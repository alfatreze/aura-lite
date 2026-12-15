#include "common.h"
#include <nds/arm9/video.h>
#include <nds/arm9/cache.h>
#include "core/Environment.h"
#include <string.h>
#include <libtwl/rtos/rtosIrq.h>
#include <libtwl/mem/memVram.h>
#include <libtwl/dma/dmaNitro.h>
#include <libtwl/dma/dmaTwl.h>
#include <libtwl/ipc/ipcFifoSystem.h>
#include "ipcChannels.h"
#include "fat/File.h"
#include "core/StringUtil.h"
#include "picoLoaderBootstrap.h"

#define PICO_LOADER_9_PATH    "/_pico/picoLoader9.bin"
#define PICO_LOADER_7_PATH    "/_pico/picoLoader7.bin"

typedef void (*pico_loader_9_func_t)(void);

static pload_params_t sLoadParams;
static char sLauncherPath[256] alignas(32);
static PicoLoaderBootDrive sBootDrive;
static const pload_cheats_t* sCheatData = nullptr;
static int8_t sGameLanguage = -1;
static bool sEnhancedExitEnable = false;
static u16 sExitComboKeys = 0;

pload_params_t* pload_getLoadParams()
{
    return &sLoadParams;
}

void pload_setBootDrive(PicoLoaderBootDrive bootDrive)
{
    sBootDrive = bootDrive;
}

void pload_setLauncherPath(const char* launcherPath)
{
    StringUtil::Copy(sLauncherPath, launcherPath, sizeof(sLauncherPath));
}

void pload_setCheatData(const pload_cheats_t* cheatData)
{
    sCheatData = cheatData;
}

void pload_setGameLanguage(int8_t lang)
{
    sGameLanguage = lang;
}

void pload_setEnhancedExit(bool enable, u16 exitComboKeys)
{
    sEnhancedExitEnable = enable;
    sExitComboKeys = exitComboKeys;
}

static bool validateSingleLoaderBinary(const char* path, u32 minSize, u32& outSize, char* outError, size_t outErrorLen)
{
    File f;
    if (f.Open(path, FA_OPEN_EXISTING | FA_READ) != FR_OK)
    {
        if (outError && outErrorLen > 0)
            snprintf(outError, outErrorLen, "Missing %s", path);
        return false;
    }
    u32 sz = f.GetSize();
    if (sz < minSize || sz > 256u * 1024u)
    {
        f.Close();
        if (outError && outErrorLen > 0)
            snprintf(outError, outErrorLen, "Corrupt size in %s", path);
        return false;
    }
    outSize = sz;
    f.Close();
    return true;
}

bool pload_validateBinaries(char* outError, size_t outErrorLen)
{
    u32 sz9 = 0, sz7 = 0;
    if (!validateSingleLoaderBinary(PICO_LOADER_9_PATH, 512, sz9, outError, outErrorLen))
        return false;
    if (!validateSingleLoaderBinary(PICO_LOADER_7_PATH, sizeof(pload_header7_t), sz7, outError, outErrorLen))
        return false;
    return true;
}

