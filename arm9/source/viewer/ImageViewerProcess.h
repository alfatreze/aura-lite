#pragma once
#include <memory>
#include <vector>
#include "core/String.h"
#include "gui/input/InputRepeater.h"
#include "gui/input/PadInputSource.h"
#include "gui/input/SampledInputProvider.h"
#include "gui/input/TouchInputSource.h"
#include "services/process/IProcess.h"
#include "services/settings/IAppSettingsService.h"

/// @brief Built-in .bmp image viewer with Top-Screen fit preview and
///        Bottom-Screen interactive stylus pan + Fit / 1x / 2x zoom + L/R folder stepping.
class alignas(32) ImageViewerProcess : public IProcess
{
public:
    explicit ImageViewerProcess(IAppSettingsService& appSettingsService);

    void Run() override;
    void Exit() override;

private:
    struct Palette
    {
        bool darkMode;
        u8 accR;
        u8 accG;
        u8 accB;
        u16 bg;
        u16 bar;
        u16 glass;
        u16 border;
        u16 text;
        u16 accent;
        u16 onAccent;
        u16 muted;
    };

    IAppSettingsService& _appSettingsService;
    Palette _pal{};
    PadInputSource _keyInputSource;
    TouchInputSource _touchInputSource;
    SampledInputProvider _inputProvider;
    InputRepeater _inputRepeater;

    std::unique_ptr<u16[]> _imagePixels;
    u32 _imgW = 0;
    u32 _imgH = 0;
    u32 _origW = 0;
    u32 _origH = 0;
    bool _loadOk = false;

    std::unique_ptr<u16[]> _topBackBuf;
    std::unique_ptr<u16[]> _bottomBackBuf;

    std::vector<String<char, 256>> _siblingBmps;
    int _siblingIndex = -1;

    u8 _zoomMode = 0; // 0 = Fit, 1 = 1:1, 2 = 2x
    int _panX = 0;
    int _panY = 0;
    bool _penDown = false;
    bool _dragged = false;
    int _penDownX = 0;
    int _penDownY = 0;
    int _lastTouchX = 0;
    int _lastTouchY = 0;
    bool _dirty = true;
    bool _hudVisible = true;
    volatile bool _exit = false;

    void ScanSiblingBmps(const char* currentPath);
    bool LoadBmp(const char* path);
    void ClampPan();
    void RenderTopScreen();
    void RenderBottomScreen();
    void DrawScaledViewport(u16* dst, int dstY0, int dstH, int zoomMode, int panX, int panY, bool fillBar) const;
};
