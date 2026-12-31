#ifndef CARD_TEST_SYSTEM_H
#define CARD_TEST_SYSTEM_H
#include <gccore.h>
typedef struct {
    u8 flash_id[2][12];
    u32 wirelessKbd_id;
    u16 wirelessPad_id[4];
    u8 dvderr_code,padding,flashID_chksum[2];
    u16 gbs,padding1;
} syssramex;
syssramex *__SYS_LockSramEx(void);
u32 __SYS_UnlockSramEx(u32);
#endif
