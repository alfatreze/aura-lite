#include "common.h"
#include "core/mini-printf.h"
#include "core/math/RgbMixer.h"
#include "gui/GraphicsContext.h"
#include "gui/VramContext.h"
#include "gui/IVramManager.h"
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
#include "themes/IFontRepository.h"
#include "systemIpc.h"
#include "DisplaySettingsBottomSheetView.h"

namespace
{
    constexpr int TITLE_LABEL_X = 16;
    constexpr int TITLE_LABEL_Y = 10;

    constexpr int SLOT2_BUTTON_X = 176;
    constexpr int THEME_BUTTON_X = 212;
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

    // 3 rows below Sorting with >= 3 px vertical gaps (all inside y+94..y+150)
    constexpr ChipLayout CHIP_LAYOUTS[9] =
    {
        {  14,  94, 118, 0 }, // 0: Accent
        { 138,  94, 104, 0 }, // 1: Mode
        {  14, 113,  74, 1 }, // 2: Petals
        {  92, 113,  72, 1 }, // 3: Bright
        { 168, 113,  74, 1 }, // 4: SFX
        {  14, 132,  58, 2 }, // 5: BGM
        {  76, 132,  56, 2 }, // 6: Clean
        { 136, 132,  50, 2 }, // 7: Cal
        { 190, 132,  54, 2 }  // 8: Lock
    };

    constexpr const char* ACCENT_NAMES[6] = { "Theme", "Sakura", "Indigo", "Matcha", "Amber", "Cobalt" };
    constexpr const char* MODE_NAMES[3]   = { "Auto", "Dark", "Light" };
    constexpr const char* PETAL_NAMES[4]  = { "Off", "Low", "Med", "High" };
}

DisplaySettingsBottomSheetView::DisplaySettingsBottomSheetView(
    DisplaySettingsViewModel* viewModel, const MaterialColorScheme* materialColorScheme,
    const IFontRepository* fontRepository)
    : _viewModel(viewModel)
    , _titleLabel(Label2DView::CreateShared(148, 16, 25, fontRepository->GetFont(FontType::Medium11)))
    , _slot2Button(IconButton2DView::CreateShared(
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

    _titleLabel->SetText(u"Display & Sakura");
    AddChildTail(_titleLabel.GetPointer());

    if (_hasSlot2Gba)
    {
        _slot2Button->SetAction([] (IconButtonView*, void*)
        {
            sys_bootSlot2Gba();
        }, this);
        AddChildTail(_slot2Button.GetPointer());
    }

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
        auto chip = Label2DView::CreateShared(CHIP_LAYOUTS[i].w, 16, 24, fontRepository->GetFont(FontType::Medium7_5));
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
        _themeButton->SetIconVramOffset(LoadIcon(*objVramManager, themeIconTiles, themeIconTilesLen));

        _layoutOptions[0]->SetIconVramOffset(LoadIcon(*objVramManager, hGridIconTiles, hGridIconTilesLen));
        _layoutOptions[1]->SetIconVramOffset(LoadIcon(*objVramManager, vGridIconTiles, vGridIconTilesLen));
        _layoutOptions[2]->SetIconVramOffset(LoadIcon(*objVramManager, bannerListIconTiles, bannerListIconTilesLen));
        _layoutOptions[3]->SetIconVramOffset(LoadIcon(*objVramManager, coverflowIconTiles, coverflowIconTilesLen));

        _sortOptions[0]->SetIconVramOffset(LoadIcon(*objVramManager, sortNameAscendingIconTiles, sortNameAscendingIconTilesLen));
        _sortOptions[1]->SetIconVramOffset(LoadIcon(*objVramManager, sortNameDescendingIconTiles, sortNameDescendingIconTilesLen));
        _sortOptions[2]->SetIconVramOffset(LoadIcon(*objVramManager, recentIconTiles, recentIconTilesLen));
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
        case 2: _viewModel->CyclePetalDensity(); break;
        case 3:
            _brightness = sys_cycleBacklightLevel(&_maxBrightness);
            gUiSoundService.Play(UiSound::ScrollTick);
            break;
        case 4: _viewModel->ToggleUiSounds(); break;
        case 5: _viewModel->ToggleBgm(); break;
        case 6: _viewModel->ToggleCleanFilenames(); break;
        case 7: _viewModel->ToggleShowCalendar(); break;
        case 8: _viewModel->ToggleKioskMode(); break;
        default: break;
    }
    RefreshChipTexts(true);
}

