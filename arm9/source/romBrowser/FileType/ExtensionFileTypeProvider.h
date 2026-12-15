#pragma once
#include <memory>
#include <vector>
#include "IFileTypeProvider.h"
#include "services/settings/AppSettings.h"
#include "CustomFileType.h"

/// @brief Implementation of \see IFileTypeProvider that uses extensions, explicit settings
///        associations, and M3 Sakura / extlink emulator auto-discovery.
class ExtensionFileTypeProvider : public IFileTypeProvider
{
public:
    explicit ExtensionFileTypeProvider(const AppSettings& appSettings);

    const FileType* GetFileType(const TCHAR* path) const override;

private:
    const AppSettings& _appSettings;
    std::unique_ptr<CustomFileType[]> _customFileTypes;
    std::vector<FileAssociation> _autoAssociations;
    std::vector<CustomFileType> _autoCustomFileTypes;
};
