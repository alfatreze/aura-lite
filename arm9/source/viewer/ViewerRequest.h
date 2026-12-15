#pragma once
#include "common.h"
#include "core/StringUtil.h"

class ViewerRequest
{
public:
    static void SetTarget(const char* targetPath, const char* returnBrowsePath)
    {
        StringUtil::Copy(sTargetPath, targetPath ? targetPath : "", sizeof(sTargetPath));
        StringUtil::Copy(sReturnBrowsePath, returnBrowsePath ? returnBrowsePath : "", sizeof(sReturnBrowsePath));
    }

    static const char* GetTargetPath() { return sTargetPath; }

    static bool ConsumeReturnPath(char* outPath, u32 maxLen)
    {
        if (sReturnBrowsePath[0] == 0)
            return false;
        StringUtil::Copy(outPath, sReturnBrowsePath, maxLen);
        sReturnBrowsePath[0] = 0;
        return true;
    }

private:
    static inline char sTargetPath[256] = "";
    static inline char sReturnBrowsePath[256] = "";
};
