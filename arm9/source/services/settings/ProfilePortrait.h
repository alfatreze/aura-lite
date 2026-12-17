#pragma once
#include <cstdint>
#include <string>

// One active player's 32x32 OBJ data. Cache failures too, until switching
// player or reopening the sheet, so a missing file never causes per-frame I/O.
class ProfilePortrait
{
public:
    bool Refresh(const std::string& uid8, uint8_t avatar);
    bool Ready() const { return _ready; }
    uint32_t tiles[128]{};
    uint16_t palette[16]{};

private:
    char _uid[9]{};
    uint8_t _avatar = 255;
    bool _ready = false;
};
