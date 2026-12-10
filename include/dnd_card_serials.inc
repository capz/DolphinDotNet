/* Shared by the two exclusive memory-card mount owners. The caller must own
 * a current initialized CARD attachment and check its removal flag again
 * before publishing the local result. Never derive the device ID from a save
 * image: SRAM contains the Flash ID established by the current CARD mount. */
#include <ogc/system.h>
extern syssramex *__SYS_LockSramEx(void);
extern u32 __SYS_UnlockSramEx(u32 write);

static int card_serial_snapshot(int slot,const void *work,int fields,
                                const volatile bool *removed,
                                unsigned char result[20]) {
    if(slot<0||slot>1||!work||!removed||*removed)return -1001;
    if(fields<1||fields>3)return -1002;
    s32 size=0,sector=0;
    int rc=CARD_ProbeEx(slot,&size,&sector);
    if(*removed)return -1001;
    if(rc<0)return rc;
    if(size<=0||sector<=0)return -1002;
    unsigned char snapshot[20]={0};
    if(fields&1) {
        syssramex *sram=__SYS_LockSramEx();
        if(!sram)return CARD_ERROR_BUSY;
        unsigned sum=0;
        for(int i=0;i<12;i++){snapshot[i]=sram->flash_id[slot][i];sum+=snapshot[i];}
        unsigned char checksum=sram->flashID_chksum[slot];
        __SYS_UnlockSramEx(0);
        if(*removed)return -1001;
        if((unsigned char)~sum!=checksum)return CARD_ERROR_IOERROR;
    }
    if(fields&2) {
        /* libogc2 has no CARD_GetSerialNo symbol. This is its libogc equivalent:
         * serial1 = word[0]^word[2]^word[4]^word[6], serial2 uses the odd words.
         * XOR bytes in their saved big-endian order so host and PPC agree. */
        const unsigned char *header=work;
        for(int i=0;i<8;i++)snapshot[12+i]=header[i]^header[8+i]^header[16+i]^header[24+i];
    }
    rc=CARD_ProbeEx(slot,&size,&sector);
    if(*removed)return -1001;
    if(rc<0)return rc;
    memcpy(result,snapshot,sizeof(snapshot));
    return 0;
}
