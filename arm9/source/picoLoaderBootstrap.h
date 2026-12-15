#pragma once
#include "picoLoader7.h"

pload_params_t* pload_getLoadParams();
void pload_setBootDrive(PicoLoaderBootDrive bootDrive);
void pload_setLauncherPath(const char* launcherPath);
void pload_setCheatData(const pload_cheats_t* cheatData);
bool pload_validateBinaries(char* outError, size_t outErrorLen);
bool pload_start(char* outError = nullptr, size_t outErrorLen = 0);
