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
            u8 c0 = static_cast<u8>(*src++);
            if (c0 == 0)
            {
                dst[i] = 0;
                return i;
            }

            // decode UTF-8 safely without reading past NUL terminator
            if ((c0 & 0x80) == 0)
            {
                // 1 byte
                dst[i] = c0 & 0x7F;
            }
            else if ((c0 & 0xE0) == 0xC0)
            {
                // 2 bytes
                u8 c1 = static_cast<u8>(*src);
                if ((c1 & 0xC0) != 0x80)
                {
                    dst[i] = '?';
                }
                else
                {
                    src++;
                    dst[i] = ((c0 & 0x1F) << 6) | (c1 & 0x3F);
                }
            }
            else if ((c0 & 0xF0) == 0xE0)
            {
                // 3 bytes
                u8 c1 = static_cast<u8>(*src);
                if ((c1 & 0xC0) != 0x80)
                {
                    dst[i] = '?';
                }
                else
                {
                    u8 c2 = static_cast<u8>(src[1]);
                    if ((c2 & 0xC0) != 0x80)
                    {
                        src++;
                        dst[i] = '?';
                    }
                    else
                    {
                        src += 2;
                        dst[i] = ((c0 & 0x0F) << 12) | ((c1 & 0x3F) << 6) | (c2 & 0x3F);
                    }
                }
            }
            else
            {
                // 4 bytes or stray continuation; advance safely while bytes remain continuation
                while ((static_cast<u8>(*src) & 0xC0) == 0x80)
                    src++;
                dst[i] = '?'; // substitute with question mark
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
    // Strip file extension if plausible (2..5 alnum chars with at least one letter, e.g. .nds/.7z/.dsi)
    const char* dot = strrchr(start, '.');
    if (dot && dot > start && strlen(dot) >= 3 && strlen(dot) <= 6)
    {
        bool allAlnum = true;
        bool hasAlpha = false;
        for (const char* p = dot + 1; *p != 0; p++)
        {
            unsigned char ch = static_cast<unsigned char>(*p);
            bool isAlpha = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
            bool isDigit = (ch >= '0' && ch <= '9');
            if (!isAlpha && !isDigit)
            {
                allAlnum = false;
                break;
            }
            if (isAlpha)
                hasAlpha = true;
        }
        if (allAlnum && hasAlpha)
        {
            len = static_cast<u32>(dot - start);
        }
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

u32 StringUtil::CopyGameCode4(char* dst, const char* gameCode, u32 dstLength)
{
    if (!dst || dstLength == 0)
        return 0;
    if (!gameCode)
    {
        dst[0] = 0;
        return 0;
    }
    u32 limit = (dstLength - 1) < 4u ? (dstLength - 1) : 4u;
    u32 k = 0;
    for (; k < limit && gameCode[k] != 0; ++k)
        dst[k] = gameCode[k];
    dst[k] = 0;
    return k;
}
