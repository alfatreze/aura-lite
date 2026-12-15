#include "common.h"
#include <algorithm>
#include <memory>
#include <string.h>
#include <nds/arm9/cache.h>
#include <libtwl/mem/memVram.h>
#include <libtwl/dma/dmaNitro.h>
#include <libtwl/gfx/gfx.h>
#include <libtwl/gfx/gfxBackground.h>
#include <libtwl/gfx/gfxPalette.h>
#include <libtwl/gfx/gfxWindow.h>
#include "../viewModels/RomBrowserViewModel.h"
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "core/math/ColorConverter.h"
#include "gui/Alignment.h"
#include "gui/GraphicsContext.h"
#include "gui/IVramManager.h"
#include "themes/IFontRepository.h"
#include "themes/material/MaterialColorScheme.h"
#include "../FileType/FileCover.h"
#include "../Theme/IRomBrowserViewFactory.h"
#include "../Theme/IThemeFileIconFactory.h"
#include "systemIpc.h"
#include "MiniCalendarRenderer.h"
#include "RomBrowserTopScreenView.h"

RomBrowserTopScreenView::RomBrowserTopScreenView(
    SharedPtr<RomBrowserViewModel> viewModel,
    const RomBrowserDisplayMode* displayMode,
    const IThemeFileIconFactory* themeFileIconFactory,
    const IRomBrowserViewFactory* romBrowserViewFactory,
    const MaterialColorScheme* materialColorScheme,
    const IFontRepository* fontRepository)
    : _viewModel(std::move(viewModel))
    , _themeFileIconFactory(themeFileIconFactory)
    , _fileInfoView(romBrowserViewFactory->CreateFileInfoView())
    , _pathHudLabel(Label2DView::CreateShared(124, 16, 128, fontRepository->GetFont(FontType::Medium7_5)))
    , _clockHudLabel(Label2DView::CreateShared(118, 16, 40, fontRepository->GetFont(FontType::Medium7_5)))
    , _materialColorScheme(materialColorScheme)
    , _showCover(displayMode->ShowCoverOnTopScreen())
    , _coverPosition(romBrowserViewFactory->GetTopCoverPosition())
{
    _pathHudLabel->SetPosition(8, 3);
    _pathHudLabel->SetEllipsisStyle(LabelView::EllipsisStyle::Ellipsis);
    _clockHudLabel->SetPosition(130, 3);
    _clockHudLabel->SetHorizontalAlignment(Alignment::End);

    AddChildTail(_pathHudLabel.GetPointer());
    AddChildTail(_clockHudLabel.GetPointer());
    AddChildTail(_fileInfoView.GetPointer());

    const auto* controller = _viewModel->GetRomBrowserController();
    const char* sq = controller ? controller->GetSearchQuery() : nullptr;
    if (sq && sq[0] != 0)
    {
        char findBuf[48];
        mini_snprintf(findBuf, sizeof(findBuf), "Find: %s", sq);
        _pathHudLabel->SetText(findBuf);
    }
    else
    {
        _pathHudLabel->SetText(controller ? controller->GetCurrentFolderPath() : "/");
    }
    UpdateHudLabels(true);
}

void RomBrowserTopScreenView::InitVram(const VramContext& vramContext)
{
    ViewContainer::InitVram(vramContext);
    int tileIndex = 0;
    vu16* mapPtr = (vu16*)((u8*)GFX_BG_SUB + 0x3800);
    for (int y = 0; y < 12; y++)
    {
        for (int x = 0; x < 14; x++)
        {
            *mapPtr++ = tileIndex;
            tileIndex++;
        }
        mapPtr += 2;
    }
}

