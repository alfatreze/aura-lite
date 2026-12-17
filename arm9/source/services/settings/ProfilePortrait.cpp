#include "common.h"
#include "ProfilePortrait.h"
#include "fat/File.h"
#include "aura/portrait.hpp"
#include <memory>
#include <new>

namespace
{
    // Keep decode and conversion scratch off the ARM9 stack. Only the finished
    // tiles and palette live for the lifetime of the sheet.
    struct Scratch
    {
        uint8_t raw[aura::kPortraitBytes];
        aura::Portrait decoded;
        uint16_t distance[1024];
        uint8_t index[1024];
    };

    unsigned colorDistance(uint16_t a, uint16_t b)
    {
        int r = (a & 31) - (b & 31);
        int g = ((a >> 5) & 31) - ((b >> 5) & 31);
        int blue = ((a >> 10) & 31) - ((b >> 10) & 31);
        return r*r + g*g + blue*blue;
    }

    // Banner-style 4bpp OBJ, with index zero reserved for transparency.
    // Repeatedly add the least well represented source color. Up to 15 unique
    // colors are lossless, and high-contrast details survive in photographs.
    void makeSprite(Scratch& s, ProfilePortrait& sprite)
    {
        const auto* pixels = s.decoded.pixels;
        unsigned next = 0;
        for (unsigned slot = 1; slot < 16; ++slot)
        {
            unsigned worst = 0;
            const auto color = sprite.palette[slot] = pixels[next] & 0x7fff;
            for (unsigned i = 0; i < 1024; ++i)
            {
                unsigned d = colorDistance(pixels[i], color);
                if (slot == 1 || d < s.distance[i])
                {
                    s.distance[i] = d;
                    s.index[i] = slot;
                }
                if (s.distance[i] > worst)
                {
                    worst = s.distance[i];
                    next = i;
                }
            }
            if (!worst) break;
        }

        // Each 8x8 tile contains eight words, low nibble first.
        for (unsigned y = 0; y < 32; ++y)
            for (unsigned x = 0; x < 32; x += 8)
            {
                uint32_t word = 0;
                for (unsigned j = 0; j < 8; ++j)
                    word |= uint32_t(s.index[y * 32 + x + j]) << (j * 4);
                sprite.tiles[(y / 8) * 32 + x + y % 8] = word;
            }
    }
}

bool ProfilePortrait::Refresh(const std::string& uid8, uint8_t avatar)
{
    if (uid8.size() != 8 || !aura::ValidPortraitUid(uid8.c_str()) || avatar > 11)
    {
        _ready = false;
        _uid[0] = 0;
        return false;
    }
    if (_avatar == avatar && uid8 == _uid)
        return false;

    _ready = false;
    _avatar = avatar;
    memcpy(_uid, uid8.c_str(), sizeof(_uid));
    char path[] = "/_aura/p/00000000/portrait.bin";
    memcpy(path + sizeof("/_aura/p/") - 1, _uid, 8);
    File file;
    if (file.Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
        return false;

    std::unique_ptr<Scratch> scratch(new (std::nothrow) Scratch);
    const bool read = scratch && file.GetSize() == aura::kPortraitBytes &&
        file.ReadExact(scratch->raw, sizeof(scratch->raw));
    if (file.Close() != FR_OK || !read ||
        !aura::DecodePortrait(scratch->raw, sizeof(scratch->raw), _uid, avatar, scratch->decoded))
        return false;

    makeSprite(*scratch, *this);
    _ready = true;
    return true;
}
