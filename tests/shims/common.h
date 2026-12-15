#pragma once
#define AURA_COMMON_H_SHIMMED
#include <cmath>
#include <nds/ndstypes.h>
#include <new>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include "fat/ff.h"

#ifdef __cplusplus
#include "core/math/fixed.h"
#include "VBlank.h"

constexpr std::align_val_t cache_align { 32 };

#ifndef MAX_COMPILED_LOG_LEVEL
#define MAX_COMPILED_LOG_LEVEL 0
#endif

#define LOG_FATAL(...) do {} while (0)
#define LOG_ERROR(...) do {} while (0)
#define LOG_WARNING(...) do {} while (0)
#define LOG_INFO(...) do {} while (0)
#define LOG_DEBUG(...) do {} while (0)
#define LOG_TRACE(...) do {} while (0)

#endif

extern FATFS gFatFs;