void RomBrowserTopScreenView::Update()
{
    int selectedItem = _viewModel->GetSelectedItem();
    if (selectedItem != _lastSelectedItem && selectedItem >= 0)
    {
        auto& fileInfoManager = _viewModel->GetFileInfoManager();
        if (fileInfoManager.IsFileInfoLoaded(selectedItem))
        {
            const auto& item = fileInfoManager.GetItem(selectedItem);
            auto info = fileInfoManager.GetInternalFileInfo(selectedItem);
            const auto* controller = _viewModel->GetRomBrowserController();
            bool isGiftWrapped = controller && controller->IsGameGiftWrapped(item);

            std::unique_ptr<FileIcon> giftIcon = isGiftWrapped ? _themeFileIconFactory->CreateGiftIcon() : nullptr;
            if (isGiftWrapped && giftIcon)
            {
                _selectedFileIcon = std::move(giftIcon);
                _selectedFileIcon->SetAnimFrame(_viewModel->GetIconFrameCounter());
                _iconGraphicsUploaded = false;
                _fileInfoView->SetIcon(std::move(_selectedFileIcon));
                _fileInfoView->SetGameTitleAsync(_viewModel->GetBgTaskQueue(), u"New Gift!");
                _fileInfoView->SetFileNameAsync(_viewModel->GetBgTaskQueue(), "Press A or Tap to Unwrap", false);
                _lastSelectedItem = selectedItem;
                _selectedFileCover.Reset();
                _calendarUploaded = false;
            }
            else
            {
                bool fileNameAsTitle = true;
                const char16_t* gameTitle = info ? info->GetGameTitle() : nullptr;
                if (gameTitle && gameTitle[0] != 0)
                {
                    _fileInfoView->SetGameTitleAsync(_viewModel->GetBgTaskQueue(), gameTitle);
                    fileNameAsTitle = false;
                }

                _selectedFileIcon = info ? info->CreateGameIcon() : nullptr;
                if (!_selectedFileIcon)
                {
                    _selectedFileIcon = item.GetFileType()->CreateFileIcon("", _themeFileIconFactory);
                }
                if (_selectedFileIcon)
                {
                    _selectedFileIcon->SetAnimFrame(_viewModel->GetIconFrameCounter());
                    _iconGraphicsUploaded = false;
                }
                _fileInfoView->SetIcon(std::move(_selectedFileIcon));

                bool cleanNames = controller && controller->GetAppSettings().cleanFilenames
                    && item.GetFileType()->GetClassification() != FileTypeClassification::Folder;
                if (fileNameAsTitle && cleanNames)
                {
                    char cleanName[128];
                    StringUtil::CleanRomDisplayName(cleanName, item.GetFileName(), sizeof(cleanName));
                    _fileInfoView->SetFileNameAsync(_viewModel->GetBgTaskQueue(), cleanName, true);
                }
                else
                {
                    _fileInfoView->SetFileNameAsync(_viewModel->GetBgTaskQueue(), item.GetFileName(), fileNameAsTitle);
                }

                _lastSelectedItem = selectedItem;
                _coverPopFrames = 12;

                auto cover = fileInfoManager.GetFileCover(selectedItem);
                if (cover.IsValid())
                {
                    _selectedFileCover = std::move(cover);
                    _coverGraphicsUploaded = false;
                    if (!_selectedFileCover->IsActualCover())
                    {
                        _calendarUploaded = false;
                    }
                }
                else
                {
                    _selectedFileCover.Reset();
                    _calendarUploaded = false;
                }
            }
        }
    }
    UpdateHudLabels(false);

    _coverAnimFrame++;
    if (_coverPopFrames > 0)
        _coverPopFrames--;

    if (_calendarUploaded && _pendingCalendarBitmap)
    {
        _pendingCalendarBitmap.reset();
    }

    bool hasActualCover = _selectedFileCover.IsValid() && _selectedFileCover->IsActualCover();
    const auto* ctrl = _viewModel->GetRomBrowserController();
    bool showCalendar = _showCover && !hasActualCover &&
        (!ctrl || ctrl->GetAppSettings().showCalendar);
    if (showCalendar && !_calendarUploaded && !_calendarReady)
    {
        PrepareCalendarBuffer();
    }

    ViewContainer::Update();
}

void RomBrowserTopScreenView::Draw(GraphicsContext& graphicsContext)
{
    if (_materialColorScheme)
    {
        _pathHudLabel->SetBackgroundColor(_materialColorScheme->inverseOnSurface);
        _pathHudLabel->SetForegroundColor(_showingToast
            ? _materialColorScheme->primary
            : _materialColorScheme->onSurfaceVariant);
        _clockHudLabel->SetBackgroundColor(_materialColorScheme->inverseOnSurface);
        _clockHudLabel->SetForegroundColor(_materialColorScheme->primary);
    }
    ViewContainer::Draw(graphicsContext);
}

