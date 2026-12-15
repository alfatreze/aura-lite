#include "common.h"
#include <algorithm>
#include <string.h>
#include <nds/arm9/cache.h>
#include <libtwl/dma/dmaNitro.h>
#include <libtwl/gfx/gfx.h>
#include <libtwl/gfx/gfxBackground.h>
#include <libtwl/gfx/gfxWindow.h>
#include <libtwl/mem/memVram.h>
#include <libtwl/sys/sysPower.h>
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "fat/Directory.h"
#include "fat/File.h"
#include "bgm/UiSoundService.h"
#include "services/process/ProcessManager.h"
#include "App.h"
#include "BitmapCanvas.h"
#include "ViewerRequest.h"
#include "ImageViewerProcess.h"

namespace
{
    constexpr u16 BG_BMP16_256x256_BASE0 = (1u << 14) | (1u << 7) | (1u << 2);
    vu16* const MAIN_BG_VRAM = reinterpret_cast<vu16*>(0x06000000);
    vu16* const SUB_BG_VRAM = reinterpret_cast<vu16*>(0x06200000);
    constexpr u32 MAX_DECODED_DIM = 512;
    constexpr int BAR_H = 16;

    constexpr u16 COL_BG = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(18, 14, 22));
    constexpr u16 COL_BAR = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(34, 24, 40));
    constexpr u16 COL_TEXT = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(248, 232, 240));
    constexpr u16 COL_ACCENT = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(255, 141, 184));
    constexpr u16 COL_MUTED = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(168, 138, 160));

    inline u16 readLe16(const u8* p)
    {
        return static_cast<u16>(p[0] | (static_cast<u16>(p[1]) << 8));
    }

    inline u32 readLe32(const u8* p)
    {
        return static_cast<u32>(p[0])
            | (static_cast<u32>(p[1]) << 8)
            | (static_cast<u32>(p[2]) << 16)
            | (static_cast<u32>(p[3]) << 24);
    }

    inline s32 readLeS32(const u8* p)
    {
        return static_cast<s32>(readLe32(p));
    }

    bool endsWithBmp(const char* name)
    {
        const char* dot = strrchr(name, '.');
        return dot && strcasecmp(dot + 1, "bmp") == 0;
    }
}

ImageViewerProcess::ImageViewerProcess()
    : _inputProvider(&_keyInputSource, &_touchInputSource)
    , _inputRepeater(&_inputProvider,
        InputKey::DpadUp | InputKey::DpadDown | InputKey::DpadLeft | InputKey::DpadRight | InputKey::L | InputKey::R,
        14, 3) { }

void ImageViewerProcess::ScanSiblingBmps(const char* currentPath)
{
    _siblingBmps.clear();
    _siblingIndex = -1;
    if (!currentPath || currentPath[0] == 0)
        return;

    const char* lastSlash = strrchr(currentPath, '/');
    if (!lastSlash || lastSlash[1] == 0)
        return;

    char dirPath[256];
    if (lastSlash == currentPath)
    {
        StringUtil::Copy(dirPath, "/", sizeof(dirPath));
    }
    else
    {
        u32 len = std::min<u32>(static_cast<u32>(lastSlash - currentPath), sizeof(dirPath) - 1);
        memcpy(dirPath, currentPath, len);
        dirPath[len] = 0;
    }

    Directory dir;
    if (dir.Open(dirPath) != FR_OK)
        return;

    FILINFO fi;
    while (dir.Read(&fi) == FR_OK && fi.fname[0] != 0)
    {
        if (fi.fattrib & AM_DIR)
            continue;
        if (fi.fname[0] == '.' || !endsWithBmp(fi.fname))
            continue;

        char full[256];
        if (strcmp(dirPath, "/") == 0)
            mini_snprintf(full, sizeof(full), "/%s", fi.fname);
        else
            mini_snprintf(full, sizeof(full), "%s/%s", dirPath, fi.fname);
        _siblingBmps.emplace_back(full);
        if (_siblingBmps.size() >= 64)
            break;
    }

    std::sort(_siblingBmps.begin(), _siblingBmps.end(),
        [] (const String<char, 256>& a, const String<char, 256>& b)
        {
            return strcasecmp(a.GetString(), b.GetString()) < 0;
        });

    for (u32 i = 0; i < _siblingBmps.size(); ++i)
    {
        if (strcasecmp(_siblingBmps[i].GetString(), currentPath) == 0)
        {
            _siblingIndex = static_cast<int>(i);
            break;
        }
    }
}

