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
#include "gui/IVramManager.h"
#include "themes/IFontRepository.h"
#include "themes/material/MaterialColorScheme.h"
#include "../FileType/FileCover.h"
#include "../Theme/IRomBrowserViewFactory.h"
#include "systemIpc.h"
#include "RomBrowserTopScreenView.h"

namespace
{
    constexpr int CAL_W = 106;
    constexpr int CAL_H = 96;
    constexpr int CAL_STRIDE = 128;

    // Ultra-compact 3x5 glyphs (columns encoded in bottom 5 bits, 3 bytes per char)
    // Covers: '0'-'9' (0..9), 'A'-'Z' (10..35), ' ' (36), '/' (37)
    constexpr u8 TINY_FONT[38][3] =
    {
        {0x1F,0x11,0x1F}, // 0
        {0x02,0x1F,0x00}, // 1
        {0x1D,0x15,0x17}, // 2
        {0x11,0x15,0x1F}, // 3
        {0x07,0x04,0x1F}, // 4
        {0x17,0x15,0x1D}, // 5
        {0x1F,0x15,0x1D}, // 6
        {0x01,0x1D,0x03}, // 7
        {0x1F,0x15,0x1F}, // 8
        {0x17,0x15,0x1F}, // 9
        {0x1E,0x05,0x1E}, // A
        {0x1F,0x15,0x0A}, // B
        {0x0E,0x11,0x11}, // C
        {0x1F,0x11,0x0E}, // D
        {0x1F,0x15,0x11}, // E
        {0x1F,0x05,0x01}, // F
        {0x0E,0x11,0x1D}, // G
        {0x1F,0x04,0x1F}, // H
        {0x11,0x1F,0x11}, // I
        {0x08,0x10,0x0F}, // J
        {0x1F,0x04,0x1B}, // K
        {0x1F,0x10,0x10}, // L
        {0x1F,0x06,0x1F}, // M
        {0x1F,0x0E,0x1F}, // N
        {0x0E,0x11,0x0E}, // O
        {0x1F,0x05,0x02}, // P
        {0x0E,0x19,0x1E}, // Q
        {0x1F,0x0D,0x16}, // R
        {0x12,0x15,0x09}, // S
        {0x01,0x1F,0x01}, // T
        {0x0F,0x10,0x0F}, // U
        {0x07,0x18,0x07}, // V
        {0x1F,0x0C,0x1F}, // W
        {0x1B,0x04,0x1B}, // X
        {0x03,0x1C,0x03}, // Y
        {0x19,0x15,0x13}, // Z
        {0x00,0x00,0x00}, // ' '
        {0x18,0x04,0x03}  // '/'
    };

    int tinyGlyphIndex(char ch)
    {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'A' && ch <= 'Z') return 10 + (ch - 'A');
        if (ch >= 'a' && ch <= 'z') return 10 + (ch - 'a');
        if (ch == '/') return 37;
        return 36;
    }

    inline void calPutPixel(u8* buf, int x, int y, u8 colorIdx)
    {
        if (x < 0 || x >= CAL_W || y < 0 || y >= CAL_H)
            return;
        // Sub BG3 uses vertical flip (REG_BG3PD_SUB = -0x100), so row 0 is at the bottom
        buf[(CAL_H - 1 - y) * CAL_STRIDE + x] = colorIdx;
    }

    void calFillRect(u8* buf, int x, int y, int w, int h, u8 colorIdx)
    {
        for (int py = y; py < y + h; ++py)
            for (int px = x; px < x + w; ++px)
                calPutPixel(buf, px, py, colorIdx);
    }

    void calDrawText(u8* buf, int x, int y, const char* text, u8 colorIdx)
    {
        for (int i = 0; text[i] != 0; ++i)
        {
            const u8* glyph = TINY_FONT[tinyGlyphIndex(text[i])];
            for (int col = 0; col < 3; ++col)
            {
                u8 bits = glyph[col];
                for (int row = 0; row < 5; ++row)
                {
                    if (bits & (1u << row))
                        calPutPixel(buf, x + i * 4 + col, y + row, colorIdx);
                }
            }
        }
    }

    // Sakamoto's algorithm: 0 = Sunday .. 6 = Saturday
    int dayOfWeek(int year, int month, int day)
    {
        static constexpr int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
        int y = year;
        if (month < 3)
            y -= 1;
        return (y + y / 4 - y / 100 + y / 400 + t[month - 1] + day) % 7;
    }

    int daysInMonth(int year, int month)
    {
        static constexpr u8 days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        if (month == 2)
        {
            bool leap = (year % 4 == 0) && ((year % 100 != 0) || (year % 400 == 0));
            return leap ? 29 : 28;
        }
        return days[month - 1];
    }

    constexpr const char* MONTH_NAMES[12] =
    {
        "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
        "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"
    };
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

            const auto* controller = _viewModel->GetRomBrowserController();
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
    UpdateHudLabels(false);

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
        _pathHudLabel->SetForegroundColor(_materialColorScheme->onSurfaceVariant);
        _clockHudLabel->SetBackgroundColor(_materialColorScheme->inverseOnSurface);
        _clockHudLabel->SetForegroundColor(_materialColorScheme->primary);
    }
    ViewContainer::Draw(graphicsContext);
}

