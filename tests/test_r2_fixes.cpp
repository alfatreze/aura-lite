#include "test_framework.h"
#include "host_fs.h"
#include "aura/aura_launch_state.h"
#include "aura/aura_resolve_save.h"
#pragma push_macro("snprintf")
#undef snprintf
#include "aura/profile_state_format.hpp"
#pragma pop_macro("snprintf")
#include "fat/AtomicFatFile.h"
#include "fat/File.h"
#include "romBrowser/SaveSlotManager.h"
#include "romBrowser/LumenLaunch.h"
#include "services/loader/LoaderCaps.h"
#include "services/settings/ProfileService.h"
#include "profile_fixture.h"
#include "services/settings/ProfilePortrait.h"
#include "aura/portrait.hpp"
#include "services/process/ProcessManager.h"
#include "PicoLoaderProcess.h"
#include "picoLoaderBootstrap.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// Host video register backing storage for PicoLoaderProcess (P1-06)
u32 gHostRegDispcnt = 0;
u32 gHostRegDispcntSub = 0;
u16 gHostRegMasterBright = 0;
u16 gHostRegMasterBrightSub = 0;

// Testable App/ProcessManager harness for P1-06
class App : public IProcess
{
public:
    static inline int sRunCount = 0;
    void Run() override { ++sRunCount; }
    void Exit() override { }
};

class OneShotNoGotoProcess : public IProcess
{
public:
    static inline int sRunCount = 0;
    void Run() override { ++sRunCount; }
    void Exit() override { }
};

ProcessManager gProcessManager;

template <>
std::unique_ptr<IProcess> ProcessFactory::Construct<App>()
{
    return std::make_unique<App>();
}

template <>
std::unique_ptr<IProcess> ProcessFactory::Construct<PicoLoaderProcess>()
{
    return std::make_unique<PicoLoaderProcess>();
}

template <>
std::unique_ptr<IProcess> ProcessFactory::Construct<OneShotNoGotoProcess>()
{
    return std::make_unique<OneShotNoGotoProcess>();
}

namespace
{
    struct FaultGuard
    {
        FaultGuard()
        {
            HostFs::ResetFaults();
            gHostPloadMock.Reset();
        }
        ~FaultGuard()
        {
            HostFs::ResetFaults();
            gHostPloadMock.Reset();
        }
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

