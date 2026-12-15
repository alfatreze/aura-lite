#include "common.h"
#include <nds/arm9/video.h>
#include "services/process/ProcessManager.h"
#include <picoLoaderBootstrap.h>
#include "PicoLoaderProcess.h"

extern ProcessManager gProcessManager;
class App;

void PicoLoaderProcess::Run()
{
    char errBuf[64]{};
    if (!pload_hasStagedBinaries() && !pload_validateBinaries(errBuf, sizeof(errBuf)))
    {
        pload_releaseStagedBinaries();
        gProcessManager.Goto<App>();
        return;
    }

    const u32 savedDispcnt = REG_DISPCNT;
    const u32 savedDispcntSub = REG_DISPCNT_SUB;
    const u16 savedBright = REG_MASTER_BRIGHT;
    const u16 savedBrightSub = REG_MASTER_BRIGHT_SUB;

    REG_MASTER_BRIGHT = 0x401F;
    REG_MASTER_BRIGHT_SUB = 0x401F;
    REG_DISPCNT = 0;
    REG_DISPCNT_SUB = 0;
    if (!pload_start(errBuf, sizeof(errBuf)))
    {
        pload_releaseStagedBinaries();
        REG_DISPCNT = savedDispcnt;
        REG_DISPCNT_SUB = savedDispcntSub;
        REG_MASTER_BRIGHT = savedBright;
        REG_MASTER_BRIGHT_SUB = savedBrightSub;
        gProcessManager.Goto<App>();
    }
}
