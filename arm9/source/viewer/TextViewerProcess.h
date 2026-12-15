#pragma once
#include <memory>
#include <vector>
#include "animation/KineticScroller.h"
#include "gui/input/InputRepeater.h"
#include "gui/input/PadInputSource.h"
#include "gui/input/SampledInputProvider.h"
#include "gui/input/TouchInputSource.h"
#include "services/process/IProcess.h"

/// @brief Built-in M3 Sakura-inspired dual-screen .txt / walkthrough reader
///        with 60 fps kinetic stylus drag scrolling and Twilight/Sepia/Daylight themes.
class alignas(32) TextViewerProcess : public IProcess
{
public:
    TextViewerProcess();

    void Run() override;
    void Exit() override;

private:
    struct LineSpan
    {
        u32 offset;
        u16 length;
    };

    PadInputSource _keyInputSource;
    TouchInputSource _touchInputSource;
    SampledInputProvider _inputProvider;
    InputRepeater _inputRepeater;

    std::unique_ptr<char[]> _textData;
    u32 _textLength = 0;
    std::vector<LineSpan> _lines;

    std::unique_ptr<u16[]> _topBackBuf;
    std::unique_ptr<u16[]> _bottomBackBuf;

    KineticScroller _scroller;
    int _lastScrollY = -9999;
    int _lastThemeIdx = -1;
    u8 _readerTheme = 0; // 0 = Twilight, 1 = Sepia, 2 = Daylight
    bool _penDown = false;
    bool _dragged = false;
    int _penDownX = 0;
    int _penDownY = 0;
    volatile bool _exit = false;

    void LoadTextFile(const char* path);
    void BuildWrappedLines();
    int GetMaxScrollPx() const;
    void RenderFrame();
    void DrawScreenLines(u16* buf, int startY, int firstLineIdx, int lineCount, u16 bgColor, u16 fgColor) const;
};
