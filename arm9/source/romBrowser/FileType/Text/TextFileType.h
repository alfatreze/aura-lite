#pragma once
#include "../FileType.h"
#include "../../Theme/IThemeFileIconFactory.h"

/// @brief Built-in M3 Sakura-style plain text / walkthrough viewer file type.
class TextFileType : public FileType
{
public:
    static const TextFileType sInstance;

    std::unique_ptr<FileIcon> CreateFileIcon(const TCHAR* fileName,
        const IThemeFileIconFactory* themeFileIconFactory) const override
    {
        return themeFileIconFactory->CreateGenericFileIcon(fileName);
    }

private:
    constexpr TextFileType()
        : FileType("txt", FileTypeClassification::Misc) { }
};

inline const TextFileType TextFileType::sInstance;