void RomBrowserTopScreenView::UpdateHudLabels(bool forceRead)
{
    const auto* controller = _viewModel->GetRomBrowserController();
    const char* toast = controller ? controller->GetActiveToast() : "";
    bool hasToast = toast && toast[0] != 0;
    const char* sq = controller ? controller->GetSearchQuery() : nullptr;

    char desiredPath[48];
    if (hasToast)
        StringUtil::Copy(desiredPath, toast, sizeof(desiredPath));
    else if (sq && sq[0] != 0)
        mini_snprintf(desiredPath, sizeof(desiredPath), "Find: %s", sq);
    else
        StringUtil::Copy(desiredPath, controller ? controller->GetCurrentFolderPath() : "/", sizeof(desiredPath));

    if (forceRead || hasToast != _showingToast || strcmp(desiredPath, _lastPathHudText) != 0)
    {
        _showingToast = hasToast;
        StringUtil::Copy(_lastPathHudText, desiredPath, sizeof(_lastPathHudText));
        _pathHudLabel->SetText(_lastPathHudText);
    }

    bool hudChanged = false;

    if (forceRead || _hudClockCounter == 0)
    {
        rtc_datetime_t dt { };
        rtc_readDateTime(&dt);
        if (forceRead ||
            dt.time.hour != _lastDateTime.time.hour ||
            dt.time.minute != _lastDateTime.time.minute ||
            dt.date.monthDay != _lastDateTime.date.monthDay ||
            dt.date.month != _lastDateTime.date.month ||
            dt.date.year != _lastDateTime.date.year)
        {
            if (dt.date.monthDay != _calDayRendered ||
                dt.date.month != _calMonthRendered ||
                dt.date.year != _calYearRendered)
            {
                _calendarUploaded = false;
            }
            _lastDateTime = dt;
            hudChanged = true;
        }
        _hudClockCounter = 30;
    }
    else
    {
        _hudClockCounter--;
    }

    if (forceRead || _hudBattCounter == 0)
    {
        u8 batt = sys_getBatteryStatus();
        if (batt != _lastBatteryRaw)
        {
            _lastBatteryRaw = batt;
            hudChanged = true;
        }
        _hudBattCounter = 300;
    }
    else
    {
        _hudBattCounter--;
    }

    int sel = _viewModel->GetSelectedItem();
    u32 count = _viewModel->GetFileInfoManager().GetItemCount();
    if (hudChanged || sel != _lastHudItem || count != _lastHudCount)
    {
        _lastHudItem = sel;
        _lastHudCount = count;

        bool charging = (_lastBatteryRaw & 0x80) != 0;
        u8 level = _lastBatteryRaw & 0x07;
        char battStr[8];
        if (charging)
            StringUtil::Copy(battStr, "CHG", sizeof(battStr));
        else if (level <= 1)
            StringUtil::Copy(battStr, "LOW", sizeof(battStr));
        else
            mini_snprintf(battStr, sizeof(battStr), "B%u", level);

        char hudBuf[40];
        if (count > 0 && sel >= 0)
        {
            mini_snprintf(hudBuf, sizeof(hudBuf), "%d/%u %02u:%02u %s",
                sel + 1, count, _lastDateTime.time.hour, _lastDateTime.time.minute, battStr);
        }
        else
        {
            mini_snprintf(hudBuf, sizeof(hudBuf), "%02u:%02u %s",
                _lastDateTime.time.hour, _lastDateTime.time.minute, battStr);
        }
        _clockHudLabel->SetText(hudBuf);
    }
}

void RomBrowserTopScreenView::PrepareCalendarBuffer()
{
    if (!_materialColorScheme)
        return;

    auto calBuf = std::make_unique_for_overwrite<u8[]>(MiniCalendarRenderer::STRIDE * MiniCalendarRenderer::HEIGHT);
    MiniCalendarRenderer::Render(_lastDateTime, *_materialColorScheme, calBuf.get(), _pendingCalendarPalette);

    _pendingCalendarBitmap = std::move(calBuf);
    _calDayRendered = _lastDateTime.date.monthDay;
    _calMonthRendered = _lastDateTime.date.month;
    _calYearRendered = _lastDateTime.date.year;
    _calendarReady = true;
}

