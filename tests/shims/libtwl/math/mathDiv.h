#pragma once
#include <nds/ndstypes.h>

static inline s32 math_div32(s32 num, s32 den)
{
    return den != 0 ? (num / den) : 0;
}

static inline s64 math_div6432(s64 num, s32 den)
{
    return den != 0 ? (num / den) : 0;
}
