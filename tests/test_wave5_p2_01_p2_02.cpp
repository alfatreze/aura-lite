#include "test_framework.h"
#include "host_fs.h"
#include "aura/aura_hotkeys.h"
#include "aura/aura_launch_state.h"
#pragma push_macro("snprintf")
#undef snprintf
#include "aura/profile_state_format.hpp"
#pragma pop_macro("snprintf")
#include "fat/AtomicFatFile.h"
#include "fat/File.h"
#include "services/loader/LoaderCaps.h"
#include "services/settings/ProfileService.h"

#include <cstdio>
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

    void cleanupWithSidecars(const char* basePath)
    {
        f_unlink(basePath);
        f_unlink((std::string(basePath) + ".part").c_str());
        f_unlink((std::string(basePath) + ".bak").c_str());
    }

    void cleanupProfilePlaytimeFiles(const char* uid8)
    {
        cleanupWithSidecars((std::string("/_aura/p/") + uid8 + "/playtime.json").c_str());
        cleanupWithSidecars((std::string("/_aura/p/") + uid8 + "/playtime.txt").c_str());
        if (strcmp(uid8, "owner001") == 0)
        {
            cleanupWithSidecars("/_aura/playtime.txt");
            cleanupWithSidecars("/_pico/playtime.txt");
        }
    }
}  // namespace

TEST_CASE(Wave5, P2_01_IdempotentLaunchStatePeekAckAndReplayDeduplication)
{
    FaultGuard fg;
    cleanupWithSidecars("/_aura/state/launch.json");
    cleanupProfilePlaytimeFiles("alice002");

    char savePath[256]{};
    char err[64]{};

    // 1. PreparePicoLoaderNdsLaunch generates unique non-empty ASCII sessionId (<= 23 chars)
    EXPECT_TRUE(PreparePicoLoaderNdsLaunch(
        "alice002", false, "/roms/nds/Mario Kart DS.nds", "AMCE", nullptr,
        AURA_DEFAULT_QUICK_RETURN, 0, 0, savePath, sizeof(savePath), err, sizeof(err)));

    AuraLaunchState peek1{};
    EXPECT_TRUE(LoadAuraLaunchStatePeek(peek1));
    EXPECT_TRUE(peek1.valid);
    EXPECT_TRUE(peek1.sessionId[0] != '\0');
    EXPECT_TRUE(strlen(peek1.sessionId) <= 23u);
    EXPECT_STREQ(peek1.uid8, "alice002");
    EXPECT_STREQ(peek1.gameCode, "AMCE");

    // LoadAuraLaunchStatePeek must NOT unlink launch.json
    FILINFO st{};
    EXPECT_EQ(f_stat("/_aura/state/launch.json", &st), FR_OK);

    // Second launch produces a strictly distinct sessionId
    EXPECT_TRUE(PreparePicoLoaderNdsLaunch(
        "alice002", false, "/roms/nds/Mario Kart DS.nds", "AMCE", nullptr,
        AURA_DEFAULT_QUICK_RETURN, 0, 0, savePath, sizeof(savePath), err, sizeof(err)));

    AuraLaunchState peek2{};
    EXPECT_TRUE(LoadAuraLaunchStatePeek(peek2));
    EXPECT_TRUE(peek2.sessionId[0] != '\0');
    EXPECT_NE(strcmp(peek1.sessionId, peek2.sessionId), 0);

    // 2. Simulated I/O error during durable credit leaves launch.json intact for retry
    HostFs::MutableFaults().failWriteContains = "playtime.json.part";
    AuraLaunchState failedConsume{};
    EXPECT_FALSE(ConsumeLaunchStateAndCreditPlaytime(7200u, &failedConsume));
    HostFs::ResetFaults();

    EXPECT_EQ(f_stat("/_aura/state/launch.json", &st), FR_OK);
    AuraLaunchState stillOnDisk{};
    EXPECT_TRUE(LoadAuraLaunchStatePeek(stillOnDisk));
    EXPECT_STREQ(stillOnDisk.sessionId, peek2.sessionId);
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("alice002", "AMCE"), 0u);

    // 3. Subsequent boot retry durably credits 2 minutes and acknowledges (unlinks) launch.json
    AuraLaunchState okConsume{};
    EXPECT_TRUE(ConsumeLaunchStateAndCreditPlaytime(7200u, &okConsume));
    EXPECT_STREQ(okConsume.sessionId, peek2.sessionId);
    EXPECT_NE(f_stat("/_aura/state/launch.json", &st), FR_OK);
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("alice002", "AMCE"), 2u);

    // 4. Crash-before-ack replay with identical sessionId must ack launch.json WITHOUT double-crediting
    EXPECT_TRUE(SaveAuraLaunchStateAtomic(okConsume));
    EXPECT_EQ(f_stat("/_aura/state/launch.json", &st), FR_OK);

    AuraLaunchState replayConsume{};
    EXPECT_TRUE(ConsumeLaunchStateAndCreditPlaytime(7200u, &replayConsume));
    EXPECT_NE(f_stat("/_aura/state/launch.json", &st), FR_OK);
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("alice002", "AMCE"), 2u);

    // Direct call with same sessionId also remains idempotent
    EXPECT_TRUE(RecordRasalopaPlaytimeSessionForProfile("alice002", "AMCE", 15u, okConsume.sessionId));
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("alice002", "AMCE"), 2u);

    // 5. Fresh launch generates a new sessionId and credits cleanly on top
    EXPECT_TRUE(PreparePicoLoaderNdsLaunch(
        "alice002", false, "/roms/nds/Mario Kart DS.nds", "AMCE", nullptr,
        AURA_DEFAULT_QUICK_RETURN, 0, 0, savePath, sizeof(savePath), err, sizeof(err)));
    EXPECT_TRUE(ConsumeLaunchStateAndCreditPlaytime(10800u, nullptr));  // 3 min
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("alice002", "AMCE"), 5u);

    cleanupProfilePlaytimeFiles("alice002");
    cleanupWithSidecars("/_aura/state/launch.json");
}