    void cleanupWithSidecars(const char* basePath)
    {
        f_unlink(basePath);
        f_unlink((std::string(basePath) + ".part").c_str());
        f_unlink((std::string(basePath) + ".bak").c_str());
        f_unlink((std::string(basePath) + ".meta").c_str());
    }
}  // namespace

TEST_CASE(R2Fixes, R2_03_TransientFirstStatFailsClosedAndMonotonicPrevGenerations)
{
    FaultGuard fg;
    EXPECT_TRUE(seedTransferPlayers());
    f_mkdir("/roms");
    f_mkdir("/roms/nds");

    const char* romPath = "/roms/nds/Zelda Spirit Tracks.nds";
    const char* gameCode = "BKIE";
    const char* ownerSav = "/roms/nds/Zelda Spirit Tracks.sav";

    char aliceSav[AURA_MAX_SAVE_PATH]{};
    EXPECT_TRUE(ProfileService::ResolveEffectiveDsSavePath(
        false, "alice002", gameCode, romPath, aliceSav, sizeof(aliceSav)));

    cleanupWithSidecars(ownerSav);
    cleanupWithSidecars(aliceSav);
    cleanupWithSidecars((std::string(aliceSav) + ".prev_1.sav").c_str());
    cleanupWithSidecars((std::string(aliceSav) + ".prev_2.sav").c_str());

    const char* srcV1 = "OWNER_SAVE_V1";
    const char* dstOrig = "ALICE_EXISTING_PROGRESS_MUST_BE_ARCHIVED";
    EXPECT_TRUE(writeRawBytes(ownerSav, srcV1, static_cast<u32>(strlen(srcV1))));
    EXPECT_TRUE(writeRawBytes(aliceSav, dstOrig, static_cast<u32>(strlen(dstOrig))));

    // 1. Inject FR_DISK_ERR on the FIRST f_stat(dstPath) and success thereafter.
    // Must fail closed: no destination overwrite, no source unlink, no skipped .prev archival.
    HostFs::MutableFaults().failStatContains = "alice002/nds/";
    HostFs::MutableFaults().failStatRemaining = 1;
    HostFs::MutableFaults().statError = FR_DISK_ERR;

    EXPECT_EQ(
        static_cast<int>(ProfileService::CopyOrMoveDsSaveDetailed(romPath, gameCode, "owner001", "alice002", true)),
        static_cast<int>(MoveSaveOutcome::Failed));
    HostFs::ResetFaults();

    EXPECT_TRUE(readRawBytes(ownerSav) == srcV1);
    EXPECT_TRUE(readRawBytes(aliceSav) == dstOrig);

    // A destination bound to another game must survive a transfer attempt.
    const std::string sidecar = std::string(aliceSav) + ".meta";
    const char* otherRom = "/roms/nds/Other.nds";
    EXPECT_TRUE(writeRawBytes(sidecar.c_str(), otherRom, static_cast<u32>(strlen(otherRom))));
    EXPECT_EQ(static_cast<int>(ProfileService::CopyOrMoveDsSaveDetailed(
        romPath, gameCode, "owner001", "alice002", true)), static_cast<int>(MoveSaveOutcome::Failed));
    EXPECT_TRUE(readRawBytes(ownerSav) == srcV1);
    EXPECT_TRUE(readRawBytes(aliceSav) == dstOrig);
    EXPECT_TRUE(f_unlink(sidecar.c_str()) == FR_OK);

    // 2. Retry succeeds and archives dstOrig into .prev_1.sav
    EXPECT_EQ(
        static_cast<int>(ProfileService::CopyOrMoveDsSaveDetailed(romPath, gameCode, "owner001", "alice002", true)),
        static_cast<int>(MoveSaveOutcome::Moved));
    EXPECT_TRUE(readRawBytes(aliceSav) == srcV1);
    EXPECT_TRUE(readRawBytes((std::string(aliceSav) + ".prev_1.sav").c_str()) == dstOrig);

    // 3. A second differing move allocates .prev_2.sav WITHOUT overwriting .prev_1.sav
    const char* srcV2 = "OWNER_SAVE_V2_NEWER";
    EXPECT_TRUE(writeRawBytes(ownerSav, srcV2, static_cast<u32>(strlen(srcV2))));
    EXPECT_EQ(
        static_cast<int>(ProfileService::CopyOrMoveDsSaveDetailed(romPath, gameCode, "owner001", "alice002", true)),
        static_cast<int>(MoveSaveOutcome::Moved));
    EXPECT_TRUE(readRawBytes(aliceSav) == srcV2);
    EXPECT_TRUE(readRawBytes((std::string(aliceSav) + ".prev_1.sav").c_str()) == dstOrig);
    EXPECT_TRUE(readRawBytes((std::string(aliceSav) + ".prev_2.sav").c_str()) == srcV1);
}

TEST_CASE(R2Fixes, P1_03_AtomicFatFilePreservesValidBakWhenDestinationAbsentOrCorrupt)
{
    FaultGuard fg;
    const char* dst = "/_aura/test_p1_03_r2_bak.json";
    const std::string bak = std::string(dst) + ".bak";
    const std::string part = std::string(dst) + ".part";
    cleanupWithSidecars(dst);

    // 1. No dst, intact old .bak, incoming different payload in .part, rename fails -> .bak MUST survive!
    const char* oldValid = "{\"ok\":1}";
    const char* newValid = "{\"ok\":2}";
    EXPECT_TRUE(writeRawBytes(bak.c_str(), oldValid, static_cast<u32>(strlen(oldValid))));
    EXPECT_TRUE(writeRawBytes(part.c_str(), newValid, static_cast<u32>(strlen(newValid))));

    auto exactNewValidator = [](const char* p, void*) -> bool {
        return readRawBytes(p) == "{\"ok\":2}";
    };

    HostFs::MutableFaults().failRenameContains = dst;
    EXPECT_FALSE(AtomicFatFile::CommitValidatedPartWithBackup(
        part.c_str(), dst, exactNewValidator, nullptr, nullptr, nullptr));
    HostFs::ResetFaults();
    EXPECT_TRUE(readRawBytes(bak.c_str()) == oldValid);

    // 2. Corrupt dst + valid old .bak + failed rename -> valid .bak still survives!
    EXPECT_TRUE(writeRawBytes(dst, "", 0)); // empty/corrupt dst
    EXPECT_TRUE(writeRawBytes(part.c_str(), newValid, static_cast<u32>(strlen(newValid))));
    HostFs::MutableFaults().failRenameContains = dst;
    EXPECT_FALSE(AtomicFatFile::CommitValidatedPartWithBackup(
        part.c_str(), dst, exactNewValidator, nullptr, nullptr, nullptr));
    HostFs::ResetFaults();
    EXPECT_TRUE(readRawBytes(bak.c_str()) == oldValid);
}

TEST_CASE(R2Fixes, P0_08_UnprovenMediaDurabilityRetainsSourceAndMarksOutcome)
{
    FaultGuard fg;
    EXPECT_TRUE(seedTransferPlayers());
    f_mkdir("/roms");
    f_mkdir("/roms/nds");

    const char* romPath = "/roms/nds/Mario Kart DS.nds";
    const char* gameCode = "AMCE";
    const char* ownerSav = "/roms/nds/Mario Kart DS.sav";

    char aliceSav[AURA_MAX_SAVE_PATH]{};
    EXPECT_TRUE(ProfileService::ResolveEffectiveDsSavePath(
        false, "alice002", gameCode, romPath, aliceSav, sizeof(aliceSav)));

    cleanupWithSidecars(ownerSav);
    cleanupWithSidecars(aliceSav);

    const char* payload = "DLDI_DURABILITY_UNPROVEN_KEEP_SOURCE";
    EXPECT_TRUE(writeRawBytes(ownerSav, payload, static_cast<u32>(strlen(payload))));

    HostFs::MutableFaults().unprovenMediaDurability = true;
    const MoveSaveOutcome outcome = ProfileService::CopyOrMoveDsSaveDetailed(
        romPath, gameCode, "owner001", "alice002", true);
    HostFs::ResetFaults();

    EXPECT_EQ(static_cast<int>(outcome), static_cast<int>(MoveSaveOutcome::MovedSourceRetained));
    EXPECT_TRUE(readRawBytes(aliceSav) == payload);
    EXPECT_TRUE(readRawBytes(ownerSav) == payload);
}

TEST_CASE(R2Fixes, P0_10_P0_11_LegacyAliasesEnumerationFnvCollisionAndOwnerBackups)
{
    FaultGuard fg;

    // 1. Enumerate ALL historical CRC-8 aliases (AMCE_e9, NTRA_e9, AMCE_71, NTRA_71)
    const char* mkds = "/roms/nds/Mario Kart DS.nds";
    char aliases[4][AURA_MAX_SAVE_PATH]{};
    size_t aliasCount = 0;
    EXPECT_TRUE(aura_enumerate_legacy_crc8_saves("alice002", "NTR-AMCE", mkds, aliases, 4, &aliasCount));
    EXPECT_EQ(aliasCount, 4u);

    // Seed ONLY the NTR-prefix unrooted alias (NTRA_71.sav)
    const char* ntraAlias = aliases[3];
    cleanupWithSidecars(ntraAlias);
    char mkdsCanon[AURA_MAX_SAVE_PATH]{};
    EXPECT_TRUE(SaveSlotManager::BuildSavePathForRom(false, "alice002", "NTR-AMCE", mkds, 0, mkdsCanon, sizeof(mkdsCanon)));
    cleanupWithSidecars(mkdsCanon);

    EXPECT_TRUE(writeRawBytes(ntraAlias, "LEGACY_NTRA_BYTES", 17));
    LegacySaveConflict conflict{};
    EXPECT_TRUE(SaveSlotManager::DiscoverLegacyCrc8Save(false, "alice002", "NTR-AMCE", mkds, 0, conflict));
    EXPECT_TRUE(conflict.needsReview);
    EXPECT_TRUE(conflict.legacyCrc8Exists);
    EXPECT_EQ(conflict.legacyMatchCount, 1u);
    EXPECT_STREQ(conflict.legacyCrc8Path, ntraAlias);

    // Explicit migration copies to canonical + binds .meta while keeping legacy alias intact
    EXPECT_TRUE(SaveSlotManager::MigrateLegacyCrc8Save(ntraAlias, mkdsCanon, mkds));
    EXPECT_TRUE(readRawBytes(mkdsCanon) == "LEGACY_NTRA_BYTES");
    EXPECT_TRUE(readRawBytes(ntraAlias) == "LEGACY_NTRA_BYTES");
    EXPECT_EQ(
        static_cast<int>(SaveSlotManager::CheckOrBindSaveRom(mkdsCanon, mkds, false)),
        static_cast<int>(AURA_BIND_OK_MATCH));

    // 2. Reproduced FNV-32 collision pair from 05-ds-identity.md
    const char* colA = "/roms/nds/Mod1unn5vw.nds";
    const char* colB = "/roms/nds/Mod1rmmoyc.nds";
    char savA[AURA_MAX_SAVE_PATH]{};
    char savB[AURA_MAX_SAVE_PATH]{};
    EXPECT_TRUE(SaveSlotManager::BuildSavePathForRom(false, "alice002", "NTR-AMCE", colA, 0, savA, sizeof(savA)));
    EXPECT_TRUE(SaveSlotManager::BuildSavePathForRom(false, "alice002", "NTR-AMCE", colB, 0, savB, sizeof(savB)));
    EXPECT_STREQ(savA, savB);  // Same FNV-32 suffix 668c88f5

    cleanupWithSidecars(savA);
    EXPECT_EQ(static_cast<int>(SaveSlotManager::CheckOrBindSaveRom(savA, colA, true)), static_cast<int>(AURA_BIND_OK_NEW));
    EXPECT_EQ(static_cast<int>(SaveSlotManager::CheckOrBindSaveRom(savA, colA, true)), static_cast<int>(AURA_BIND_OK_MATCH));
    EXPECT_EQ(static_cast<int>(SaveSlotManager::CheckOrBindSaveRom(savB, colB, true)), static_cast<int>(AURA_BIND_COLLISION));

    EXPECT_TRUE(writeRawBytes(savA, "SAVE_A", 6));
    char bindStatus[64]{};
    EXPECT_FALSE(SaveSlotManager::BackupSave(false, "alice002", "NTR-AMCE", colB, nullptr, 0, bindStatus, sizeof(bindStatus)));
    EXPECT_STREQ(bindStatus, "Save belongs to another ROM");
    EXPECT_FALSE(SaveSlotManager::BackupSave(false, "alice002", "NTR-AMCE", colA, nullptr, 4, bindStatus, sizeof(bindStatus)));
    EXPECT_TRUE(SaveSlotManager::BackupSave(false, "alice002", "NTR-AMCE", colA, nullptr, 0, bindStatus, sizeof(bindStatus)));
    EXPECT_TRUE(readRawBytes(savA) == "SAVE_A");

    // 3. Owner backups partitioned by canonical ROM identity + slot + monotonic .prev_<n>.sav
    const char* romDirA = "/roms/dirA/VeryLongSameFilenameTitleThatExceedsNormalStems.nds";
    const char* romDirB = "/roms/dirB/VeryLongSameFilenameTitleThatExceedsNormalStems.nds";
    const char* savOwnerA = "/roms/dirA/VeryLongSameFilenameTitleThatExceedsNormalStems.sav";
    const char* savOwnerB = "/roms/dirB/VeryLongSameFilenameTitleThatExceedsNormalStems.sav";
    EXPECT_TRUE(writeRawBytes(savOwnerA, "OWNER_DIR_A_V1", 14));
    EXPECT_TRUE(writeRawBytes(savOwnerB, "OWNER_DIR_B_V1", 14));

    char status[64]{};
    EXPECT_TRUE(SaveSlotManager::BackupSave(true, "owner001", "NTR-ABCD", romDirA, nullptr, 0, status, sizeof(status)));
    EXPECT_TRUE(SaveSlotManager::BackupSave(true, "owner001", "NTR-ABCD", romDirB, nullptr, 0, status, sizeof(status)));

    const uint32_t hA = aura_fnv32_path(romDirA);
    const uint32_t hB = aura_fnv32_path(romDirB);
    EXPECT_NE(hA, hB);
    char bakPathA[AURA_MAX_SAVE_PATH]{};
    char bakPathB[AURA_MAX_SAVE_PATH]{};
    std::snprintf(bakPathA, sizeof(bakPathA), "/_pico/backups/owner001/ABCD_%08x.sav", static_cast<unsigned>(hA));
    std::snprintf(bakPathB, sizeof(bakPathB), "/_pico/backups/owner001/ABCD_%08x.sav", static_cast<unsigned>(hB));
    EXPECT_TRUE(readRawBytes(bakPathA) == "OWNER_DIR_A_V1");
    EXPECT_TRUE(readRawBytes(bakPathB) == "OWNER_DIR_B_V1");

    // Two differing updates to A create monotonic .prev_1.sav and .prev_2.sav
    EXPECT_TRUE(writeRawBytes(savOwnerA, "OWNER_DIR_A_V2", 14));
    EXPECT_TRUE(SaveSlotManager::BackupSave(true, "owner001", "NTR-ABCD", romDirA, nullptr, 0, status, sizeof(status)));
    EXPECT_TRUE(writeRawBytes(savOwnerA, "OWNER_DIR_A_V3", 14));
    EXPECT_TRUE(SaveSlotManager::BackupSave(true, "owner001", "NTR-ABCD", romDirA, nullptr, 0, status, sizeof(status)));
    EXPECT_TRUE(readRawBytes(bakPathA) == "OWNER_DIR_A_V3");
    EXPECT_TRUE(readRawBytes((std::string(bakPathA) + ".prev_1.sav").c_str()) == "OWNER_DIR_A_V1");
    EXPECT_TRUE(readRawBytes((std::string(bakPathA) + ".prev_2.sav").c_str()) == "OWNER_DIR_A_V2");
}

TEST_CASE(R2Fixes, P2_02_FavoritesOver64LoadMergedAndPreserveAura3dsKeys)
{
    FaultGuard fg;
    cleanupWithSidecars("/_aura/p/alice002/favorites.json");

    // Seed 65 DS favorites + 5 unrecognized Aura 3DS title keys = 70 entries
    std::vector<std::string> seeded;
    for (int i = 0; i < 65; ++i)
    {
        char buf[64]{};
        std::snprintf(buf, sizeof(buf), "/roms/nds/Game_%03d.nds", i);
        seeded.emplace_back(buf);
    }
    for (int i = 0; i < 5; ++i)
    {
        char buf[64]{};
        std::snprintf(buf, sizeof(buf), "ctr:000400000010%04x", i);
        seeded.emplace_back(buf);
    }

    const std::string json70 = aura::SerializeProfileFavoritesJson("alice002", seeded);
    EXPECT_TRUE(writeRawBytes("/_aura/p/alice002/favorites.json", json70.data(), static_cast<u32>(json70.size())));

    ProfileService svc;
    std::vector<String<char, 256>> loaded;
    EXPECT_EQ(
        static_cast<int>(svc.LoadProfileFavoritesDetailed("alice002", loaded)),
        static_cast<int>(ProfileFavoritesLoadStatus::Loaded));
    EXPECT_EQ(loaded.size(), 70u);  // No 64-entry truncation!

    // Load-merge with only a subset (e.g. from settings or partial save) + 1 explicit removal:
    // preserves all remaining >64 entries AND unrecognized Aura 3DS keys!
    std::vector<String<char, 256>> partial;
    partial.emplace_back("/roms/nds/Game_000.nds");
    partial.emplace_back("/roms/nds/NewLiteFav.nds");
    std::vector<String<char, 256>> removed;
    removed.emplace_back("/roms/nds/Game_001.nds");

    EXPECT_TRUE(svc.SaveProfileFavoritesMerged("alice002", partial, removed));

    std::vector<String<char, 256>> afterMerge;
    EXPECT_TRUE(svc.LoadProfileFavorites("alice002", afterMerge));
    EXPECT_EQ(afterMerge.size(), 70u);  // 70 - 1 removed + 1 added = 70

    bool foundCtr = false;
    bool foundRemoved = false;
    bool foundNew = false;
    for (const auto& f : afterMerge)
    {
        if (strcmp(f.GetString(), "ctr:0004000000100003") == 0) foundCtr = true;
        if (strcmp(f.GetString(), "/roms/nds/Game_001.nds") == 0) foundRemoved = true;
        if (strcmp(f.GetString(), "/roms/nds/NewLiteFav.nds") == 0) foundNew = true;
    }
    EXPECT_TRUE(foundCtr);
    EXPECT_FALSE(foundRemoved);
    EXPECT_TRUE(foundNew);

    // Corrupt favorites.json fails closed and SaveProfileFavoritesMerged refuses overwrite
    const char* badFav = "{ corrupt_favs ";
    EXPECT_TRUE(writeRawBytes("/_aura/p/alice002/favorites.json", badFav, static_cast<u32>(strlen(badFav))));
    EXPECT_EQ(
        static_cast<int>(svc.LoadProfileFavoritesDetailed("alice002", loaded)),
        static_cast<int>(ProfileFavoritesLoadStatus::CorruptOrIoError));
    EXPECT_FALSE(svc.SaveProfileFavoritesMerged("alice002", partial, removed));
    EXPECT_TRUE(readRawBytes("/_aura/p/alice002/favorites.json") == badFav);
}

TEST_CASE(R2Fixes, P1_04_IniRecoveryBlocksOnHashProbeAndUnlinkErrors)
{
    FaultGuard fg;
    cleanupWithSidecars("/_nds/nds-bootstrap.ini");
    cleanupWithSidecars("/_aura/backups/nds-bootstrap.ini.bak");
    cleanupWithSidecars("/_aura/state/nds-bootstrap.tx.json");

    const char* origIni = "[NDS-BOOTSTRAP]\nNDS_PATH = /roms/orig.nds\n";
    EXPECT_TRUE(writeRawBytes("/_nds/nds-bootstrap.ini", origIni, static_cast<u32>(strlen(origIni))));
    EXPECT_TRUE(PrepareNdsBootstrapLaunchSafe("/roms/nds/Next.nds", "/_aura/p/alice002/nds/TEST_12345678.sav", false));

    const std::string stagedIni = readRawBytes("/_nds/nds-bootstrap.ini");

    // 1. Live INI hash read failure must return FailedPreserveEvidence (never skip mismatch check!)
    HostFs::MutableFaults().failReadContains = "nds-bootstrap.ini";
    EXPECT_EQ(
        static_cast<int>(RestoreNdsBootstrapIniTx()),
        static_cast<int>(NdsBootstrapRestoreStatus::FailedPreserveEvidence));
    HostFs::ResetFaults();
    EXPECT_TRUE(readRawBytes("/_nds/nds-bootstrap.ini") == stagedIni);

    FILINFO st{};
    EXPECT_EQ(f_stat("/_aura/state/nds-bootstrap.tx.json", &st), FR_OK);

    // 2. Unlink failure on cleanup returns FailedPreserveEvidence
    HostFs::MutableFaults().failUnlinkContains = "nds-bootstrap.tx.json";
    EXPECT_EQ(
        static_cast<int>(RestoreNdsBootstrapIniTx()),
        static_cast<int>(NdsBootstrapRestoreStatus::FailedPreserveEvidence));
    HostFs::ResetFaults();
    EXPECT_EQ(f_stat("/_aura/state/nds-bootstrap.tx.json", &st), FR_OK);

    // 3. Retry succeeds cleanly and restores original INI
    EXPECT_EQ(
        static_cast<int>(RestoreNdsBootstrapIniTx()),
        static_cast<int>(NdsBootstrapRestoreStatus::RestoredOriginal));
    EXPECT_TRUE(readRawBytes("/_nds/nds-bootstrap.ini") == origIni);
    EXPECT_NE(f_stat("/_aura/state/nds-bootstrap.tx.json", &st), FR_OK);
}

TEST_CASE(R2Fixes, P2_01_PendingFramesPersistedAndTransientPeekPreservesState)
{
    FaultGuard fg;
    cleanupWithSidecars("/_aura/state/launch.json");
    cleanupWithSidecars("/_aura/p/alice002/playtime.json");

    char savePath[AURA_MAX_SAVE_PATH]{};
    char err[64]{};
    EXPECT_TRUE(PreparePicoLoaderNdsLaunch(
        "alice002", false, "/roms/nds/Mario Kart DS.nds", "AMCE", nullptr,
        AURA_DEFAULT_QUICK_RETURN, 0, 0, savePath, sizeof(savePath), err, sizeof(err)));

    // 1. Transient I/O error on first peek MUST preserve launch.json (never ack!)
    HostFs::MutableFaults().failReadContains = "launch.json";
    HostFs::MutableFaults().failReadRemaining = 1;
    AuraLaunchState stPeek{};
    EXPECT_EQ(
        static_cast<int>(LoadAuraLaunchStatePeekStatus(stPeek)),
        static_cast<int>(AURA_LAUNCH_PEEK_IO_ERROR));
    HostFs::ResetFaults();

    HostFs::MutableFaults().failReadContains = "launch.json";
    HostFs::MutableFaults().failReadRemaining = 1;
    EXPECT_FALSE(ConsumeLaunchStateAndCreditPlaytime(7200u, nullptr));
    HostFs::ResetFaults();

    FILINFO st{};
    EXPECT_EQ(f_stat("/_aura/state/launch.json", &st), FR_OK);

    // 2. Credit fails (playtime.json.part write error): playFramesPending=7200 IS persisted into launch.json first!
    HostFs::MutableFaults().failWriteContains = "playtime.json.part";
    EXPECT_FALSE(ConsumeLaunchStateAndCreditPlaytime(7200u, nullptr));
    HostFs::ResetFaults();

    EXPECT_EQ(f_stat("/_aura/state/launch.json", &st), FR_OK);
    AuraLaunchState pendingPeek{};
    EXPECT_EQ(
        static_cast<int>(LoadAuraLaunchStatePeekStatus(pendingPeek)),
        static_cast<int>(AURA_LAUNCH_PEEK_OK));
    EXPECT_EQ(pendingPeek.playFramesPending, 7200u);

    // A conflicting second loader return cannot replace the first durable receipt.
    HostFs::MutableFaults().failWriteContains = "playtime.json.part";
    EXPECT_FALSE(ConsumeLaunchStateAndCreditPlaytime(36000u, nullptr));
    HostFs::ResetFaults();
    EXPECT_EQ(static_cast<int>(LoadAuraLaunchStatePeekStatus(pendingPeek)), static_cast<int>(AURA_LAUNCH_PEEK_OK));
    EXPECT_EQ(pendingPeek.playFramesPending, 7200u);

    // 3. Reboot WITHOUT playframes= argument (playFrames = 0): recovers playFramesPending=7200, credits 2 min, acks!
    EXPECT_TRUE(ConsumeLaunchStateAndCreditPlaytime(0u, nullptr));
    EXPECT_NE(f_stat("/_aura/state/launch.json", &st), FR_OK);
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("alice002", "AMCE"), 2u);

