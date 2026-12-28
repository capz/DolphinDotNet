/* Read-only ODE adapters for loose assets. Protocol references: Swiss
 * 6314f665, devices/flippydrive/flippy.c and wiikeyfusion/wkf.c.
 * Use libogc2's queued DI API and timeout handling throughout. */
#include <limits.h>

static int ode_imm(u32 opcode,u32 arg,u32 value,u32 *response) {
  dvdcmdblk block={0};
  dvdcmdbuf command={opcode,arg,value};
  return DVD_ReadImmPrio(&block,command,response,response?4:0,2);
}

/* FlippyDrive provides file handles, not a sector interface. All command
 * replies are little endian and all DMA transfers are cache-line sized. */
typedef struct { u32 position, length; u8 handle; } FlippyFile;
static int flippy_error(struct _reent *r,int code) {
  r->_errno=code;
  return -1;
}
static int flippy_status(u8 *handle,u64 *length) {
  u8 status[32] ATTRIBUTE_ALIGN(32);
  dvdcmdblk block={0};
  dvdcmdbuf command={0xb5000000,0,0};
  if(DVD_ReadDmaPrio(&block,command,status,sizeof(status),0)!=32)return EIO;
  u32 result=0;
  for(int i=3;i>=0;i--)result=(result<<8)|status[i];
  if(result)return result==4||result==5?ENOENT:EIO;
  if(handle)*handle=status[12];
  if(length){
    *length=0;
    for(int i=11;i>=4;i--)*length=(*length<<8)|status[i];
  }
  return 0;
}
static int flippy_close(struct _reent *r,void *state) {
  FlippyFile *f=state;
  if(ode_imm(0xb500000b|((u32)f->handle<<16),0,0,NULL)<0 ||
     flippy_status(NULL,NULL))return flippy_error(r,EIO);
  return 0;
}
static int flippy_open(struct _reent *r,void *state,const char *path,int flags,int mode) {
  (void)mode;
  if((flags&O_ACCMODE)!=O_RDONLY || (flags&(O_CREAT|O_TRUNC|O_APPEND)))
    return flippy_error(r,EROFS);
  const char *name=strchr(path,':');
  if(!name||name[1]!='/')return flippy_error(r,EINVAL);
  if(strlen(++name)>=256)return flippy_error(r,ENAMETOOLONG);
  u8 request[288] ATTRIBUTE_ALIGN(32)={0};
  strcpy((char *)request,name);
  request[257]=7; /* disable cache, fast seek and simulated drive speed */
  dvdcmdbuf command={strncmp(path,"fdffs:",6)==0?0xb5000011:0xb500000a,0,0};
  dvdcmdblk block={0};
  if(DVD_WriteDmaPrio(&block,command,request,sizeof(request),2)!=288)return flippy_error(r,EIO);
  FlippyFile *f=state;
  u64 length=0;
  int error=flippy_status(&f->handle,&length);
  if(error)return flippy_error(r,error);
  if(length>INT32_MAX){flippy_close(r,f);return flippy_error(r,EFBIG);}
  f->length=(u32)length;
  f->position=0;
  return (int)(intptr_t)state;
}
static ssize_t flippy_read(struct _reent *r,void *state,char *data,size_t length) {
  FlippyFile *f=state;
  if(f->position>=f->length)return 0;
  if(length>f->length-f->position)length=f->length-f->position;
  u8 bounce[512] ATTRIBUTE_ALIGN(32);
  size_t done=0;
  while(done<length){
    size_t n=length-done;
    if(n>sizeof(bounce))n=sizeof(bounce);
    u32 dma=(n+31)&~31u;
    dvdcmdbuf cmd={0xb5000008|((u32)f->handle<<16),f->position,n};
    dvdcmdblk block={0};
    if(DVD_ReadDmaPrio(&block,cmd,bounce,dma,2)!=(s32)dma)
      return done?(ssize_t)done:flippy_error(r,EIO);
    memcpy(data+done,bounce,n);
    f->position+=n;
    done+=n;
  }
  return (ssize_t)done;
}
static off_t flippy_seek(struct _reent *r,void *state,off_t offset,int origin) {
  FlippyFile *f=state;
  int64_t base=origin==SEEK_SET?0:origin==SEEK_CUR?(int64_t)f->position:
               origin==SEEK_END?(int64_t)f->length:-1;
  if(base<0||offset < -base||offset>INT32_MAX-base)return flippy_error(r,EINVAL);
  return f->position=(u32)(base+offset);
}
static int flippy_fstat(struct _reent *r,void *state,struct stat *st) {
  (void)r;
  memset(st,0,sizeof(*st));
  st->st_mode=S_IFREG|0444;
  st->st_nlink=1;
  st->st_size=((FlippyFile *)state)->length;
  return 0;
}
static int flippy_stat(struct _reent *r,const char *path,struct stat *st) {
  FlippyFile f;
  if(flippy_open(r,&f,path,O_RDONLY,0)==-1)return -1;
  flippy_fstat(r,&f,st);
  return flippy_close(r,&f);
}
#define FLIPPY_DEVICE(label) { .name=label,.structSize=sizeof(FlippyFile), \
  .open_r=flippy_open,.close_r=flippy_close,.read_r=flippy_read, \
  .seek_r=flippy_seek,.fstat_r=flippy_fstat,.stat_r=flippy_stat }