TEST_CASE(Wave5, P2_01_LargeOver32KiBPlaytimePreservedAndOversizedOrCorruptFailsClosed)
{
    FaultGuard fg;
    cleanupWithSidecars("/_aura/state/launch.json");
    cleanupProfilePlaytimeFiles("bob003");
    cleanupProfilePlaytimeFiles("corrupt4");

    // 1. Create a >= 32 KiB canonical playtime.json with 4050 entries (~223 KiB, < 256 KiB cap)
    aura::ProfilePlaytimeDoc largeDoc{};
    largeDoc.uid8 = "bob003";
    largeDoc.entries.reserve(4050);
    for (int i = 0; i < 4050; ++i)
    {
        char id[16]{};
        std::snprintf(id, sizeof(id), "G%04d", i);
        largeDoc.entries.push_back(aura::ProfilePlaytimeEntry{id, 1u, static_cast<u32>(5 + (i % 17))});
    }
    const std::string largeJson = aura::SerializeProfilePlaytimeJson(largeDoc);
    EXPECT_TRUE(largeJson.size() >= 32u * 1024u);
    EXPECT_TRUE(largeJson.size() <= 256u * 1024u);
    EXPECT_TRUE(writeRawBytes("/_aura/p/bob003/playtime.json", largeJson.data(), static_cast<u32>(largeJson.size())));

    // Query and credit a new entry without losing any of the 4050 existing entries
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("bob003", "G0000"), 5u);
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("bob003", "G2024"), static_cast<u32>(5 + (2024 % 17)));
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("bob003", "G4049"), static_cast<u32>(5 + (4049 % 17)));
    EXPECT_TRUE(RecordRasalopaPlaytimeSessionForProfile("bob003", "ZELD", 12u, "bob_large_sess_1"));

    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("bob003", "G0000"), 5u);
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("bob003", "G2024"), static_cast<u32>(5 + (2024 % 17)));
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("bob003", "G4049"), static_cast<u32>(5 + (4049 % 17)));
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("bob003", "ZELD"), 12u);

    // 2. Oversized (> 256 KiB) playtime.json fails closed and preserves existing bytes + launch.json
    std::string oversized(260u * 1024u, ' ');
    const char* prefix = "{ \"schemaVersion\": 1, \"uid8\": \"bob003\", \"entries\": [ { \"id\": \"ZELD\", \"playCount\": 1, \"playMinutes\": 12 } ] }";
    memcpy(oversized.data(), prefix, strlen(prefix));
    EXPECT_TRUE(writeRawBytes("/_aura/p/bob003/playtime.json", oversized.data(), static_cast<u32>(oversized.size())));

    char savePath[256]{};
    char err[64]{};
    EXPECT_TRUE(PreparePicoLoaderNdsLaunch(
        "bob003", false, "/roms/nds/Zelda.nds", "ZELD", nullptr,
        AURA_DEFAULT_QUICK_RETURN, 0, 0, savePath, sizeof(savePath), err, sizeof(err)));

    EXPECT_FALSE(ConsumeLaunchStateAndCreditPlaytime(3600u, nullptr));
    EXPECT_FALSE(RecordRasalopaPlaytimeSessionForProfile("bob003", "ZELD", 9u, "bob_over_sess"));

    FILINFO st{};
    EXPECT_EQ(f_stat("/_aura/state/launch.json", &st), FR_OK);
    const std::string retainedOversized = readRawBytes("/_aura/p/bob003/playtime.json");
    EXPECT_EQ(retainedOversized.size(), oversized.size());
    EXPECT_TRUE(retainedOversized == oversized);
    cleanupWithSidecars("/_aura/state/launch.json");

    // 3. Corrupt playtime.json fails closed and NEVER overwrites or truncates existing bytes
    const char* corruptPayload = "{ \"schemaVersion\": 1, \"uid8\": \"corrupt4\", \"entries\": [ TRUNCATED";
    EXPECT_TRUE(writeRawBytes("/_aura/p/corrupt4/playtime.json", corruptPayload, static_cast<u32>(strlen(corruptPayload))));

    EXPECT_TRUE(PreparePicoLoaderNdsLaunch(
        "corrupt4", false, "/roms/nds/Mario.nds", "AMCE", nullptr,
        AURA_DEFAULT_QUICK_RETURN, 0, 0, savePath, sizeof(savePath), err, sizeof(err)));
    EXPECT_FALSE(ConsumeLaunchStateAndCreditPlaytime(3600u, nullptr));
    EXPECT_EQ(f_stat("/_aura/state/launch.json", &st), FR_OK);
    EXPECT_TRUE(readRawBytes("/_aura/p/corrupt4/playtime.json") == corruptPayload);
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("corrupt4", "AMCE"), 0u);

    cleanupWithSidecars("/_aura/state/launch.json");
    cleanupProfilePlaytimeFiles("bob003");
    cleanupProfilePlaytimeFiles("corrupt4");
}