    // 4. Corrupt launch.json is quarantined (not silently discarded)
    const char* badLaunch = "{ corrupt_launch ";
    EXPECT_TRUE(writeRawBytes("/_aura/state/launch.json", badLaunch, static_cast<u32>(strlen(badLaunch))));
    AuraLaunchState badPeek{};
    EXPECT_EQ(
        static_cast<int>(LoadAuraLaunchStatePeekStatus(badPeek)),
        static_cast<int>(AURA_LAUNCH_PEEK_CORRUPT));
    EXPECT_FALSE(ConsumeLaunchStateAndCreditPlaytime(3600u, nullptr));
    EXPECT_NE(f_stat("/_aura/state/launch.json", &st), FR_OK);
    EXPECT_TRUE(readRawBytes("/_aura/profiles/.quarantine/launch_corrupt_1.json") == badLaunch);
}

TEST_CASE(R2Fixes, P1_06_PicoLoaderProcessAndProcessManagerRecoverCleanly)
{
    FaultGuard fg;

    // 1. ProcessManager clears _nextProcConstructFunc before _curProcess->Run() so no infinite loop occurs
    OneShotNoGotoProcess::sRunCount = 0;
    gProcessManager.Goto<OneShotNoGotoProcess>();
    gProcessManager.MainLoop();
    EXPECT_EQ(OneShotNoGotoProcess::sRunCount, 1);

    // 2. PicoLoaderProcess reuses staged pair (no re-read) and on pload_start failure restores display + returns to App
    App::sRunCount = 0;
    gHostRegDispcnt = 0x211F1Bu;
    gHostRegDispcntSub = 0x40211015u;
    gHostRegMasterBright = 0x4010u;
    gHostRegMasterBrightSub = 0x4010u;

    gHostPloadMock.hasStaged = true;
    gHostPloadMock.startOk = false;

    gProcessManager.Goto<PicoLoaderProcess>();
    gProcessManager.MainLoop();

    EXPECT_EQ(gHostPloadMock.validateCalls, 0);  // Reused single staged pair without re-reading
    EXPECT_EQ(gHostPloadMock.startCalls, 1);
    EXPECT_EQ(gHostPloadMock.releaseCalls, 1);
    EXPECT_EQ(gHostRegDispcnt, 0x211F1Bu);
    EXPECT_EQ(gHostRegDispcntSub, 0x40211015u);
    EXPECT_EQ(gHostRegMasterBright, 0x4010u);
    EXPECT_EQ(gHostRegMasterBrightSub, 0x4010u);
    EXPECT_EQ(App::sRunCount, 1);  // Cleanly transitioned back to browser (App) once!

    // 3. PicoLoaderProcess when staging fails before blanking -> does not touch display, transitions cleanly to App
    App::sRunCount = 0;
    gHostPloadMock.Reset();
    gHostPloadMock.hasStaged = false;
    gHostPloadMock.validateOk = false;

    gProcessManager.Goto<PicoLoaderProcess>();
    gProcessManager.MainLoop();

    EXPECT_EQ(gHostPloadMock.validateCalls, 1);
    EXPECT_EQ(gHostPloadMock.startCalls, 0);
    EXPECT_EQ(gHostPloadMock.releaseCalls, 1);
    EXPECT_EQ(App::sRunCount, 1);
}

