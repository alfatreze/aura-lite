#pragma once
#include <stddef.h>
#include <stdint.h>
#include "picoLoader7.h"

struct HostPloadMockState
{
    bool hasStaged = false;
    bool validateOk = true;
    bool startOk = true;
    int validateCalls = 0;
    int releaseCalls = 0;
    int startCalls = 0;
    void Reset()
    {
        hasStaged = false;
        validateOk = true;
        startOk = true;
        validateCalls = 0;
        releaseCalls = 0;
        startCalls = 0;
    }
};

inline HostPloadMockState gHostPloadMock{};

static inline pload_params_t* pload_getLoadParams() { return nullptr; }
static inline void pload_setBootDrive(PicoLoaderBootDrive) { }
static inline void pload_setLauncherPath(const char*) { }
static inline void pload_setCheatData(const pload_cheats_t*) { }
static inline void pload_setGameLanguage(int8_t) { }
static inline void pload_setEnhancedExit(bool, u16) { }
static inline bool pload_validateBinaries(char*, size_t)
{
    ++gHostPloadMock.validateCalls;
    gHostPloadMock.hasStaged = gHostPloadMock.validateOk;
    return gHostPloadMock.validateOk;
}
static inline bool pload_hasStagedBinaries() { return gHostPloadMock.hasStaged; }
static inline void pload_releaseStagedBinaries()
{
    ++gHostPloadMock.releaseCalls;
    gHostPloadMock.hasStaged = false;
}
static inline bool pload_start(char* = nullptr, size_t = 0)
{
    ++gHostPloadMock.startCalls;
    return gHostPloadMock.startOk;
}
