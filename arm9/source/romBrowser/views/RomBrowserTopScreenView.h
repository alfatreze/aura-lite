#pragma once
#include "core/SharedPtr.h"
#include "gui/views/ViewContainer.h"
#include "BannerView.h"
#include "gui/views/Label2DView.h"
#include "gui/views/LabelView.h"
#include "../FileType/FileIcon.h"
#include "../DisplayMode/RomBrowserDisplayMode.h"
#include "rtcIpc.h"

class RomBrowserViewModel;
class IRomBrowserViewFactory;
class IFontRepository;
struct MaterialColorScheme;

class RomBrowserTopScreenView : public ViewContainer
{
    SHARED_ONLY(RomBrowserTopScreenView)

public:
    void InitVram(const VramContext& vramContext) override;
    void Update() override;
    void Draw(GraphicsContext& graphicsContext) override;
    void VBlank() override;

    Rectangle GetBounds() const override
    {
        return Rectangle(0, 0, 256, 192);
    }

private:
    SharedPtr<RomBrowserViewModel> _viewModel;
    const IThemeFileIconFactory* _themeFileIconFactory;
    SharedPtr<BannerView> _fileInfoView;
    SharedPtr<Label2DView> _pathHudLabel;
    SharedPtr<Label2DView> _clockHudLabel;
    const MaterialColorScheme* _materialColorScheme;
    std::unique_ptr<FileIcon> _selectedFileIcon;
    SharedPtr<FileCover> _selectedFileCover;
    int _lastSelectedItem = -1;
    bool _coverGraphicsUploaded = true;
    bool _iconGraphicsUploaded = true;
    bool _showCover;
    Point _coverPosition;
    rtc_datetime_t _lastDateTime { };
    u8 _lastBatteryRaw = 0xFF;
    u16 _hudClockCounter = 0;
    u16 _hudBattCounter = 0;
    int _lastHudItem = -2;
    u32 _lastHudCount = 0xFFFFFFFF;
    u8 _calDayRendered = 0;
    u8 _calMonthRendered = 0;
    u8 _calYearRendered = 0;
    bool _calendarUploaded = false;
    bool _calendarReady = false;
    bool _showingToast = false;
    u16 _coverAnimFrame = 0;
    u8 _coverPopFrames = 0;
    u32 _batteryVramOffset = 0;
    vu16* _batteryVramAddr = nullptr;
    bool _batteryGraphicsDirty = true;
    char _lastPathHudText[48] = "";
    std::unique_ptr<u8[]> _pendingCalendarBitmap;
    u16 _pendingCalendarPalette[256] alignas(32) { };

    RomBrowserTopScreenView(
        SharedPtr<RomBrowserViewModel> viewModel,
        const RomBrowserDisplayMode* displayMode,
        const IThemeFileIconFactory* themeFileIconFactory,
        const IRomBrowserViewFactory* romBrowserViewFactory,
        const MaterialColorScheme* materialColorScheme,
        const IFontRepository* fontRepository);

    void UpdateHudLabels(bool forceRead);
    void PrepareCalendarBuffer();
    void UploadBatteryIconGraphics() const;
};
