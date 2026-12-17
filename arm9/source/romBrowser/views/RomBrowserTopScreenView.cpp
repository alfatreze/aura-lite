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
#include "core/math/RgbMixer.h"
#include "gui/Alignment.h"
#include "gui/GraphicsContext.h"
#include "gui/VramContext.h"
#include "gui/IVramManager.h"
#include "gui/OamBuilder.h"
#include "gui/OamManager.h"
#include "gui/PaletteManager.h"
#include "gui/palette/DirectPalette.h"
#include "themes/IFontRepository.h"
#include "themes/material/MaterialColorScheme.h"
#include "../FileType/FileCover.h"
#include "../Theme/IRomBrowserViewFactory.h"
#include "../Theme/IThemeFileIconFactory.h"
#include "systemIpc.h"
#include "MiniCalendarRenderer.h"
#include "RomBrowserTopScreenView.h"

namespace
{
    void formatCleanBreadcrumb(const IRomBrowserController* controller, char* outBuf, u32 maxLen)
    {
        if (!controller)
        {
            StringUtil::Copy(outBuf, "Games", maxLen);
            return;
        }
        const char* sq = controller->GetSearchQuery();
        if (sq && sq[0] != 0)
        {
            mini_snprintf(outBuf, maxLen, "Search: %s", sq);
            return;
        }
        auto vm = controller->GetViewMode();
        if (vm == RomBrowserViewMode::Favorites)
        {
            StringUtil::Copy(outBuf, "Favorites", maxLen);
            return;
        }
        if (vm == RomBrowserViewMode::Recent)
        {
            StringUtil::Copy(outBuf, "Recent", maxLen);
            return;
        }

        const char* raw = controller->GetCurrentFolderPath();
        if (!raw || raw[0] == 0)
        {
            StringUtil::Copy(outBuf, "Root", maxLen);
            return;
        }
        if (strncasecmp(raw, "fat:", 4) == 0)
            raw += 4;
        if (strcmp(raw, "/") == 0 || raw[0] == 0)
            StringUtil::Copy(outBuf, "Root", maxLen);
        else if (strcasecmp(raw, "/roms/nds") == 0 || strcasecmp(raw, "/roms") == 0)
            StringUtil::Copy(outBuf, "Games", maxLen);
        else
        {
            const char* slash = strrchr(raw, '/');
            StringUtil::Copy(outBuf, (slash && slash[1] != 0) ? (slash + 1) : raw, maxLen);
        }
    }

    void formatHeroSubMeta(const IRomBrowserController* controller, const FileInfo& item, const char* gameCode, char* outBuf, u32 maxLen)
    {
        if (item.GetFileType()->GetClassification() == FileTypeClassification::Folder)
        {
            StringUtil::Copy(outBuf, "Folder \xC2\xB7 Press A or Tap to Open", maxLen);
            return;
        }
        if (!controller)
        {
            outBuf[0] = 0;
            return;
        }
        char fullPath[256];
        controller->GetFullPathForFile(item, fullPath, sizeof(fullPath));
        const auto* meta = controller->GetAppSettings().FindGameMeta(fullPath);
        bool isFav = controller->IsFavorite(item);
        u16 plays = meta ? meta->VisiblePlayCount() : 0;
        u8 slot = meta ? meta->saveSlot : 0;
        bool cheats = meta ? meta->cheatsEnabled : false;
        u32 playMins = (gameCode && gameCode[0] != 0) ? controller->GetGamePlaytimeMinutes(gameCode) : 0;
        const char* sharedBadge = controller->GetSharedSaveIndicator(item);

        char slotStr[20];
        if (sharedBadge && sharedBadge[0] != 0)
            StringUtil::Copy(slotStr, sharedBadge, sizeof(slotStr));
        else if (!controller->GetActiveProfile().isOwner)
            StringUtil::Copy(slotStr, "Profile", sizeof(slotStr));
        else if (slot == 0)
            StringUtil::Copy(slotStr, "Default", sizeof(slotStr));
        else
            mini_snprintf(slotStr, sizeof(slotStr), "Slot %u", slot);

        if (playMins > 0)
        {
            char timeStr[16];
            if (playMins >= 60)
                mini_snprintf(timeStr, sizeof(timeStr), "%luh %lum", static_cast<unsigned long>(playMins / 60), static_cast<unsigned long>(playMins % 60));
            else
                mini_snprintf(timeStr, sizeof(timeStr), "%lum", static_cast<unsigned long>(playMins));

            if (isFav)
                mini_snprintf(outBuf, maxLen, "%s \xC2\xB7 %s \xC2\xB7 Fav", slotStr, timeStr);
            else
                mini_snprintf(outBuf, maxLen, "%s \xC2\xB7 %s", slotStr, timeStr);
        }
        else if (plays > 0)
        {
            if (isFav && cheats)
                mini_snprintf(outBuf, maxLen, "%s \xC2\xB7 %u plays \xC2\xB7 Cheats", slotStr, plays);
            else if (isFav)
                mini_snprintf(outBuf, maxLen, "Favorite \xC2\xB7 %u plays \xC2\xB7 %s", plays, slotStr);
            else
                mini_snprintf(outBuf, maxLen, "%u plays \xC2\xB7 %s", plays, slotStr);
        }
        else if (isFav)
        {
            mini_snprintf(outBuf, maxLen, "Favorite \xC2\xB7 %s", slotStr);
        }
        else
        {
            u32 mb = item.GetFileSize() / (1024 * 1024);
            if (mb > 0)
                mini_snprintf(outBuf, maxLen, "Ready \xC2\xB7 %u MB \xC2\xB7 %s", mb, slotStr);
            else
                mini_snprintf(outBuf, maxLen, "Ready \xC2\xB7 %u KB", std::max<u32>(1, item.GetFileSize() / 1024));
        }
    }