TEST_CASE(Wave5, P2_02_UnifiedFavoritesLegacyArrayAndCanonicalV1RoundTrip)
{
    FaultGuard fg;
    cleanupWithSidecars("/_aura/p/alice002/favorites.json");
    cleanupWithSidecars("/_aura/p/owner001/favorites.json");

    ProfileService svc;

    // 1. Legacy bare JSON array loads in preserved order with duplicates stripped
    const char* legacyArrayJson =
        "[\n"
        "  \"/roms/nds/Mario Kart DS.nds\",\n"
        "  \"/roms/nds/Chrono Trigger.nds\",\n"
        "  \"/roms/nds/Mario Kart DS.nds\"\n"
        "]\n";
    EXPECT_TRUE(writeRawBytes("/_aura/p/alice002/favorites.json", legacyArrayJson, static_cast<u32>(strlen(legacyArrayJson))));
    EXPECT_TRUE(svc.HasProfileFavoritesFile("alice002"));

    std::vector<String<char, 256>> loaded;
    EXPECT_TRUE(svc.LoadProfileFavorites("alice002", loaded));
    EXPECT_EQ(loaded.size(), 2u);
    EXPECT_STREQ(loaded[0].GetString(), "/roms/nds/Mario Kart DS.nds");
    EXPECT_STREQ(loaded[1].GetString(), "/roms/nds/Chrono Trigger.nds");

    // 2. SaveProfileFavorites writes canonical v1 JSON object with schemaVersion, uid8, keys
    loaded.emplace_back("/roms/nds/Pokemon Platinum.nds");
    EXPECT_TRUE(svc.SaveProfileFavorites("alice002", loaded));

    const std::string savedCanonical = readRawBytes("/_aura/p/alice002/favorites.json");
    EXPECT_TRUE(savedCanonical.find("\"schemaVersion\": 1") != std::string::npos);
    EXPECT_TRUE(savedCanonical.find("\"uid8\": \"alice002\"") != std::string::npos);
    EXPECT_TRUE(savedCanonical.find("\"keys\": [") != std::string::npos);

    std::vector<String<char, 256>> reloaded;
    EXPECT_TRUE(svc.LoadProfileFavorites("alice002", reloaded));
    EXPECT_EQ(reloaded.size(), 3u);
    EXPECT_STREQ(reloaded[0].GetString(), "/roms/nds/Mario Kart DS.nds");
    EXPECT_STREQ(reloaded[1].GetString(), "/roms/nds/Chrono Trigger.nds");
    EXPECT_STREQ(reloaded[2].GetString(), "/roms/nds/Pokemon Platinum.nds");

    // 3. Canonical v1 JSON object for owner001 also round-trips cleanly
    std::vector<String<char, 256>> ownerFavs;
    ownerFavs.emplace_back("/roms/nds/Kirby Super Star Ultra.nds");
    EXPECT_TRUE(svc.SaveProfileFavorites("owner001", ownerFavs));
    const std::string ownerJson = readRawBytes("/_aura/p/owner001/favorites.json");
    EXPECT_TRUE(ownerJson.find("\"uid8\": \"owner001\"") != std::string::npos);

    std::vector<String<char, 256>> reloadedOwner;
    EXPECT_TRUE(svc.LoadProfileFavorites("owner001", reloadedOwner));
    EXPECT_EQ(reloadedOwner.size(), 1u);
    EXPECT_STREQ(reloadedOwner[0].GetString(), "/roms/nds/Kirby Super Star Ultra.nds");

    cleanupWithSidecars("/_aura/p/alice002/favorites.json");
    cleanupWithSidecars("/_aura/p/owner001/favorites.json");
}

