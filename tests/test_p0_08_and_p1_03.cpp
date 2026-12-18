#include "test_framework.h"
#include "host_fs.h"
#include "fat/AtomicFatFile.h"
#include "fat/File.h"
#include "services/settings/JsonAppSettingsSerializer.h"
#include "services/settings/JsonAppSettingsService.h"
#include "services/settings/AppSettings.h"
#include "services/settings/ProfileService.h"
#include "profile_fixture.h"
#include "viewer/GameNotesStorage.h"

#include <cstring>
#include <string>

// diskio.h defines FatFs disk_read/disk_write/disk_ioctl and CTRL_SYNC/RES_* using BYTE/WORD/DWORD/UINT from tests/shims/fat/ff.h.
#include "fat/diskio.h"
#include "dldiIpc.h"
#include "dsiSdIpc.h"
#include "diskio_env/core/Environment.h"

bool Environment::sMockDsiMode = false;

namespace
{
    struct MockDiskDrivers
    {
        bool dldiReadOk = true;
        bool dldiWriteOk = true;
        bool dldiSyncOk = true;
        u32 dsisdReadErr = 0;
        u32 dsisdWriteErr = 0;
        u32 dsisdSyncErr = 0;
        int dldiReadCalls = 0;
        int dldiWriteCalls = 0;
        int dldiSyncCalls = 0;
        int dsisdReadCalls = 0;
        int dsisdWriteCalls = 0;
        int dsisdSyncCalls = 0;
    };

    MockDiskDrivers sMockDrivers;

    struct FaultGuard
    {
        FaultGuard() { HostFs::ResetFaults(); }
        ~FaultGuard() { HostFs::ResetFaults(); }
    };

