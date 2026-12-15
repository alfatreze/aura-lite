#include "test_framework.h"
#include "host_fs.h"
#include "core/StringUtil.h"
#include "romBrowser/FileInfo.h"
#include "romBrowser/SdFolder.h"
#include "romBrowser/SdFolderFactory.h"
#include "romBrowser/FileType/IFileTypeProvider.h"
#include "romBrowser/FileType/UnknownFileType.h"
#include "services/settings/AppSettings.h"
#include "fat/File.h"
#include <string.h>

namespace
{
    class MockNdsFileType : public FileType
    {
    public:
        MockNdsFileType() : FileType("nds", FileTypeClassification::Game) { }
    };

    class TestFileTypeProvider : public IFileTypeProvider
    {
        MockNdsFileType _nds;
    public:
        const FileType* GetFileType(const TCHAR* path) const override
        {
            if (path && strlen(path) >= 4 && strcasecmp(path + strlen(path) - 4, ".nds") == 0)
                return &_nds;
            return &UnknownFileType::sInstance;
        }
    };
}

TEST_CASE(FolderSortSearchClean, CleanRomDisplayNamePreservesDotsInTitles)
{
    char out[128];

    StringUtil::CleanRomDisplayName(out, "0042 - Electroplankton (USA) (En,Fr,De,Es,It).nds", sizeof(out));
    EXPECT_STREQ(out, "Electroplankton");

    StringUtil::CleanRomDisplayName(out, "1234 - Pokemon Black 2 (USA, Europe) [b1].nds", sizeof(out));
    EXPECT_STREQ(out, "Pokemon Black 2");

    // Must NOT truncate titles with dots/version numbers when no ROM extension follows
    StringUtil::CleanRomDisplayName(out, "Mr. Bean", sizeof(out));
    EXPECT_STREQ(out, "Mr. Bean");

    StringUtil::CleanRomDisplayName(out, "Mario v1.1 (USA).nds", sizeof(out));
    EXPECT_STREQ(out, "Mario v1.1");

    StringUtil::CleanRomDisplayName(out, "Dr. Mario Express.dsi", sizeof(out));
    EXPECT_STREQ(out, "Dr. Mario Express");
}

TEST_CASE(FolderSortSearchClean, Utf8ToUtf16NeverReadsPastNullTerminator)
{
    // Allocate exact heap buffer with no slack bytes so ASan immediately flags any 1-3 byte over-read!
    const char rawBad2Byte[] = { 'A', static_cast<char>(0xC3), '\0' };
    char* exact2 = new char[sizeof(rawBad2Byte)];
    memcpy(exact2, rawBad2Byte, sizeof(rawBad2Byte));

    char16_t dst[16];
    u32 len = StringUtil::Copy(dst, exact2, 16);
    EXPECT_TRUE(len >= 1 && dst[0] == u'A');
    delete[] exact2;

    const char rawBad3Byte[] = { 'B', static_cast<char>(0xE2), static_cast<char>(0x82), '\0' };
    char* exact3 = new char[sizeof(rawBad3Byte)];
    memcpy(exact3, rawBad3Byte, sizeof(rawBad3Byte));
    len = StringUtil::Copy(dst, exact3, 16);
    EXPECT_TRUE(len >= 1 && dst[0] == u'B');
    delete[] exact3;
}

TEST_CASE(FolderSortSearchClean, FileInfoDefaultAndCopySafety)
{
    FileInfo defInfo;
    EXPECT_STREQ(defInfo.GetFileName(), "");
    FileInfo copyOfDef(defInfo);
    EXPECT_STREQ(copyOfDef.GetFileName(), "");
}

TEST_CASE(FolderSortSearchClean, FilterAndSortDescendingStrictWeakOrderingAndLastModified)
{
    f_mkdir("/roms_test");
    auto createFile = [](const char* path, const char* data)
    {
        File f;
        f.Open(path, FA_WRITE | FA_CREATE_ALWAYS);
        u32 w = 0;
        f.Write(data, strlen(data), w);
        f.Close();
    };

    createFile("/roms_test/Alpha.nds", "a");
    createFile("/roms_test/Beta.nds", "b");
    createFile("/roms_test/.DS_Store", "junk");
    createFile("/roms_test/HiddenGame.nds", "h");

    TestFileTypeProvider ftp;
    SdFolderFactory factory(&ftp);

    // Construct a path list containing duplicate basenames ("Beta.nds") which exposes strict-weak-ordering UB
    f_mkdir("/roms_alt");
    createFile("/roms_alt/Beta.nds", "b2");
    std::vector<String<char, 256>> listPaths;
    listPaths.push_back("/roms_test/Alpha.nds");
    listPaths.push_back("/roms_test/Beta.nds");
    listPaths.push_back("/roms_alt/Beta.nds");
    listPaths.push_back("/roms_test/HiddenGame.nds");

    auto listFolder = factory.CreateFromPathList(listPaths);
    EXPECT_TRUE(listFolder != nullptr);

    AppSettings settings;
    settings.hiddenPaths.push_back("/roms_test/HiddenGame.nds");
    auto& mAlpha = settings.GetOrCreateGameMeta("/roms_test/Alpha.nds");
    mAlpha.playCount = 1;
    auto& mBeta = settings.GetOrCreateGameMeta("/roms_test/Beta.nds");
    mBeta.playCount = 9;

    // Name Descending with duplicate names + hidden filtering + trailing slash check
    SdFolderFilterSortParams descParams(SdFolderSortType::Name, SdFolderSortDirection::Descending, false);
    descParams.hiddenPaths = &settings.hiddenPaths;
    descParams.currentFolderPath = "/";
    u32 outCount = 0;
    auto sortedDesc = listFolder->FilterAndSort(descParams, outCount);
    EXPECT_EQ(outCount, 3u);
    if (outCount == 3u)
    {
        EXPECT_STREQ(sortedDesc[0]->GetFileName(), "Beta.nds");
        EXPECT_STREQ(sortedDesc[2]->GetFileName(), "Alpha.nds");
    }

    // Folder scan with search filter + trailing slash normalization
    auto dirFolder = factory.CreateFromPath("/roms_test");
    EXPECT_TRUE(dirFolder != nullptr);
    SdFolderFilterSortParams searchParams(SdFolderSortType::MostPlayed, SdFolderSortDirection::Descending, false);
    searchParams.gameMeta = &settings.gameMeta;
    searchParams.currentFolderPath = "/roms_test/"; // deliberate trailing slash
    searchParams.hiddenPaths = &settings.hiddenPaths;
    u32 dirCount = 0;
    auto sortedMost = dirFolder->FilterAndSort(searchParams, dirCount);
    EXPECT_EQ(dirCount, 2u); // .DS_Store & HiddenGame.nds excluded
    if (dirCount == 2u)
    {
        EXPECT_STREQ(sortedMost[0]->GetFileName(), "Beta.nds");
        EXPECT_STREQ(sortedMost[1]->GetFileName(), "Alpha.nds");
    }

    // Search query matching substring
    searchParams.searchQuery = "alp";
    auto searched = dirFolder->FilterAndSort(searchParams, dirCount);
    EXPECT_EQ(dirCount, 1u);
    if (dirCount == 1u)
        EXPECT_STREQ(searched[0]->GetFileName(), "Alpha.nds");
}
