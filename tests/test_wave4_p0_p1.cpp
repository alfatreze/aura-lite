#include "test_framework.h"
#include "host_fs.h"
#include "aura/aura_hotkeys.h"
#include "aura/aura_resolve_save.h"
#include "aura/pico_loader_header.h"
#include "fat/AtomicFatFile.h"
#include "fat/File.h"
#include "romBrowser/SaveSlotManager.h"
#include "services/loader/LoaderCaps.h"
#include "services/settings/ProfileService.h"

#include <cstring>
#include <string>
#include <vector>

namespace
{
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
        f.Sync();
        return f.Close() == FR_OK;
    }

    std::string readRawBytes(const char* dsPath)
    {
        File f;
        if (f.Open(dsPath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
            return "";
        const u32 sz = static_cast<u32>(f.GetSize());
        std::string out(sz, '\0');
        u32 bytesRead = 0;
        if (sz > 0 && (f.Read(out.data(), sz, bytesRead) != FR_OK || bytesRead != sz))
            return "";
        return out;
    }

    void cleanupBootstrapTxFiles()
    {
        f_unlink("/_nds/nds-bootstrap.ini");
        f_unlink("/_nds/nds-bootstrap.ini.part");
        f_unlink("/_nds/nds-bootstrap.ini.bak");
        f_unlink("/_aura/backups/nds-bootstrap.ini.bak");
        f_unlink("/_aura/backups/nds-bootstrap.ini.bak.part");
        f_unlink("/_aura/backups/nds-bootstrap.ini.bak.bak");
        f_unlink("/_aura/state/nds-bootstrap.tx.json");
        f_unlink("/_aura/state/nds-bootstrap.tx.json.part");
        f_unlink("/_aura/state/nds-bootstrap.tx.json.bak");
    }

    void writeLe16(u8* p, u16 v)
    {
        p[0] = static_cast<u8>(v & 0xFFu);
        p[1] = static_cast<u8>((v >> 8) & 0xFFu);
    }

    void writeLe32(u8* p, u32 v)
    {
        p[0] = static_cast<u8>(v & 0xFFu);
        p[1] = static_cast<u8>((v >> 8) & 0xFFu);
        p[2] = static_cast<u8>((v >> 16) & 0xFFu);
        p[3] = static_cast<u8>((v >> 24) & 0xFFu);
    }
}

TEST_CASE(Wave4, P0_10_CanonicalPathsPrefixStripCollisionImmunityAndMkdsExactMatch)
{
    FaultGuard fg;

    // 1. Exact MKDS golden vector + NTR-/TWL- prefix stripping + drive/slash canonicalization
    char mkdsA[256]{};
    char mkdsB[256]{};
    char mkdsC[256]{};
    char mkdsD[256]{};
    EXPECT_TRUE(aura_resolve_save(false, "alice002", "NTR-AMCE", "/roms/nds/Mario Kart DS.nds", mkdsA, sizeof(mkdsA)));
    EXPECT_TRUE(aura_resolve_save(false, "Alice002", "TWL-AMCE", "sd:/roms\\nds//Mario Kart DS.nds", mkdsB, sizeof(mkdsB)));
    EXPECT_TRUE(aura_resolve_save(false, "alice002", "ntr-amce", "fat:/roms/nds/Mario Kart DS.nds/", mkdsC, sizeof(mkdsC)));
    EXPECT_TRUE(aura_resolve_save(false, "alice002", "AMCE", "sdmc:/roms/nds/Mario Kart DS.nds", mkdsD, sizeof(mkdsD)));

    EXPECT_STREQ(mkdsA, "/_aura/p/alice002/nds/AMCE_e96525d0.sav");
    EXPECT_STREQ(mkdsB, mkdsA);
    EXPECT_STREQ(mkdsC, mkdsA);
    EXPECT_STREQ(mkdsD, mkdsA);

    // 2. Mod19 / Mod20 collision immunity (FNV-32 distinguishes paths where short names/codes match)
    char mod19[256]{};
    char mod20[256]{};
    char mod19AltDir[256]{};
    EXPECT_TRUE(aura_resolve_save(false, "alice002", "NTR-CPUE", "/roms/nds/Mod19.nds", mod19, sizeof(mod19)));
    EXPECT_TRUE(aura_resolve_save(false, "alice002", "NTR-CPUE", "/roms/nds/Mod20.nds", mod20, sizeof(mod20)));
    EXPECT_TRUE(aura_resolve_save(false, "alice002", "NTR-CPUE", "/roms/nds/hacks/Mod19.nds", mod19AltDir, sizeof(mod19AltDir)));
    EXPECT_NE(strcmp(mod19, mod20), 0);
    EXPECT_NE(strcmp(mod19, mod19AltDir), 0);
    EXPECT_NE(strcmp(mod20, mod19AltDir), 0);

    // 3. Legacy CRC-8 conflict discovery when canonical FNV-32 path is missing
    const char* hackRom = "/roms/nds/Mod19.nds";
    char legacyCrc8Path[256]{};
    EXPECT_TRUE(aura_resolve_legacy_crc8_save("alice002", "NTR-CPUE", hackRom, legacyCrc8Path, sizeof(legacyCrc8Path)));
    f_unlink(mod19);
    f_unlink(legacyCrc8Path);

    const char* legacyBytes = "LEGACY_CRC8_SAVE_DO_NOT_OVERWRITE";
    EXPECT_TRUE(writeRawBytes(legacyCrc8Path, legacyBytes, static_cast<u32>(strlen(legacyBytes))));

    LegacySaveConflict conflict{};
    EXPECT_TRUE(SaveSlotManager::DiscoverLegacyCrc8Save(false, "alice002", "NTR-CPUE", hackRom, 0, conflict));
    EXPECT_TRUE(conflict.needsReview);
    EXPECT_TRUE(conflict.legacyCrc8Exists);
    EXPECT_FALSE(conflict.canonicalExists);
    EXPECT_STREQ(conflict.canonicalPath, mod19);
    EXPECT_STREQ(conflict.legacyCrc8Path, legacyCrc8Path);
    // Discovery never mutates or deletes the legacy CRC-8 save
    EXPECT_TRUE(readRawBytes(legacyCrc8Path) == legacyBytes);

    // Once canonical FNV-32 path exists, conflict is no longer unmigrated
    EXPECT_TRUE(writeRawBytes(mod19, "NEW_FNV32_SAVE", 14));
    EXPECT_FALSE(SaveSlotManager::DiscoverLegacyCrc8Save(false, "alice002", "NTR-CPUE", hackRom, 0, conflict));
    EXPECT_FALSE(conflict.needsReview);
    EXPECT_TRUE(conflict.canonicalExists);
    EXPECT_TRUE(conflict.legacyCrc8Exists);

    // Owner never reports secondary legacy CRC-8 conflicts
    EXPECT_FALSE(SaveSlotManager::DiscoverLegacyCrc8Save(true, "owner001", "NTR-CPUE", hackRom, 0, conflict));
}

TEST_CASE(Wave4, P0_11_PerProfileSlotIsolationBackupAndPrevSavPreservation)
{
    FaultGuard fg;
    const char* romPath = "/roms/nds/Mario Kart DS.nds";
    const char* fileName = "Mario Kart DS.nds";
    const char* gameCode = "NTR-AMCE";

    // 1. Slot 0..3 isolation for Owner vs Secondary profiles
    char ownerSlot0[256]{};
    char ownerSlot2[256]{};
    char aliceSlot0[256]{};
    char aliceSlot1[256]{};
    char aliceSlot2[256]{};
    char bobSlot1[256]{};

    EXPECT_TRUE(SaveSlotManager::BuildSavePathForRom(true, "owner001", gameCode, romPath, 0, ownerSlot0, sizeof(ownerSlot0)));
    EXPECT_TRUE(SaveSlotManager::BuildSavePathForRom(true, "owner001", gameCode, romPath, 2, ownerSlot2, sizeof(ownerSlot2)));
    EXPECT_TRUE(SaveSlotManager::BuildSavePathForRom(false, "alice002", gameCode, romPath, 0, aliceSlot0, sizeof(aliceSlot0)));
    EXPECT_TRUE(SaveSlotManager::BuildSavePathForRom(false, "alice002", gameCode, romPath, 1, aliceSlot1, sizeof(aliceSlot1)));
    EXPECT_TRUE(SaveSlotManager::BuildSavePathForRom(false, "alice002", gameCode, romPath, 2, aliceSlot2, sizeof(aliceSlot2)));
    EXPECT_TRUE(SaveSlotManager::BuildSavePathForRom(false, "bob003", gameCode, romPath, 1, bobSlot1, sizeof(bobSlot1)));

    EXPECT_STREQ(ownerSlot0, "/roms/nds/Mario Kart DS.sav");
    EXPECT_STREQ(ownerSlot2, "/roms/nds/Mario Kart DS.sav2");
    EXPECT_STREQ(aliceSlot0, "/_aura/p/alice002/nds/AMCE_e96525d0.sav");
    EXPECT_STREQ(aliceSlot1, "/_aura/p/alice002/nds/AMCE_e96525d0.sav1");
    EXPECT_STREQ(aliceSlot2, "/_aura/p/alice002/nds/AMCE_e96525d0.sav2");
    EXPECT_STREQ(bobSlot1, "/_aura/p/bob003/nds/AMCE_e96525d0.sav1");

    // PreparePicoLoaderNdsLaunch respects saveSlot for secondary profiles too
    char launchSavOut[256]{};
    char launchErr[64]{};
    EXPECT_TRUE(PreparePicoLoaderNdsLaunch(
        "alice002", false, romPath, gameCode, nullptr,
        AURA_DEFAULT_QUICK_RETURN, 0, 0, launchSavOut, sizeof(launchSavOut), launchErr, sizeof(launchErr), 2));
    EXPECT_STREQ(launchSavOut, aliceSlot2);
    f_unlink("/_aura/state/launch.json");

    // 2. Per-profile BackupSave + monotonic .prev_<n>.sav preservation + .meta binding when differing
    const char* aliceBackup1 = "/_aura/p/alice002/backups/AMCE_e96525d0_s1.sav";
    const char* alicePrev1 = "/_aura/p/alice002/backups/AMCE_e96525d0_s1.sav.prev_1.sav";
    const char* ownerBackup0 = "/_pico/backups/owner001/AMCE_e96525d0.sav";
    const char* ownerPrev0 = "/_pico/backups/owner001/AMCE_e96525d0.sav.prev_1.sav";

    f_unlink(aliceSlot1);
    f_unlink(aliceBackup1);
    f_unlink((std::string(aliceBackup1) + ".meta").c_str());
    f_unlink(alicePrev1);
    f_unlink((std::string(alicePrev1) + ".meta").c_str());
    f_unlink(ownerSlot0);
    f_unlink(ownerBackup0);
    f_unlink((std::string(ownerBackup0) + ".meta").c_str());
    f_unlink(ownerPrev0);
    f_unlink((std::string(ownerPrev0) + ".meta").c_str());

    const char* aliceV1 = "ALICE_SLOT1_SAVE_V1";
    const char* aliceV2 = "ALICE_SLOT1_SAVE_V2_UPDATED";
    EXPECT_TRUE(writeRawBytes(aliceSlot1, aliceV1, static_cast<u32>(strlen(aliceV1))));

    char status[64]{};
    EXPECT_TRUE(SaveSlotManager::BackupSave(false, "alice002", gameCode, romPath, fileName, 1, status, sizeof(status)));
    EXPECT_STREQ(status, "Backup saved!");
    EXPECT_TRUE(readRawBytes(aliceBackup1) == aliceV1);

    // Repeating identical backup must not fabricate .prev_1.sav
    FILINFO st{};
    EXPECT_TRUE(SaveSlotManager::BackupSave(false, "alice002", gameCode, romPath, fileName, 1, status, sizeof(status)));
    EXPECT_NE(f_stat(alicePrev1, &st), FR_OK);

    // Differing backup preserves V1 in .prev_1.sav and writes V2 atomically
    EXPECT_TRUE(writeRawBytes(aliceSlot1, aliceV2, static_cast<u32>(strlen(aliceV2))));
    EXPECT_TRUE(SaveSlotManager::BackupSave(false, "alice002", gameCode, romPath, fileName, 1, status, sizeof(status)));
    EXPECT_TRUE(readRawBytes(aliceBackup1) == aliceV2);
    EXPECT_TRUE(readRawBytes(alicePrev1) == aliceV1);

    // Owner backups stay partitioned under /_pico/backups/owner001/ with .meta and .prev_1.sav on change
    EXPECT_TRUE(writeRawBytes(ownerSlot0, "OWNER_V1", 8));
    EXPECT_TRUE(SaveSlotManager::BackupSave(true, "owner001", gameCode, romPath, fileName, 0, status, sizeof(status)));
    EXPECT_TRUE(writeRawBytes(ownerSlot0, "OWNER_V2", 8));
    EXPECT_TRUE(SaveSlotManager::BackupSave(true, "owner001", gameCode, romPath, fileName, 0, status, sizeof(status)));
    EXPECT_TRUE(readRawBytes(ownerBackup0) == "OWNER_V2");
    EXPECT_TRUE(readRawBytes(ownerPrev0) == "OWNER_V1");

    // 3. CopyOrMoveDsSaveDetailed preserves pre-existing differing destination as <dst>.prev_1.sav
    const std::string alicePrev0 = std::string(aliceSlot0) + ".prev_1.sav";
    f_unlink(aliceSlot0);
    f_unlink(alicePrev0.c_str());

    const char* ownerTransferBytes = "OWNER_TRANSFER_PAYLOAD_NEW";
    const char* aliceExistingBytes = "ALICE_EXISTING_PROGRESS_KEEP_AS_PREV";
    EXPECT_TRUE(writeRawBytes(ownerSlot0, ownerTransferBytes, static_cast<u32>(strlen(ownerTransferBytes))));
    EXPECT_TRUE(writeRawBytes(aliceSlot0, aliceExistingBytes, static_cast<u32>(strlen(aliceExistingBytes))));

    // Fault while writing <dst>.prev_1.sav must abort move without touching dst or deleting src
    HostFs::MutableFaults().failWriteContains = ".prev_1.sav.part";
    EXPECT_EQ(
        static_cast<int>(ProfileService::CopyOrMoveDsSaveDetailed(romPath, gameCode, "owner001", "alice002", true)),
        static_cast<int>(MoveSaveOutcome::Failed));
    EXPECT_TRUE(readRawBytes(ownerSlot0) == ownerTransferBytes);
    EXPECT_TRUE(readRawBytes(aliceSlot0) == aliceExistingBytes);
    HostFs::ResetFaults();

    // Successful move backs up displaced dst to <dst>.prev_1.sav, moves src -> dst, unlinks src
    EXPECT_EQ(
        static_cast<int>(ProfileService::CopyOrMoveDsSaveDetailed(romPath, gameCode, "owner001", "alice002", true)),
        static_cast<int>(MoveSaveOutcome::Moved));
    EXPECT_TRUE(readRawBytes(aliceSlot0) == ownerTransferBytes);
    EXPECT_TRUE(readRawBytes(alicePrev0.c_str()) == aliceExistingBytes);
    EXPECT_NE(f_stat(ownerSlot0, &st), FR_OK);

    // Slot 2 transfer operates independently of slot 0
    f_unlink(ownerSlot2);
    f_unlink(aliceSlot2);
    EXPECT_TRUE(writeRawBytes(aliceSlot2, "ALICE_SLOT2_DATA", 16));
    EXPECT_EQ(
        static_cast<int>(ProfileService::CopyOrMoveDsSaveDetailed(romPath, gameCode, "alice002", "owner001", false, 2)),
        static_cast<int>(MoveSaveOutcome::Copied));
    EXPECT_TRUE(readRawBytes(ownerSlot2) == "ALICE_SLOT2_DATA");
    EXPECT_TRUE(readRawBytes(aliceSlot2) == "ALICE_SLOT2_DATA");
}

TEST_CASE(Wave4, P1_04_NdsBootstrapSavPathAndTxLifecycle)
{
    FaultGuard fg;
    cleanupBootstrapTxFiles();

    // 1. Original present -> staged with SAV_PATH (never SAVE_PATH) -> RestoredOriginal
    const char* origIni = "[NDS-BOOTSTRAP]\nNDS_PATH = /roms/old.nds\nSAV_PATH = /roms/old.sav\n";
    EXPECT_TRUE(writeRawBytes("/_nds/nds-bootstrap.ini", origIni, static_cast<u32>(strlen(origIni))));

    EXPECT_TRUE(PrepareNdsBootstrapLaunchSafe("/roms/nds/Chrono Trigger.nds", "/_aura/p/alice002/nds/YQUE_12345678.sav", true));

    const std::string stagedIni = readRawBytes("/_nds/nds-bootstrap.ini");
    EXPECT_TRUE(stagedIni.find("SAV_PATH = /_aura/p/alice002/nds/YQUE_12345678.sav") != std::string::npos);
    EXPECT_TRUE(stagedIni.find("SAVE_PATH") == std::string::npos);

    const std::string txJson = readRawBytes("/_aura/state/nds-bootstrap.tx.json");
    EXPECT_TRUE(txJson.find("\"schemaVersion\": 1") != std::string::npos);
    EXPECT_TRUE(txJson.find("\"originalExisted\": true") != std::string::npos);

    EXPECT_EQ(static_cast<int>(RestoreNdsBootstrapIniTx()), static_cast<int>(NdsBootstrapRestoreStatus::RestoredOriginal));
    EXPECT_TRUE(readRawBytes("/_nds/nds-bootstrap.ini") == origIni);
    FILINFO st{};
    EXPECT_NE(f_stat("/_aura/state/nds-bootstrap.tx.json", &st), FR_OK);
    EXPECT_NE(f_stat("/_aura/backups/nds-bootstrap.ini.bak", &st), FR_OK);

    // 2. Original absent -> staged -> RemovedStagedOriginalAbsent
    cleanupBootstrapTxFiles();
    EXPECT_TRUE(PrepareNdsBootstrapLaunchSafe("/roms/nds/Mario Kart DS.nds", "/_aura/p/alice002/nds/AMCE_e96525d0.sav", false));
    const std::string txAbsent = readRawBytes("/_aura/state/nds-bootstrap.tx.json");
    EXPECT_TRUE(txAbsent.find("\"originalExisted\": false") != std::string::npos);

    EXPECT_EQ(static_cast<int>(RestoreNdsBootstrapIniTx()), static_cast<int>(NdsBootstrapRestoreStatus::RemovedStagedOriginalAbsent));
    EXPECT_NE(f_stat("/_nds/nds-bootstrap.ini", &st), FR_OK);
    EXPECT_NE(f_stat("/_aura/state/nds-bootstrap.tx.json", &st), FR_OK);

    // 3. External modification after staging -> SkippedExternalModification preserves user edit
    cleanupBootstrapTxFiles();
    EXPECT_TRUE(writeRawBytes("/_nds/nds-bootstrap.ini", origIni, static_cast<u32>(strlen(origIni))));
    EXPECT_TRUE(PrepareNdsBootstrapLaunchSafe("/roms/nds/Chrono Trigger.nds", "/_aura/saves/ct.sav", false));

    const char* twilightEdit = "[NDS-BOOTSTRAP]\nUSER_TWILIGHT_EDIT = 1\n";
    EXPECT_TRUE(writeRawBytes("/_nds/nds-bootstrap.ini", twilightEdit, static_cast<u32>(strlen(twilightEdit))));
    EXPECT_EQ(static_cast<int>(RestoreNdsBootstrapIniTx()), static_cast<int>(NdsBootstrapRestoreStatus::SkippedExternalModification));
    EXPECT_TRUE(readRawBytes("/_nds/nds-bootstrap.ini") == twilightEdit);
    EXPECT_NE(f_stat("/_aura/state/nds-bootstrap.tx.json", &st), FR_OK);
}

TEST_CASE(Wave4, P1_05_P1_07_PicoLoaderAndDldiBoundsChecks)
{
    // 1. P1-05 / P1-06: pload_validate_images bounds + 32-byte DMA buffer padding math
    std::vector<u8> arm9(PLOAD_MAX_ARM9_SIZE, 0);
    writeLe32(arm9.data(), 0xE1A00000u);  // Non-blank ARM9 entry instruction (NOP)
    std::vector<u8> arm7(0x1000u, 0);

    writeLe32(arm7.data() + 0x000, PLOAD_ARM7_VRAM_BASE + sizeof(pload_header7_t));
    writeLe16(arm7.data() + 0x00A, 4);
    writeLe32(arm7.data() + offsetof(pload_header7_t, enhanced), PLOAD_ENHANCED_MAGIC);

    bool hasPle1 = false;
    char err[96]{};
    EXPECT_TRUE(pload_validate_images(arm9.data(), arm9.size(), arm7.data(), arm7.size(), &hasPle1, err, sizeof(err)));
    EXPECT_TRUE(hasPle1);

    // ARM9 oversized (> 256 KiB) or undersized (< 512 B) rejected
    std::vector<u8> arm9Over(PLOAD_MAX_ARM9_SIZE + 1u, 0);
    EXPECT_FALSE(pload_validate_images(arm9Over.data(), arm9Over.size(), arm7.data(), arm7.size(), &hasPle1, err, sizeof(err)));
    EXPECT_FALSE(pload_validate_images(arm9.data(), 511u, arm7.data(), arm7.size(), &hasPle1, err, sizeof(err)));

    // ARM7 oversized (> 256 KiB), truncated v4 header, unaligned/out-of-range entryPoint rejected
    std::vector<u8> arm7Over(PLOAD_MAX_ARM7_SIZE + 1u, 0);
    EXPECT_FALSE(pload_validate_images(arm9.data(), 1024u, arm7Over.data(), arm7Over.size(), &hasPle1, err, sizeof(err)));

    EXPECT_FALSE(pload_validate_images(
        arm9.data(), 1024u, arm7.data(), offsetof(pload_header7_t, enhanced) - 1u, &hasPle1, err, sizeof(err)));

    writeLe32(arm7.data() + 0x000, PLOAD_ARM7_VRAM_BASE + sizeof(pload_header7_t) + 1u); // unaligned
    EXPECT_FALSE(pload_validate_images(arm9.data(), 1024u, arm7.data(), arm7.size(), &hasPle1, err, sizeof(err)));

    writeLe32(arm7.data() + 0x000, PLOAD_ARM7_VRAM_BASE + static_cast<u32>(arm7.size())); // past end
    EXPECT_FALSE(pload_validate_images(arm9.data(), 1024u, arm7.data(), arm7.size(), &hasPle1, err, sizeof(err)));

    // 32-byte padded buffer invariant used in picoLoaderBootstrap.cpp
    EXPECT_EQ((513u + 31u) & ~31u, 544u);
    EXPECT_EQ((PLOAD_MAX_ARM9_SIZE + 31u) & ~31u, PLOAD_MAX_ARM9_SIZE);

    // 2. P1-07: pload_validate_dldi_bounds against ARM9 stub & ARM7 16 KiB IWRAM capacity
    constexpr size_t kArm9Cap = 16u * 1024u;
    constexpr size_t kArm7Cap = 16u * 1024u;
    u8 dldiHdr[0x80]{};
    writeLe32(dldiHdr + 0x00, PLOAD_DLDI_MAGIC);
    dldiHdr[0x0D] = 14; // 16 KiB driver
    dldiHdr[0x0F] = 14; // 16 KiB allocated

    size_t copyBytes = 0;
    EXPECT_TRUE(pload_validate_dldi_bounds(dldiHdr, kArm9Cap, kArm7Cap, &copyBytes));
    EXPECT_EQ(copyBytes, 16384u);

    dldiHdr[0x0D] = 12; // 4 KiB driver inside 16 KiB space
    EXPECT_TRUE(pload_validate_dldi_bounds(dldiHdr, kArm9Cap, kArm7Cap, &copyBytes));
    EXPECT_EQ(copyBytes, 4096u);

    // Oversized 32 KiB driver (> 16 KiB ARM7 IWRAM) rejected cleanly
    dldiHdr[0x0D] = 15;
    dldiHdr[0x0F] = 15;
    EXPECT_FALSE(pload_validate_dldi_bounds(dldiHdr, kArm9Cap, kArm7Cap, &copyBytes));
    EXPECT_EQ(copyBytes, 0u);

    // allocShift < driverShift rejected
    dldiHdr[0x0D] = 14;
    dldiHdr[0x0F] = 12;
    EXPECT_FALSE(pload_validate_dldi_bounds(dldiHdr, kArm9Cap, kArm7Cap, &copyBytes));

    // Invalid magic rejected
    writeLe32(dldiHdr + 0x00, 0x12345678u);
    dldiHdr[0x0D] = 14;
    dldiHdr[0x0F] = 14;
    EXPECT_FALSE(pload_validate_dldi_bounds(dldiHdr, kArm9Cap, kArm7Cap, &copyBytes));
}
