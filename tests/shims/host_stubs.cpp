#include "common.h"
#include "romBrowser/FileType/Folder/FolderFileType.h"
#include "romBrowser/FileType/UnknownFileType.h"
#include "romBrowser/Theme/IThemeFileIconFactory.h"

const FolderFileType FolderFileType::sInstance;
const UnknownFileType UnknownFileType::sInstance;

extern "C" void cover_bitmapToTiledCopy(const void*, void*) { }
