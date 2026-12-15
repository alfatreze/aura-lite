#include "common.h"
#include "core/mini-printf.h"
#include "core/math/RgbMixer.h"
#include "gui/GraphicsContext.h"
#include "gui/RoundedPillTiles.h"
#include "gui/VramContext.h"
#include "gui/IVramManager.h"
#include "gui/palette/GradientPalette.h"
#include "hGridIcon.h"
#include "vGridIcon.h"
#include "bannerListIcon.h"
#include "sortNameAscendingIcon.h"
#include "sortNameDescendingIcon.h"
#include "recentIcon.h"
#include "gamesIcon.h"
#include "coverflowIcon.h"
#include "themeIcon.h"
#include "../IRomBrowserController.h"
#include "gui/input/InputProvider.h"
#include "themes/material/MaterialColorScheme.h"
#include "themes/sakura/SakuraColorPalette.h"
#include "themes/IFontRepository.h"
#include "systemIpc.h"
#include "DisplaySettingsBottomSheetView.h"

namespace
{
    constexpr int TITLE_LABEL_X = 14;
    constexpr int TITLE_LABEL_Y = 10;

    constexpr int SLOT2_BUTTON_X = 112;
    constexpr int NOTES_BUTTON_X = 146;
    constexpr int ACTIVITY_BUTTON_X = 180;
    constexpr int THEME_BUTTON_X = 214;
    constexpr int HEADER_BUTTON_Y = 2;

    constexpr int LAYOUT_LABEL_X = 16;
    constexpr int LAYOUT_LABEL_Y = 38;

    constexpr int SORTING_LABEL_X = 16;
    constexpr int SORTING_LABEL_Y = 68;

    constexpr RomBrowserLayout sRomBrowserDisplayModes[4] =
    {
        RomBrowserLayout::HorizontalIconGrid,
        RomBrowserLayout::VerticalIconGrid,
        RomBrowserLayout::BannerList,
        RomBrowserLayout::CoverFlow
    };

    constexpr RomBrowserSortMode sRomBrowserSortModes[3] =
    {
        RomBrowserSortMode::NameAscending,
        RomBrowserSortMode::NameDescending,
        RomBrowserSortMode::MostPlayed
    };

    struct ChipLayout
    {
        u8 x;
        u8 y;
        u8 w;
        u8 row;
    };

    // 4x3 grid below Sorting with >= 3 px vertical gaps (all inside y+94..y+148)
    constexpr ChipLayout CHIP_LAYOUTS[12] =
    {
        {  14,  94, 56, 0 }, // 0: Accent Color
        {  74,  94, 54, 0 }, // 1: Dark/Light Mode
        { 132,  94, 54, 0 }, // 2: Theme Shuffle
        { 190,  94, 52, 0 }, // 3: 3DS Grid Zoom (1/2/3 rows)
        {  14, 113, 56, 1 }, // 4: 3DS Gift Wrap Mode
        {  74, 113, 54, 1 }, // 5: Petal Density
        { 132, 113, 54, 1 }, // 6: Backlight Brightness
        { 190, 113, 52, 1 }, // 7: UI Sound FX
        {  14, 132, 56, 2 }, // 8: BGM
        {  74, 132, 54, 2 }, // 9: Clean Names
        { 132, 132, 54, 2 }, // 10: Calendar
        { 190, 132, 52, 2 }  // 11: Kiosk Lock
    };

    void setPixel16(u8* tiles, int x, int y, u8 val)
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

    void buildNotesIcon16x16(u8* tiles)
    {
        memset(tiles, 0, 128);
        for (int y = 2; y <= 13; ++y)
        {
            setPixel16(tiles, 3, y, 15);
            setPixel16(tiles, 12, y, 15);
        }
        for (int x = 3; x <= 12; ++x)
        {
            setPixel16(tiles, x, 2, 15);
            setPixel16(tiles, x, 13, 15);
        }
        for (int x = 5; x <= 10; ++x)
        {
            setPixel16(tiles, x, 5, 11);
            setPixel16(tiles, x, 8, 11);
            setPixel16(tiles, x, 11, 11);
        }
        // Small pencil tip accent on bottom-right
        setPixel16(tiles, 10, 10, 15);
        setPixel16(tiles, 11, 9, 15);
        setPixel16(tiles, 12, 8, 15);
    }

