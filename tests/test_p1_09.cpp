#include "test_framework.h"
#include "host_fs.h"
#include "fat/AtomicFatFile.h"
#include "fat/File.h"
#include "services/settings/ProfileService.h"

#include <cstring>
#include <string>
#include <vector>

namespace
{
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

    void cleanupManifestFiles()
    {
        const char* base = aura::ProfilePaths::ManifestPath();
        f_unlink(base);
        f_unlink((std::string(base) + ".part").c_str());
        f_unlink((std::string(base) + ".bak").c_str());
        f_unlink(aura::ProfilePaths::ProfileJsonPath("owner001").c_str());
        f_unlink((aura::ProfilePaths::ProfileJsonPath("owner001") + ".part").c_str());
        f_unlink((aura::ProfilePaths::ProfileJsonPath("owner001") + ".bak").c_str());
    }
}

TEST_CASE(P1_09, MissingManifestInitializesCleanlyAndSubsequentLoadReadsLoaded)
{
    HostFs::ResetFaults();
    cleanupManifestFiles();

    ProfileService svc;
    EXPECT_TRUE(svc.Load());
    EXPECT_TRUE(svc.WasAutoSeeded());
    EXPECT_FALSE(svc.IsManifestCorrupt());
    EXPECT_EQ(static_cast<int>(svc.GetManifestLoadStatus()), static_cast<int>(aura::ManifestLoadStatus::Missing));
    EXPECT_EQ(svc.GetProfileCount(), 1u);
    EXPECT_STREQ(svc.GetActiveProfile().uid8.c_str(), "owner001");
    EXPECT_TRUE(svc.GetActiveProfile().isOwner);

    FILINFO st{};
    EXPECT_EQ(f_stat(aura::ProfilePaths::ManifestPath(), &st), FR_OK);
    EXPECT_TRUE(st.fsize > 0);

    ProfileService reloaded;
    EXPECT_TRUE(reloaded.Load());
    EXPECT_FALSE(reloaded.WasAutoSeeded());
    EXPECT_FALSE(reloaded.IsManifestCorrupt());
    EXPECT_EQ(static_cast<int>(reloaded.GetManifestLoadStatus()), static_cast<int>(aura::ManifestLoadStatus::Loaded));
    EXPECT_EQ(reloaded.GetProfileCount(), 1u);
    EXPECT_STREQ(reloaded.GetActiveProfile().uid8.c_str(), "owner001");
}

TEST_CASE(P1_09, CorruptAndSemanticInvalidManifestsBlockedAndRetainedAcrossSave)
{
    HostFs::ResetFaults();

    struct BadManifestCase
    {
        const char* label;
        const char* payload;
    };

    const BadManifestCase cases[] = {
        {
            "corrupt_syntax",
            "{ \"schemaVersion\": 1, corrupt_garbage"
        },
        {
            "truncated_json",
            "{\"schemaVersion\":1,\"activeUid\":\"owner001\",\"profiles\":[{\"uid8\":\"owner001\",\"isOwner\":true"
        },
        {
            "duplicate_uid",
            "{\"schemaVersion\":1,\"activeUid\":\"owner001\",\"profiles\":[{\"uid8\":\"owner001\",\"isOwner\":true},{\"uid8\":\"owner001\",\"isOwner\":false}]}"
        },
        {
            "duplicate_owner",
            "{\"schemaVersion\":1,\"activeUid\":\"owner001\",\"profiles\":[{\"uid8\":\"owner001\",\"isOwner\":true},{\"uid8\":\"alice002\",\"isOwner\":true}]}"
        },
        {
            "zero_owners",
            "{\"schemaVersion\":1,\"activeUid\":\"alice002\",\"profiles\":[{\"uid8\":\"alice002\",\"isOwner\":false}]}"
        },
        {
            "bad_active_uid",
            "{\"schemaVersion\":1,\"activeUid\":\"ghost999\",\"profiles\":[{\"uid8\":\"owner001\",\"isOwner\":true}]}"
        },
        {
            "trailing_garbage",
            "{\"schemaVersion\":1,\"activeUid\":\"owner001\",\"profiles\":[{\"uid8\":\"owner001\",\"isOwner\":true}]}TRAILING"
        },
    };

    const char* manifestPath = aura::ProfilePaths::ManifestPath();
    for (const auto& c : cases)
    {
        cleanupManifestFiles();
        EXPECT_TRUE(writeRawBytes(manifestPath, c.payload, static_cast<u32>(strlen(c.payload))));

        ProfileService svc;
        EXPECT_FALSE(svc.Load());
        EXPECT_TRUE(svc.IsManifestCorrupt());
        EXPECT_FALSE(svc.WasAutoSeeded());
        EXPECT_EQ(
            static_cast<int>(svc.GetManifestLoadStatus()),
            static_cast<int>(aura::ManifestLoadStatus::CorruptOrUnsupported));

        // Safe in-memory fallback held without silently changing identity or wiping disk
        EXPECT_EQ(svc.GetProfileCount(), 1u);
        EXPECT_STREQ(svc.GetActiveProfile().uid8.c_str(), "owner001");
        EXPECT_TRUE(svc.GetActiveProfile().isOwner);

        // Save(), CreateProfile(), and SwitchProfile() refuse to overwrite corrupt manifest
        svc.GetMutableActiveProfile().displayName = "Tampered";
        EXPECT_FALSE(svc.Save());
        EXPECT_FALSE(svc.CreateProfile("Blocked", 1, ""));
        EXPECT_FALSE(svc.SaveProfileFavorites("owner001", {}));
        EXPECT_FALSE(svc.SaveProfileFavoritesMerged("owner001", {}, {}));
        EXPECT_FALSE(svc.SwitchProfile("owner001", ""));

        EXPECT_TRUE(readRawBytes(manifestPath) == c.payload);

        FILINFO st{};
        EXPECT_NE(f_stat((std::string(manifestPath) + ".bak").c_str(), &st), FR_OK);
        EXPECT_NE(f_stat((std::string(manifestPath) + ".part").c_str(), &st), FR_OK);
    }
}