TEST_CASE(Wave5, P2_02_LegacyPlaytimeTxtMigrationForOwnerAndSecondaryProfiles)
{
    FaultGuard fg;
    cleanupProfilePlaytimeFiles("alice002");
    cleanupProfilePlaytimeFiles("owner001");

    // 1. Secondary profile (alice002): migrate >= 32 KiB legacy /_aura/p/alice002/playtime.txt -> playtime.json
    std::string legacyAliceTxt = "AMCE=45\nYQUE=12\n";
    for (int i = 0; i < 3600; ++i)
    {
        char line[32]{};
        std::snprintf(line, sizeof(line), "LEG%04d=%d\n", i, 10 + (i % 9));
        legacyAliceTxt.append(line);
    }
    EXPECT_TRUE(legacyAliceTxt.size() >= 32u * 1024u);
    EXPECT_TRUE(writeRawBytes("/_aura/p/alice002/playtime.txt", legacyAliceTxt.data(), static_cast<u32>(legacyAliceTxt.size())));

    // Load migrates transparently and writes canonical /_aura/p/alice002/playtime.json
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("alice002", "AMCE"), 45u);
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("alice002", "YQUE"), 12u);
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("alice002", "LEG3599"), static_cast<u32>(10 + (3599 % 9)));

    const std::string migratedAliceJson = readRawBytes("/_aura/p/alice002/playtime.json");
    aura::ProfilePlaytimeDoc parsedAlice{};
    EXPECT_TRUE(aura::ParseProfilePlaytimeJson(migratedAliceJson, parsedAlice));
    EXPECT_STREQ(parsedAlice.uid8.c_str(), "alice002");
    EXPECT_EQ(aura::LookupPlaytimeMinutes(parsedAlice, "AMCE"), 45u);
    EXPECT_EQ(aura::LookupPlaytimeMinutes(parsedAlice, "LEG3599"), static_cast<u32>(10 + (3599 % 9)));

    // Credit updates canonical playtime.json; older .txt must never clobber it
    EXPECT_TRUE(RecordRasalopaPlaytimeSessionForProfile("alice002", "AMCE", 15u, "alice_mig_1"));
    const char* staleTxt = "AMCE=1\nYQUE=1\n";
    EXPECT_TRUE(writeRawBytes("/_aura/p/alice002/playtime.txt", staleTxt, static_cast<u32>(strlen(staleTxt))));
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("alice002", "AMCE"), 60u);
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("alice002", "YQUE"), 12u);

    // 2. Owner profile (owner001): migrate both /_aura/playtime.txt and legacy /_pico/playtime.txt -> /_aura/p/owner001/playtime.json
    const char* auraOwnerTxt = "AENE=30\nCPUE=50\n";
    const char* picoOwnerTxt = "CPUE=120\nBKIE=75\n";
    EXPECT_TRUE(writeRawBytes("/_aura/playtime.txt", auraOwnerTxt, static_cast<u32>(strlen(auraOwnerTxt))));
    EXPECT_TRUE(writeRawBytes("/_pico/playtime.txt", picoOwnerTxt, static_cast<u32>(strlen(picoOwnerTxt))));

    EXPECT_TRUE(RecordRasalopaPlaytimeSessionForProfile("owner001", "CPUE", 10u, "owner_mig_1"));
    EXPECT_EQ(LoadRasalopaPlaytimeTotal("CPUE"), 130u);
    EXPECT_EQ(LoadRasalopaPlaytimeTotal("AENE"), 30u);
    EXPECT_EQ(LoadRasalopaPlaytimeTotal("BKIE"), 75u);

    const std::string migratedOwnerJson = readRawBytes("/_aura/p/owner001/playtime.json");
    aura::ProfilePlaytimeDoc parsedOwner{};
    EXPECT_TRUE(aura::ParseProfilePlaytimeJson(migratedOwnerJson, parsedOwner));
    EXPECT_STREQ(parsedOwner.uid8.c_str(), "owner001");
    EXPECT_EQ(aura::LookupPlaytimeMinutes(parsedOwner, "CPUE"), 130u);
    EXPECT_EQ(aura::LookupPlaytimeMinutes(parsedOwner, "AENE"), 30u);
    EXPECT_EQ(aura::LookupPlaytimeMinutes(parsedOwner, "BKIE"), 75u);
    EXPECT_TRUE(parsedOwner.appliedSessions.size() == 1u);
    EXPECT_STREQ(parsedOwner.appliedSessions[0].c_str(), "owner_mig_1");

    cleanupProfilePlaytimeFiles("alice002");
    cleanupProfilePlaytimeFiles("owner001");
}

