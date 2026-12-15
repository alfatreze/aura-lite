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

static u8* sStagedLoader9 = nullptr;
static u32 sStagedLoader9Size = 0;
static u32 sStagedLoader9Padded = 0;
static u8* sStagedLoader7 = nullptr;
static u32 sStagedLoader7Size = 0;
static u32 sStagedLoader7Padded = 0;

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

static bool readPaddedLoaderBinary(
    const char* path,
    u32 minSize,
    u32 maxSize,
    u8*& outBuf,
    u32& outSize,
    u32& outPaddedSize,
    char* outError,
    size_t outErrorLen)
{
    outBuf = nullptr;
    outSize = 0;
    outPaddedSize = 0;

    File f;
    if (f.Open(path, FA_OPEN_EXISTING | FA_READ) != FR_OK)
    {
        if (outError && outErrorLen > 0)
            snprintf(outError, outErrorLen, "Missing %s", path);
        return false;
    }

    const u32 sz = f.GetSize();
    if (sz < minSize || sz > maxSize)
    {
        f.Close();
        if (outError && outErrorLen > 0)
            snprintf(outError, outErrorLen, "Invalid %s size", path);
        return false;
    }

    const u32 paddedSize = (sz + 31u) & ~31u;
    u8* buf = new(cache_align) u8[paddedSize];
    if (!buf)
    {
        f.Close();
        if (outError && outErrorLen > 0)
            snprintf(outError, outErrorLen, "Out of memory: %s", path);
        return false;
    }

    u32 bytesRead = 0;
    const FRESULT fr = f.Read(buf, sz, bytesRead);
    f.Close();
    if (fr != FR_OK || bytesRead != sz)
    {
        delete[] buf;
        if (outError && outErrorLen > 0)
            snprintf(outError, outErrorLen, "Read failed: %s", path);
        return false;
    }

    if (paddedSize > sz)
        memset(buf + sz, 0, paddedSize - sz);

    outBuf = buf;
    outSize = sz;
    outPaddedSize = paddedSize;
    return true;
}

bool pload_hasStagedBinaries()
{
    return sStagedLoader9 != nullptr && sStagedLoader7 != nullptr &&
           sStagedLoader9Size > 0 && sStagedLoader7Size > 0;
}

void pload_releaseStagedBinaries()
{
    delete[] sStagedLoader9;
    delete[] sStagedLoader7;
    sStagedLoader9 = nullptr;
    sStagedLoader9Size = 0;
    sStagedLoader9Padded = 0;
    sStagedLoader7 = nullptr;
    sStagedLoader7Size = 0;
    sStagedLoader7Padded = 0;
}

bool pload_validateBinaries(char* outError, size_t outErrorLen)
{
    pload_releaseStagedBinaries();

    u8* buf9 = nullptr;
    u8* buf7 = nullptr;
    u32 sz9 = 0, padded9 = 0;
    u32 sz7 = 0, padded7 = 0;

    if (!readPaddedLoaderBinary(
            PICO_LOADER_9_PATH, PLOAD_MIN_ARM9_SIZE, PLOAD_MAX_ARM9_SIZE,
            buf9, sz9, padded9, outError, outErrorLen))
    {
        return false;
    }

    if (!readPaddedLoaderBinary(
            PICO_LOADER_7_PATH, static_cast<u32>(offsetof(pload_header7_t, v2)), PLOAD_MAX_ARM7_SIZE,
            buf7, sz7, padded7, outError, outErrorLen))
    {
        delete[] buf9;
        return false;
    }

    if (!pload_validate_images(buf9, sz9, buf7, sz7, nullptr, outError, outErrorLen))
    {
        delete[] buf9;
        delete[] buf7;
        return false;
    }

    sStagedLoader9 = buf9;
    sStagedLoader9Size = sz9;
    sStagedLoader9Padded = padded9;
    sStagedLoader7 = buf7;
    sStagedLoader7Size = sz7;
    sStagedLoader7Padded = padded7;
    return true;
}

bool pload_start(char* outError, size_t outErrorLen)
{
    // P1-06: Reuse the single validated owned ARM9/ARM7 buffer pair staged before video teardown
    // rather than re-reading and re-allocating 3x after display blanking.
    if (!pload_hasStagedBinaries() && !pload_validateBinaries(outError, outErrorLen))
    {
        return false;
    }

    if (!pload_validate_images(
            sStagedLoader9, sStagedLoader9Size,
            sStagedLoader7, sStagedLoader7Size,
            nullptr, outError, outErrorLen))
    {
        pload_releaseStagedBinaries();
        return false;
    }

    u8* picoLoader9 = sStagedLoader9;
    const u32 picoLoader9Size = sStagedLoader9Size;
    const u32 padded9 = sStagedLoader9Padded;
    u8* picoLoader7 = sStagedLoader7;
    const u32 picoLoader7Size = sStagedLoader7Size;
    const u32 padded7 = sStagedLoader7Padded;
    sStagedLoader9 = nullptr;
    sStagedLoader9Size = 0;
    sStagedLoader9Padded = 0;
    sStagedLoader7 = nullptr;
    sStagedLoader7Size = 0;
    sStagedLoader7Padded = 0;

    // Stage header fields in cached RAM before flushing and DMA'ing to VRAM-C/D,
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

    // Map full 256 KiB VRAM A+B for ARM9 loader and 256 KiB VRAM C+D for ARM7 loader.
    mem_setVramAMapping(MEM_VRAM_AB_LCDC);
    mem_setVramBMapping(MEM_VRAM_AB_LCDC);
    mem_setVramCMapping(MEM_VRAM_C_LCDC);
    mem_setVramDMapping(MEM_VRAM_D_LCDC);

    DC_FlushRange(picoLoader9, padded9);
    dma_ntrCopy16(3, picoLoader9, (void*)0x06800000, (picoLoader9Size + 1u) & ~1u);
    delete[] picoLoader9;

    DC_FlushRange(picoLoader7, padded7);
    dma_ntrCopy16(3, picoLoader7, (void*)0x06840000, (picoLoader7Size + 1u) & ~1u);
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