#include <cstdio>
#include <cstring>
#include <vector>
#include <stdint.h>

extern "C" {
#include "ff.h"
#include "diskio.h"
}

namespace {

constexpr uint32_t kSectorSize = 512u;
constexpr uint32_t kTotalSectors = 67584u;
constexpr uint32_t kReservedSectors = 32u;
constexpr uint32_t kFatSizeSectors = 528u;
constexpr uint32_t kFat1Start = kReservedSectors;
constexpr uint32_t kFat2Start = kReservedSectors + kFatSizeSectors;
constexpr uint32_t kFsInfoSector = 1u;

struct FakeBlockDevice {
    std::vector<uint8_t> sectors;
    bool failFat2Writes = false;
    bool failFsInfoWrites = false;
    uint32_t fat2WriteFailures = 0;
    uint32_t fsInfoWriteFailures = 0;

    void FormatFat32() {
        sectors.assign(static_cast<size_t>(kTotalSectors) * kSectorSize, 0u);
        failFat2Writes = false;
        failFsInfoWrites = false;
        fat2WriteFailures = 0;
        fsInfoWriteFailures = 0;

        auto put16 = [&](uint32_t sec, uint32_t off, uint16_t v) {
            uint8_t* p = &sectors[static_cast<size_t>(sec) * kSectorSize + off];
            p[0] = static_cast<uint8_t>(v & 0xFFu);
            p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        };
        auto put32 = [&](uint32_t sec, uint32_t off, uint32_t v) {
            uint8_t* p = &sectors[static_cast<size_t>(sec) * kSectorSize + off];
            p[0] = static_cast<uint8_t>(v & 0xFFu);
            p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
            p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
            p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
        };

        // Boot sector (SFD FAT32 volume at sector 0)
        uint8_t* bs = &sectors[0];
        bs[0] = 0xEB; bs[1] = 0x58; bs[2] = 0x90;
        memcpy(bs + 3, "MSDOS5.0", 8);
        put16(0, 11, kSectorSize);
        bs[13] = 1; // SecPerClus
        put16(0, 14, static_cast<uint16_t>(kReservedSectors));
        bs[16] = 2; // NumFATs
        put16(0, 17, 0);
        put16(0, 19, 0);
        bs[21] = 0xF8;
        put16(0, 22, 0);
        put32(0, 32, kTotalSectors);
        put32(0, 36, kFatSizeSectors);
        put32(0, 44, 2); // RootClus
        put16(0, 48, static_cast<uint16_t>(kFsInfoSector));
        put16(0, 50, 6);
        bs[66] = 0x29;
        memcpy(bs + 82, "FAT32   ", 8);
        put16(0, 510, 0xAA55u);

        // FSInfo sector
        const uint32_t dataSectors = kTotalSectors - (kReservedSectors + 2u * kFatSizeSectors);
        put32(kFsInfoSector, 0, 0x41615252u);
        put32(kFsInfoSector, 484, 0x61417272u);
        put32(kFsInfoSector, 488, dataSectors - 1u);
        put32(kFsInfoSector, 492, 2u);
        put16(kFsInfoSector, 510, 0xAA55u);

        // FAT1 & FAT2 initial clusters (0, 1, 2=root)
        for (uint32_t fatBase : {kFat1Start, kFat2Start}) {
            put32(fatBase, 0, 0x0FFFFFF8u);
            put32(fatBase, 4, 0x0FFFFFFFu);
            put32(fatBase, 8, 0x0FFFFFFFu);
        }
    }
};

FakeBlockDevice gDev;

int gFailures = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        ++gFailures; \
        std::printf("[FAIL] %s (line %d)\n", msg, __LINE__); \
    } \
} while (0)

} // namespace

