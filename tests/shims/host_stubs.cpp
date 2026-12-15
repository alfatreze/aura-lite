#include "common.h"
#include "romBrowser/FileType/Folder/FolderFileType.h"
#include "romBrowser/FileType/UnknownFileType.h"
#include "romBrowser/FileType/UnknownFileCover.h"
#include "romBrowser/Theme/IThemeFileIconFactory.h"

const FolderFileType FolderFileType::sInstance;
const UnknownFileType UnknownFileType::sInstance;

static const u8 sDummyCoverBmp[4] = { 0 };
static const u16 sDummyCoverPal[4] = { 0 };
const void* UnknownFileCover::GetBitmapData() { return sDummyCoverBmp; }
const void* UnknownFileCover::GetPaletteData() { return sDummyCoverPal; }

extern "C" void cover_bitmapToTiledCopy(const void*, void*) { }
