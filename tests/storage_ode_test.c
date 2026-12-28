/* Exercise the read-only adapters with a deterministic DI transport. */
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "dnd_storage.h"
typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;
typedef u32 sec_t;
typedef int32_t s32;
typedef int dvdcmdblk;
typedef u32 dvdcmdbuf[3];
typedef struct {u32 rel_date;u8 pad[24];} dvddrvinfo;
#define ATTRIBUTE_ALIGN(n) __attribute__((aligned(n)))
#define DVD_RESETHARD 0
#define FEATURE_MEDIUM_CANREAD 1
#define FEATURE_GAMECUBE_DVD 256
struct _reent {int _errno;};
typedef struct {const char *name;size_t structSize;
  int (*open_r)(struct _reent*,void*,const char*,int,int);
  int (*close_r)(struct _reent*,void*);
  ssize_t (*read_r)(struct _reent*,void*,char*,size_t);
  off_t (*seek_r)(struct _reent*,void*,off_t,int);
  int (*fstat_r)(struct _reent*,void*,struct stat*);
  int (*stat_r)(struct _reent*,const char*,struct stat*);
} devoptab_t;
typedef struct disc DISC_INTERFACE;
struct disc {u32 ioType,features;
 bool (*startup)(DISC_INTERFACE*),(*isInserted)(DISC_INTERFACE*);
 bool (*readSectors)(DISC_INTERFACE*,sec_t,sec_t,void*);
 bool (*flush)(DISC_INTERFACE*),(*shutdown)(DISC_INTERFACE*);
 u32 numberOfSectors,sectorsPerBlock,bytesPerSector;
};
static u32 drive,sector;
static int AddDevice(const devoptab_t *dev){return !strcmp(dev->name,"fldrv")?1:-1;}
static void DVD_Init(void){}
static void DVD_Reset(int reset){(void)reset;}
static int DVD_Inquiry(dvdcmdblk *b,dvddrvinfo *i){(void)b;i->rel_date=drive;i->pad[4]=1;return 32;}
static int DVD_ReadImmPrio(dvdcmdblk *b,dvdcmdbuf c,u32 *out,int n,int p){
 (void)b;(void)p;
 if(out)*out=drive;
 if(c[0]==0xde000000)sector=c[1];
 return n;
}
static int DVD_WriteDmaPrio(dvdcmdblk *b,dvdcmdbuf c,u8 *data,int n,int p){
 (void)b;(void)p;
 assert(c[0]==0xb500000a && n==288 && !strcmp((char*)data,"/game.bin") && data[257]==7);
 return n;
}
static int DVD_ReadDmaPrio(dvdcmdblk *b,dvdcmdbuf c,u8 *data,int n,int p){
 (void)b;(void)p;
 assert(!((uintptr_t)data%32)&&!(n%32));
 if(c[0]==0xb5000000){memset(data,0,n);data[5]=2;data[4]=1;data[12]=2;}
 else if(c[0]==0xa8000000)memset(data,sector,n);
 else {assert(c[0]==0xb5020008&&c[2]<=(u32)n);memset(data,c[1]?2:1,n);}
 return n;
}
#include "../source/storage_ode.inc"
int main(void){
 struct _reent r={0};FlippyFile f;char data[1024];
 assert(!flippy_mount(DND_FLIPPY)&&!wkf_start(&wkf_interface));
 drive=0x20220426;assert(flippy_mount(DND_FLIPPY));
 assert(flippy_open(&r,&f,"fldrv:/game.bin",O_WRONLY,0)==-1&&r._errno==EROFS);
 assert(flippy_open(&r,&f,"fldrv:/game.bin",O_RDONLY,0)!=-1);
 assert(flippy_read(&r,&f,data,sizeof(data))==513&&data[0]==1&&data[512]==2);
 assert(flippy_read(&r,&f,data,1)==0&&flippy_seek(&r,&f,-1,SEEK_END)==512);
 assert(flippy_close(&r,&f)==0);
 drive=1;assert(wkf_start(&wkf_interface)&&wkf_read(&wkf_interface,8,2,data));
 assert(data[0]==8&&data[512]==9&&wkf_stop(&wkf_interface)&&sector==0);
}