    bool writeRawBytes(const char* dsPath, const void* data, u32 len)
    {
        AtomicFatFile::EnsureParentDirectories(dsPath);
        File f;
        if (f.Open(dsPath, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
            return false;
        u32 wrote = 0;
        if (len > 0 && (f.Write(data, len, wrote) != FR_OK || wrote != len))
            return false;
        return f.Close() == FR_OK;
    }

    std::string readRawBytes(const char* dsPath)
    {
        File f;
        if (f.Open(dsPath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
            return "";
        u32 sz = f.GetSize();
        std::string out(sz, '\0');
        u32 bytesRead = 0;
        if (sz > 0 && (f.Read(out.data(), sz, bytesRead) != FR_OK || bytesRead != sz))
            return "";
        return out;
    }

    void cleanupWithSidecars(const char* basePath)
    {
        f_unlink(basePath);
        f_unlink((std::string(basePath) + ".part").c_str());
        f_unlink((std::string(basePath) + ".bak").c_str());
        f_unlink((std::string(basePath) + ".tmp").c_str());
    }
}

extern "C"
{
    bool dldi_readSectors(void* buffer, u32 sector, u32 count)
    {
        (void)buffer;
        (void)sector;
        (void)count;
        ++sMockDrivers.dldiReadCalls;
        return sMockDrivers.dldiReadOk;
    }

    bool dldi_writeSectors(const void* buffer, u32 sector, u32 count)
    {
        (void)buffer;
        (void)sector;
        (void)count;
        ++sMockDrivers.dldiWriteCalls;
        return sMockDrivers.dldiWriteOk;
    }

    bool dldi_sync(void)
    {
        ++sMockDrivers.dldiSyncCalls;
        return sMockDrivers.dldiSyncOk;
    }

    u32 dsisd_readSectors(void* buffer, u32 sector, u32 count)
    {
        (void)buffer;
        (void)sector;
        (void)count;
        ++sMockDrivers.dsisdReadCalls;
        return sMockDrivers.dsisdReadErr;
    }

    u32 dsisd_writeSectors(const void* buffer, u32 sector, u32 count)
    {
        (void)buffer;
        (void)sector;
        (void)count;
        ++sMockDrivers.dsisdWriteCalls;
        return sMockDrivers.dsisdWriteErr;
    }

    u32 dsisd_sync(void)
    {
        ++sMockDrivers.dsisdSyncCalls;
        return sMockDrivers.dsisdSyncErr;
    }

    int sh_callSemihostingFunction(int function, const void* parameters)
    {
        (void)function;
        (void)parameters;
        return 0;
    }
}

TEST_CASE(P0_08, DiskIoPropagatesDldiAndDsiSdReadWriteSyncErrors)
{
    sMockDrivers = MockDiskDrivers{};
    Environment::sMockDsiMode = true;
    u8 buf[512]{};

    // 1. DLDI (DEV_FAT = 0) success and failure propagation
    EXPECT_EQ(disk_read(0, buf, 10, 1), RES_OK);
    EXPECT_EQ(disk_write(0, buf, 10, 1), RES_OK);
    EXPECT_EQ(disk_ioctl(0, CTRL_SYNC, nullptr), RES_OK);

    sMockDrivers.dldiReadOk = false;
    sMockDrivers.dldiWriteOk = false;
    sMockDrivers.dldiSyncOk = false;
    EXPECT_EQ(disk_read(0, buf, 10, 1), RES_ERROR);
    EXPECT_EQ(disk_write(0, buf, 10, 1), RES_ERROR);
    EXPECT_EQ(disk_ioctl(0, CTRL_SYNC, nullptr), RES_ERROR);

    // 2. DSi SD (DEV_SD = 1) success, generic I/O error, and write-protect mapping
    EXPECT_EQ(disk_read(1, buf, 20, 2), RES_OK);
    EXPECT_EQ(disk_write(1, buf, 20, 2), RES_OK);
    EXPECT_EQ(disk_ioctl(1, CTRL_SYNC, nullptr), RES_OK);

    sMockDrivers.dsisdReadErr = 21u;  // SDMMC_ERR_SECT_RW
    sMockDrivers.dsisdWriteErr = 21u; // SDMMC_ERR_SECT_RW
    sMockDrivers.dsisdSyncErr = 20u;  // SDMMC_ERR_NO_CARD
    EXPECT_EQ(disk_read(1, buf, 20, 2), RES_ERROR);
    EXPECT_EQ(disk_write(1, buf, 20, 2), RES_ERROR);
    EXPECT_EQ(disk_ioctl(1, CTRL_SYNC, nullptr), RES_ERROR);

    sMockDrivers.dsisdWriteErr = 22u; // SDMMC_ERR_WRITE_PROT
    EXPECT_EQ(disk_write(1, buf, 20, 2), RES_WRPRT);

    // 3. ioctl GET_SECTOR_SIZE / GET_BLOCK_SIZE / unsupported commands
    WORD sectorSize = 0;
    DWORD blockSize = 0;
    EXPECT_EQ(disk_ioctl(0, GET_SECTOR_SIZE, &sectorSize), RES_OK);
    EXPECT_EQ(sectorSize, 512);
    EXPECT_EQ(disk_ioctl(1, GET_BLOCK_SIZE, &blockSize), RES_OK);
    EXPECT_EQ(blockSize, 1u);
    EXPECT_EQ(disk_ioctl(0, GET_SECTOR_SIZE, nullptr), RES_PARERR);
    EXPECT_EQ(disk_ioctl(0, 99, &sectorSize), RES_PARERR);

    // 4. DSi SD rejected in DS mode
    Environment::sMockDsiMode = false;
    EXPECT_EQ(disk_read(1, buf, 0, 1), RES_PARERR);
    EXPECT_EQ(disk_write(1, buf, 0, 1), RES_PARERR);
    EXPECT_EQ(disk_ioctl(1, CTRL_SYNC, nullptr), RES_PARERR);
}

TEST_CASE(P0_08, SaveMovePreservesSourceAndExistingDestOnIoOrVerifyFailure)
{
    FaultGuard fg;
    EXPECT_TRUE(seedTransferPlayers());
    f_mkdir("/roms");
    f_mkdir("/roms/nds");

    const char* romPath = "/roms/nds/Zelda Spirit Tracks.nds";
    const char* gameCode = "BKIE";
    const char* ownerSav = "/roms/nds/Zelda Spirit Tracks.sav";

    char aliceSav[256]{};
    EXPECT_TRUE(ProfileService::ResolveEffectiveDsSavePath(
        false, "alice002", gameCode, romPath, aliceSav, sizeof(aliceSav)));

    cleanupWithSidecars(ownerSav);
    cleanupWithSidecars(aliceSav);

    const char* srcBytes = "OWNER_ZELDA_ORIGINAL_SAVE_BYTES_1234567890";
    const char* dstBytes = "ALICE_EXISTING_SAVE_MUST_NOT_BE_CORRUPTED";
    EXPECT_TRUE(writeRawBytes(ownerSav, srcBytes, static_cast<u32>(strlen(srcBytes))));
    EXPECT_TRUE(writeRawBytes(aliceSav, dstBytes, static_cast<u32>(strlen(dstBytes))));

    // 1. Physical write error during move (.part write fails) -> returns Failed, keeps both files intact
    HostFs::MutableFaults().failWriteContains = ".part";
    EXPECT_EQ(
        static_cast<int>(ProfileService::CopyOrMoveDsSaveDetailed(romPath, gameCode, "owner001", "alice002", true)),
        static_cast<int>(MoveSaveOutcome::Failed));
    EXPECT_FALSE(ProfileService::CopyOrMoveDsSaveBetweenProfiles(romPath, gameCode, "owner001", "alice002", true));
    EXPECT_TRUE(readRawBytes(ownerSav) == srcBytes);
    EXPECT_TRUE(readRawBytes(aliceSav) == dstBytes);
    HostFs::ResetFaults();

    // 2. Physical sync error during move -> returns Failed, keeps both files intact
    HostFs::MutableFaults().failSyncContains = ".part";
    EXPECT_FALSE(ProfileService::CopyOrMoveDsSaveBetweenProfiles(romPath, gameCode, "owner001", "alice002", true));
    EXPECT_TRUE(readRawBytes(ownerSav) == srcBytes);
    EXPECT_TRUE(readRawBytes(aliceSav) == dstBytes);
    HostFs::ResetFaults();

    // 3. Reopen verification catches silent storage corruption on dstPath -> restores .bak and keeps srcPath
    HostFs::MutableFaults().corruptReadExactPath = aliceSav;
    EXPECT_EQ(
        static_cast<int>(ProfileService::CopyOrMoveDsSaveDetailed(romPath, gameCode, "owner001", "alice002", true)),
        static_cast<int>(MoveSaveOutcome::Failed));
    HostFs::ResetFaults();
    EXPECT_TRUE(readRawBytes(ownerSav) == srcBytes);
    EXPECT_TRUE(readRawBytes(aliceSav) == dstBytes);

    FILINFO st{};
    EXPECT_NE(f_stat((std::string(aliceSav) + ".part").c_str(), &st), FR_OK);
    EXPECT_NE(f_stat((std::string(aliceSav) + ".bak").c_str(), &st), FR_OK);

    // 4. f_unlink(srcPath) fails after verified copy -> reports MovedSourceRetained, keeps source, returns false
    HostFs::MutableFaults().failUnlinkContains = ownerSav;
    EXPECT_FALSE(ProfileService::CopyOrMoveDsSaveBetweenProfiles(romPath, gameCode, "owner001", "alice002", true));
    EXPECT_EQ(static_cast<int>(ProfileService::GetLastMoveResult()), static_cast<int>(MoveSaveOutcome::MovedSourceRetained));
    EXPECT_STREQ(
        ProfileService::FormatMoveSaveOutcome(ProfileService::GetLastMoveResult()),
        "Copied (original kept)");
    HostFs::ResetFaults();

    EXPECT_TRUE(readRawBytes(aliceSav) == srcBytes);
    EXPECT_TRUE(readRawBytes(ownerSav) == srcBytes);
}

TEST_CASE(P1_03, RecoverValidatedRestoresValidBakAndPreservesAllCorruptEvidence)
{
    FaultGuard fg;
    cleanupWithSidecars("/_aura/profiles/profiles.json");
    cleanupWithSidecars("/_aura/p/owner001/profile.json");

    // 1. Seed valid manifest via ProfileService
    {
        ProfileService svc;
        EXPECT_TRUE(svc.Load());
        aura::UserProfile bob{};
        EXPECT_TRUE(svc.CreateProfile("Bob", 2, "", &bob));
        EXPECT_TRUE(svc.Save());
    }

    std::string validManifest = readRawBytes("/_aura/profiles/profiles.json");
    EXPECT_TRUE(validManifest.find("Bob") != std::string::npos);

    // 2. Simulate crash: current is corrupt JSON, .bak is valid manifest, .part is truncated garbage
    EXPECT_TRUE(writeRawBytes("/_aura/profiles/profiles.json.bak", validManifest.data(), static_cast<u32>(validManifest.size())));
    EXPECT_TRUE(writeRawBytes("/_aura/profiles/profiles.json", "{ \"corrupt\": ", 13));
    EXPECT_TRUE(writeRawBytes("/_aura/profiles/profiles.json.part", "{ \"half_part", 12));

    ProfileService recovered;
    EXPECT_TRUE(recovered.Load());
    EXPECT_EQ(recovered.GetProfileCount(), 2u);

    FILINFO st{};
    EXPECT_NE(f_stat("/_aura/profiles/profiles.json.bak", &st), FR_OK);
    EXPECT_NE(f_stat("/_aura/profiles/profiles.json.part", &st), FR_OK);

    // 3. When current, .bak, and .part are ALL corrupt, Load() fails AND preserves all three files
    EXPECT_TRUE(writeRawBytes("/_aura/profiles/profiles.json", "{bad_cur", 8));
    EXPECT_TRUE(writeRawBytes("/_aura/profiles/profiles.json.bak", "{bad_bak", 8));
    EXPECT_TRUE(writeRawBytes("/_aura/profiles/profiles.json.part", "{bad_part", 9));

    ProfileService allCorrupt;
    EXPECT_FALSE(allCorrupt.Load());
    EXPECT_TRUE(readRawBytes("/_aura/profiles/profiles.json") == "{bad_cur");
    EXPECT_TRUE(readRawBytes("/_aura/profiles/profiles.json.bak") == "{bad_bak");
    EXPECT_TRUE(readRawBytes("/_aura/profiles/profiles.json.part") == "{bad_part");

    // 4. Missing current + corrupt .bak + valid .part -> promotes valid .part
    f_unlink("/_aura/profiles/profiles.json");
    EXPECT_TRUE(writeRawBytes("/_aura/profiles/profiles.json.part", validManifest.data(), static_cast<u32>(validManifest.size())));
    ProfileService fromPart;
    EXPECT_TRUE(fromPart.Load());
    EXPECT_EQ(fromPart.GetProfileCount(), 2u);
    EXPECT_NE(f_stat("/_aura/profiles/profiles.json.part", &st), FR_OK);
    EXPECT_NE(f_stat("/_aura/profiles/profiles.json.bak", &st), FR_OK);
}

TEST_CASE(P1_03, SettingsSerializerAtomicNoUnlinkBeforeRenameAndRecoversBak)
{
    FaultGuard fg;
    const char* settingsPath = "/_aura/test_p1_03_settings.json";
    cleanupWithSidecars(settingsPath);

    AppSettings initial;
    initial.theme = "matcha-cream";
    initial.gridRows = 3;

    JsonAppSettingsSerializer ser;
    ser.Serialize(&initial, settingsPath);
    std::string initialJson = readRawBytes(settingsPath);
    EXPECT_TRUE(initialJson.find("matcha-cream") != std::string::npos);

    // 1. Write/sync/rename failures must preserve original settings.json (never unlink-before-rename or truncate)
    AppSettings updated;
    updated.theme = "cyber-berry";
    updated.gridRows = 1;

    HostFs::MutableFaults().failWriteContains = ".part";
    ser.Serialize(&updated, settingsPath);
    HostFs::ResetFaults();
    EXPECT_TRUE(readRawBytes(settingsPath) == initialJson);

    HostFs::MutableFaults().failRenameContains = settingsPath;
    ser.Serialize(&updated, settingsPath);
    HostFs::ResetFaults();
    EXPECT_TRUE(readRawBytes(settingsPath) == initialJson);

    // 2. Corrupt settings.json + valid .bak -> Deserialize recovers .bak
    EXPECT_TRUE(writeRawBytes((std::string(settingsPath) + ".bak").c_str(), initialJson.data(), static_cast<u32>(initialJson.size())));
    EXPECT_TRUE(writeRawBytes(settingsPath, "{ truncated_settings", 20));

    AppSettings reloaded;
    EXPECT_TRUE(ser.Deserialize(&reloaded, settingsPath));
    EXPECT_STREQ(reloaded.theme.GetString(), "matcha-cream");
    EXPECT_EQ(reloaded.gridRows, 3);
}

TEST_CASE(P1_03, GameNotesAtomicBmpWriteVerificationAndBakRecovery)
{
    FaultGuard fg;
    f_mkdir("/_pico");
    f_mkdir("/_pico/notes");

    char notePath[48]{};
    GameNotesStorage::BuildNotePath(0, notePath, sizeof(notePath));
    cleanupWithSidecars(notePath);

    std::string canvasV1(GameNotesStorage::CANVAS_BYTES, '\0');
    canvasV1[0] = 0x12;
    canvasV1[500] = 0x34;
    EXPECT_TRUE(GameNotesStorage::SaveNoteBmpAtomic(
        notePath, reinterpret_cast<const u8*>(canvasV1.data()), GameNotesStorage::CANVAS_BYTES));
    EXPECT_TRUE(GameNotesStorage::ValidateNoteBmpFile(notePath));

    std::string savedV1Bmp = readRawBytes(notePath);
    EXPECT_EQ(savedV1Bmp.size(), static_cast<size_t>(GameNotesStorage::BMP_HEADER_SIZE + GameNotesStorage::CANVAS_BYTES));

    // 1. Failing sync or readback verification on v2 write preserves v1 BMP intact
    std::string canvasV2(GameNotesStorage::CANVAS_BYTES, '\x22');
    HostFs::MutableFaults().failSyncContains = ".part";
    EXPECT_FALSE(GameNotesStorage::SaveNoteBmpAtomic(
        notePath, reinterpret_cast<const u8*>(canvasV2.data()), GameNotesStorage::CANVAS_BYTES));
    HostFs::ResetFaults();
    EXPECT_TRUE(readRawBytes(notePath) == savedV1Bmp);

    HostFs::MutableFaults().corruptReadExactPath = notePath;
    EXPECT_FALSE(GameNotesStorage::SaveNoteBmpAtomic(
        notePath, reinterpret_cast<const u8*>(canvasV2.data()), GameNotesStorage::CANVAS_BYTES));
    HostFs::ResetFaults();
    EXPECT_TRUE(readRawBytes(notePath) == savedV1Bmp);

    // 2. Corrupt current BMP + valid .bak -> LoadNoteBmp recovers v1
    EXPECT_TRUE(writeRawBytes((std::string(notePath) + ".bak").c_str(), savedV1Bmp.data(), static_cast<u32>(savedV1Bmp.size())));
    EXPECT_TRUE(writeRawBytes(notePath, "NOT_A_BMP", 9));

    std::string loadedCanvas(GameNotesStorage::CANVAS_BYTES, '\0');
    EXPECT_TRUE(GameNotesStorage::LoadNoteBmp(
        notePath, reinterpret_cast<u8*>(loadedCanvas.data()), GameNotesStorage::CANVAS_BYTES));
    EXPECT_TRUE(loadedCanvas == canvasV1);
}