    void buildActivityIcon16x16(u8* tiles)
    {
        memset(tiles, 0, 128);
        for (int x = 2; x <= 13; ++x)
            setPixel16(tiles, x, 13, 11);
        for (int y = 7; y <= 12; ++y)
            for (int x = 2; x <= 4; ++x)
                setPixel16(tiles, x, y, 13);
        for (int y = 3; y <= 12; ++y)
            for (int x = 6; x <= 8; ++x)
                setPixel16(tiles, x, y, 15);
        for (int y = 5; y <= 12; ++y)
            for (int x = 10; x <= 12; ++x)
                setPixel16(tiles, x, y, 14);
    }
}

DisplaySettingsBottomSheetView::DisplaySettingsBottomSheetView(
    DisplaySettingsViewModel* viewModel, const MaterialColorScheme* materialColorScheme,
    const IFontRepository* fontRepository)
    : _viewModel(viewModel)
    , _titleLabel(Label2DView::CreateShared(94, 16, 18, fontRepository->GetFont(FontType::Medium11)))
    , _slot2Button(IconButton2DView::CreateShared(
        IconButtonView::Type::Standard,
        IconButtonView::State::NoToggle,
        md::sys::color::inverseOnSurface,
        materialColorScheme))
    , _notesButton(IconButton2DView::CreateShared(
        IconButtonView::Type::Standard,
        IconButtonView::State::NoToggle,
        md::sys::color::inverseOnSurface,
        materialColorScheme))
    , _activityButton(IconButton2DView::CreateShared(
        IconButtonView::Type::Standard,
        IconButtonView::State::NoToggle,
        md::sys::color::inverseOnSurface,
        materialColorScheme))
    , _themeButton(IconButton2DView::CreateShared(
        IconButtonView::Type::Standard,
        IconButtonView::State::NoToggle,
        md::sys::color::inverseOnSurface,
        materialColorScheme))
    , _layoutLabel(Label2DView::CreateShared(52, 16, 16, fontRepository->GetFont(FontType::Regular10)))
    , _sortingLabel(Label2DView::CreateShared(52, 16, 16, fontRepository->GetFont(FontType::Regular10)))
    , _materialColorScheme(materialColorScheme)
    , _hasSlot2Gba(sys_hasSlot2Gba())
{
    _brightness = sys_getBacklightLevel(&_maxBrightness);

    _titleLabel->SetText(u"Sakura");
    AddChildTail(_titleLabel.GetPointer());

    if (_hasSlot2Gba)
    {
        _slot2Button->SetAction([] (IconButtonView*, void*)
        {
            sys_bootSlot2Gba();
        }, this);
        AddChildTail(_slot2Button.GetPointer());
    }

    _notesButton->SetAction([] (IconButtonView*, void* arg)
    {
        ((DisplaySettingsBottomSheetView*)arg)->_viewModel->OpenGameNotes();
    }, this);
    AddChildTail(_notesButton.GetPointer());

    _activityButton->SetAction([] (IconButtonView*, void* arg)
    {
        ((DisplaySettingsBottomSheetView*)arg)->_viewModel->OpenActivityLog();
    }, this);
    AddChildTail(_activityButton.GetPointer());

    _themeButton->SetAction([] (IconButtonView*, void* arg)
    {
        ((DisplaySettingsBottomSheetView*)arg)->_viewModel->GotoSettingsScreen();
    }, this);
    AddChildTail(_themeButton.GetPointer());

    _layoutLabel->SetText(u"Layout");
    AddChildTail(_layoutLabel.GetPointer());
    _sortingLabel->SetText(u"Sort");
    AddChildTail(_sortingLabel.GetPointer());

    for (auto& layoutOption : _layoutOptions)
    {
        layoutOption = CreateLayoutOptionIconButton();
        AddChildTail(layoutOption.GetPointer());
    }

    for (auto& sortOption : _sortOptions)
    {
        sortOption = CreateSortOptionIconButton();
        AddChildTail(sortOption.GetPointer());
    }

    for (int i = 0; i < CHIP_COUNT; ++i)
    {
        auto chip = Label2DView::CreateShared(CHIP_LAYOUTS[i].w - 6, 16, 16, fontRepository->GetFont(FontType::Medium7_5));
        chip->SetEllipsisStyle(LabelView::EllipsisStyle::Ellipsis);
        _chipLabels[i] = std::move(chip);
        AddChildTail(_chipLabels[i].GetPointer());
    }

    RefreshChipTexts(true);
}