TEST_CASE(ProfilePortrait, ReadOnlySpriteCacheIdentityAndCorruption)
{
    FaultGuard guard;
    const char* path = "/_aura/p/face0001/portrait.bin";
    f_unlink(path);
    ProfilePortrait portrait;
    EXPECT_FALSE(portrait.Refresh("face0001", 7));
    EXPECT_FALSE(portrait.Ready());

    std::vector<uint8_t> data(aura::kPortraitBytes);
    memcpy(data.data(), "ALP1face0001", 12);
    data[12] = 7;
    data[13] = 255;
    auto color = [](int x, int y) { return (x + 3*y) % 15; };
    for (int i = 0; i < 1024; ++i)
    {
        data[16 + i*2] = color(i%32, i/32);
        data[17 + i*2] = 0x80;
    }
    const auto crc = aura::PortraitCrc32(data.data(), data.size()-4);
    for (int i = 0; i < 4; ++i)
        data[data.size()-4+i] = crc >> (8*i);
    EXPECT_TRUE(writeRawBytes(path, data.data(), data.size()));
    // A cached miss is stable until the profile changes or the sheet is reopened.
    EXPECT_FALSE(portrait.Refresh("face0001", 7));
    EXPECT_FALSE(portrait.Ready());
    EXPECT_FALSE(portrait.Refresh("face0001", 6));
    EXPECT_TRUE(portrait.Refresh("face0001", 7));
    EXPECT_TRUE(portrait.Ready());
    for (int tile = 0; tile < 16; ++tile)
        for (int row = 0; row < 8; ++row)
            for (int x = 0; x < 8; ++x)
            {
                auto index = (portrait.tiles[tile*8 + row] >> (x*4)) & 15;
                EXPECT_TRUE(index != 0);
                EXPECT_EQ(portrait.palette[index], color((tile%4)*8 + x, (tile/4)*8 + row));
            }
    EXPECT_TRUE(readRawBytes(path) == std::string(reinterpret_cast<const char*>(data.data()), data.size()));
    HostFs::MutableFaults().failReadContains = "portrait.bin";
    EXPECT_FALSE(portrait.Refresh("face0001", 7));
    EXPECT_TRUE(portrait.Ready());
    EXPECT_FALSE(portrait.Refresh("face0001", 8));
    EXPECT_FALSE(portrait.Ready());
    EXPECT_FALSE(portrait.Refresh("face0001", 7));
    EXPECT_FALSE(portrait.Ready());
    HostFs::ResetFaults();

    EXPECT_FALSE(portrait.Refresh("../wrong", 7));
    EXPECT_FALSE(portrait.Refresh(std::string("face0001\0extra", 14), 7));
    EXPECT_FALSE(portrait.Refresh("face0001", 12));
    data[29] ^= 1;
    EXPECT_TRUE(writeRawBytes(path, data.data(), data.size()));
    EXPECT_FALSE(portrait.Refresh("face0001", 7));
    EXPECT_FALSE(portrait.Ready());
    data[29] ^= 1;
    data.push_back(0);
    EXPECT_TRUE(writeRawBytes(path, data.data(), data.size()));
    EXPECT_FALSE(portrait.Refresh("face0002", 7));
    EXPECT_FALSE(portrait.Refresh("face0001", 7));
    EXPECT_FALSE(portrait.Ready());
    f_unlink(path);
}

