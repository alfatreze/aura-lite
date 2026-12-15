#include "test_framework.h"
#include "host_fs.h"
#include "cheats/UsrCheatRepositoryFactory.h"
#include "cheats/PicoLoaderCheatDataFactory.h"
#include "cheats/UsrCheatDat.h"
#include "romBrowser/SdFolderFactory.h"
#include "romBrowser/FileType/NullFileTypeProvider.h"
#include "fat/File.h"
#include <cstring>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

static u32 hostCrc32(const void* buffer, u32 length)
{
    u32 crc = ~0u;
    const u8* p = static_cast<const u8*>(buffer);
    while (length--)
    {
        crc ^= *p++;
        for (int i = 0; i < 8; i++)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320u : 0u);
    }
    return crc;
}

static void appendU32(std::vector<u8>& buf, u32 v)
{
    buf.push_back(static_cast<u8>(v & 0xFF));
    buf.push_back(static_cast<u8>((v >> 8) & 0xFF));
    buf.push_back(static_cast<u8>((v >> 16) & 0xFF));
    buf.push_back(static_cast<u8>((v >> 24) & 0xFF));
}

static void appendStrRaw(std::vector<u8>& buf, const char* s)
{
    size_t len = strlen(s) + 1;
    buf.insert(buf.end(), s, s + len);
}

static void alignBuf4(std::vector<u8>& buf)
{
    while (buf.size() & 3)
        buf.push_back(0);
}

static FastFileRef createDummyRomAndComputeHeader(const char* dsDir, const char* romName, u32 gameCode, u32& outCrc32)
{
    f_mkdir(dsDir);
    std::string full = std::string(dsDir) + "/" + romName;
    std::vector<u8> hdr(512, 0);
    memcpy(hdr.data(), "TESTROM", 7);
    memcpy(hdr.data() + 0x0C, &gameCode, 4);
    outCrc32 = hostCrc32(hdr.data(), 512);

    File f;
    f.Open(full.c_str(), FA_WRITE | FA_CREATE_ALWAYS);
    u32 w = 0;
    f.Write(hdr.data(), 512, w);
    f.Close();

    NullFileTypeProvider ftp;
    auto folder = SdFolderFactory(&ftp).CreateFromPath(dsDir);
    for (int i = 0; i < folder->GetFileCount(); i++)
    {
        if (strcmp(folder->GetFiles()[i]->GetFileName(), romName) == 0)
            return folder->GetFiles()[i]->GetFastFileRef();
    }
    return FastFileRef();
}

static void writeSyntheticUsrCheatDat(const char* dsPath, u32 gameCode, u32 crc32)
{
    std::vector<u8> data;
    data.resize(0x100, 0);
    memcpy(data.data(), "R4 CheatCode", 12);

    u32 gameOffset = 0x120;
    usr_cheat_index_entry_t idx1{ gameCode, crc32, gameOffset, 0 };
    usr_cheat_index_entry_t idxEnd{ 0, 0, 0, 0 };
    data.resize(gameOffset, 0);
    memcpy(data.data() + 0x100, &idx1, sizeof(idx1));
    memcpy(data.data() + 0x110, &idxEnd, sizeof(idxEnd));

    appendStrRaw(data, "Test Game");
    alignBuf4(data);
    appendU32(data, 2); // total items
    for (int i = 0; i < 8; i++)
        appendU32(data, 0);

    appendU32(data, (1u << 28) | 1u); // Category, 1 child
    appendStrRaw(data, "Money & Items");
    appendStrRaw(data, "Economy cheats");
    alignBuf4(data);

    appendU32(data, 0u); // inactive cheat, 2 code words
    appendStrRaw(data, "Max Coins");
    appendStrRaw(data, "Sets coins to 9999");
    alignBuf4(data);
    appendU32(data, 2);
    appendU32(data, 0x02100000);
    appendU32(data, 0x0000270F);

    File f;
    f.Open(dsPath, FA_WRITE | FA_CREATE_ALWAYS);
    u32 w = 0;
    f.Write(data.data(), static_cast<u32>(data.size()), w);
    f.Close();
}

