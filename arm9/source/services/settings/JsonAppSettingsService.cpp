#include "common.h"
#include "JsonAppSettingsService.h"

JsonAppSettingsService::JsonAppSettingsService(const char* filePath)
    : _filePath(filePath)
{
    rtos_createMutex(&_mutex);
    if (!_serializer.Deserialize(&_appSettings, _filePath))
    {
        FILINFO info{};
        if (f_stat(_filePath, &info) != FR_OK)
            Save();
    }
}

void JsonAppSettingsService::Save() const
{
    rtos_lockMutex(&_mutex);
    _serializer.Serialize(&_appSettings, _filePath);
    rtos_unlockMutex(&_mutex);
}