void RomBrowserTopScreenView::UpdateHudLabels(bool forceRead)
{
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

    auto calBuf = std::make_unique<u8[]>(CAL_STRIDE * CAL_H);
    memset(calBuf.get(), 0, CAL_STRIDE * CAL_H);

    // Rounded card backdrop (indices: 1=cardBg, 2=hdrBg, 3=fg, 4=muted, 5=primary, 6=onPrimary, 7=border)
    calFillRect(calBuf.get(), 1, 1, CAL_W - 2, CAL_H - 2, 1);
    calFillRect(calBuf.get(), 2, 0, CAL_W - 4, 1, 7);
    calFillRect(calBuf.get(), 2, CAL_H - 1, CAL_W - 4, 1, 7);
    calFillRect(calBuf.get(), 0, 2, 1, CAL_H - 4, 7);
    calFillRect(calBuf.get(), CAL_W - 1, 2, 1, CAL_H - 4, 7);

    // Header bar
    calFillRect(calBuf.get(), 1, 1, CAL_W - 2, 14, 2);

    int year = 2000 + static_cast<int>(_lastDateTime.date.year);
    int month = std::clamp<int>(_lastDateTime.date.month, 1, 12);
    int today = std::clamp<int>(_lastDateTime.date.monthDay, 1, 31);

    char hdrBuf[16];
    mini_snprintf(hdrBuf, sizeof(hdrBuf), "%s %d", MONTH_NAMES[month - 1], year);
    calDrawText(calBuf.get(), 10, 6, hdrBuf, 3);

    // Weekday row: S M T W T F S
    static constexpr char WEEKDAYS[7] = { 'S', 'M', 'T', 'W', 'T', 'F', 'S' };
    for (int w = 0; w < 7; ++w)
    {
        char wk[2] = { WEEKDAYS[w], 0 };
        calDrawText(calBuf.get(), 8 + w * 14, 19, wk, (w == 0 || w == 6) ? 5 : 4);
    }
    calFillRect(calBuf.get(), 6, 26, CAL_W - 12, 1, 7);

    int firstDow = dayOfWeek(year, month, 1);
    int numDays = daysInMonth(year, month);
    for (int d = 1; d <= numDays; ++d)
    {
        int slot = firstDow + (d - 1);
        int col = slot % 7;
        int row = slot / 7;
        if (row >= 6)
            break;

        int cellX = 5 + col * 14;
        int cellY = 29 + row * 11;
        bool isToday = (d == today);
        if (isToday)
        {
            calFillRect(calBuf.get(), cellX, cellY, 12, 9, 5);
        }

        char dayStr[4];
        mini_snprintf(dayStr, sizeof(dayStr), "%2d", d);
        calDrawText(calBuf.get(), cellX + 2, cellY + 2, dayStr, isToday ? 6 : 3);
    }

    memset(_pendingCalendarPalette, 0, sizeof(_pendingCalendarPalette));
    _pendingCalendarPalette[0] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(_materialColorScheme->inverseOnSurface));
    _pendingCalendarPalette[1] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(
        RgbMixer::Lerp(_materialColorScheme->inverseOnSurface, _materialColorScheme->secondaryContainer, 55, 100)));
    _pendingCalendarPalette[2] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(
        RgbMixer::Lerp(_materialColorScheme->secondaryContainer, _materialColorScheme->primary, 28, 100)));
    _pendingCalendarPalette[3] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(_materialColorScheme->onSurface));
    _pendingCalendarPalette[4] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(_materialColorScheme->onSurfaceVariant));
    _pendingCalendarPalette[5] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(_materialColorScheme->primary));
    _pendingCalendarPalette[6] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(_materialColorScheme->onPrimary));
    _pendingCalendarPalette[7] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(_materialColorScheme->outline));

    DC_FlushRange(calBuf.get(), CAL_STRIDE * CAL_H);
    DC_FlushRange(_pendingCalendarPalette, sizeof(_pendingCalendarPalette));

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
        REG_BG3PA_SUB = 0x100;
        REG_BG3PB_SUB = 0;
        REG_BG3PC_SUB = 0;
        REG_BG3PD_SUB = -0x100;
        REG_BG3X_SUB = (-_coverPosition.x) << 8;
        REG_BG3Y_SUB = (96 + _coverPosition.y - 1) << 8;
        REG_BG3CNT_SUB = 0x0705;
        REG_DISPCNT_SUB |= ((1 << 3) | (1 << 5)) << 8;
        gfx_setSubWindow0(x0, y0, x1, y1);
        REG_WININ_SUB = 0x002A;
        REG_WINOUT_SUB = ~(1 << 3);
    }

    if (!_iconGraphicsUploaded)
    {
        _fileInfoView->UploadIconGraphics();
        _iconGraphicsUploaded = true;
    }
}