#include "services/loader/ProfileActivity.h"

TEST_CASE(Audit, ActivityIsIsolatedAndMergesOnlyTheSelectedPlayersPlaytime)
{
    FaultGuard guard;
    const char* owner = "owner001";
    const char* guest = "guest002";
    const char* ownerLog = "/_aura/p/owner001/activity.json";
    const char* guestLog = "/_aura/p/guest002/activity.json";
    cleanupWithSidecars(ownerLog);
    cleanupWithSidecars(guestLog);
    cleanupProfilePlaytimeFiles(owner);
    cleanupProfilePlaytimeFiles(guest);

    const auto day = AppSettings::PackDate(2026,12,17);
    EXPECT_TRUE(RecordProfileLaunch(owner, "ABCD", "/roms/Owner.nds", day));
    EXPECT_TRUE(RecordRasalopaPlaytimeSessionForProfile(owner, "ABCD", 30, "ownerreturn"));
    ProfileActivity activity;
    EXPECT_TRUE(LoadProfileActivity(guest, activity));
    EXPECT_TRUE(activity.games.empty());
    EXPECT_TRUE(activity.days.empty());
    EXPECT_TRUE(RecordProfileLaunch(guest, "EFGH", "/roms/Guest.nds", day));
    EXPECT_TRUE(RecordProfileLaunch(guest, "EFGH", "/roms/Guest.nds", day));
    EXPECT_TRUE(RecordRasalopaPlaytimeSessionForProfile(guest, "EFGH", 12, "first"));
    EXPECT_TRUE(RecordRasalopaPlaytimeSessionForProfile(guest, "JKLM", 7, "other"));
    EXPECT_TRUE(LoadProfileActivity(guest, activity));
    EXPECT_EQ(activity.games.size(),2u);
    EXPECT_EQ(activity.days.size(),1u);
    if (activity.games.size() == 2 && !activity.days.empty()) {
        EXPECT_STREQ(activity.games[0].id.c_str(), "EFGH");
        EXPECT_EQ(activity.games[0].playCount,2u);
        EXPECT_EQ(activity.games[0].playMinutes,12u);
        EXPECT_EQ(activity.games[1].playMinutes,7u);
        EXPECT_EQ(activity.games[1].lastPlayedDate,0);
        EXPECT_EQ(activity.days[0].launches,2u);
    }
    cleanupWithSidecars("/_aura/state/launch.json");
    EXPECT_FALSE(AddProfileMinutes(guest, "EFGH", 12u, 1441u));
    EXPECT_FALSE(AddProfileMinutes(owner, "EFGH", 12u, 5u));
    EXPECT_TRUE(AddProfileMinutes(guest, "EFGH", 12u, 5u));
    EXPECT_FALSE(AddProfileMinutes(guest, "EFGH", 12u, 5u));
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile(guest, "EFGH"), 17u);
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile(owner, "ABCD"), 30u);
    EXPECT_TRUE(LoadProfileActivity(guest, activity));
    EXPECT_EQ(activity.games[0].playCount,2u);
    AppSettings settings;
    settings.GetOrCreateGameMeta("/roms/Owner.nds").playCount = 99;
    settings.GetOrCreateGameMeta("/roms/Guest.nds").playCount = 88;
    ApplyProfilePlayCounts(activity,settings);
    EXPECT_EQ(settings.FindGameMeta("/roms/Owner.nds")->VisiblePlayCount(),0u);
    EXPECT_EQ(settings.FindGameMeta("/roms/Guest.nds")->VisiblePlayCount(),2u);
    EXPECT_TRUE(LoadProfileActivity(owner,activity));
    ApplyProfilePlayCounts(activity,settings);
    EXPECT_EQ(settings.FindGameMeta("/roms/Owner.nds")->VisiblePlayCount(),1u);
    EXPECT_EQ(settings.FindGameMeta("/roms/Guest.nds")->VisiblePlayCount(),0u);
    EXPECT_EQ(settings.FindGameMeta("/roms/Owner.nds")->playCount,99u);
    EXPECT_EQ(activity.games.size(),1u);
    if (!activity.games.empty()) {
        EXPECT_EQ(activity.games[0].playCount,1u);
        EXPECT_EQ(activity.games[0].playMinutes,30u);
    }
    // A folder copied under the wrong UID must never expose or overwrite another player's log.
    const std::string wrong = readRawBytes(ownerLog);
    EXPECT_TRUE(writeRawBytes(guestLog,wrong.data(),static_cast<u32>(wrong.size())));
    EXPECT_FALSE(LoadProfileActivity(guest, activity));
    EXPECT_TRUE(activity.games.empty() && activity.days.empty());
    EXPECT_FALSE(RecordProfileLaunch(guest, "WXYZ", "/roms/new.nds", day));
    EXPECT_TRUE(wrong == readRawBytes(guestLog));
    EXPECT_FALSE(LoadProfileActivity("", activity));
    cleanupWithSidecars(ownerLog);
    cleanupWithSidecars(guestLog);
    cleanupProfilePlaytimeFiles(owner);
    cleanupProfilePlaytimeFiles(guest);
}
