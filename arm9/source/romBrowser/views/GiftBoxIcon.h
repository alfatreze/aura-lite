#pragma once
#include "romBrowser/FileType/FileIcon.h"

class MaterialColorScheme;

/// @brief Nintendo 3DS HOME Menu style Gift Wrap 32x32 4bpp OBJ icon
///        with theme-matched ribbon and bow shading.
class GiftBoxIcon : public FileIcon
{
public:
    explicit GiftBoxIcon(const MaterialColorScheme* materialColorScheme)
        : _materialColorScheme(materialColorScheme) { }

    void UploadGraphics() override;
    void Update() override { _frame++; }
    void Draw(GraphicsContext& graphicsContext, const Rgb<8, 8, 8>& backgroundColor) override;
    void SetShakeOffset(s8 dx) { _shakeOffset = dx; }

private:
    const MaterialColorScheme* _materialColorScheme;
    s8 _shakeOffset = 0;
};
