#include "common.h"
#include <string.h>
#include "StringUtil.h"

u32 StringUtil::Copy(char* dst, const char* src, u32 dstLength)
{
    if (!dst || dstLength == 0)
    {
        return 0;
    }

    u32 i = 0;
    if (src)
    {
        for (; i < dstLength - 1; i++)
        {
            char c = src[i];
            dst[i] = c;
            if (c == 0)
            {
                return i;
            }
        }
    }

    dst[i] = 0;
    return i;
}

u32 StringUtil::Copy(char16_t* dst, const char16_t* src, u32 dstLength)
{
    if (!dst || dstLength == 0)
    {
        return 0;
    }

    u32 i = 0;
    if (src)
    {
        for (; i < dstLength - 1; i++)
        {
            char16_t c = src[i];
            dst[i] = c;
            if (c == 0)
            {
                return i;
            }
        }
    }

    dst[i] = 0;
    return i;
}

u32 StringUtil::Copy(char16_t* dst, const char* src, u32 dstLength)
{
    if (!dst || dstLength == 0)
    {
        return 0;
    }

    u32 i = 0;
    if (src)
    {
        for (; i < dstLength - 1; i++)
        {
            char c0 = *src++;

            // decode UTF-8
            if ((c0 & 0x80) == 0)
            {
                // 1 byte
                dst[i] = c0 & 0x7F;
            }
            else if ((c0 & 0xE0) == 0xC0)
            {
                // 2 bytes
                char c1 = *src++;
                dst[i] = ((c0 & 0x1F) << 6) | (c1 & 0x3F);
            }
            else if ((c0 & 0xF0) == 0xE0)
            {
                // 3 bytes
                char c1 = *src++;
                char c2 = *src++;
                dst[i] = ((c0 & 0x0F) << 12) | ((c1 & 0x3F) << 6) | (c2 & 0x3F);
            }
            else
            {
                // 4 bytes; not supported
                src += 3;
                dst[i] = '?'; // substitute with question mark
            }

            if (c0 == 0)
            {
                return i;
            }
        }
    }

    dst[i] = 0;
    return i;
}

u32 StringUtil::CleanRomDisplayName(char* dst, const char* fileName, u32 dstLength)
{
    if (!dst || dstLength == 0)
        return 0;

    if (!fileName || fileName[0] == 0)
    {
        dst[0] = 0;
        return 0;
    }

    const char* start = fileName;
    // Strip leading "NNNN - " scene release prefix if present
    u32 digits = 0;
    while (start[digits] >= '0' && start[digits] <= '9' && digits < 6)
        digits++;
    if (digits >= 3 && digits <= 5 &&
        start[digits] == ' ' && start[digits + 1] == '-' && start[digits + 2] == ' ')
    {
        start += digits + 3;
    }

    u32 len = strlen(start);
    // Strip file extension if reasonable length (<= 5 chars)
    const char* dot = strrchr(start, '.');
    if (dot && dot > start && strlen(dot) <= 6)
    {
        len = static_cast<u32>(dot - start);
    }

    // Trim trailing spaces and (...) / [...] tags as long as content remains
    while (len > 0)
    {
        while (len > 0 && start[len - 1] == ' ')
            len--;

        if (len == 0)
            break;

        char closeChar = start[len - 1];
        if (closeChar != ')' && closeChar != ']')
            break;

        char openChar = (closeChar == ')') ? '(' : '[';
        int scan = static_cast<int>(len) - 2;
        int depth = 1;
        while (scan >= 0 && depth > 0)
        {
            if (start[scan] == closeChar)
                depth++;
            else if (start[scan] == openChar)
                depth--;
            scan--;
        }
        int newLen = scan + 1;
        while (newLen > 0 && start[newLen - 1] == ' ')
            newLen--;
        if (depth != 0 || newLen <= 0)
            break;

        len = static_cast<u32>(newLen);
    }

    if (len == 0)
        return Copy(dst, fileName, dstLength);

    u32 copyLen = len < dstLength - 1 ? len : dstLength - 1;
    memcpy(dst, start, copyLen);
    dst[copyLen] = 0;
    return copyLen;
}
