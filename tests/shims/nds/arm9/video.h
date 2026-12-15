#pragma once
#include <nds/ndstypes.h>

extern u32 gHostRegDispcnt;
extern u32 gHostRegDispcntSub;
extern u16 gHostRegMasterBright;
extern u16 gHostRegMasterBrightSub;

#define REG_DISPCNT           gHostRegDispcnt
#define REG_DISPCNT_SUB       gHostRegDispcntSub
#define REG_MASTER_BRIGHT     gHostRegMasterBright
#define REG_MASTER_BRIGHT_SUB gHostRegMasterBrightSub
