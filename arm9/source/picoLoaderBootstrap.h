#pragma once
#include <stddef.h>
#include <stdint.h>
#include "picoLoader7.h"

pload_params_t* pload_getLoadParams();
void pload_setBootDrive(PicoLoaderBootDrive bootDrive);
void pload_setLauncherPath(const char* launcherPath);
void pload_setCheatData(const pload_cheats_t* cheatData);
void pload_setGameLanguage(int8_t lang);
void pload_setEnhancedExit(bool enable, u16 exitComboKeys);
bool pload_validateBinaries(char* outError, size_t outErrorLen);
bool pload_hasStagedBinaries();
void pload_releaseStagedBinaries();
bool pload_start(char* outError = nullptr, size_t outErrorLen = 0);