TEST_CASE(ProfilePortrait, FullColorSetUsesOnlyOpaqueObjIndices)
{
    FaultGuard guard;
    const char* path = "/_aura/p/face0003/portrait.bin";
    std::vector<uint8_t> data(aura::kPortraitBytes);
    memcpy(data.data(), "ALP1face0003", 12);
    data[13] = 9;
    for (int i = 0; i < 1024; ++i)
    {
        const auto color = 0x8000 | i | ((i % 32) << 10);
        data[16 + i*2] = color & 255;
        data[17 + i*2] = color >> 8;
    }
    const auto crc = aura::PortraitCrc32(data.data(), data.size()-4);
    for (int i = 0; i < 4; ++i)
        data[data.size()-4+i] = crc >> (8*i);
    EXPECT_TRUE(writeRawBytes(path, data.data(), data.size()));

    ProfilePortrait portrait;
    EXPECT_TRUE(portrait.Refresh("face0003", 0));
    unsigned used = 0;
    for (auto tile : portrait.tiles)
        for (int i = 0; i < 8; ++i)
            used |= 1u << ((tile >> (i * 4)) & 15);
    EXPECT_EQ(used, 0xfffeu);
    EXPECT_EQ(portrait.palette[portrait.tiles[0] & 15], 0);
    EXPECT_EQ(portrait.palette[portrait.tiles[127] >> 28], 0x7fff);
    f_unlink(path);
}