SharedPtr<IconButton2DView> DisplaySettingsBottomSheetView::CreateLayoutOptionIconButton()
{
    auto layoutOption = IconButton2DView::CreateShared(
        IconButtonView::Type::Tonal,
        IconButtonView::State::ToggleUnselected,
        md::sys::color::surfaceContainerLow,
        _materialColorScheme);
    layoutOption->SetAction([] (IconButtonView* sender, void* arg)
    {
        auto self = reinterpret_cast<DisplaySettingsBottomSheetView*>(arg);
        self->_focusedChip = -1;
        for (u32 i = 0; i < self->_layoutOptions.size(); i++)
        {
            if (self->_layoutOptions[i].GetPointer() == sender)
            {
                self->_viewModel->SetRomBrowserDisplayMode(sRomBrowserDisplayModes[i]);
                break;
            }
        }
    }, this);
    return layoutOption;
}

SharedPtr<IconButton2DView> DisplaySettingsBottomSheetView::CreateSortOptionIconButton()
{
    auto sortOption = IconButton2DView::CreateShared(
        IconButtonView::Type::Tonal,
        IconButtonView::State::ToggleUnselected,
        md::sys::color::surfaceContainerLow,
        _materialColorScheme);
    sortOption->SetAction([] (IconButtonView* sender, void* arg)
    {
        auto self = reinterpret_cast<DisplaySettingsBottomSheetView*>(arg);
        self->_focusedChip = -1;
        for (u32 i = 0; i < self->_sortOptions.size(); i++)
        {
            if (self->_sortOptions[i].GetPointer() == sender)
            {
                self->_viewModel->SetRomBrowserSortMode(sRomBrowserSortModes[i]);
                break;
            }
        }
    }, this);
    return sortOption;
}

void DisplaySettingsBottomSheetView::InitVram(const VramContext& vramContext)
{
    BottomSheetView::InitVram(vramContext);

    const auto objVramManager = vramContext.GetObjVramManager();
    if (objVramManager)
    {
        if (_hasSlot2Gba)
        {
            _slot2Button->SetIconVramOffset(LoadIcon(*objVramManager, gamesIconTiles, gamesIconTilesLen));
        }

        alignas(32) unsigned int notesTiles[128 / 4];
        buildNotesIcon16x16(reinterpret_cast<u8*>(notesTiles));
        _notesButton->SetIconVramOffset(LoadIcon(*objVramManager, notesTiles, sizeof(notesTiles)));

        alignas(32) unsigned int actTiles[128 / 4];
        buildActivityIcon16x16(reinterpret_cast<u8*>(actTiles));
        _activityButton->SetIconVramOffset(LoadIcon(*objVramManager, actTiles, sizeof(actTiles)));

        _themeButton->SetIconVramOffset(LoadIcon(*objVramManager, themeIconTiles, themeIconTilesLen));

        _layoutOptions[0]->SetIconVramOffset(LoadIcon(*objVramManager, hGridIconTiles, hGridIconTilesLen));
        _layoutOptions[1]->SetIconVramOffset(LoadIcon(*objVramManager, vGridIconTiles, vGridIconTilesLen));
        _layoutOptions[2]->SetIconVramOffset(LoadIcon(*objVramManager, bannerListIconTiles, bannerListIconTilesLen));
        _layoutOptions[3]->SetIconVramOffset(LoadIcon(*objVramManager, coverflowIconTiles, coverflowIconTilesLen));

        _sortOptions[0]->SetIconVramOffset(LoadIcon(*objVramManager, sortNameAscendingIconTiles, sortNameAscendingIconTilesLen));
        _sortOptions[1]->SetIconVramOffset(LoadIcon(*objVramManager, sortNameDescendingIconTiles, sortNameDescendingIconTilesLen));
        _sortOptions[2]->SetIconVramOffset(LoadIcon(*objVramManager, recentIconTiles, recentIconTilesLen));

        alignas(32) u32 capBuf[RoundedPillTiles::TILE32x16_BYTES / 4];
        alignas(32) u32 midBuf[RoundedPillTiles::TILE32x16_BYTES / 4];
        alignas(32) u32 unusedKey[RoundedPillTiles::TILE32x16_BYTES / 4];
        RoundedPillTiles::BuildSmallPill16(capBuf, midBuf, unusedKey);

        _chipCapVramOffset = objVramManager->Alloc(RoundedPillTiles::TILE32x16_BYTES);
        dma_ntrCopy32(3, capBuf, objVramManager->GetVramAddress(_chipCapVramOffset), RoundedPillTiles::TILE32x16_BYTES);

        _chipMidVramOffset = objVramManager->Alloc(RoundedPillTiles::TILE32x16_BYTES);
        dma_ntrCopy32(3, midBuf, objVramManager->GetVramAddress(_chipMidVramOffset), RoundedPillTiles::TILE32x16_BYTES);
    }
}

