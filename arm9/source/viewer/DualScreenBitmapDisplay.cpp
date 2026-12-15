#include "common.h"
#include <libtwl/dma/dmaNitro.h>
#include <libtwl/gfx/gfx.h>
#include <libtwl/gfx/gfxBackground.h>
#include <libtwl/gfx/gfxWindow.h>
#include <libtwl/mem/memVram.h>
#include <libtwl/sys/sysPower.h>
#include "animation/Animator.h"
#include "gui/materialDesign.h"
#include "VBlank.h"
#include "DualScreenBitmapDisplay.h"

namespace
{
    constexpr u16 BG_BMP16_256x256_BASE0 = (1u << 14) | (1u << 7) | (1u << 2);
    vu16* const MAIN_BG_VRAM = reinterpret_cast<vu16*>(0x06000000);
    vu16* const SUB_BG_VRAM = reinterpret_cast<vu16*>(0x06200000);
}

void DualScreenBitmapDisplay::Initialize(const u16* initialTop, const u16* initialBottom)
{
    mem_setVramFMapping(MEM_VRAM_FG_LCDC);
    mem_setVramGMapping(MEM_VRAM_FG_LCDC);
    mem_setVramAMapping(MEM_VRAM_AB_MAIN_BG_00000);
    mem_setVramCMapping(MEM_VRAM_C_SUB_BG_00000);

    VBlank::Wait();
    sys_setMainEngineToBottomScreen();
    REG_DISPCNT = (1u << 16) | 5 | (1u << 11);
    REG_DISPCNT_SUB = (1u << 16) | 5 | (1u << 11);
    REG_BG3CNT = BG_BMP16_256x256_BASE0;
    REG_BG3CNT_SUB = BG_BMP16_256x256_BASE0;
    REG_BG3PA = 0x100;
    REG_BG3PB = 0;
    REG_BG3PC = 0;
    REG_BG3PD = 0x100;
    REG_BG3X = 0;
    REG_BG3Y = 0;
    REG_BG3PA_SUB = 0x100;
    REG_BG3PB_SUB = 0;
    REG_BG3PC_SUB = 0;
    REG_BG3PD_SUB = 0x100;
    REG_BG3X_SUB = 0;
    REG_BG3Y_SUB = 0;
    REG_WININ = 0;
    REG_WINOUT = 0;
    REG_BLDCNT = 0;
    REG_BLDCNT_SUB = 0;
    REG_MASTER_BRIGHT = 0x4010;
    REG_MASTER_BRIGHT_SUB = 0x4010;

    Present(initialTop, initialBottom);

    // Smooth 10-frame fade in
    Animator<int> fade(16, 0, 10, &md::sys::motion::easing::linear);
    while (!fade.Update())
    {
        VBlank::Wait();
        u16 val = static_cast<u16>(0x4000 | fade.GetValue());
        REG_MASTER_BRIGHT = val;
        REG_MASTER_BRIGHT_SUB = val;
    }
    REG_MASTER_BRIGHT = 0;
    REG_MASTER_BRIGHT_SUB = 0;
}

void DualScreenBitmapDisplay::Present(const u16* topBackBuf, const u16* bottomBackBuf) const
{
    if (bottomBackBuf)
        dma_ntrCopy32(3, bottomBackBuf, MAIN_BG_VRAM, 256 * 192 * 2);
    if (topBackBuf)
        dma_ntrCopy32(3, topBackBuf, SUB_BG_VRAM, 256 * 192 * 2);
}

void DualScreenBitmapDisplay::FadeOut()
{
    Animator<int> fade(0, 16, 8, &md::sys::motion::easing::linear);
    while (!fade.Update())
    {
        VBlank::Wait();
        u16 val = static_cast<u16>(0x4000 | fade.GetValue());
        REG_MASTER_BRIGHT = val;
        REG_MASTER_BRIGHT_SUB = val;
    }
    REG_MASTER_BRIGHT = 0x4010;
    REG_MASTER_BRIGHT_SUB = 0x4010;
    REG_DISPCNT = 0;
    REG_DISPCNT_SUB = 0;
    REG_BG3CNT = 0;
    REG_BG3CNT_SUB = 0;
    REG_BG3PA = 0;
    REG_BG3PB = 0;
    REG_BG3PC = 0;
    REG_BG3PD = 0;
    REG_BG3X = 0;
    REG_BG3Y = 0;
    REG_BG3PA_SUB = 0;
    REG_BG3PB_SUB = 0;
    REG_BG3PC_SUB = 0;
    REG_BG3PD_SUB = 0;
    REG_BG3X_SUB = 0;
    REG_BG3Y_SUB = 0;

    // Clear 16-bit viewer framebuffers from VRAM_A/VRAM_C before handing banks back to App
    mem_setVramAMapping(MEM_VRAM_AB_LCDC);
    mem_setVramCMapping(MEM_VRAM_C_LCDC);
    for (vu32* p = reinterpret_cast<vu32*>(0x06800000); p < reinterpret_cast<vu32*>(0x06820000); ++p)
        *p = 0;
    for (vu32* p = reinterpret_cast<vu32*>(0x06840000); p < reinterpret_cast<vu32*>(0x06860000); ++p)
        *p = 0;

    mem_setVramAMapping(MEM_VRAM_AB_TEX_SLOT_1);
    mem_setVramCMapping(MEM_VRAM_C_SUB_BG_00000);
    mem_setVramFMapping(MEM_VRAM_FG_MAIN_BG_00000);
    mem_setVramGMapping(MEM_VRAM_FG_MAIN_BG_04000);
}