void RomBrowserTopScreenView::VBlank()
{
    ViewContainer::VBlank();

    bool hasActualCover = _selectedFileCover.IsValid() && _selectedFileCover->IsActualCover();
    const auto* controller = _viewModel->GetRomBrowserController();
    bool showCalendar = _showCover && !hasActualCover &&
        (!controller || controller->GetAppSettings().showCalendar);

    if (!_coverGraphicsUploaded && _selectedFileCover.IsValid())
    {
        if (_showCover && hasActualCover)
        {
            _selectedFileCover->Upload2DCoverBitmap((u8*)GFX_BG_SUB + 0x4000);
            mem_setVramHMapping(MEM_VRAM_H_LCDC);
            _selectedFileCover->Upload2DCoverPalette((void*)0x0689E000);
            GFX_PLTT_BG_SUB[0] = *(vu16*)0x0689E000;
            mem_setVramHMapping(MEM_VRAM_H_SUB_BG_EXT_PLTT_SLOT_0123);
        }
        _coverGraphicsUploaded = true;
    }

    if (showCalendar && _calendarReady && _pendingCalendarBitmap && _materialColorScheme)
    {
        cover_bitmapToTiledCopy(_pendingCalendarBitmap.get(), (u8*)GFX_BG_SUB + 0x4000);
        mem_setVramHMapping(MEM_VRAM_H_LCDC);
        dma_ntrCopy32(3, _pendingCalendarPalette, (void*)0x0689E000, sizeof(_pendingCalendarPalette));
        GFX_PLTT_BG_SUB[0] = ColorConverter::ToGBGR565(_materialColorScheme->inverseOnSurface);
        mem_setVramHMapping(MEM_VRAM_H_SUB_BG_EXT_PLTT_SLOT_0123);
        _calendarUploaded = true;
        _calendarReady = false;
    }

    int x0 = std::clamp(_coverPosition.x, 0, 256);
    int x1 = std::clamp(_coverPosition.x + 106, 0, 256);
    int y0 = std::clamp(_coverPosition.y, 0, 192);
    int y1 = std::clamp(_coverPosition.y + 96, 0, 192);
    if (!_showCover || (!hasActualCover && !showCalendar) || x0 >= x1 || y0 >= y1)
    {
        REG_DISPCNT_SUB &= ~(((1 << 3) | (1 << 5)) << 8);
    }
    else
    {
        // 3DS-style pop-in scale + gentle floating hover & subtle tilt
        s32 invScale = 256;
        if (_coverPopFrames > 0)
        {
            if (hasActualCover)
            {
                static constexpr s16 POP_INV_SCALE[13] = {
                    256, 254, 252, 248, 250, 254, 260, 268, 276, 284, 290, 294, 296
                };
                invScale = POP_INV_SCALE[std::min<u8>(_coverPopFrames, 12)];
            }
            else
            {
                invScale = 256 + static_cast<s32>(_coverPopFrames);
            }
        }

        int floatY = 0;
        s32 sinTilt = 0;
        if (hasActualCover)
        {
            floatY = (gSinTable.Sin(static_cast<u16>(_coverAnimFrame * 420)).GetRawValue() * 3) >> 13;
            sinTilt = (gSinTable.Sin(static_cast<u16>(_coverAnimFrame * 260)).GetRawValue() * 7) >> 12;
        }

        const s32 pa = (256 * invScale) >> 8;
        const s32 pb = (sinTilt * invScale) >> 8;
        const s32 pc = (sinTilt * invScale) >> 8;
        const s32 pd = (-256 * invScale) >> 8;
        const int cx = _coverPosition.x + 53;
        const int cy = _coverPosition.y + 48 + floatY;

        REG_BG3PA_SUB = static_cast<s16>(pa);
        REG_BG3PB_SUB = static_cast<s16>(pb);
        REG_BG3PC_SUB = static_cast<s16>(pc);
        REG_BG3PD_SUB = static_cast<s16>(pd);
        REG_BG3X_SUB = (53 << 8) - pa * cx - pb * cy;
        REG_BG3Y_SUB = (48 << 8) - pc * cx - pd * cy - 256;
        REG_BG3CNT_SUB = 0x0705;
        REG_DISPCNT_SUB |= ((1 << 3) | (1 << 5)) << 8;

        int halfW = (53 * 256) / invScale - (sinTilt != 0 ? 1 : 0);
        int halfH = (48 * 256) / invScale - (sinTilt != 0 ? 1 : 0);
        int wx0 = std::clamp(cx - halfW, 0, 256);
        int wx1 = std::clamp(cx + halfW, 0, 256);
        int wy0 = std::clamp(cy - halfH, 0, 192);
        int wy1 = std::clamp(cy + halfH, 0, 192);
        gfx_setSubWindow0(wx0, wy0, wx1, wy1);
        REG_WININ_SUB = 0x002A;
        REG_WINOUT_SUB = ~(1 << 3);
    }

    if (!_iconGraphicsUploaded)
    {
        _fileInfoView->UploadIconGraphics();
        _iconGraphicsUploaded = true;
    }
}
