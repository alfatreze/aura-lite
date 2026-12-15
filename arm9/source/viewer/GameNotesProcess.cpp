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
        { 0,   4,  21 }, // Ink
        { 1,  24,  41 }, // Sakura
        { 2,  44,  61 }, // Cobalt
        { 3,  64,  81 }, // Matcha
        { 4,  86, 113 }, // Eraser
        { 5, 117, 142 }, // Size
        { 6, 146, 175 }, // Clear
        { 7, 179, 198 }, // Prev page
        { 8, 201, 220 }, // Next page
        { 9, 224, 252 }, // Save & OK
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

    if (darkMode)
    {
        _pal.paper = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(22, 18, 28));
        _pal.ruleLine = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(38, 30, 48));
        _pal.barBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(34, 24, 42));
        _pal.cardBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(30, 22, 38));
        _pal.border = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(64, 48, 78));
        _pal.text = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(246, 236, 242));
        _pal.muted = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(168, 146, 168));
        _pal.pen[1] = _pal.text;
    }
    else
    {
        _pal.paper = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(252, 248, 244));
        _pal.ruleLine = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(226, 214, 222));
        _pal.barBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(240, 224, 234));
        _pal.cardBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(246, 234, 240));
        _pal.border = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(208, 182, 198));
        _pal.text = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(42, 32, 38));
        _pal.muted = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(126, 104, 118));
        _pal.pen[1] = _pal.text;
    }
    _pal.accent = BitmapCanvas::ToDs16(primary);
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
    BitmapCanvas::Clear(buf, _pal.paper);

    // Header banner
    BitmapCanvas::FillRect(buf, 0, 0, 256, 22, _pal.barBg);
    BitmapCanvas::FillRect(buf, 0, 22, 256, 1, _pal.border);
    BitmapCanvas::DrawText(buf, 8, 7, "SAKURA GAME NOTES", 20, _pal.accent);

    char pageStr[16];
    mini_snprintf(pageStr, sizeof(pageStr), "Page %02d/%02d", _currentPage + 1, PAGE_COUNT);
    BitmapCanvas::DrawText(buf, 186, 7, pageStr, 12, _pal.text);

    // Context card
    BitmapCanvas::FillRect(buf, 8, 32, 240, 42, _pal.cardBg);
    BitmapCanvas::FillRect(buf, 8, 32, 3, 42, _pal.accent);
    BitmapCanvas::DrawText(buf, 16, 38, "ACTIVE CONTEXT", 18, _pal.muted);
    BitmapCanvas::DrawText(buf, 16, 52, _contextTitle, 36, _pal.text);

    const char* status = _dirty ? "Unsaved edits" : (_pageUsed[_currentPage] ? "Saved" : "Blank page");
    BitmapCanvas::DrawText(buf, 16, 64, status, 24, _dirty ? _pal.accent : _pal.muted);

    // 16-page thumbnail strip (2 rows of 8)
    BitmapCanvas::DrawText(buf, 8, 84, "NOTEBOOK PAGES (1-16)", 24, _pal.muted);
    for (int i = 0; i < PAGE_COUNT; ++i)
    {
        int col = i & 7;
        int row = i >> 3;
        int bx = 8 + col * 30;
        int by = 96 + row * 24;
        bool active = (i == _currentPage);
        u16 boxBg = active ? _pal.accent : _pal.cardBg;
        u16 numFg = active ? _pal.paper : (_pageUsed[i] ? _pal.text : _pal.muted);

        BitmapCanvas::FillRect(buf, bx, by, 26, 20, _pal.border);
        BitmapCanvas::FillRect(buf, bx + 1, by + 1, 24, 18, boxBg);

        char numBuf[4];
        mini_snprintf(numBuf, sizeof(numBuf), "%02d", i + 1);
        BitmapCanvas::DrawText(buf, bx + 6, by + 5, numBuf, 3, numFg);
        if (_pageUsed[i])
        {
            BitmapCanvas::FillRect(buf, bx + 10, by + 14, 6, 2, active ? _pal.paper : _pal.accent);
        }
    }

    // Controls footer card
    BitmapCanvas::FillRect(buf, 8, 150, 240, 34, _pal.cardBg);
    BitmapCanvas::DrawText(buf, 14, 156, "Stylus: Sketch   L/R: Switch Page", 38, _pal.text);
    BitmapCanvas::DrawText(buf, 14, 169, "Y: Undo  X: Size  B/START: Save&Exit", 38, _pal.muted);

    DC_FlushRange(buf, 256 * 192 * 2);
}