Rectangle DisplaySettingsBottomSheetView::GetChipRect(int idx) const
{
    const auto& c = CHIP_LAYOUTS[idx];
    return Rectangle(_position.x + c.x, _position.y + c.y, c.w, 18);
}

int DisplaySettingsBottomSheetView::HitTestChip(const Point& p) const
{
    for (int i = 0; i < CHIP_COUNT; ++i)
    {
        if (GetChipRect(i).Contains(p))
            return i;
    }
    return -1;
}

void DisplaySettingsBottomSheetView::ActivateChip(int idx)
{
    switch (idx)
    {
        case 0: _viewModel->CycleAccentPreset(); break;
        case 1: _viewModel->CycleDarkModeOverride(); break;
        case 2: _viewModel->CycleThemeShuffle(); break;
        case 3: _viewModel->CycleGridZoom(); break;
        case 4: _viewModel->ToggleGiftWrapMode(); break;
        case 5: _viewModel->CyclePetalDensity(); break;
        case 6:
            _brightness = sys_cycleBacklightLevel(&_maxBrightness);
            gUiSoundService.Play(UiSound::ScrollTick);
            break;
        case 7: _viewModel->ToggleUiSounds(); break;
        case 8: _viewModel->ToggleBgm(); break;
        case 9: _viewModel->ToggleCleanFilenames(); break;
        case 10: _viewModel->ToggleShowCalendar(); break;
        case 11: _viewModel->ToggleKioskMode(); break;
        default: break;
    }
    RefreshChipTexts(true);
}

void DisplaySettingsBottomSheetView::RefreshChipTexts(bool force)
{
    static constexpr const char* SHORT_ACCENTS[6] = { "Thm", "Sak", "Ind", "Mat", "Amb", "Cob" };
    static constexpr const char* SHORT_MODES[3] = { "Auto", "Dark", "Lite" };
    static constexpr const char* SHORT_SHUF[3] = { "Off", "Col", "Thm" };

    const auto& s = _viewModel->GetAppSettings();
    u32 sig = (static_cast<u32>(s.accentPreset & 7))
        | (static_cast<u32>(s.darkModeOverride & 3) << 3)
        | (static_cast<u32>(s.themeShuffleMode & 3) << 5)
        | (static_cast<u32>(s.gridRows & 3) << 7)
        | (static_cast<u32>(s.giftWrapMode ? 1 : 0) << 9)
        | (static_cast<u32>(s.petalDensity & 3) << 10)
        | (static_cast<u32>(_brightness & 7) << 12)
        | (static_cast<u32>(s.uiSoundsEnabled ? 1 : 0) << 15)
        | (static_cast<u32>(s.bgmEnabled ? 1 : 0) << 16)
        | (static_cast<u32>(s.cleanFilenames ? 1 : 0) << 17)
        | (static_cast<u32>(s.showCalendar ? 1 : 0) << 18)
        | (static_cast<u32>(s.kioskMode ? 1 : 0) << 19);
    if (!force && sig == _chipRefreshSig)
        return;
    _chipRefreshSig = sig;

    char buf[20];
    mini_snprintf(buf, sizeof(buf), "Col:%s", SHORT_ACCENTS[s.accentPreset % 6]);
    _chipLabels[0]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Mod:%s", SHORT_MODES[s.darkModeOverride % 3]);
    _chipLabels[1]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Shf:%s", SHORT_SHUF[s.themeShuffleMode % 3]);
    _chipLabels[2]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Zom:%uRw", s.gridRows);
    _chipLabels[3]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Gft:%s", s.giftWrapMode ? "On" : "Off");
    _chipLabels[4]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Pet:%s", SakuraColorPalette::PETAL_NAMES[s.petalDensity % 4]);
    _chipLabels[5]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Bri:%u/%u", _brightness + 1, _maxBrightness + 1);
    _chipLabels[6]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "SFX:%s", s.uiSoundsEnabled ? "On" : "Off");
    _chipLabels[7]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "BGM:%s", s.bgmEnabled ? "On" : "Off");
    _chipLabels[8]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Cln:%s", s.cleanFilenames ? "On" : "Off");
    _chipLabels[9]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Cal:%s", s.showCalendar ? "On" : "Off");
    _chipLabels[10]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Lck:%s", s.kioskMode ? "On" : "Off");
    _chipLabels[11]->SetText(buf);
}

