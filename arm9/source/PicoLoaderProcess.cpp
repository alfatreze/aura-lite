#include "common.h"
#include <nds/arm9/video.h>
#include "picoLoaderBootstrap.h"
#include "PicoLoaderProcess.h"

void PicoLoaderProcess::Run()
{
    char errBuf[64]{};
    if (!pload_validateBinaries(errBuf, sizeof(errBuf)))
        return;

    REG_MASTER_BRIGHT = 0x401F;
    REG_MASTER_BRIGHT_SUB = 0x401F;
    REG_DISPCNT = 0;
    REG_DISPCNT_SUB = 0;
    if (!pload_start(errBuf, sizeof(errBuf)))
    {
        REG_MASTER_BRIGHT = 0;
        REG_MASTER_BRIGHT_SUB = 0;
    }
}