extern "C" {

DSTATUS disk_status(BYTE pdrv) {
    return (pdrv == 0) ? 0 : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv) {
    return (pdrv == 0) ? 0 : STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE* buff, DWORD sector, UINT count) {
    if (pdrv != 0 || !buff || count == 0) return RES_PARERR;
    if (sector + count > kTotalSectors) return RES_PARERR;
    memcpy(buff, &gDev.sectors[static_cast<size_t>(sector) * kSectorSize], static_cast<size_t>(count) * kSectorSize);
    return RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE* buff, DWORD sector, UINT count) {
    if (pdrv != 0 || !buff || count == 0) return RES_PARERR;
    if (sector + count > kTotalSectors) return RES_PARERR;
    for (UINT i = 0; i < count; ++i) {
        const uint32_t s = sector + i;
        if (gDev.failFat2Writes && s >= kFat2Start && s < kFat2Start + kFatSizeSectors) {
            ++gDev.fat2WriteFailures;
            return RES_ERROR;
        }
        if (gDev.failFsInfoWrites && s == kFsInfoSector) {
            ++gDev.fsInfoWriteFailures;
            return RES_ERROR;
        }
    }
    memcpy(&gDev.sectors[static_cast<size_t>(sector) * kSectorSize], buff, static_cast<size_t>(count) * kSectorSize);
    return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void* buff) {
    if (pdrv != 0) return RES_PARERR;
    switch (cmd) {
        case CTRL_SYNC:
            return RES_OK;
        case GET_SECTOR_SIZE:
            if (!buff) return RES_PARERR;
            *static_cast<WORD*>(buff) = static_cast<WORD>(kSectorSize);
            return RES_OK;
        case GET_BLOCK_SIZE:
            if (!buff) return RES_PARERR;
            *static_cast<DWORD*>(buff) = 1;
            return RES_OK;
        default:
            return RES_PARERR;
    }
}

int ff_cre_syncobj(BYTE vol, FF_SYNC_t* sobj) {
    (void)vol;
    static int dummy = 1;
    *sobj = &dummy;
    return 1;
}
int ff_del_syncobj(FF_SYNC_t sobj) { (void)sobj; return 1; }
int ff_req_grant(FF_SYNC_t sobj) { (void)sobj; return 1; }
void ff_rel_grant(FF_SYNC_t sobj) { (void)sobj; }

} // extern "C"

