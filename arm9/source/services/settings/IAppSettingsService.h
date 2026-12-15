#pragma once
#include "AppSettings.h"

class IAppSettingsService
{
public:
    virtual ~IAppSettingsService() { }

    virtual AppSettings& GetAppSettings() = 0;
    virtual const AppSettings& GetAppSettings() const = 0;
    virtual void Save() const = 0;
    virtual void Lock() const = 0;
    virtual void Unlock() const = 0;
};

/// @brief RAII scope guard protecting concurrent access to AppSettings across main and IO threads.
class AppSettingsGuard
{
public:
    explicit AppSettingsGuard(const IAppSettingsService* service)
        : _service(service)
    {
        if (_service)
            _service->Lock();
    }

    ~AppSettingsGuard()
    {
        if (_service)
            _service->Unlock();
    }

    AppSettingsGuard(const AppSettingsGuard&) = delete;
    AppSettingsGuard& operator=(const AppSettingsGuard&) = delete;

private:
    const IAppSettingsService* _service;
};
