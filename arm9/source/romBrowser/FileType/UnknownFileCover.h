#pragma once
#include "StaticFileCover.h"

/// @brief Clean procedural DS jewel-case cover rendered when no box-art BMP exists.
class UnknownFileCover : public StaticFileCover
{
public:
    UnknownFileCover()
        : StaticFileCover(GetBitmapData(), GetPaletteData()) { }

private:
    static const void* GetBitmapData();
    static const void* GetPaletteData();
};
