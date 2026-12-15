#pragma once

#include <nds/ndstypes.h>

namespace GameNotesStorage
{
    constexpr int CANVAS_W = 256;
    constexpr int CANVAS_H = 168;
    constexpr int CANVAS_STRIDE = CANVAS_W / 2;
    constexpr u32 CANVAS_BYTES = CANVAS_STRIDE * CANVAS_H;
    constexpr u32 BMP_HEADER_SIZE = 14 + 40 + 16 * 4;

    void BuildNotePath(int pageIdx, char* outPath, u32 maxLen);
    bool ValidateNoteBmpFile(const char* path, void* ctx = nullptr);
    bool RecoverNoteBmp(const char* path);
    bool SaveNoteBmpAtomic(const char* path, const u8* canvas, u32 canvasBytes);
    bool LoadNoteBmp(const char* path, u8* outCanvas, u32 canvasBytes);
}
