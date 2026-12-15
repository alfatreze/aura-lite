#pragma once
#include <stdio.h>
#include <stdarg.h>

static inline int mini_snprintf(char* buffer, unsigned int bufferLen, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    int res = vsnprintf(buffer, bufferLen, fmt, args);
    va_end(args);
    return res;
}

static inline int mini_vsnprintf(char* buffer, unsigned int bufferLen, const char* fmt, va_list args)
{
    return vsnprintf(buffer, bufferLen, fmt, args);
}