void DisplaySettingsBottomSheetView::RefreshChipTexts(bool force)
{
    const auto& s = _viewModel->GetAppSettings();
    u32 sig = (static_cast<u32>(s.accentPreset & 7))
        | (static_cast<u32>(s.darkModeOverride & 3) << 3)
        | (static_cast<u32>(s.petalDensity & 3) << 5)
        | (static_cast<u32>(_brightness & 7) << 7)
        | (static_cast<u32>(s.uiSoundsEnabled ? 1 : 0) << 10)
        | (static_cast<u32>(s.bgmEnabled ? 1 : 0) << 11)
        | (static_cast<u32>(s.cleanFilenames ? 1 : 0) << 12)
        | (static_cast<u32>(s.showCalendar ? 1 : 0) << 13)
        | (static_cast<u32>(s.kioskMode ? 1 : 0) << 14);
    if (!force && sig == _chipRefreshSig)
        return;
    _chipRefreshSig = sig;

    char buf[28];
    mini_snprintf(buf, sizeof(buf), "Accent: %s", ACCENT_NAMES[s.accentPreset % 6]);
    _chipLabels[0]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Mode: %s", MODE_NAMES[s.darkModeOverride % 3]);
    _chipLabels[1]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Petal:%s", PETAL_NAMES[s.petalDensity % 4]);
    _chipLabels[2]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Lum:%u/%u", _brightness + 1, _maxBrightness + 1);
    _chipLabels[3]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "SFX:%s", s.uiSoundsEnabled ? "On" : "Off");
    _chipLabels[4]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "BGM:%s", s.bgmEnabled ? "On" : "Off");
    _chipLabels[5]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Cln:%s", s.cleanFilenames ? "On" : "Off");
    _chipLabels[6]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Cal:%s", s.showCalendar ? "On" : "Off");
    _chipLabels[7]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Ksk:%s", s.kioskMode ? "On" : "Off");
    _chipLabels[8]->SetText(buf);
}

void DisplaySettingsBottomSheetView::UpdateLabels()
{
    _titleLabel->SetPosition(_position.x + TITLE_LABEL_X, _position.y + TITLE_LABEL_Y);
    _layoutLabel->SetPosition(_position.x + LAYOUT_LABEL_X, _position.y + LAYOUT_LABEL_Y);
    _sortingLabel->SetPosition(_position.x + SORTING_LABEL_X, _position.y + SORTING_LABEL_Y);
    for (int i = 0; i < CHIP_COUNT; ++i)
    {
        _chipLabels[i]->SetPosition(_position.x + CHIP_LAYOUTS[i].x, _position.y + CHIP_LAYOUTS[i].y);
    }
}

void DisplaySettingsBottomSheetView::Update()
{
    BottomSheetView::Update();
    if (_hasSlot2Gba)
        _slot2Button->SetPosition(_position.x + SLOT2_BUTTON_X, _position.y + HEADER_BUTTON_Y);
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
        if (direction == FocusMoveDirection::Left && _hasSlot2Gba)
            return _slot2Button;
        if (direction == FocusMoveDirection::Down)
            return _layoutOptions[0];
        return nullptr;
    }
    if (_hasSlot2Gba && currentFocus.GetPointer() == _slot2Button.GetPointer())
    {
        _focusedChip = -1;
        if (direction == FocusMoveDirection::Right)
            return _themeButton;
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