int main() {
    std::printf("=== FatFs R2-02 Real Block-Device Fault Tests ===\n");

    auto fatPath = [](const char* s) {
        static char bufs[4][64];
        static int idx = 0;
        char* b = bufs[idx++ & 3];
        memset(b, 0, 64);
        snprintf(b, 64, "%s", s);
        return b;
    };

    // 1. Fail ONLY FAT2 (mirror FAT) write -> f_sync / f_close MUST return FR_DISK_ERR and keep wflag dirty
    {
        gDev.FormatFat32();
        FATFS fs{};
        CHECK(f_mount(&fs, fatPath("fat:"), 1) == FR_OK, "mount fat: for FAT2 fault test");
        CHECK(fs.n_fats == 2 && fs.fs_type == FS_FAT32, "volume mounted as 2-FAT FAT32");

        FIL src{};
        CHECK(f_open(&src, fatPath("fat:/src.sav"), FA_WRITE | FA_CREATE_ALWAYS) == FR_OK, "create src.sav");
        UINT bw = 0;
        const char* payload = "IMPORTANT_SAVE_DATA_1234567890";
        CHECK(f_write(&src, payload, static_cast<UINT>(strlen(payload)), &bw) == FR_OK, "write src.sav");
        CHECK(f_close(&src) == FR_OK, "close src.sav");

        FIL dst{};
        CHECK(f_open(&dst, fatPath("fat:/dst.sav"), FA_WRITE | FA_CREATE_ALWAYS) == FR_OK, "create dst.sav");
        CHECK(f_write(&dst, payload, static_cast<UINT>(strlen(payload)), &bw) == FR_OK, "write dst.sav");

        gDev.failFat2Writes = true;
        const FRESULT syncRes = f_sync(&dst);
        CHECK(syncRes == FR_DISK_ERR, "f_sync must return FR_DISK_ERR when FAT2 mirror write fails");
        CHECK(gDev.fat2WriteFailures > 0, "FAT2 write failure was exercised");
        CHECK(fs.wflag == 1, "window dirty flag remains set on FAT2 failure");

        // Close also propagates error rather than returning FR_OK
        const FRESULT closeRes = f_close(&dst);
        CHECK(closeRes != FR_OK, "f_close must not return FR_OK while FAT2 mirror failed");

        // Because f_sync/f_close failed, caller preserves src.sav; then recover FAT2 and verify remount!
        gDev.failFat2Writes = false;
        FIL touch{};
        CHECK(f_open(&touch, fatPath("fat:/retry.tmp"), FA_WRITE | FA_CREATE_ALWAYS) == FR_OK, "open retry.tmp");
        CHECK(f_close(&touch) == FR_OK, "close retry.tmp flushes pending FAT window");

        // Remount cleanly and verify src.sav and FAT1==FAT2 for allocated sectors
        CHECK(f_mount(nullptr, fatPath("fat:"), 0) == FR_OK, "unmount");
        FATFS remountFs{};
        CHECK(f_mount(&remountFs, fatPath("fat:"), 1) == FR_OK, "remount after FAT2 recovery");

        FIL verifySrc{};
        CHECK(f_open(&verifySrc, fatPath("fat:/src.sav"), FA_READ | FA_OPEN_EXISTING) == FR_OK, "src.sav preserved after FAT2 failure");
        char readBuf[64]{};
        UINT br = 0;
        CHECK(f_read(&verifySrc, readBuf, static_cast<UINT>(strlen(payload)), &br) == FR_OK &&
              br == strlen(payload) && memcmp(readBuf, payload, br) == 0,
              "src.sav bytes intact after remount");
        f_close(&verifySrc);

        const int fatCmp = memcmp(
            &gDev.sectors[static_cast<size_t>(kFat1Start) * kSectorSize],
            &gDev.sectors[static_cast<size_t>(kFat2Start) * kSectorSize],
            static_cast<size_t>(kFatSizeSectors) * kSectorSize);
        CHECK(fatCmp == 0, "FAT1 and FAT2 match after recovery");
        f_mount(nullptr, fatPath("fat:"), 0);
    }

    // 2. Fail ONLY FSInfo write -> sync_fs MUST return FR_DISK_ERR and keep fs.fsi_flag == 1
    {
        gDev.FormatFat32();
        FATFS fs{};
        CHECK(f_mount(&fs, fatPath("fat:"), 1) == FR_OK, "mount fat: for FSInfo fault test");

        FIL f{};
        CHECK(f_open(&f, fatPath("fat:/fsinfo_test.bin"), FA_WRITE | FA_CREATE_ALWAYS) == FR_OK, "open fsinfo_test.bin");
        UINT bw = 0;
        const char data[1024] = {0x42};
        CHECK(f_write(&f, data, sizeof(data), &bw) == FR_OK && bw == sizeof(data), "write 2 clusters");

        gDev.failFsInfoWrites = true;
        const FRESULT syncRes = f_sync(&f);
        CHECK(syncRes == FR_DISK_ERR, "f_sync must return FR_DISK_ERR when FSInfo write fails");
        CHECK(gDev.fsInfoWriteFailures > 0, "FSInfo write failure was exercised");
        CHECK(fs.fsi_flag == 1, "fs->fsi_flag remains 1 when FSInfo write fails");

        // Retry via a subsequent write + f_sync once FSInfo is writable -> flushes retained fsi_flag = 1 and clears it to 0
        gDev.failFsInfoWrites = false;
        const char extra[4] = {0x01, 0x02, 0x03, 0x04};
        CHECK(f_write(&f, extra, sizeof(extra), &bw) == FR_OK && bw == sizeof(extra), "write extra bytes for retry");
        CHECK(f_sync(&f) == FR_OK, "retry f_sync succeeds once FSInfo is writable");
        CHECK(fs.fsi_flag == 0, "fs->fsi_flag cleared after successful FSInfo write");
        CHECK(f_close(&f) == FR_OK, "close fsinfo_test.bin");

        // Remount and verify FSInfo sector on disk has valid signatures & free cluster count
        f_mount(nullptr, fatPath("fat:"), 0);
        const uint8_t* fsi = &gDev.sectors[static_cast<size_t>(kFsInfoSector) * kSectorSize];
        const uint32_t leadSig = fsi[0] | (fsi[1] << 8) | (fsi[2] << 16) | (fsi[3] << 24);
        CHECK(leadSig == 0x41615252u, "FSInfo LeadSig valid on disk");

        FATFS remountFs{};
        CHECK(f_mount(&remountFs, fatPath("fat:"), 1) == FR_OK, "remount after FSInfo recovery");
        FIL vf{};
        CHECK(f_open(&vf, fatPath("fat:/fsinfo_test.bin"), FA_READ | FA_OPEN_EXISTING) == FR_OK, "reopen fsinfo_test.bin after remount");
        CHECK(f_size(&vf) == sizeof(data) + sizeof(extra), "fsinfo_test.bin size matches after remount");
        f_close(&vf);
        f_mount(nullptr, fatPath("fat:"), 0);
    }

    if (gFailures == 0) {
        std::printf("[PASS] FatFs R2-02 FAT2 mirror & FSInfo fault tests\n");
        return 0;
    }
    std::printf("[FAIL] FatFs R2-02: %d failure(s)\n", gFailures);
    return 1;
}
