#pragma once
#include <nds/ndstypes.h>
#include <string>

namespace HostFs
{
    void SetRoot(const std::string& rootPath);
    const std::string& GetRoot();
    std::string ResolvePath(const char* dsPath);
    const std::string& GetCwd();
    void SetCwd(const std::string& dsPath);
}