bool ImageViewerProcess::LoadBmp(const char* path)
{
    _loadOk = false;
    _imgW = 0;
    _imgH = 0;
    _origW = 0;
    _origH = 0;
    _imagePixels.reset();

    auto file = std::make_unique<File>();
    if (!path || path[0] == 0 || file->Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
        return false;

    u8 hdr[54];
    u32 bytesRead = 0;
    if (file->Read(hdr, 54, bytesRead) != FR_OK || bytesRead < 54)
        return false;

    if (hdr[0] != 'B' || hdr[1] != 'M')
        return false;

    u32 dataOffset = readLe32(hdr + 10);
    s32 rawW = readLeS32(hdr + 18);
    s32 rawH = readLeS32(hdr + 22);
    u16 bpp = readLe16(hdr + 28);
    u32 compression = readLe32(hdr + 30);

    if (rawW <= 0 || rawH == 0 || (bpp != 16 && bpp != 24 && bpp != 32) || (compression != 0 && compression != 3))
        return false;

    bool topDown = rawH < 0;
    u32 srcW = static_cast<u32>(rawW);
    u32 srcH = static_cast<u32>(topDown ? -rawH : rawH);
    _origW = srcW;
    _origH = srcH;

    u32 step = 1;
    while ((srcW / step) > MAX_DECODED_DIM || (srcH / step) > MAX_DECODED_DIM)
        step++;

    _imgW = std::max<u32>(1, srcW / step);
    _imgH = std::max<u32>(1, srcH / step);
    _imagePixels = std::make_unique_for_overwrite<u16[]>(_imgW * _imgH);

    u32 bytesPerPixel = bpp >> 3;
    u32 rowStride = ((srcW * bytesPerPixel) + 3u) & ~3u;
    if (rowStride > 16384)
        return false;

    auto rowBuf = std::make_unique_for_overwrite<u8[]>(rowStride);
    for (u32 dstY = 0; dstY < _imgH; ++dstY)
    {
        u32 srcRowTopDown = dstY * step;
        u32 fileRow = topDown ? srcRowTopDown : (srcH - 1 - srcRowTopDown);
        file->Seek(dataOffset + fileRow * rowStride);
        u32 readLen = 0;
        if (file->Read(rowBuf.get(), rowStride, readLen) != FR_OK || readLen < srcW * bytesPerPixel)
            return false;

        u16* dstRow = _imagePixels.get() + dstY * _imgW;
        for (u32 dstX = 0; dstX < _imgW; ++dstX)
        {
            const u8* p = rowBuf.get() + (dstX * step) * bytesPerPixel;
            u16 pix = 0x8000u;
            if (bpp == 16)
            {
                u16 raw = readLe16(p);
                if (compression == 3)
                {
                    // RGB565
                    u8 r = static_cast<u8>((raw >> 11) & 31);
                    u8 g = static_cast<u8>((raw >> 6) & 31);
                    u8 b = static_cast<u8>(raw & 31);
                    pix = BitmapCanvas::ToDs16(r, g, b);
                }
                else
                {
                    // XRGB1555 -> XBGR1555
                    u8 r = static_cast<u8>((raw >> 10) & 31);
                    u8 g = static_cast<u8>((raw >> 5) & 31);
                    u8 b = static_cast<u8>(raw & 31);
                    pix = BitmapCanvas::ToDs16(r, g, b);
                }
            }
            else
            {
                // 24-bit BGR or 32-bit BGRA
                u8 b = p[0] >> 3;
                u8 g = p[1] >> 3;
                u8 r = p[2] >> 3;
                pix = BitmapCanvas::ToDs16(r, g, b);
            }
            dstRow[dstX] = pix;
        }
    }

    _panX = 0;
    _panY = 0;
    _zoomMode = 0;
    _loadOk = true;
    return true;
}

void ImageViewerProcess::ClampPan()
{
    if (!_loadOk || _zoomMode == 0)
    {
        _panX = 0;
        _panY = 0;
        return;
    }

    int viewW = 256;
    int viewH = 192 - BAR_H;
    int dispW = (_zoomMode == 2) ? static_cast<int>(_imgW) * 2 : static_cast<int>(_imgW);
    int dispH = (_zoomMode == 2) ? static_cast<int>(_imgH) * 2 : static_cast<int>(_imgH);

    int maxPanX = std::max(0, dispW - viewW);
    int maxPanY = std::max(0, dispH - viewH);
    _panX = std::clamp(_panX, 0, maxPanX);
    _panY = std::clamp(_panY, 0, maxPanY);
}

void ImageViewerProcess::DrawScaledViewport(
    u16* dst, int dstY0, int dstH, int zoomMode, int panX, int panY, bool centerWhenSmaller) const
{
    if (!_loadOk || !_imagePixels || _imgW == 0 || _imgH == 0)
        return;

    int dispW = 0;
    int dispH = 0;
    if (zoomMode == 0)
    {
        // Aspect fit into 256 x dstH
        if (static_cast<u32>(256) * _imgH <= static_cast<u32>(dstH) * _imgW)
        {
            dispW = 256;
            dispH = std::max(1, static_cast<int>((256U * _imgH) / _imgW));
        }
        else
        {
            dispH = dstH;
            dispW = std::max(1, static_cast<int>((static_cast<u32>(dstH) * _imgW) / _imgH));
        }
    }
    else if (zoomMode == 1)
    {
        dispW = static_cast<int>(_imgW);
        dispH = static_cast<int>(_imgH);
    }
    else
    {
        dispW = static_cast<int>(_imgW) * 2;
        dispH = static_cast<int>(_imgH) * 2;
    }

    int offX = (centerWhenSmaller && dispW < 256) ? ((256 - dispW) / 2) : -panX;
    int offY = (centerWhenSmaller && dispH < dstH) ? ((dstH - dispH) / 2) : -panY;

    int x0 = std::max(0, offX);
    int x1 = std::min(256, offX + dispW);
    int y0 = std::max(0, offY);
    int y1 = std::min(dstH, offY + dispH);

    u32 xStepFp = (static_cast<u32>(_imgW) << 16) / static_cast<u32>(std::max(1, dispW));
    u32 yStepFp = (static_cast<u32>(_imgH) << 16) / static_cast<u32>(std::max(1, dispH));

    for (int py = y0; py < y1; ++py)
    {
        u32 srcY = ((static_cast<u32>(py - offY) * yStepFp) >> 16);
        if (srcY >= _imgH) srcY = _imgH - 1;
        const u16* srcRow = _imagePixels.get() + srcY * _imgW;
        u16* outRow = dst + (dstY0 + py) * 256;

        u32 srcXFp = static_cast<u32>(x0 - offX) * xStepFp;
        for (int px = x0; px < x1; ++px)
        {
            u32 sx = srcXFp >> 16;
            if (sx >= _imgW) sx = _imgW - 1;
            outRow[px] = srcRow[sx];
            srcXFp += xStepFp;
        }
    }
}

void ImageViewerProcess::RenderTopScreen()
{
    BitmapCanvas::Clear(_topBackBuf.get(), COL_BG);
    DrawScaledViewport(_topBackBuf.get(), BAR_H, 192 - BAR_H, 0, 0, 0, true);

    BitmapCanvas::FillRect(_topBackBuf.get(), 0, 0, 256, BAR_H, COL_BAR);
    BitmapCanvas::FillRect(_topBackBuf.get(), 0, BAR_H - 1, 256, 1, COL_ACCENT);

    const char* path = (_siblingIndex >= 0 && _siblingIndex < static_cast<int>(_siblingBmps.size()))
        ? _siblingBmps[_siblingIndex].GetString()
        : ViewerRequest::GetTargetPath();
    const char* slash = strrchr(path, '/');
    const char* name = (slash && slash[1] != 0) ? slash + 1 : path;
    BitmapCanvas::DrawText(_topBackBuf.get(), 6, 4, name, 22, COL_TEXT);

    char metaBuf[24];
    const char* zStr = _zoomMode == 0 ? "Fit" : (_zoomMode == 1 ? "1x" : "2x");
    if (_loadOk)
        mini_snprintf(metaBuf, sizeof(metaBuf), "%ux%u %s", _origW, _origH, zStr);
    else
        StringUtil::Copy(metaBuf, "Unsupported BMP", sizeof(metaBuf));

    int mx = 250 - static_cast<int>(strlen(metaBuf)) * 6;
    BitmapCanvas::DrawText(_topBackBuf.get(), mx, 4, metaBuf, -1, COL_ACCENT);

    if (!_loadOk)
    {
        BitmapCanvas::DrawText(_topBackBuf.get(), 28, 92, "Need uncompressed 16/24/32bpp BMP", -1, COL_TEXT);
    }

    DC_FlushRange(_topBackBuf.get(), 256 * 192 * 2);
}

void ImageViewerProcess::RenderBottomScreen()
{
    BitmapCanvas::Clear(_bottomBackBuf.get(), COL_BG);
    DrawScaledViewport(_bottomBackBuf.get(), 0, 192 - BAR_H, _zoomMode, _panX, _panY, true);

    BitmapCanvas::FillRect(_bottomBackBuf.get(), 0, 192 - BAR_H, 256, BAR_H, COL_BAR);
    BitmapCanvas::FillRect(_bottomBackBuf.get(), 0, 192 - BAR_H, 256, 1, COL_MUTED);
    BitmapCanvas::DrawText(_bottomBackBuf.get(), 6, 192 - BAR_H + 4,
        "Drag/Pad:Pan  X:Zoom  L/R:Img  B:Back", 39, COL_MUTED);

    DC_FlushRange(_bottomBackBuf.get(), 256 * 192 * 2);
}

void ImageViewerProcess::Run()
{
    mem_setVramAMapping(MEM_VRAM_AB_MAIN_BG_00000);
    mem_setVramCMapping(MEM_VRAM_C_SUB_BG_00000);

    _topBackBuf = std::make_unique_for_overwrite<u16[]>(256 * 192);
    _bottomBackBuf = std::make_unique_for_overwrite<u16[]>(256 * 192);

    const char* initialPath = ViewerRequest::GetTargetPath();
    ScanSiblingBmps(initialPath);
    LoadBmp(initialPath);
    _dirty = true;

    VBlank::Wait();
    sys_setMainEngineToBottomScreen();
    REG_DISPCNT = (1u << 16) | 5 | (1u << 11);
    REG_DISPCNT_SUB = (1u << 16) | 5 | (1u << 11);
    REG_BG3CNT = BG_BMP16_256x256_BASE0;
    REG_BG3CNT_SUB = BG_BMP16_256x256_BASE0;
    REG_BG3PA = 0x100;
    REG_BG3PB = 0;
    REG_BG3PC = 0;
    REG_BG3PD = 0x100;
    REG_BG3X = 0;
    REG_BG3Y = 0;
    REG_BG3PA_SUB = 0x100;
    REG_BG3PB_SUB = 0;
    REG_BG3PC_SUB = 0;
    REG_BG3PD_SUB = 0x100;
    REG_BG3X_SUB = 0;
    REG_BG3Y_SUB = 0;
    REG_WININ = 0;
    REG_WINOUT = 0;
    REG_BLDCNT = 0;
    REG_BLDCNT_SUB = 0;
    REG_MASTER_BRIGHT = 0;
    REG_MASTER_BRIGHT_SUB = 0;

    gUiSoundService.Play(UiSound::Confirm);

    while (!_exit)
    {
        VBlank::Wait();

        if (_dirty)
        {
            ClampPan();
            RenderTopScreen();
            RenderBottomScreen();
            dma_ntrCopy32(3, _bottomBackBuf.get(), MAIN_BG_VRAM, 256 * 192 * 2);
            dma_ntrCopy32(3, _topBackBuf.get(), SUB_BG_VRAM, 256 * 192 * 2);
            _dirty = false;
        }

        _inputProvider.Sample();
        _inputRepeater.Update();

        if (_inputRepeater.Triggered(InputKey::B))
        {
            gUiSoundService.Play(UiSound::Cancel);
            Exit();
            break;
        }
        if (_inputRepeater.Triggered(InputKey::X) || _inputRepeater.Triggered(InputKey::Y))
        {
            _zoomMode = static_cast<u8>((_zoomMode + 1) % 3);
            gUiSoundService.Play(UiSound::ScrollTick);
            _dirty = true;
        }

        if (_siblingBmps.size() > 1 &&
            (_inputRepeater.Triggered(InputKey::L) || _inputRepeater.Triggered(InputKey::R)))
        {
            int dir = _inputRepeater.Triggered(InputKey::L) ? -1 : 1;
            int n = static_cast<int>(_siblingBmps.size());
            _siblingIndex = (_siblingIndex < 0) ? 0 : ((_siblingIndex + dir + n) % n);
            LoadBmp(_siblingBmps[_siblingIndex].GetString());
            gUiSoundService.Play(UiSound::Confirm);
            _dirty = true;
        }

        constexpr int PAN_STEP = 16;
        if (_inputRepeater.Triggered(InputKey::DpadLeft))  { _panX -= PAN_STEP; _dirty = true; }
        if (_inputRepeater.Triggered(InputKey::DpadRight)) { _panX += PAN_STEP; _dirty = true; }
        if (_inputRepeater.Triggered(InputKey::DpadUp))    { _panY -= PAN_STEP; _dirty = true; }
        if (_inputRepeater.Triggered(InputKey::DpadDown))  { _panY += PAN_STEP; _dirty = true; }

        Point touchPoint;
        if (_inputRepeater.Triggered(InputKey::Touch) && _inputRepeater.GetCurrentTouchPoint(touchPoint))
        {
            _penDown = true;
            _lastTouchX = touchPoint.x;
            _lastTouchY = touchPoint.y;
        }
        else if (_inputRepeater.Released(InputKey::Touch))
        {
            _penDown = false;
        }
        else if (_penDown && _inputRepeater.Current(InputKey::Touch) && _inputRepeater.GetCurrentTouchPoint(touchPoint))
        {
            int dx = touchPoint.x - _lastTouchX;
            int dy = touchPoint.y - _lastTouchY;
            if (dx != 0 || dy != 0)
            {
                _panX -= dx;
                _panY -= dy;
                _lastTouchX = touchPoint.x;
                _lastTouchY = touchPoint.y;
                _dirty = true;
            }
        }
    }

    REG_MASTER_BRIGHT = 0x4010;
    REG_MASTER_BRIGHT_SUB = 0x4010;
    gProcessManager.Goto<App>();
}

void ImageViewerProcess::Exit()
{
    _exit = true;
}