TEST_CASE(R2Fixes, LumenShortcutRequiresReadableBootPathAndDurablePickerFlag)
{
    FaultGuard guard;
    cleanupWithSidecars("/LUMEN_SWITCHER.nds");
    cleanupWithSidecars("/_picoboot.nds");
    cleanupWithSidecars("/_switcher/config.json");
    cleanupWithSidecars("/_switcher/force_menu");
    EXPECT_TRUE(writeRawBytes("/_picoboot.nds", "BOOT", 4));
    EXPECT_TRUE(LumenLaunch::ResolvePath() == nullptr);
    EXPECT_TRUE(writeRawBytes("/_switcher/config.json", "{}", 2));
    EXPECT_STREQ(LumenLaunch::ResolvePath(), "/_picoboot.nds");
    EXPECT_TRUE(writeRawBytes("/LUMEN_SWITCHER.nds", "BOOT", 4));
    EXPECT_STREQ(LumenLaunch::ResolvePath(), "/LUMEN_SWITCHER.nds");
    HostFs::MutableFaults().failStatContains = "LUMEN_SWITCHER";
    HostFs::MutableFaults().failStatRemaining = 1;
    HostFs::MutableFaults().statError = FR_DISK_ERR;
    EXPECT_TRUE(LumenLaunch::ResolvePath() == nullptr);
    HostFs::ResetFaults();
    HostFs::MutableFaults().failWriteContains = "force_menu.part";
    EXPECT_FALSE(LumenLaunch::RequestPicker());
    HostFs::ResetFaults();
    EXPECT_TRUE(AtomicFatFile::ProbeFile("/_switcher/force_menu") == AtomicFatFile::FatProbeStatus::Absent);
    EXPECT_TRUE(LumenLaunch::RequestPicker());
    EXPECT_TRUE(readRawBytes("/_switcher/force_menu") == "1");
}
