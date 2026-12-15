#include "common.h"
#include <algorithm>
#include <string.h>
#include <nds/arm9/cache.h>
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "fat/File.h"
#include "bgm/UiSoundService.h"
#include "services/process/ProcessManager.h"
#include "themes/sakura/SakuraColorPalette.h"
#include "App.h"
#include "BitmapCanvas.h"
#include "DualScreenBitmapDisplay.h"
#include "ViewerRequest.h"
#include "GameNotesProcess.h"

namespace
{
    constexpr u32 BMP_HEADER_SIZE = 14 + 40 + 16 * 4; // 118 bytes

    struct NoteToolBtn
    {
        u8 id;
        int x0;
        int x1;
    };

    constexpr NoteToolBtn TOOLBAR_BUTTONS[] =
    {
        { 0,   3,  17 }, // Ink swatch
        { 1,  19,  33 }, // Sakura swatch
        { 2,  35,  49 }, // Cobalt swatch
        { 3,  51,  65 }, // Matcha swatch
        { 4,  68,  91 }, // Eraser
        { 5,  93, 112 }, // Size
        { 6, 114, 139 }, // Undo
        { 7, 141, 163 }, // Clear
        { 8, 166, 182 }, // Prev page
        { 9, 184, 200 }, // Next page
        { 10, 204, 252 }, // Save & OK
    };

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

    void makeNotePath(int pageIdx, char* outPath, u32 maxLen)
    {
        mini_snprintf(outPath, maxLen, "/_pico/notes/note_%02d.bmp", pageIdx + 1);
    }
}

GameNotesProcess::GameNotesProcess(IAppSettingsService& appSettingsService)
    : _appSettingsService(appSettingsService)
    , _inputProvider(&_keyInputSource, &_touchInputSource)
    , _inputRepeater(&_inputProvider,
        InputKey::DpadLeft | InputKey::DpadRight | InputKey::L | InputKey::R,
        20, 6) { }

void GameNotesProcess::BuildPalette()
{
    Rgb<8, 8, 8> primary;
    bool darkMode = true;
    {
        AppSettingsGuard lock(&_appSettingsService);
        SakuraColorPalette::ResolveForStandalone(_appSettingsService.GetAppSettings(), primary, darkMode);
    }

    Rgb<8, 8, 8> inkAccent = SakuraColorPalette::ContrastAccentInk(primary, darkMode);
    _pal.darkMode = darkMode;
    _pal.accR = primary.r;
    _pal.accG = primary.g;
    _pal.accB = primary.b;

    if (darkMode)
    {
        _pal.paper = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(20, 15, 32));
        _pal.ruleLine = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(58, 46, 82));
        _pal.barBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(28, 21, 44));
        _pal.cardBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(33, 25, 50));
        _pal.border = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(84, 64, 110));
        _pal.glass = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(255, 255, 255));
        _pal.text = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(249, 243, 252));
        _pal.muted = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(176, 158, 194));
        _pal.onAccent = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(20, 12, 28));
        _pal.pen[1] = _pal.text;
    }
    else
    {
        _pal.paper = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(253, 249, 251));
        _pal.ruleLine = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(212, 198, 216));
        _pal.barBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(244, 232, 240));
        _pal.cardBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(255, 252, 254));
        _pal.border = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(198, 174, 206));
        _pal.glass = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(92, 68, 116));
        _pal.text = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(32, 22, 40));
        _pal.muted = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(110, 92, 124));
        _pal.onAccent = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(255, 252, 255));
        _pal.pen[1] = _pal.text;
    }
    _pal.accent = BitmapCanvas::ToDs16(inkAccent);
    _pal.pen[0] = _pal.paper;
    _pal.pen[2] = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(242, 108, 158)); // Sakura
    _pal.pen[3] = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(92, 166, 250));  // Cobalt
    _pal.pen[4] = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(96, 198, 134));  // Matcha
}