template <typename Fn>
static bool runInSubprocess(Fn&& fn)
{
    pid_t pid = fork();
    if (pid == 0)
    {
        bool ok = fn();
        _exit(ok ? 0 : 2);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

TEST_CASE(Cheats, ParseTogglePersistAndBuildPicoLoaderPayload)
{
    f_mkdir("/_pico");
    u32 gameCode = 0x454B4C41; // "ALKE"
    u32 hdrCrc = 0;
    FastFileRef romRef = createDummyRomAndComputeHeader("/cheat_roms", "sample.nds", gameCode, hdrCrc);
    writeSyntheticUsrCheatDat("/_pico/usrcheat.dat", gameCode, hdrCrc);

    bool ok = runInSubprocess([&]()
    {
        UsrCheatRepositoryFactory factory;
        auto repo = factory.FromUsrCheatDat("/_pico/usrcheat.dat");
        if (!repo) return false;
        auto game = repo->GetCheatsForGame(romRef);
        if (!game) return false;
        u32 topCount = 0;
        const CheatEntry* topSubs = game->GetSubEntries(topCount);
        if (topCount != 1 || !topSubs) return false;
        const auto& cat = topSubs[0];
        u32 catCount = 0;
        const CheatEntry* catSubs = cat.GetSubEntries(catCount);
        if (!cat.IsCheatCategory() || catCount != 1 || !catSubs) return false;
        const auto& cheat = catSubs[0];
        if (cheat.GetIsCheatActive()) return false;

        cheat.SetIsCheatActive(true);
        repo->UpdateEnabledCheatsForGame(game);

        auto repo2 = factory.FromUsrCheatDat("/_pico/usrcheat.dat");
        auto game2 = repo2->GetCheatsForGame(romRef);
        u32 topCount2 = 0, catCount2 = 0;
        const CheatEntry* topSubs2 = game2 ? game2->GetSubEntries(topCount2) : nullptr;
        const CheatEntry* catSubs2 = (topSubs2 && topCount2 > 0) ? topSubs2[0].GetSubEntries(catCount2) : nullptr;
        if (!catSubs2 || catCount2 == 0 || !catSubs2[0].GetIsCheatActive())
            return false;

        PicoLoaderCheatDataFactory loaderFactory;
        pload_cheats_t* blob = loaderFactory.CreateCheatData(game2);
        if (!blob) return false;
        bool valid = (blob->numberOfCheats == 1)
            && (blob->firstCheat.length == 8)
            && (blob->firstCheat.opcodes[0].a == 0x02100000)
            && (blob->firstCheat.opcodes[0].b == 0x0000270F);
        delete[] reinterpret_cast<u8*>(blob);
        return valid;
    });
    EXPECT_TRUE(ok);
}

TEST_CASE(Cheats, ReadOnlyUsrCheatDatFallsBackCleanly)
{
    f_mkdir("/_pico");
    u32 gameCode = 0x454B4C42;
    u32 hdrCrc = 0;
    FastFileRef romRef = createDummyRomAndComputeHeader("/cheat_roms_ro", "sample_ro.nds", gameCode, hdrCrc);
    writeSyntheticUsrCheatDat("/_pico/usrcheat_ro.dat", gameCode, hdrCrc);

    std::string hostPath = HostFs::ResolvePath("/_pico/usrcheat_ro.dat");
    chmod(hostPath.c_str(), 0444);

    bool ok = runInSubprocess([&]()
    {
        UsrCheatRepositoryFactory factory;
        auto repo = factory.FromUsrCheatDat("/_pico/usrcheat_ro.dat");
        if (!repo) return false;
        auto game = repo->GetCheatsForGame(romRef);
        return game != nullptr;
    });

    chmod(hostPath.c_str(), 0644);
    EXPECT_TRUE(ok);
}

TEST_CASE(Cheats, MalformedIndexOffsetUnderflowRejectedSafely)
{
    f_mkdir("/_pico");
    u32 gameCode = 0x41414141;
    u32 hdrCrc = 0;
    FastFileRef romRef = createDummyRomAndComputeHeader("/cheat_roms_bad", "bad.nds", gameCode, hdrCrc);

    std::vector<u8> bad(0x130, 0);
    memcpy(bad.data(), "R4 CheatCode", 12);
    usr_cheat_index_entry_t badIdx{ gameCode, hdrCrc, 0x20, 0 };
    memcpy(bad.data() + 0x100, &badIdx, sizeof(badIdx));
    File f;
    f.Open("/_pico/usrcheat_bad.dat", FA_WRITE | FA_CREATE_ALWAYS);
    u32 w = 0;
    f.Write(bad.data(), static_cast<u32>(bad.size()), w);
    f.Close();

    bool ok = runInSubprocess([&]()
    {
        UsrCheatRepositoryFactory factory;
        auto repo = factory.FromUsrCheatDat("/_pico/usrcheat_bad.dat");
        if (repo && repo->GetCheatsForGame(romRef) != nullptr)
            return false;
        return true;
    });
    EXPECT_TRUE(ok);
}