static const devoptab_t flippy_sd=FLIPPY_DEVICE("fldrv");
static const devoptab_t flippy_flash=FLIPPY_DEVICE("fdffs");
static bool flippy_mount(int device) {
  DVD_Init();
  dvddrvinfo info ATTRIBUTE_ALIGN(32);
  dvdcmdblk block={0};
  if(DVD_Inquiry(&block,&info)<0||info.rel_date!=0x20220426||info.pad[4]<1)return false;
  return AddDevice(device==DND_FLIPPY?&flippy_sd:&flippy_flash)>=0;
}

/* Wiikey/Wasp Fusion presents its card via the DI read command. Only set
 * volatile mapping registers after the SPI ID and card checks succeed. */
static bool wkf_present(DISC_INTERFACE *disc) {
  (void)disc;
  u32 status=0;
  return ode_imm(0xdf000000,0x10000,0,&status)==4 && status!=UINT32_MAX &&
         (status&0xf0000)!=0x70000;
}
static bool wkf_start(DISC_INTERFACE *disc) {
  DVD_Init();
  u32 id=0;
  if(ode_imm(0xdf000000,0xe0009f00,0,&id)!=4||!id||id==UINT32_MAX||!wkf_present(disc))return false;
  DVD_Reset(DVD_RESETHARD);
  usleep(300000);
  return ode_imm(0xdd000000,0,0,NULL)>=0 && ode_imm(0xdd000000,2,0,NULL)>=0 &&
         ode_imm(0xdd000000,4,0xffff,NULL)>=0 && ode_imm(0xde000000,0,0x5a000000,NULL)>=0;
}
static bool wkf_read(DISC_INTERFACE *disc,sec_t sector,sec_t count,void *data) {
  (void)disc;
  if((uint64_t)sector+count>UINT32_MAX)return false;
  u8 buffer[512] ATTRIBUTE_ALIGN(32);
  for(;count;count--,sector++) {
    dvdcmdblk block={0};
    dvdcmdbuf cmd={0xa8000000,0,sizeof(buffer)};
    if(ode_imm(0xde000000,sector,0x5a000000,NULL)<0 ||
       DVD_ReadDmaPrio(&block,cmd,buffer,sizeof(buffer),2)!=512)return false;
    memcpy(data,buffer,sizeof(buffer));
    data=(u8 *)data+sizeof(buffer);
  }
  return true;
}
static bool wkf_flush(DISC_INTERFACE *disc){(void)disc;return true;}
static bool wkf_stop(DISC_INTERFACE *disc){
  (void)disc;
  return ode_imm(0xde000000,0,0x5a000000,NULL)>=0;
}
static DISC_INTERFACE wkf_interface={
  .ioType=0x574b4621,.features=FEATURE_MEDIUM_CANREAD|FEATURE_GAMECUBE_DVD,
  .startup=wkf_start,.isInserted=wkf_present,.readSectors=wkf_read,
  .flush=wkf_flush,.shutdown=wkf_stop,.numberOfSectors=UINT32_MAX,
  .sectorsPerBlock=1,.bytesPerSector=512
};
