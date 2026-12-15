#pragma once
#include <array>
#include <memory>
#include "gui/input/InputRepeater.h"
#include "gui/input/PadInputSource.h"
#include "gui/input/SampledInputProvider.h"
#include "gui/input/TouchInputSource.h"
#include "services/process/IProcess.h"
#include "services/settings/IAppSettingsService.h"

/// @brief Nintendo 3DS HOME Menu-inspired dual-screen Game Notes stylus sketchpad
///        with 16 persistent 4bpp BMP pages in /_pico/notes/, undo support, and ink swatches.
class alignas(32) GameNotesProcess : public IProcess
{
public:
    explicit GameNotesProcess(IAppSettingsService& appSettingsService);

    void Run() override;
    void Exit() override;

private:
    static constexpr int PAGE_COUNT = 16;
    static constexpr int TOOLBAR_H = 24;
    static constexpr int CANVAS_W = 256;
    static constexpr int CANVAS_H = 192 - TOOLBAR_H; // 168
    static constexpr int CANVAS_STRIDE = CANVAS_W / 2; // 128 bytes/row
    static constexpr u32 CANVAS_BYTES = CANVAS_STRIDE * CANVAS_H; // 21,504 bytes

    struct Palette
    {
        bool darkMode;
        u8 accR;
        u8 accG;
        u8 accB;
        u16 paper;
        u16 ruleLine;
        u16 barBg;
        u16 cardBg;
        u16 border;
        u16 glass;
        u16 text;
        u16 muted;
        u16 accent;
        u16 onAccent;
        u16 pen[5]; // 0 = unused/paper, 1 = ink, 2 = sakura, 3 = cobalt, 4 = matcha
    };

    IAppSettingsService& _appSettingsService;
    PadInputSource _keyInputSource;
    TouchInputSource _touchInputSource;
    SampledInputProvider _inputProvider;
    InputRepeater _inputRepeater;

    std::unique_ptr<u16[]> _topBackBuf;
    std::unique_ptr<u16[]> _bottomBackBuf;
    std::unique_ptr<u8[]> _canvas;
    std::unique_ptr<u8[]> _undoCanvas;

    Palette _pal { };
    std::array<bool, PAGE_COUNT> _pageUsed { };
    char _contextTitle[44] = "";

    int _currentPage = 0;
    u8 _activePen = 1; // 1..4 (color), 0 when _eraser == true
    bool _eraser = false;
    u8 _brushRadius = 1; // 1..3
    bool _dirty = false;
    bool _hasUndo = false;
    bool _clearArmed = false;

    bool _drawing = false;
    int _lastPenX = 0;
    int _lastPenY = 0;
    volatile bool _exit = false;

    void BuildPalette();
    void ScanExistingPages();
    bool HasNonEmptyPixels() const;
    bool LoadPage(int pageIdx);
    bool SavePageIfDirty();
    void SwitchPage(int nextPage);

    void SetCanvasPixel(int x, int y, u8 idx);
    void DrawBrushDot(int cx, int cy, int r, u8 idx);
    void DrawBrushLine(int x0, int y0, int x1, int y1, int r, u8 idx);

    void RenderTopScreen();
    void RenderBottomScreen();
    bool HandleToolbarTap(int x, int y);
};