void DisplaySettingsBottomSheetView::UpdateLabels()
{
    _titleLabel->SetPosition(_position.x + TITLE_LABEL_X, _position.y + TITLE_LABEL_Y);
    _layoutLabel->SetPosition(_position.x + LAYOUT_LABEL_X, _position.y + LAYOUT_LABEL_Y);
    _sortingLabel->SetPosition(_position.x + SORTING_LABEL_X, _position.y + SORTING_LABEL_Y);
    for (int i = 0; i < CHIP_COUNT; ++i)
    {
        _chipLabels[i]->SetPosition(_position.x + CHIP_LAYOUTS[i].x + 4, _position.y + CHIP_LAYOUTS[i].y);
    }
}

void DisplaySettingsBottomSheetView::Update()
{
    BottomSheetView::Update();
    if (_hasSlot2Gba)
        _slot2Button->SetPosition(_position.x + SLOT2_BUTTON_X, _position.y + HEADER_BUTTON_Y);
    _notesButton->SetPosition(_position.x + NOTES_BUTTON_X, _position.y + HEADER_BUTTON_Y);
    _activityButton->SetPosition(_position.x + ACTIVITY_BUTTON_X, _position.y + HEADER_BUTTON_Y);
    _themeButton->SetPosition(_position.x + THEME_BUTTON_X, _position.y + HEADER_BUTTON_Y);
    UpdateLabels();
    RefreshChipTexts(false);

    auto selectedDisplayMode = _viewModel->GetRomBrowserDisplayMode();
    int x = 70;
    u32 idx = 0;
    for (auto& layoutOption : _layoutOptions)
    {
        layoutOption->SetPosition(x, _position.y + 30);
        layoutOption->SetState(sRomBrowserDisplayModes[idx] == selectedDisplayMode
            ? IconButtonView::State::ToggleSelected
            : IconButtonView::State::ToggleUnselected);
        x += 32;
        idx++;
    }
    auto selectedSortMode = _viewModel->GetRomBrowserSortMode();
    x = 70;
    idx = 0;
    for (auto& sortOption : _sortOptions)
    {
        sortOption->SetPosition(x, _position.y + 60);
        sortOption->SetState(sRomBrowserSortModes[idx] == selectedSortMode
            ? IconButtonView::State::ToggleSelected
            : IconButtonView::State::ToggleUnselected);
        x += 32;
        idx++;
    }
}

void DisplaySettingsBottomSheetView::Draw(GraphicsContext& graphicsContext)
{
    graphicsContext.SetClipArea(GetBounds());
    u32 oldPrio = graphicsContext.SetPriority(1);
    {
        auto sheetBg = _materialColorScheme->GetColor(md::sys::color::surfaceContainerLow);
        auto chipHiBg = RgbMixer::Lerp(sheetBg, _materialColorScheme->primary, 26, 100);

        _titleLabel->SetBackgroundColor(sheetBg);
        _titleLabel->SetForegroundColor(_materialColorScheme->onSurface);
        _layoutLabel->SetBackgroundColor(sheetBg);
        _layoutLabel->SetForegroundColor(_materialColorScheme->onSurfaceVariant);
        _sortingLabel->SetBackgroundColor(sheetBg);
        _sortingLabel->SetForegroundColor(_materialColorScheme->onSurfaceVariant);

        for (int i = 0; i < CHIP_COUNT; ++i)
        {
            bool hi = (i == _focusedChip || i == _pressedChip);
            _chipLabels[i]->SetBackgroundColor(hi ? chipHiBg : sheetBg);
            _chipLabels[i]->SetForegroundColor(hi ? _materialColorScheme->primary : _materialColorScheme->onSurface);

            if (hi && _chipCapVramOffset != 0)
            {
                const auto& c = CHIP_LAYOUTS[i];
                int cy = _position.y + c.y;
                u32 pillPalRow = graphicsContext.GetPaletteManager().AllocRow(
                    GradientPalette(chipHiBg, chipHiBg), cy, cy + 16);
                RoundedPillTiles::DrawPill32x16(graphicsContext,
                    _position.x + c.x, cy, c.w,
                    _chipCapVramOffset, _chipMidVramOffset, pillPalRow);
            }
        }

        BottomSheetView::Draw(graphicsContext);
    }
    graphicsContext.SetPriority(oldPrio);
    graphicsContext.ResetClipArea();
}

