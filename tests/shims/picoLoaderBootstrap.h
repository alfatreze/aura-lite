#pragma once
#include "picoLoader7.h"

static inline pload_params_t* pload_getLoadParams() { return nullptr; }
static inline void pload_setBootDrive(PicoLoaderBootDrive) { }
static inline void pload_setLauncherPath(const char*) { }
static inline void pload_setCheatData(const pload_cheats_t*) { }
static inline void pload_start() { }