void GameNotesProcess::ScanExistingPages()
{
    for (int i = 0; i < PAGE_COUNT; ++i)
    {
        char path[48];
        makeNotePath(i, path, sizeof(path));
        FILINFO fi;
        _pageUsed[i] = (f_stat(path, &fi) == FR_OK && fi.fsize >= BMP_HEADER_SIZE + CANVAS_BYTES);
    }
}

bool GameNotesProcess::HasNonEmptyPixels() const
{
    for (u32 i = 0; i < CANVAS_BYTES; ++i)
    {
        if (_canvas[i] != 0)
            return true;
    }
    return false;
}

bool GameNotesProcess::LoadPage(int pageIdx)
{
    memset(_canvas.get(), 0, CANVAS_BYTES);
    _dirty = false;
    _hasUndo = false;
    _clearArmed = false;

    char path[48];
    makeNotePath(pageIdx, path, sizeof(path));
    auto file = std::make_unique<File>();
    if (file->Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
    {
        _pageUsed[pageIdx] = false;
        return false;
    }

    if (file->GetSize() < BMP_HEADER_SIZE + CANVAS_BYTES)
        return false;

    u8 header[BMP_HEADER_SIZE];
    u32 readBytes = 0;
    if (file->Read(header, BMP_HEADER_SIZE, readBytes) != FR_OK || readBytes != BMP_HEADER_SIZE)
        return false;

    // Read bottom-up rows into top-down canvas buffer
    for (int row = CANVAS_H - 1; row >= 0; --row)
    {
        if (file->Read(_canvas.get() + row * CANVAS_STRIDE, CANVAS_STRIDE, readBytes) != FR_OK ||
            readBytes != CANVAS_STRIDE)
        {
            return false;
        }
    }

    _pageUsed[pageIdx] = HasNonEmptyPixels();
    return true;
}

bool GameNotesProcess::SavePageIfDirty()
{
    if (!_dirty)
        return true;

    f_mkdir("/_pico");
    f_mkdir("/_pico/notes");

    char path[48];
    makeNotePath(_currentPage, path, sizeof(path));

    bool nonEmpty = HasNonEmptyPixels();
    _pageUsed[_currentPage] = nonEmpty;

    auto file = std::make_unique<File>();
    if (file->Open(path, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
        return false;

    u8 header[BMP_HEADER_SIZE];
    memset(header, 0, sizeof(header));
    header[0] = 'B';
    header[1] = 'M';
    writeLe32(header + 2, BMP_HEADER_SIZE + CANVAS_BYTES);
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

    u32 written = 0;
    if (file->Write(header, BMP_HEADER_SIZE, written) != FR_OK || written != BMP_HEADER_SIZE)
        return false;

    for (int row = CANVAS_H - 1; row >= 0; --row)
    {
        if (file->Write(_canvas.get() + row * CANVAS_STRIDE, CANVAS_STRIDE, written) != FR_OK ||
            written != CANVAS_STRIDE)
        {
            return false;
        }
    }

    _dirty = false;
    return true;
}

void GameNotesProcess::SwitchPage(int nextPage)
{
    int clamped = (nextPage + PAGE_COUNT) % PAGE_COUNT;
    if (clamped == _currentPage)
        return;

    SavePageIfDirty();
    _currentPage = clamped;
    LoadPage(_currentPage);
    gUiSoundService.Play(UiSound::ScrollTick);
}

void GameNotesProcess::SetCanvasPixel(int x, int y, u8 idx)
{
    if (x < 0 || x >= CANVAS_W || y < 0 || y >= CANVAS_H)
        return;
    u32 byteIdx = static_cast<u32>(y * CANVAS_STRIDE + (x >> 1));
    if (x & 1)
        _canvas[byteIdx] = static_cast<u8>((_canvas[byteIdx] & 0xF0u) | (idx & 0x0Fu));
    else
        _canvas[byteIdx] = static_cast<u8>((_canvas[byteIdx] & 0x0Fu) | ((idx & 0x0Fu) << 4));
}

void GameNotesProcess::DrawBrushDot(int cx, int cy, int r, u8 idx)
{
    int rad = std::max(0, r - 1);
    int r2 = rad * rad + (rad > 1 ? 1 : 0);
    for (int dy = -rad; dy <= rad; ++dy)
    {
        for (int dx = -rad; dx <= rad; ++dx)
        {
            if (dx * dx + dy * dy <= r2)
                SetCanvasPixel(cx + dx, cy + dy, idx);
        }
    }
}

void GameNotesProcess::DrawBrushLine(int x0, int y0, int x1, int y1, int r, u8 idx)
{
    int dx = std::abs(x1 - x0);
    int sx = (x0 < x1) ? 1 : -1;
    int dy = -std::abs(y1 - y0);
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;

    while (true)
    {
        DrawBrushDot(x0, y0, r, idx);
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = err * 2;
        if (e2 >= dy)
        {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx)
        {
            err += dx;
            y0 += sy;
        }
    }
}

void GameNotesProcess::RenderTopScreen()
{
    u16* buf = _topBackBuf.get();
    if (_pal.darkMode)
        BitmapCanvas::RenderAuraBackdrop(buf, 22, 16, 35, 32, 22, 50, 128, 70, 100, _pal.accR, _pal.accG, _pal.accB, 46, 44, 24);
    else
        BitmapCanvas::RenderAuraBackdrop(buf, 253, 247, 253, 242, 232, 246, 128, 70, 100, _pal.accR, _pal.accG, _pal.accB, 42, 44, 22);

    // Header
    BitmapCanvas::DrawTextAA(buf, kFontBody, 10, 4, "Game Notes", _pal.accent);
    char pageStr[16];
    mini_snprintf(pageStr, sizeof(pageStr), "Page %02d / %02d", _currentPage + 1, PAGE_COUNT);
    BitmapCanvas::DrawTextRightAA(buf, kFontCaption, 246, 5, pageStr, _pal.text);

    // Context card (y = 24..64)
    BitmapCanvas::DrawRoundedCard(buf, 8, 24, 240, 40, 10, _pal.cardBg, _pal.darkMode ? 215 : 238, _pal.glass, 32);
    BitmapCanvas::FillRoundedRect(buf, 13, 30, 3, 28, 2, _pal.accent, 255);
    BitmapCanvas::DrawTextAA(buf, kFontCaption, 22, 27, "Notebook Context", _pal.muted);
    BitmapCanvas::DrawTextAA(buf, kFontBody, 22, 41, _contextTitle, _pal.text, 160);

    const char* status = _dirty ? "Unsaved" : (_pageUsed[_currentPage] ? "Saved" : "Blank");
    BitmapCanvas::FillCircleAlpha(buf, 194, 48, 3, _dirty ? _pal.accent : (_pageUsed[_currentPage] ? _pal.pen[4] : _pal.muted), 255);
    BitmapCanvas::DrawTextRightAA(buf, kFontCaption, 240, 42, status, _dirty ? _pal.accent : _pal.muted);

    // 16-page rounded thumbnail pills (2 rows of 8, y = 84..140)
    BitmapCanvas::DrawTextAA(buf, kFontCaption, 10, 69, "Pages (1 - 16)", _pal.muted);
    for (int i = 0; i < PAGE_COUNT; ++i)
    {
        int col = i & 7;
        int row = i >> 3;
        int bx = 8 + col * 30;
        int by = 85 + row * 28;
        bool active = (i == _currentPage);

        if (active)
        {
            BitmapCanvas::DrawRoundedCard(buf, bx, by, 27, 23, 7, _pal.accent, 240, _pal.text, 120);
        }
        else
        {
            BitmapCanvas::DrawRoundedCard(buf, bx, by, 27, 23, 7, _pal.cardBg, _pal.darkMode ? 200 : 230, _pal.glass, 32);
        }

        u16 numFg = active ? _pal.onAccent : (_pageUsed[i] ? _pal.text : _pal.muted);
        char numBuf[4];
        mini_snprintf(numBuf, sizeof(numBuf), "%02d", i + 1);
        BitmapCanvas::DrawTextCenteredInBox(buf, kFontCaption, bx, by, 27, 17, numBuf, numFg);
        if (_pageUsed[i])
        {
            BitmapCanvas::FillCircleAlpha(buf, bx + 13, by + 18, 2, active ? _pal.onAccent : _pal.accent, 255);
        }
    }

    // Controls footer card (y = 148..182)
    BitmapCanvas::DrawRoundedCard(buf, 8, 148, 240, 34, 9, _pal.cardBg, _pal.darkMode ? 205 : 235, _pal.glass, 28);
    BitmapCanvas::DrawTextCenteredAA(buf, kFontCaption, 128, 151, "Stylus: Sketch  \x01  L/R: Switch Page", _pal.text);
    BitmapCanvas::DrawTextCenteredAA(buf, kFontCaption, 128, 165, "Y: Undo  \x01  X: Size  \x01  B/START: Save & Exit", _pal.muted);

    DC_FlushRange(buf, 256 * 192 * 2);
}

void GameNotesProcess::RenderBottomScreen()
{
    u16* buf = _bottomBackBuf.get();

    // Aura glass toolbar (y = 0..23)
    BitmapCanvas::FillRect(buf, 0, 0, 256, TOOLBAR_H - 1, _pal.barBg);
    BitmapCanvas::DrawHorizontalDivider(buf, 0, TOOLBAR_H - 1, 256, _pal.border, 180);

    // 4 true circular 1:1 color swatches
    for (int i = 0; i < 4; ++i)
    {
        const auto& btn = TOOLBAR_BUTTONS[i];
        int cx = (btn.x0 + btn.x1) / 2;
        int cy = 11;
        bool selected = (!_eraser && _activePen == static_cast<u8>(i + 1));
        if (selected)
        {
            BitmapCanvas::FillCircleAlpha(buf, cx, cy, 7, _pal.accent, 255);
            BitmapCanvas::FillCircleAlpha(buf, cx, cy, 5, _pal.barBg, 255);
            BitmapCanvas::FillCircleAlpha(buf, cx, cy, 4, _pal.pen[i + 1], 255);
        }
        else
        {
            BitmapCanvas::FillCircleAlpha(buf, cx, cy, 6, _pal.border, 160);
            BitmapCanvas::FillCircleAlpha(buf, cx, cy, 5, _pal.pen[i + 1], 255);
        }
    }

    auto drawBtn = [&] (int btnIdx, const char* label, bool active, bool danger, bool enabled)
    {
        const auto& b = TOOLBAR_BUTTONS[btnIdx];
        int w = b.x1 - b.x0 + 1;
        u16 bg = active ? _pal.accent : (danger ? _pal.pen[2] : _pal.cardBg);
        u16 border = active ? _pal.text : _pal.glass;
        u8 bAlpha = active ? 110 : 38;
        u16 fg = (active || danger) ? _pal.onAccent : (enabled ? _pal.text : BitmapCanvas::BlendRgb15(_pal.muted, _pal.text, 90));
        BitmapCanvas::DrawRoundedCard(buf, b.x0, 3, w, 17, 6, bg, enabled ? 235 : 185, border, bAlpha);
        BitmapCanvas::DrawTextCenteredInBox(buf, kFontCaption, b.x0, 3, w, 17, label, fg);
    };

    char sizeStr[4];
    mini_snprintf(sizeStr, sizeof(sizeStr), "S%u", _brushRadius);
    drawBtn(4, "ERS", _eraser, false, true);
    drawBtn(5, sizeStr, false, false, true);
    drawBtn(6, "UND", false, false, _hasUndo);
    drawBtn(7, _clearArmed ? "Y?" : "CLR", false, _clearArmed, true);
    drawBtn(8, "<", false, false, true);
    drawBtn(9, ">", false, false, true);
    drawBtn(10, "Save", true, false, true);

    // Blit 4bpp canvas onto bottom screen y = 24..191 with subtle 8x8 dot-grid paper
    const u8* src = _canvas.get();
    for (int y = 0; y < CANVAS_H; ++y)
    {
        bool dotRow = ((y & 7) == 4);
        u16* dstRow = buf + (TOOLBAR_H + y) * CANVAS_W;
        const u8* srcRow = src + y * CANVAS_STRIDE;
        for (int xb = 0; xb < CANVAS_STRIDE; ++xb)
        {
            u8 packed = srcRow[xb];
            u8 p0 = (packed >> 4) & 0x0Fu;
            u8 p1 = packed & 0x0Fu;
            u16 bg0 = (dotRow && ((xb & 3) == 2)) ? _pal.ruleLine : _pal.paper;
            dstRow[xb * 2] = (p0 >= 1 && p0 <= 4) ? _pal.pen[p0] : bg0;
            dstRow[xb * 2 + 1] = (p1 >= 1 && p1 <= 4) ? _pal.pen[p1] : _pal.paper;
        }
    }

    DC_FlushRange(buf, 256 * 192 * 2);
}

bool GameNotesProcess::HandleToolbarTap(int x, int y)
{
    if (y >= TOOLBAR_H)
        return false;

    for (const auto& btn : TOOLBAR_BUTTONS)
    {
        if (x < btn.x0 || x > btn.x1)
            continue;

        if (btn.id <= 3)
        {
            _eraser = false;
            _activePen = static_cast<u8>(btn.id + 1);
            _clearArmed = false;
            gUiSoundService.Play(UiSound::ScrollTick);
            return true;
        }
        switch (btn.id)
        {
            case 4:
                _eraser = true;
                _clearArmed = false;
                gUiSoundService.Play(UiSound::ScrollTick);
                return true;
            case 5:
                _brushRadius = static_cast<u8>((_brushRadius % 3) + 1);
                _clearArmed = false;
                gUiSoundService.Play(UiSound::ScrollTick);
                return true;
            case 6:
                if (_hasUndo)
                {
                    memcpy(_canvas.get(), _undoCanvas.get(), CANVAS_BYTES);
                    _hasUndo = false;
                    _dirty = true;
                    _pageUsed[_currentPage] = HasNonEmptyPixels();
                    _clearArmed = false;
                    gUiSoundService.Play(UiSound::Cancel);
                    return true;
                }
                return false;
            case 7:
                if (!_clearArmed)
                {
                    _clearArmed = true;
                    gUiSoundService.Play(UiSound::ScrollTick);
                }
                else
                {
                    memcpy(_undoCanvas.get(), _canvas.get(), CANVAS_BYTES);
                    _hasUndo = true;
                    memset(_canvas.get(), 0, CANVAS_BYTES);
                    _dirty = true;
                    _pageUsed[_currentPage] = false;
                    _clearArmed = false;
                    gUiSoundService.Play(UiSound::Cancel);
                }
                return true;
            case 8:
                SwitchPage(_currentPage - 1);
                return true;
            case 9:
                SwitchPage(_currentPage + 1);
                return true;
            case 10:
                SavePageIfDirty();
                gUiSoundService.Play(UiSound::Confirm);
                Exit();
                return true;
        }
    }
    return false;
}

void GameNotesProcess::Run()
{
    _topBackBuf = std::make_unique_for_overwrite<u16[]>(256 * 192);
    _bottomBackBuf = std::make_unique_for_overwrite<u16[]>(256 * 192);
    _canvas = std::make_unique_for_overwrite<u8[]>(CANVAS_BYTES);
    _undoCanvas = std::make_unique_for_overwrite<u8[]>(CANVAS_BYTES);

    const char* target = ViewerRequest::GetTargetPath();
    if (target && target[0] != 0)
        StringUtil::Copy(_contextTitle, target, sizeof(_contextTitle));
    else
        StringUtil::Copy(_contextTitle, "Quick Sketchpad", sizeof(_contextTitle));

    BuildPalette();
    ScanExistingPages();
    LoadPage(_currentPage);

    RenderTopScreen();
    RenderBottomScreen();

    DualScreenBitmapDisplay display;
    display.Initialize(_topBackBuf.get(), _bottomBackBuf.get());
    gUiSoundService.Play(UiSound::DrawerSlide);

    while (!_exit)
    {
        VBlank::Wait();
        _inputProvider.Sample();
        _inputRepeater.Update();

        bool redrawTop = false;
        bool redrawBottom = false;

        if (_inputRepeater.Triggered(InputKey::B) || _inputRepeater.Triggered(InputKey::Start))
        {
            SavePageIfDirty();
            gUiSoundService.Play(UiSound::Cancel);
            Exit();
            break;
        }
        if (_inputRepeater.Triggered(InputKey::L) || _inputRepeater.Triggered(InputKey::DpadLeft))
        {
            SwitchPage(_currentPage - 1);
            redrawTop = true;
            redrawBottom = true;
        }
        else if (_inputRepeater.Triggered(InputKey::R) || _inputRepeater.Triggered(InputKey::DpadRight))
        {
            SwitchPage(_currentPage + 1);
            redrawTop = true;
            redrawBottom = true;
        }
        if (_inputRepeater.Triggered(InputKey::X))
        {
            _brushRadius = static_cast<u8>((_brushRadius % 3) + 1);
            gUiSoundService.Play(UiSound::ScrollTick);
            redrawBottom = true;
        }
        if (_inputRepeater.Triggered(InputKey::Y) && _hasUndo)
        {
            memcpy(_canvas.get(), _undoCanvas.get(), CANVAS_BYTES);
            _hasUndo = false;
            _dirty = true;
            _pageUsed[_currentPage] = HasNonEmptyPixels();
            gUiSoundService.Play(UiSound::Cancel);
            redrawTop = true;
            redrawBottom = true;
        }

        Point pt;
        if (_inputRepeater.Triggered(InputKey::Touch) && _inputRepeater.GetCurrentTouchPoint(pt))
        {
            if (pt.y < TOOLBAR_H)
            {
                if (HandleToolbarTap(pt.x, pt.y))
                {
                    redrawTop = true;
                    redrawBottom = true;
                }
            }
            else
            {
                memcpy(_undoCanvas.get(), _canvas.get(), CANVAS_BYTES);
                _hasUndo = true;
                _clearArmed = false;
                _drawing = true;
                _lastPenX = pt.x;
                _lastPenY = pt.y - TOOLBAR_H;
                u8 ink = _eraser ? 0 : _activePen;
                DrawBrushDot(_lastPenX, _lastPenY, _eraser ? (_brushRadius + 2) : _brushRadius, ink);
                if (!_dirty)
                    redrawTop = true;
                _dirty = true;
                _pageUsed[_currentPage] = HasNonEmptyPixels();
                redrawBottom = true;
            }
        }
        else if (_drawing && _inputRepeater.Current(InputKey::Touch) && _inputRepeater.GetCurrentTouchPoint(pt))
        {
            int cx = pt.x;
            int cy = std::clamp(pt.y - TOOLBAR_H, 0, CANVAS_H - 1);
            if (cx != _lastPenX || cy != _lastPenY)
            {
                u8 ink = _eraser ? 0 : _activePen;
                DrawBrushLine(_lastPenX, _lastPenY, cx, cy, _eraser ? (_brushRadius + 2) : _brushRadius, ink);
                _lastPenX = cx;
                _lastPenY = cy;
                _dirty = true;
                redrawBottom = true;
            }
        }
        else if (_inputRepeater.Released(InputKey::Touch))
        {
            if (_drawing)
            {
                _drawing = false;
                _pageUsed[_currentPage] = HasNonEmptyPixels();
                redrawTop = true;
            }
        }

        if (_exit)
            break;

        if (redrawTop)
            RenderTopScreen();
        if (redrawBottom)
            RenderBottomScreen();
        if (redrawTop || redrawBottom)
            display.Present(_topBackBuf.get(), _bottomBackBuf.get());
    }

    display.FadeOut();
    gProcessManager.Goto<App>();
}

void GameNotesProcess::Exit()
{
    _exit = true;
}
