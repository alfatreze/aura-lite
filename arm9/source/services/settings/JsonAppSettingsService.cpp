#include "common.h"
#include <string.h>
#include "JsonAppSettingsService.h"

JsonAppSettingsService::JsonAppSettingsService(const char* filePath)
    : _filePath(filePath)
{
    rtos_createMutex(&_mutex);
    if (!_serializer.Deserialize(&_appSettings, _filePath))
    {
        // Automatically migrate legacy /_pico/settings.json -> /_aura/settings.json on first boot.
        if (strcmp(_filePath, "/_aura/settings.json") == 0 &&
            _serializer.Deserialize(&_appSettings, "/_pico/settings.json"))
        {
            Save();
        }
        else
        {
            FILINFO info{};
            if (f_stat(_filePath, &info) != FR_OK)
                Save();
        }
    }
}

void JsonAppSettingsService::Save() const
{
    rtos_lockMutex(&_mutex);
    _serializer.Serialize(&_appSettings, _filePath);
    rtos_unlockMutex(&_mutex);
}