TEST_CASE(P1_09, MissingMainWithCorruptSidecarsBlockedAndExplicitResetRepairs)
{
    HostFs::ResetFaults();
    cleanupManifestFiles();

    const char* manifestPath = aura::ProfilePaths::ManifestPath();
    const std::string bakPath = std::string(manifestPath) + ".bak";
    const std::string partPath = std::string(manifestPath) + ".part";
    const char* badBak = "{\"schemaVersion\":1,\"activeUid\":\"ghost999\",\"profiles\":[{\"uid8\":\"owner001\",\"isOwner\":true}]}";
    const char* badPart = "{\"schemaVersion\":1,\"activeUid\":\"owner001\",\"profiles\":[";

    EXPECT_TRUE(writeRawBytes(bakPath.c_str(), badBak, static_cast<u32>(strlen(badBak))));
    EXPECT_TRUE(writeRawBytes(partPath.c_str(), badPart, static_cast<u32>(strlen(badPart))));

    ProfileService svc;
    EXPECT_FALSE(svc.Load());
    EXPECT_TRUE(svc.IsManifestCorrupt());
    EXPECT_FALSE(svc.WasAutoSeeded());
    EXPECT_EQ(
        static_cast<int>(svc.GetManifestLoadStatus()),
        static_cast<int>(aura::ManifestLoadStatus::CorruptOrUnsupported));
    EXPECT_FALSE(svc.Save());

    // Both corrupt sidecars remain untouched and main file is not auto-seeded over them
    FILINFO st{};
    EXPECT_NE(f_stat(manifestPath, &st), FR_OK);
    EXPECT_TRUE(readRawBytes(bakPath.c_str()) == badBak);
    EXPECT_TRUE(readRawBytes(partPath.c_str()) == badPart);

    HostFs::MutableFaults().failWriteContains = "profile.json.part";
    EXPECT_FALSE(svc.ResetCorruptManifestToDefault());
    HostFs::ResetFaults();
    EXPECT_TRUE(svc.IsManifestCorrupt());
    EXPECT_FALSE(svc.WasAutoSeeded());
    EXPECT_FALSE(svc.Save());

    // Explicit repair/reset writes a clean default owner manifest and clears corrupt state
    EXPECT_TRUE(svc.ResetCorruptManifestToDefault());
    EXPECT_FALSE(svc.IsManifestCorrupt());
    EXPECT_EQ(f_stat(manifestPath, &st), FR_OK);

    ProfileService cleanReload;
    EXPECT_TRUE(cleanReload.Load());
    EXPECT_FALSE(cleanReload.IsManifestCorrupt());
    EXPECT_EQ(static_cast<int>(cleanReload.GetManifestLoadStatus()), static_cast<int>(aura::ManifestLoadStatus::Loaded));
    EXPECT_EQ(cleanReload.GetProfileCount(), 1u);
    EXPECT_STREQ(cleanReload.GetActiveProfile().uid8.c_str(), "owner001");
}

TEST_CASE(P1_09, FailedMirrorCannotCommitSwitchOrCreate)
{
    HostFs::ResetFaults();
    cleanupManifestFiles();
    ProfileService svc;
    EXPECT_TRUE(svc.Load());
    aura::UserProfile player;
    EXPECT_TRUE(svc.CreateProfile("Player", 1, "", &player));
    EXPECT_FALSE(svc.ResetCorruptManifestToDefault());
    EXPECT_FALSE(svc.SwitchProfile("owner001/"));
    const auto before = readRawBytes(aura::ProfilePaths::ManifestPath());
    HostFs::MutableFaults().failRenameContains = "/profile.json";
    EXPECT_FALSE(svc.SwitchProfile(player.uid8));
    EXPECT_FALSE(svc.CreateProfile("New", 2, ""));
    HostFs::ResetFaults();
    EXPECT_TRUE(readRawBytes(aura::ProfilePaths::ManifestPath()) == before);
    ProfileService reloaded;
    EXPECT_TRUE(reloaded.Load());
    EXPECT_STREQ(reloaded.GetActiveProfile().uid8.c_str(), "owner001");
    EXPECT_EQ(reloaded.GetProfileCount(), 2u);

    EXPECT_TRUE(writeRawBytes("/roms/Guard.sav", "SAVE", 4));
    EXPECT_FALSE(ProfileService::CopyOrMoveDsSaveBetweenProfiles(
        "/roms/Guard.nds", "TEST", "owner001", "ghost999", true));
    EXPECT_FALSE(ProfileService::CopyOrMoveDsSaveBetweenProfiles(
        "/roms/Guard.nds", "TEST", "owner001/", player.uid8.c_str(), true));
    EXPECT_TRUE(readRawBytes("/roms/Guard.sav") == "SAVE");
    EXPECT_FALSE(ProfileService::CopyOrMoveDsSaveBetweenProfiles(
        "/roms/Absent.nds", "TEST", "owner001", "owner001", false));
    cleanupManifestFiles();
}