bool DisplaySettingsBottomSheetView::HandleInput(
    const InputProvider& inputProvider, FocusManager& focusManager)
{
    (void)focusManager;
    if (inputProvider.Triggered(InputKey::B) || inputProvider.Triggered(InputKey::Start))
    {
        _viewModel->Close();
        return true;
    }
    if (_focusedChip >= 0 && inputProvider.Triggered(InputKey::A))
    {
        ActivateChip(_focusedChip);
        return true;
    }
    return false;
}

void DisplaySettingsBottomSheetView::HandlePenDown(const Point& touchPoint, FocusManager& focusManager)
{
    BottomSheetView::HandlePenDown(touchPoint, focusManager);
    _pressedChip = HitTestChip(touchPoint);
    if (_pressedChip >= 0)
    {
        _focusedChip = _pressedChip;
        focusManager.Focus(_chipLabels[_focusedChip]);
    }
    else
    {
        _focusedChip = -1;
    }
}

void DisplaySettingsBottomSheetView::HandlePenMove(const Point& touchPoint, FocusManager& focusManager)
{
    BottomSheetView::HandlePenMove(touchPoint, focusManager);
    if (_pressedChip >= 0 && HitTestChip(touchPoint) != _pressedChip)
        _pressedChip = -1;
}

void DisplaySettingsBottomSheetView::HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager)
{
    int hit = HitTestChip(lastTouchPoint);
    if (_pressedChip >= 0 && hit == _pressedChip)
    {
        ActivateChip(hit);
    }
    _pressedChip = -1;
    BottomSheetView::HandlePenUp(lastTouchPoint, focusManager);
}

