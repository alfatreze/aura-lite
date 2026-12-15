#include "common.h"
#include <algorithm>
#include <string.h>
#include <nds/arm9/cache.h>
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "fat/Directory.h"
#include "fat/File.h"
#include "bgm/UiSoundService.h"
#include "services/process/ProcessManager.h"
#include "App.h"
#include "BitmapCanvas.h"
#include "DualScreenBitmapDisplay.h"
#include "ViewerRequest.h"
#include "themes/sakura/SakuraColorPalette.h"
#include "ImageViewerProcess.h"

namespace
{
    constexpr u32 MAX_DECODED_DIM = 512;
    constexpr int BAR_H = 16;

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

ImageViewerProcess::ImageViewerProcess(IAppSettingsService& appSettingsService)
    : _appSettingsService(appSettingsService)
    , _inputProvider(&_keyInputSource, &_touchInputSource)
    , _inputRepeater(&_inputProvider,
        InputKey::DpadUp | InputKey::DpadDown | InputKey::DpadLeft | InputKey::DpadRight | InputKey::L | InputKey::R,
        14, 3)
{
    Rgb<8, 8, 8> primary;
    bool darkMode = true;
    SakuraColorPalette::ResolveForStandalone(_appSettingsService.GetAppSettings(), primary, darkMode);
    _pal.accent = BitmapCanvas::ToDs16(primary);
    if (darkMode)
    {
        _pal.bg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(18, 14, 22));
        _pal.bar = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(34, 24, 40));
        _pal.text = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(248, 232, 240));
        _pal.muted = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(168, 138, 160));
    }
    else
    {
        _pal.bg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(252, 244, 248));
        _pal.bar = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(236, 220, 228));
        _pal.text = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(42, 28, 36));
        _pal.muted = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(130, 102, 118));
    }
}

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
    u32 dibSize = readLe32(hdr + 14);
    s32 rawW = readLeS32(hdr + 18);
    s32 rawH = readLeS32(hdr + 22);
    u16 bpp = readLe16(hdr + 28);
    u32 compression = readLe32(hdr + 30);
    u32 colorsUsed = readLe32(hdr + 46);

    if (rawW <= 0 || rawH == 0 ||
        (bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32) ||
        (compression != 0 && compression != 3))
    {
        return false;
    }

    u16 indexedPal[256] = { 0 };
    if (bpp <= 8)
    {
        u32 maxPalColors = (bpp == 4) ? 16u : 256u;
        u32 palCount = (colorsUsed > 0 && colorsUsed <= maxPalColors) ? colorsUsed : maxPalColors;
        if (dibSize < 40)
            return false;
        file->Seek(14 + dibSize);
        u8 palRaw[256 * 4];
        u32 palRead = 0;
        if (file->Read(palRaw, palCount * 4, palRead) != FR_OK || palRead < palCount * 4)
            return false;
        for (u32 i = 0; i < palCount; ++i)
        {
            u8 b = palRaw[i * 4 + 0] >> 3;
            u8 g = palRaw[i * 4 + 1] >> 3;
            u8 r = palRaw[i * 4 + 2] >> 3;
            indexedPal[i] = BitmapCanvas::ToDs16(r, g, b);
        }
    }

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

    u32 rawRowBytes = (bpp == 4) ? ((srcW + 1u) / 2u) : (srcW * (bpp >> 3));
    u32 rowStride = (rawRowBytes + 3u) & ~3u;
    if (rowStride > 16384)
        return false;

    auto rowBuf = std::make_unique_for_overwrite<u8[]>(rowStride);
    for (u32 dstY = 0; dstY < _imgH; ++dstY)
    {
        u32 srcRowTopDown = dstY * step;
        u32 fileRow = topDown ? srcRowTopDown : (srcH - 1 - srcRowTopDown);
        file->Seek(dataOffset + fileRow * rowStride);
        u32 readLen = 0;
        if (file->Read(rowBuf.get(), rowStride, readLen) != FR_OK || readLen < rawRowBytes)
            return false;

        u16* dstRow = _imagePixels.get() + dstY * _imgW;
        for (u32 dstX = 0; dstX < _imgW; ++dstX)
        {
            u32 srcX = dstX * step;
            u16 pix = 0x8000u;
            if (bpp == 4)
            {
                u8 byteVal = rowBuf[srcX >> 1];
                u8 idx = (srcX & 1) ? (byteVal & 0x0F) : ((byteVal >> 4) & 0x0F);
                pix = indexedPal[idx];
            }
            else if (bpp == 8)
            {
                pix = indexedPal[rowBuf[srcX]];
            }
            else if (bpp == 16)
            {
                const u8* p = rowBuf.get() + srcX * 2;
                u16 raw = readLe16(p);
                if (compression == 3)
                {
                    u8 r = static_cast<u8>((raw >> 11) & 31);
                    u8 g = static_cast<u8>((raw >> 6) & 31);
                    u8 b = static_cast<u8>(raw & 31);
                    pix = BitmapCanvas::ToDs16(r, g, b);
                }
                else
                {
                    u8 r = static_cast<u8>((raw >> 10) & 31);
                    u8 g = static_cast<u8>((raw >> 5) & 31);
                    u8 b = static_cast<u8>(raw & 31);
                    pix = BitmapCanvas::ToDs16(r, g, b);
                }
            }
            else
            {
                const u8* p = rowBuf.get() + srcX * (bpp >> 3);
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
    BitmapCanvas::Clear(_topBackBuf.get(), _pal.bg);
    DrawScaledViewport(_topBackBuf.get(), BAR_H, 192 - BAR_H, 0, 0, 0, true);

    BitmapCanvas::FillRect(_topBackBuf.get(), 0, 0, 256, BAR_H, _pal.bar);
    BitmapCanvas::FillRect(_topBackBuf.get(), 0, BAR_H - 1, 256, 1, _pal.accent);

    const char* path = (_siblingIndex >= 0 && _siblingIndex < static_cast<int>(_siblingBmps.size()))
        ? _siblingBmps[_siblingIndex].GetString()
        : ViewerRequest::GetTargetPath();
    const char* slash = strrchr(path, '/');
    const char* name = (slash && slash[1] != 0) ? slash + 1 : path;
    BitmapCanvas::DrawText(_topBackBuf.get(), 6, 4, name, 22, _pal.text);

    char metaBuf[24];
    const char* zStr = _zoomMode == 0 ? "Fit" : (_zoomMode == 1 ? "1x" : "2x");
    if (_loadOk)
        mini_snprintf(metaBuf, sizeof(metaBuf), "%ux%u %s", _origW, _origH, zStr);
    else
        StringUtil::Copy(metaBuf, "Unsupported BMP", sizeof(metaBuf));

    int mx = 250 - static_cast<int>(strlen(metaBuf)) * 6;
    BitmapCanvas::DrawText(_topBackBuf.get(), mx, 4, metaBuf, -1, _pal.accent);

    if (!_loadOk)
    {
        BitmapCanvas::DrawText(_topBackBuf.get(), 18, 92, "Need uncompressed 4/8/16/24/32bpp BMP", -1, _pal.text);
    }

    DC_FlushRange(_topBackBuf.get(), 256 * 192 * 2);
}

void ImageViewerProcess::RenderBottomScreen()
{
    BitmapCanvas::Clear(_bottomBackBuf.get(), _pal.bg);
    DrawScaledViewport(_bottomBackBuf.get(), 0, 192 - BAR_H, _zoomMode, _panX, _panY, true);

    BitmapCanvas::FillRect(_bottomBackBuf.get(), 0, 192 - BAR_H, 256, BAR_H, _pal.bar);
    BitmapCanvas::FillRect(_bottomBackBuf.get(), 0, 192 - BAR_H, 256, 1, _pal.muted);
    BitmapCanvas::DrawText(_bottomBackBuf.get(), 6, 192 - BAR_H + 4,
        "Drag/Pad:Pan", 12, _pal.muted);

    // Interactive bottom HUD touch buttons (< | > | ZOOM | BACK)
    BitmapCanvas::FillRect(_bottomBackBuf.get(), 114, 192 - BAR_H + 2, 18, BAR_H - 3, _pal.accent);
    BitmapCanvas::DrawText(_bottomBackBuf.get(), 120, 192 - BAR_H + 4, "<", 1, _pal.bar);
    BitmapCanvas::FillRect(_bottomBackBuf.get(), 136, 192 - BAR_H + 2, 18, BAR_H - 3, _pal.accent);
    BitmapCanvas::DrawText(_bottomBackBuf.get(), 142, 192 - BAR_H + 4, ">", 1, _pal.bar);
    BitmapCanvas::FillRect(_bottomBackBuf.get(), 158, 192 - BAR_H + 2, 46, BAR_H - 3, _pal.accent);
    const char* zBtn = _zoomMode == 0 ? "ZOOM:FT" : (_zoomMode == 1 ? "ZOOM:1X" : "ZOOM:2X");
    BitmapCanvas::DrawText(_bottomBackBuf.get(), 160, 192 - BAR_H + 4, zBtn, 7, _pal.bar);
    BitmapCanvas::FillRect(_bottomBackBuf.get(), 208, 192 - BAR_H + 2, 42, BAR_H - 3, _pal.accent);
    BitmapCanvas::DrawText(_bottomBackBuf.get(), 217, 192 - BAR_H + 4, "BACK", 4, _pal.bar);

    DC_FlushRange(_bottomBackBuf.get(), 256 * 192 * 2);
}

void ImageViewerProcess::Run()
{
    _topBackBuf = std::make_unique_for_overwrite<u16[]>(256 * 192);
    _bottomBackBuf = std::make_unique_for_overwrite<u16[]>(256 * 192);

    const char* initialPath = ViewerRequest::GetTargetPath();
    ScanSiblingBmps(initialPath);
    LoadBmp(initialPath);
    ClampPan();
    RenderTopScreen();
    RenderBottomScreen();
    _dirty = false;

    DualScreenBitmapDisplay display;
    display.Initialize(_topBackBuf.get(), _bottomBackBuf.get());
    gUiSoundService.Play(UiSound::Confirm);

    while (!_exit)
    {
        VBlank::Wait();

        if (_dirty)
        {
            ClampPan();
            RenderTopScreen();
            RenderBottomScreen();
            display.Present(_topBackBuf.get(), _bottomBackBuf.get());
            _dirty = false;
        }

        _inputProvider.Sample();
        _inputRepeater.Update();

        if (_inputRepeater.Triggered(InputKey::B) || _inputRepeater.Triggered(InputKey::Start))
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

        if (_zoomMode > 0)
        {
            constexpr int PAN_STEP = 16;
            if (_inputRepeater.Triggered(InputKey::DpadLeft))  { _panX -= PAN_STEP; _dirty = true; }
            if (_inputRepeater.Triggered(InputKey::DpadRight)) { _panX += PAN_STEP; _dirty = true; }
            if (_inputRepeater.Triggered(InputKey::DpadUp))    { _panY -= PAN_STEP; _dirty = true; }
            if (_inputRepeater.Triggered(InputKey::DpadDown))  { _panY += PAN_STEP; _dirty = true; }
        }

        Point touchPoint;
        if (_inputRepeater.Triggered(InputKey::Touch) && _inputRepeater.GetCurrentTouchPoint(touchPoint))
        {
            _penDown = true;
            _dragged = false;
            _penDownX = touchPoint.x;
            _penDownY = touchPoint.y;
            _lastTouchX = touchPoint.x;
            _lastTouchY = touchPoint.y;
        }
        else if (_inputRepeater.Released(InputKey::Touch))
        {
            if (_penDown && !_dragged && _penDownY >= 192 - BAR_H)
            {
                if (_penDownX >= 208)
                {
                    gUiSoundService.Play(UiSound::Cancel);
                    Exit();
                    break;
                }
                else if (_penDownX >= 158)
                {
                    _zoomMode = static_cast<u8>((_zoomMode + 1) % 3);
                    gUiSoundService.Play(UiSound::ScrollTick);
                    _dirty = true;
                }
                else if (_siblingBmps.size() > 1 && _penDownX >= 114 && _penDownX < 156)
                {
                    int dir = (_penDownX < 135) ? -1 : 1;
                    int n = static_cast<int>(_siblingBmps.size());
                    _siblingIndex = (_siblingIndex < 0) ? 0 : ((_siblingIndex + dir + n) % n);
                    LoadBmp(_siblingBmps[_siblingIndex].GetString());
                    gUiSoundService.Play(UiSound::Confirm);
                    _dirty = true;
                }
            }
            _penDown = false;
            _dragged = false;
        }
        else if (_penDown && _inputRepeater.Current(InputKey::Touch) && _inputRepeater.GetCurrentTouchPoint(touchPoint))
        {
            int dx = touchPoint.x - _lastTouchX;
            int dy = touchPoint.y - _lastTouchY;
            if (std::abs(touchPoint.x - _penDownX) > 6 || std::abs(touchPoint.y - _penDownY) > 6)
                _dragged = true;
            if (_zoomMode > 0 && _penDownY < 192 - BAR_H && (dx != 0 || dy != 0))
            {
                _panX -= dx;
                _panY -= dy;
                _lastTouchX = touchPoint.x;
                _lastTouchY = touchPoint.y;
                _dirty = true;
            }
        }
    }

    display.FadeOut();
    gProcessManager.Goto<App>();
}

void ImageViewerProcess::Exit()
{
    _exit = true;
}
