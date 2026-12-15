#include <dirent.h>
#include <string.h>

extern "C" {

void* host_posix_opendir(const char* path)
{
    return opendir(path);
}

int host_posix_readdir(void* handle, char* outName, unsigned int maxLen)
{
    if (!handle || !outName || maxLen == 0)
        return 0;
    struct dirent* ent = nullptr;
    while ((ent = readdir((DIR*)handle)) != nullptr)
    {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
            continue;
        strncpy(outName, ent->d_name, maxLen - 1);
        outName[maxLen - 1] = 0;
        return 1;
    }
    outName[0] = 0;
    return 0;
}

void host_posix_closedir(void* handle)
{
    if (handle)
        closedir((DIR*)handle);
}

void host_posix_rewinddir(void* handle)
{
    if (handle)
        rewinddir((DIR*)handle);
}

}
