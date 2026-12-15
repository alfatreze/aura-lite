#pragma once
#include <libtwl/rtos/rtosMutex.h>
#include "IAppSettingsService.h"
#include "JsonAppSettingsSerializer.h"

class JsonAppSettingsService : public IAppSettingsService
{
    JsonAppSettingsSerializer _serializer;
    AppSettings _appSettings;
    const char* _filePath;
    mutable rtos_mutex_t _mutex;

public:
    explicit JsonAppSettingsService(const char* filePath);

    AppSettings& GetAppSettings() override { return _appSettings; }
    const AppSettings& GetAppSettings() const override { return _appSettings; }

    void Lock() const override { rtos_lockMutex(&_mutex); }
    void Unlock() const override { rtos_unlockMutex(&_mutex); }

    void Save() const override;
};