    void setBattPx(u8* tiles, int x, int y, u8 val)
    {
        if (x < 0 || x >= 16 || y < 0 || y >= 16)
            return;
        int tx = x >> 3;
        int ty = y >> 3;
        int lx = x & 7;
        int ly = y & 7;
        int idx = (ty * 2 + tx) * 32 + ly * 4 + (lx >> 1);
        if (lx & 1)
            tiles[idx] = static_cast<u8>((tiles[idx] & 0x0F) | ((val & 0x0F) << 4));
        else
            tiles[idx] = static_cast<u8>((tiles[idx] & 0xF0) | (val & 0x0F));
    }

    // Visual 15x9 battery silhouette placed cleanly in a 16x16 OAM sprite:
    // Color 1 = outline rim, Color 2 = active bar fill, Color 3 = empty track
    void buildBatteryTiles(u8* tiles, u8 bars, bool charging)
    {
        memset(tiles, 0, 128);
        // Body y=3..11, x=1..13, nub y=5..9, x=14
        for (int x = 1; x <= 13; ++x)
        {
            setBattPx(tiles, x, 3, 1);
            setBattPx(tiles, x, 11, 1);
        }
        for (int y = 4; y <= 10; ++y)
        {
            setBattPx(tiles, 1, y, 1);
            setBattPx(tiles, 13, y, 1);
        }
        for (int y = 5; y <= 9; ++y)
            setBattPx(tiles, 14, y, 1);

        // Clean symmetric 2px wide bars at x=2..3, 5..6, 8..9, 11..12 inside inner 2..12:
        for (int y = 4; y <= 10; ++y)
            for (int x = 2; x <= 12; ++x)
                setBattPx(tiles, x, y, 0);
        for (int b = 0; b < 4; ++b)
        {
            int x0 = 2 + b * 3;
            if (b == 3) x0 = 11;
            u8 col = (charging || b < bars) ? 2 : 3;
            for (int y = 5; y <= 9; ++y)
            {
                setBattPx(tiles, x0, y, col);
                setBattPx(tiles, x0 + 1, y, col);
            }
        }
    }
}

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
    , _pathHudLabel(Label2DView::CreateShared(136, 16, 128, fontRepository->GetFont(FontType::Medium7_5)))
    , _clockHudLabel(Label2DView::CreateShared(94, 16, 40, fontRepository->GetFont(FontType::Medium7_5)))
    , _materialColorScheme(materialColorScheme)
    , _showCover(displayMode->ShowCoverOnTopScreen())
    , _coverPosition(romBrowserViewFactory->GetTopCoverPosition())
{
    _pathHudLabel->SetPosition(8, 3);
    _pathHudLabel->SetEllipsisStyle(LabelView::EllipsisStyle::Ellipsis);
    _clockHudLabel->SetPosition(136, 3);
    _clockHudLabel->SetHorizontalAlignment(Alignment::End);

    AddChildTail(_pathHudLabel.GetPointer());
    AddChildTail(_clockHudLabel.GetPointer());
    AddChildTail(_fileInfoView.GetPointer());

    char crumb[48];
    formatCleanBreadcrumb(_viewModel->GetRomBrowserController(), crumb, sizeof(crumb));
    _pathHudLabel->SetText(crumb);
    UpdateHudLabels(true);
}

