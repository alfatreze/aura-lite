#pragma once
#include "../FileType.h"
#include "../../Theme/IThemeFileIconFactory.h"

/// @brief Built-in BMP image viewer file type.
class ImageFileType : public FileType
{
public:
    static const ImageFileType sInstance;

    std::unique_ptr<FileIcon> CreateFileIcon(const TCHAR* fileName,
        const IThemeFileIconFactory* themeFileIconFactory) const override
    {
        return themeFileIconFactory->CreateGenericFileIcon(fileName);
    }

private:
    constexpr ImageFileType()
        : FileType("bmp", FileTypeClassification::Misc) { }
};

inline const ImageFileType ImageFileType::sInstance;
