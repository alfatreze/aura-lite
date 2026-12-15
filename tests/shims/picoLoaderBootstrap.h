#pragma once
#include <stdint.h>
#include "picoLoader7.h"

static inline pload_params_t* pload_getLoadParams() { return nullptr; }
static inline void pload_setBootDrive(PicoLoaderBootDrive) { }
static inline void pload_setLauncherPath(const char*) { }
static inline void pload_setCheatData(const pload_cheats_t*) { }
static inline void pload_setGameLanguage(int8_t) { }
static inline void pload_setEnhancedExit(bool, u16) { }
static inline bool pload_validateBinaries(char*, size_t) { return true; }
static inline bool pload_start(char* = nullptr, size_t = 0) { return true; }