void RomBrowserTopScreenView::InitVram(const VramContext& vramContext)
{
    ViewContainer::InitVram(vramContext);
    const auto objVramManager = vramContext.GetObjVramManager();
    if (objVramManager)
    {
        _batteryVramOffset = objVramManager->Alloc(128);
        _batteryVramAddr = objVramManager->GetVramAddress(_batteryVramOffset);
        _batteryGraphicsDirty = true;
    }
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

void RomBrowserTopScreenView::UploadBatteryIconGraphics() const
{
    if (!_batteryVramAddr)
        return;
    bool charging = (_lastBatteryRaw & 0x80) != 0;
    u8 rawLvl = _lastBatteryRaw & 0x07;
    u8 bars = (rawLvl == 0) ? 1 : ((rawLvl > 4) ? 4 : rawLvl);
    alignas(32) u8 tiles[128];
    buildBatteryTiles(tiles, bars, charging);
    CopyCpu32ToVram(tiles, _batteryVramAddr, sizeof(tiles));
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
                    if (fileNameAsTitle)
                    {
                        _fileInfoView->SetFileNameAsync(_viewModel->GetBgTaskQueue(), item.GetFileName(), true);
                    }
                    else
                    {
                        char subMeta[64];
                        formatHeroSubMeta(controller, item, info ? info->GetGameCode() : nullptr, subMeta, sizeof(subMeta));
                        _fileInfoView->SetFileNameAsync(_viewModel->GetBgTaskQueue(), subMeta, false);
                    }
                }

                _lastSelectedItem = selectedItem;
                _coverPopFrames = 15;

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

        if (_batteryVramOffset != 0)
        {
            bool charging = (_lastBatteryRaw & 0x80) != 0;
            u8 rawLvl = _lastBatteryRaw & 0x07;
            u16 battPltt[16] = { };
            battPltt[0] = 0x0000;
            battPltt[1] = ColorConverter::ToGBGR565(_materialColorScheme->onSurfaceVariant);
            if (charging)
                battPltt[2] = ColorConverter::ToGBGR565(Rgb<8, 8, 8>(255, 214, 112));
            else if (rawLvl <= 1)
                battPltt[2] = ColorConverter::ToGBGR565(Rgb<8, 8, 8>(255, 118, 136));
            else
                battPltt[2] = ColorConverter::ToGBGR565(Rgb<8, 8, 8>(124, 224, 168));
            battPltt[3] = ColorConverter::ToGBGR565(RgbMixer::Lerp(_materialColorScheme->inverseOnSurface, _materialColorScheme->onSurfaceVariant, 25, 100));

            u32 palRow = graphicsContext.GetPaletteManager().AllocRow(DirectPalette(battPltt), 2, 18);
            auto* oam = graphicsContext.GetOamManager().AllocOams(1);
            OamBuilder::OamWithSize<16, 16>(234, 1, _batteryVramOffset >> 7)
                .WithPalette16(palRow)
                .WithPriority(graphicsContext.GetPriority())
                .Build(oam[0]);
        }
    }
    ViewContainer::Draw(graphicsContext);
}

void RomBrowserTopScreenView::UpdateHudLabels(bool forceRead)
{
    const auto* controller = _viewModel->GetRomBrowserController();
    const char* toast = controller ? controller->GetActiveToast() : "";
    bool hasToast = toast && toast[0] != 0;

    char desiredPath[48];
    if (hasToast)
        StringUtil::Copy(desiredPath, toast, sizeof(desiredPath));
    else
        formatCleanBreadcrumb(controller, desiredPath, sizeof(desiredPath));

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
            _batteryGraphicsDirty = true;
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

        char hudBuf[32];
        if (count > 0 && sel >= 0)
        {
            mini_snprintf(hudBuf, sizeof(hudBuf), "%d/%u  %02u:%02u",
                sel + 1, count, _lastDateTime.time.hour, _lastDateTime.time.minute);
        }
        else
        {
            mini_snprintf(hudBuf, sizeof(hudBuf), "%02u:%02u",
                _lastDateTime.time.hour, _lastDateTime.time.minute);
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
                // Elastic overshoot reveal (~0.84x -> 1.16x -> 0.96x -> 1.00x)
                static constexpr s16 POP_INV_SCALE[16] = {
                    256, 254, 250, 245, 240, 232, 224, 220, 228, 242, 260, 280, 294, 304, 310, 314
                };
                invScale = POP_INV_SCALE[std::min<u8>(_coverPopFrames, 15)];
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
    if (_batteryGraphicsDirty)
    {
        UploadBatteryIconGraphics();
        _batteryGraphicsDirty = false;
    }
}
