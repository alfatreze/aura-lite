#include "common.h"
#include "GameNotesStorage.h"

#include "core/mini-printf.h"
#include "fat/AtomicFatFile.h"
#include "fat/File.h"
#include "fat/ff.h"

#include <memory>
#include <string.h>

namespace
{
    void writeLe16(u8* p, u16 v)
    {
        p[0] = static_cast<u8>(v & 0xFF);
        p[1] = static_cast<u8>((v >> 8) & 0xFF);
    }

    void writeLe32(u8* p, u32 v)
    {
        p[0] = static_cast<u8>(v & 0xFF);
        p[1] = static_cast<u8>((v >> 8) & 0xFF);
        p[2] = static_cast<u8>((v >> 16) & 0xFF);
        p[3] = static_cast<u8>((v >> 24) & 0xFF);
    }

    u16 readLe16(const u8* p)
    {
        return static_cast<u16>(p[0]) | (static_cast<u16>(p[1]) << 8);
    }

    u32 readLe32(const u8* p)
    {
        return static_cast<u32>(p[0])
            | (static_cast<u32>(p[1]) << 8)
            | (static_cast<u32>(p[2]) << 16)
            | (static_cast<u32>(p[3]) << 24);
    }
}

namespace GameNotesStorage
{
    void BuildNotePath(int pageIdx, char* outPath, u32 maxLen)
    {
        mini_snprintf(outPath, maxLen, "/_pico/notes/note_%02d.bmp", pageIdx + 1);
    }

    bool ValidateNoteBmpFile(const char* path, void*)
    {
        if (!path || path[0] == '\0')
            return false;

        File f;
        if (f.Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
            return false;

        const u32 fileSize = static_cast<u32>(f.GetSize());
        if (fileSize < BMP_HEADER_SIZE + CANVAS_BYTES)
            return false;

        u8 header[BMP_HEADER_SIZE]{};
        u32 readBytes = 0;
        if (f.Read(header, BMP_HEADER_SIZE, readBytes) != FR_OK || readBytes != BMP_HEADER_SIZE)
            return false;

        if (header[0] != 'B' || header[1] != 'M')
            return false;

        const u32 bfSize = readLe32(header + 2);
        const u32 bfOffBits = readLe32(header + 10);
        const u32 biSize = readLe32(header + 14);
        const u32 biWidth = readLe32(header + 18);
        const u32 biHeight = readLe32(header + 22);
        const u16 biPlanes = readLe16(header + 26);
        const u16 biBitCount = readLe16(header + 28);
        const u32 biCompression = readLe32(header + 30);

        if (bfSize < BMP_HEADER_SIZE + CANVAS_BYTES || bfSize > fileSize)
            return false;
        if (bfOffBits < 54u || bfOffBits > fileSize - CANVAS_BYTES)
            return false;
        if (biSize < 40u || biWidth != static_cast<u32>(CANVAS_W) || biHeight != static_cast<u32>(CANVAS_H))
            return false;
        if (biPlanes != 1u || biBitCount != 4u || biCompression != 0u)
            return false;

        if (bfOffBits != BMP_HEADER_SIZE && f.Seek(bfOffBits) != FR_OK)
            return false;

        u8 rowBuf[CANVAS_STRIDE]{};
        for (int row = 0; row < CANVAS_H; ++row)
        {
            if (f.Read(rowBuf, CANVAS_STRIDE, readBytes) != FR_OK || readBytes != CANVAS_STRIDE)
                return false;
        }

        return f.Close() == FR_OK;
    }

    bool RecoverNoteBmp(const char* path)
    {
        return AtomicFatFile::RecoverValidated(path, ValidateNoteBmpFile, nullptr);
    }

    bool SaveNoteBmpAtomic(const char* path, const u8* canvas, u32 canvasBytes)
    {
        if (!path || path[0] == '\0' || !canvas || canvasBytes != CANVAS_BYTES)
            return false;

        constexpr u32 totalSize = BMP_HEADER_SIZE + CANVAS_BYTES;
        auto bmp = std::make_unique<u8[]>(totalSize);
        u8* header = bmp.get();
        memset(header, 0, BMP_HEADER_SIZE);

        header[0] = 'B';
        header[1] = 'M';
        writeLe32(header + 2, totalSize);
        writeLe32(header + 10, BMP_HEADER_SIZE);
        writeLe32(header + 14, 40);
        writeLe32(header + 18, CANVAS_W);
        writeLe32(header + 22, CANVAS_H);
        writeLe16(header + 26, 1);
        writeLe16(header + 28, 4);
        writeLe32(header + 34, CANVAS_BYTES);
        writeLe32(header + 46, 16);

        // 16-entry BGRX palette matching pen indices 0..4
        static constexpr u8 PAL_BGR[16][3] =
        {
            { 244, 248, 252 }, // 0 paper
            {  38,  32,  42 }, // 1 ink
            { 158, 108, 242 }, // 2 sakura
            { 250, 166,  92 }, // 3 cobalt
            { 134, 198,  96 }, // 4 matcha
        };
        for (int i = 0; i < 16; ++i)
        {
            u8* q = header + 54 + i * 4;
            q[0] = PAL_BGR[i][0];
            q[1] = PAL_BGR[i][1];
            q[2] = PAL_BGR[i][2];
            q[3] = 0;
        }

        u8* pixelDst = bmp.get() + BMP_HEADER_SIZE;
        for (int row = CANVAS_H - 1; row >= 0; --row)
        {
            memcpy(pixelDst, canvas + row * CANVAS_STRIDE, CANVAS_STRIDE);
            pixelDst += CANVAS_STRIDE;
        }

        return AtomicFatFile::WriteValidated(path, bmp.get(), totalSize, ValidateNoteBmpFile, nullptr);
    }

    bool LoadNoteBmp(const char* path, u8* outCanvas, u32 canvasBytes)
    {
        if (!path || path[0] == '\0' || !outCanvas || canvasBytes != CANVAS_BYTES)
            return false;

        RecoverNoteBmp(path);

        File f;
        if (f.Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
            return false;

        const u32 fileSize = static_cast<u32>(f.GetSize());
        if (fileSize < BMP_HEADER_SIZE + CANVAS_BYTES)
            return false;

        u8 header[BMP_HEADER_SIZE]{};
        u32 readBytes = 0;
        if (f.Read(header, BMP_HEADER_SIZE, readBytes) != FR_OK || readBytes != BMP_HEADER_SIZE)
            return false;

        if (header[0] != 'B' || header[1] != 'M')
            return false;

        const u32 bfOffBits = readLe32(header + 10);
        const u32 biWidth = readLe32(header + 18);
        const u32 biHeight = readLe32(header + 22);
        const u16 biBitCount = readLe16(header + 28);
        if (bfOffBits < 54u || bfOffBits > fileSize - CANVAS_BYTES ||
            biWidth != static_cast<u32>(CANVAS_W) ||
            biHeight != static_cast<u32>(CANVAS_H) ||
            biBitCount != 4u)
        {
            return false;
        }

        if (bfOffBits != BMP_HEADER_SIZE && f.Seek(bfOffBits) != FR_OK)
            return false;

        // Read bottom-up rows into top-down canvas buffer
        for (int row = CANVAS_H - 1; row >= 0; --row)
        {
            if (f.Read(outCanvas + row * CANVAS_STRIDE, CANVAS_STRIDE, readBytes) != FR_OK ||
                readBytes != CANVAS_STRIDE)
            {
                return false;
            }
        }

        return true;
    }
}