void GameNotesProcess::RenderBottomScreen()
{
    u16* buf = _bottomBackBuf.get();

    // Top toolbar (y = 0..23)
    BitmapCanvas::FillRect(buf, 0, 0, 256, TOOLBAR_H - 1, _pal.barBg);
    BitmapCanvas::FillRect(buf, 0, TOOLBAR_H - 1, 256, 1, _pal.border);

    // 4 color swatches
    for (int i = 0; i < 4; ++i)
    {
        const auto& btn = TOOLBAR_BUTTONS[i];
        bool selected = (!_eraser && _activePen == static_cast<u8>(i + 1));
        u16 frame = selected ? _pal.accent : _pal.border;
        BitmapCanvas::FillRect(buf, btn.x0, 3, btn.x1 - btn.x0 + 1, 17, frame);
        BitmapCanvas::FillRect(buf, btn.x0 + 2, 5, btn.x1 - btn.x0 - 3, 13, _pal.pen[i + 1]);
    }

    auto drawBtn = [&] (int btnIdx, const char* label, bool active, bool danger)
    {
        const auto& b = TOOLBAR_BUTTONS[btnIdx];
        int w = b.x1 - b.x0 + 1;
        u16 bg = active ? _pal.accent : (danger ? _pal.pen[2] : _pal.cardBg);
        u16 fg = (active || danger) ? _pal.paper : _pal.text;
        BitmapCanvas::FillRect(buf, b.x0, 3, w, 17, _pal.border);
        BitmapCanvas::FillRect(buf, b.x0 + 1, 4, w - 2, 15, bg);
        int textLen = static_cast<int>(strlen(label));
        int tx = b.x0 + std::max(2, (w - textLen * 6) / 2);
        BitmapCanvas::DrawText(buf, tx, 8, label, 5, fg);
    };

    char sizeStr[4];
    mini_snprintf(sizeStr, sizeof(sizeStr), "S%u", _brushRadius);
    drawBtn(4, "ERS", _eraser, false);
    drawBtn(5, sizeStr, false, false);
    drawBtn(6, _clearArmed ? "Y?" : "CLR", false, _clearArmed);
    drawBtn(7, "<", false, false);
    drawBtn(8, ">", false, false);
    drawBtn(9, "OK", false, false);

    // Blit 4bpp canvas onto bottom screen y = 24..191 with subtle ruled paper lines
    const u8* src = _canvas.get();
    for (int y = 0; y < CANVAS_H; ++y)
    {
        u16 bg = ((y & 15) == 15) ? _pal.ruleLine : _pal.paper;
        u16* dstRow = buf + (TOOLBAR_H + y) * CANVAS_W;
        const u8* srcRow = src + y * CANVAS_STRIDE;
        for (int xb = 0; xb < CANVAS_STRIDE; ++xb)
        {
            u8 packed = srcRow[xb];
            u8 p0 = (packed >> 4) & 0x0Fu;
            u8 p1 = packed & 0x0Fu;
            dstRow[xb * 2] = (p0 >= 1 && p0 <= 4) ? _pal.pen[p0] : bg;
            dstRow[xb * 2 + 1] = (p1 >= 1 && p1 <= 4) ? _pal.pen[p1] : bg;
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
            case 7:
                SwitchPage(_currentPage - 1);
                return true;
            case 8:
                SwitchPage(_currentPage + 1);
                return true;
            case 9:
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