bool pload_start(char* outError, size_t outErrorLen)
{
    // [N5] Validate & read both binaries BEFORE blanking screens, touching VRAM, or disabling IRQs.
    auto file = new File();
    if (file->Open(PICO_LOADER_9_PATH, FA_OPEN_EXISTING | FA_READ) != FR_OK)
    {
        delete file;
        if (outError && outErrorLen > 0) snprintf(outError, outErrorLen, "Missing %s", PICO_LOADER_9_PATH);
        return false;
    }
    u32 picoLoader9Size = file->GetSize();
    if (picoLoader9Size < 512 || picoLoader9Size > 256u * 1024u)
    {
        file->Close();
        delete file;
        if (outError && outErrorLen > 0) snprintf(outError, outErrorLen, "Invalid picoLoader9.bin size");
        return false;
    }
    auto picoLoader9 = new(cache_align) u8[picoLoader9Size];
    u32 bytesRead9 = 0;
    FRESULT fr9 = file->Read(picoLoader9, picoLoader9Size, bytesRead9);
    file->Close();
    if (fr9 != FR_OK || bytesRead9 != picoLoader9Size)
    {
        delete[] picoLoader9;
        delete file;
        if (outError && outErrorLen > 0) snprintf(outError, outErrorLen, "Read failed: picoLoader9.bin");
        return false;
    }

    if (file->Open(PICO_LOADER_7_PATH, FA_OPEN_EXISTING | FA_READ) != FR_OK)
    {
        delete[] picoLoader9;
        delete file;
        if (outError && outErrorLen > 0) snprintf(outError, outErrorLen, "Missing %s", PICO_LOADER_7_PATH);
        return false;
    }
    u32 picoLoader7Size = file->GetSize();
    if (picoLoader7Size < sizeof(pload_header7_t) || picoLoader7Size > 256u * 1024u)
    {
        file->Close();
        delete[] picoLoader9;
        delete file;
        if (outError && outErrorLen > 0) snprintf(outError, outErrorLen, "Invalid picoLoader7.bin size");
        return false;
    }
    auto picoLoader7 = new(cache_align) u8[picoLoader7Size];
    u32 bytesRead7 = 0;
    FRESULT fr7 = file->Read(picoLoader7, picoLoader7Size, bytesRead7);
    file->Close();
    delete file;
    if (fr7 != FR_OK || bytesRead7 != picoLoader7Size)
    {
        delete[] picoLoader9;
        delete[] picoLoader7;
        if (outError && outErrorLen > 0) snprintf(outError, outErrorLen, "Read failed: picoLoader7.bin");
        return false;
    }

    // Stage header fields in cached RAM before flushing and DMA'ing to VRAM-C,
    // avoiding 8-bit VRAM writes and preserving apiVersion / PLE1 safety guards.
    auto* header = reinterpret_cast<pload_header7_t*>(picoLoader7);
    header->bootDrive = static_cast<uint16_t>(sBootDrive);
    memcpy(&header->loadParams, &sLoadParams, sizeof(pload_params_t));
    if (header->apiVersion >= 2)
    {
        memcpy(&header->v2.launcherPath, sLauncherPath, sizeof(header->v2.launcherPath));
    }
    if (header->apiVersion >= 3)
    {
        header->v3.cheats = sCheatData;
    }
    pload_apply_extended_header(
        header,
        sGameLanguage >= 0 ? static_cast<uint8_t>(sGameLanguage) : 0u,
        sGameLanguage >= 0,
        sEnhancedExitEnable ? PLOAD_ENHANCED_FLAG_QUICK_RETURN : 0u,
        sEnhancedExitEnable ? sExitComboKeys : 0u);

    mem_setVramAMapping(MEM_VRAM_AB_LCDC);
    mem_setVramCMapping(MEM_VRAM_C_LCDC);
    mem_setVramDMapping(MEM_VRAM_D_LCDC);

    DC_FlushRange(picoLoader9, picoLoader9Size);
    dma_ntrCopy16(3, picoLoader9, (void*)0x06800000, (picoLoader9Size + 1) & ~1);
    delete[] picoLoader9;

    DC_FlushRange(picoLoader7, picoLoader7Size);
    dma_ntrCopy16(3, picoLoader7, (void*)0x06840000, (picoLoader7Size + 1) & ~1);
    delete[] picoLoader7;

    rtos_disableIrqs();
    REG_IME = 0;

    dma_ntrStopSafe(0);
    dma_ntrStopSafe(1);
    dma_ntrStopSafe(2);
    dma_ntrStopSafe(3);

    if (Environment::IsDsiMode())
    {
        REG_NDMA0CNT = 0;
        REG_NDMA1CNT = 0;
        REG_NDMA2CNT = 0;
        REG_NDMA3CNT = 0;
    }

    DC_FlushAll();
    DC_InvalidateAll();
    IC_InvalidateAll();

    mem_setVramCMapping(MEM_VRAM_C_ARM7_00000);
    mem_setVramDMapping(MEM_VRAM_D_ARM7_20000);
    ipc_sendFifoMessage(IPC_CHANNEL_LOADER, 1);
    ((pico_loader_9_func_t)0x06800000)();
    return true;
}