SharedPtr<View> DisplaySettingsBottomSheetView::MoveFocus(const SharedPtr<View>& currentFocus,
    FocusMoveDirection direction, View* source)
{
    (void)source;
    if (currentFocus.GetPointer() == _themeButton.GetPointer())
    {
        _focusedChip = -1;
        if (direction == FocusMoveDirection::Left)
            return _activityButton;
        if (direction == FocusMoveDirection::Down)
            return _layoutOptions[0];
        return nullptr;
    }
    if (currentFocus.GetPointer() == _activityButton.GetPointer())
    {
        _focusedChip = -1;
        if (direction == FocusMoveDirection::Left)
            return _notesButton;
        if (direction == FocusMoveDirection::Right)
            return _themeButton;
        if (direction == FocusMoveDirection::Down)
            return _layoutOptions[0];
        return nullptr;
    }
    if (currentFocus.GetPointer() == _notesButton.GetPointer())
    {
        _focusedChip = -1;
        if (direction == FocusMoveDirection::Left && _hasSlot2Gba)
            return _slot2Button;
        if (direction == FocusMoveDirection::Right)
            return _activityButton;
        if (direction == FocusMoveDirection::Down)
            return _layoutOptions[0];
        return nullptr;
    }
    if (_hasSlot2Gba && currentFocus.GetPointer() == _slot2Button.GetPointer())
    {
        _focusedChip = -1;
        if (direction == FocusMoveDirection::Right)
            return _notesButton;
        if (direction == FocusMoveDirection::Down)
            return _layoutOptions[0];
        return nullptr;
    }

    int idx = 0;
    for (auto& layoutOption : _layoutOptions)
    {
        if (currentFocus.GetPointer() == layoutOption.GetPointer())
        {
            _focusedChip = -1;
            if (direction == FocusMoveDirection::Left)
            {
                if (--idx < 0) idx += _layoutOptions.size();
                return _layoutOptions[idx];
            }
            if (direction == FocusMoveDirection::Right)
            {
                if (++idx >= (int)_layoutOptions.size()) idx = 0;
                return _layoutOptions[idx];
            }
            if (direction == FocusMoveDirection::Up)
                return _themeButton;
            if (idx >= (int)_sortOptions.size())
                idx = _sortOptions.size() - 1;
            return _sortOptions[idx];
        }
        idx++;
    }

    idx = 0;
    for (auto& sortOption : _sortOptions)
    {
        if (currentFocus.GetPointer() == sortOption.GetPointer())
        {
            if (direction == FocusMoveDirection::Left)
            {
                if (--idx < 0) idx += _sortOptions.size();
                return _sortOptions[idx];
            }
            if (direction == FocusMoveDirection::Right)
            {
                if (++idx >= (int)_sortOptions.size()) idx = 0;
                return _sortOptions[idx];
            }
            if (direction == FocusMoveDirection::Up)
                return _layoutOptions[std::min<int>(idx, _layoutOptions.size() - 1)];
            if (direction == FocusMoveDirection::Down)
            {
                _focusedChip = 0;
                return _chipLabels[0];
            }
        }
        idx++;
    }

    for (int i = 0; i < CHIP_COUNT; ++i)
    {
        if (currentFocus.GetPointer() == _chipLabels[i].GetPointer())
        {
            if (direction == FocusMoveDirection::Left)
            {
                _focusedChip = (i + CHIP_COUNT - 1) % CHIP_COUNT;
                return _chipLabels[_focusedChip];
            }
            if (direction == FocusMoveDirection::Right)
            {
                _focusedChip = (i + 1) % CHIP_COUNT;
                return _chipLabels[_focusedChip];
            }
            int row = CHIP_LAYOUTS[i].row;
            if (direction == FocusMoveDirection::Up)
            {
                if (row == 0)
                {
                    _focusedChip = -1;
                    return _sortOptions[i == 0 ? 0 : 1];
                }
                int targetRow = row - 1;
                int targetX = CHIP_LAYOUTS[i].x;
                int best = 0;
                int bestDist = 9999;
                for (int c = 0; c < CHIP_COUNT; ++c)
                {
                    if (CHIP_LAYOUTS[c].row != targetRow) continue;
                    int d = std::abs(static_cast<int>(CHIP_LAYOUTS[c].x) - targetX);
                    if (d < bestDist) { bestDist = d; best = c; }
                }
                _focusedChip = best;
                return _chipLabels[best];
            }
            if (direction == FocusMoveDirection::Down && row < 2)
            {
                int targetRow = row + 1;
                int targetX = CHIP_LAYOUTS[i].x;
                int best = 0;
                int bestDist = 9999;
                for (int c = 0; c < CHIP_COUNT; ++c)
                {
                    if (CHIP_LAYOUTS[c].row != targetRow) continue;
                    int d = std::abs(static_cast<int>(CHIP_LAYOUTS[c].x) - targetX);
                    if (d < bestDist) { bestDist = d; best = c; }
                }
                _focusedChip = best;
                return _chipLabels[best];
            }
            return nullptr;
        }
    }

    return nullptr;
}

void DisplaySettingsBottomSheetView::SetGraphics(
    const IconButton2DView::VramToken& iconButtonVramToken)
{
    if (_hasSlot2Gba)
        _slot2Button->SetGraphics(iconButtonVramToken);
    _notesButton->SetGraphics(iconButtonVramToken);
    _activityButton->SetGraphics(iconButtonVramToken);
    _themeButton->SetGraphics(iconButtonVramToken);
    for (auto& layoutOption : _layoutOptions)
    {
        layoutOption->SetGraphics(iconButtonVramToken);
    }
    for (auto& sortOption : _sortOptions)
    {
        sortOption->SetGraphics(iconButtonVramToken);
    }
}

void DisplaySettingsBottomSheetView::Close()
{
    _focusedChip = -1;
    _viewModel->Close();
}

u32 DisplaySettingsBottomSheetView::LoadIcon(IVramManager& vramManager,
    const unsigned int* tiles, u32 tilesLength) const
{
    u32 vramOffset = vramManager.Alloc(tilesLength);
    dma_ntrCopy32(3, tiles, vramManager.GetVramAddress(vramOffset), tilesLength);
    return vramOffset;
}
