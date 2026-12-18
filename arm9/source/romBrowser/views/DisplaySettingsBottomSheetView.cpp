#include "common.h"
#include <algorithm>
#include <nds/arm9/cache.h>
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "core/math/RgbMixer.h"
#include "gui/GraphicsContext.h"
#include "gui/OamBuilder.h"
#include "gui/palette/DirectPalette.h"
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
#include "coverflowIcon.h"
#include "../IRomBrowserController.h"
#include "gui/input/InputProvider.h"
#include "themes/material/MaterialColorScheme.h"
#include "themes/sakura/SakuraColorPalette.h"
#include "themes/IFontRepository.h"
#include "bgm/UiSoundService.h"
#include "services/settings/BackdropFxCatalog.h"
#include "DisplaySettingsBottomSheetView.h"

namespace
{
    constexpr int TITLE_LABEL_X = 14;
    constexpr int TITLE_LABEL_Y = 9;
    constexpr int THEMES_BTN_X  = 68;
    constexpr int PORTRAIT_X = 212;
    constexpr int PORTRAIT_Y = 2;
    constexpr int THEMES_BTN_Y  = 7;
    constexpr int THEMES_BTN_W  = 60;

    constexpr int LAYOUT_LABEL_X = 14;
    constexpr int LAYOUT_LABEL_Y = 36;
    constexpr int SORTING_LABEL_X = 14;
    constexpr int SORTING_LABEL_Y = 64;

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
        s8 row;
    };

    // Readable 2-column Display Studio controls + compact Shuffle chip next to Sort + header Profile switcher
    constexpr ChipLayout CHIP_LAYOUTS[10] =
    {
        { 168,  60,  76,  0 }, // 0: Theme Shuffle
        {  14,  86, 110,  1 }, // 1: Accent Preset
        { 132,  86, 112,  1 }, // 2: Dark/Light Mode
        {  14, 103, 110,  2 }, // 3: Grid Rows (1/2/3)
        { 132, 103, 112,  2 }, // 4: Backdrop FX
        {  14, 120, 110,  3 }, // 5: Gift Wrap Mode
        { 132, 120, 112,  3 }, // 6: Clean Names
        {  14, 137, 110,  4 }, // 7: UI Sound FX
        { 132, 137, 112,  4 }, // 8: Music / BGM
        { 132,   8,  74, -1 }, // 9: CycleProfile
    };
}

DisplaySettingsBottomSheetView::DisplaySettingsBottomSheetView(
    DisplaySettingsViewModel* viewModel, const MaterialColorScheme* materialColorScheme,
    const IFontRepository* fontRepository)
    : _viewModel(viewModel)
    , _titleLabel(Label2DView::CreateShared(52, 16, 20, fontRepository->GetFont(FontType::Medium11)))
    , _themesPillLabel(Label2DView::CreateShared(THEMES_BTN_W - 8, 16, 16, fontRepository->GetFont(FontType::Medium7_5)))
    , _layoutLabel(Label2DView::CreateShared(52, 16, 16, fontRepository->GetFont(FontType::Regular10)))
    , _sortingLabel(Label2DView::CreateShared(52, 16, 16, fontRepository->GetFont(FontType::Regular10)))
    , _materialColorScheme(materialColorScheme)
{
    _titleLabel->SetText("Display");
    AddChildTail(_titleLabel.GetPointer());

    _themesPillLabel->SetHorizontalAlignment(Alignment::Center);
    _themesPillLabel->SetText("Themes \xE2\x80\xBA");
    AddChildTail(_themesPillLabel.GetPointer());

    _layoutLabel->SetText("Layout");
    AddChildTail(_layoutLabel.GetPointer());
    _sortingLabel->SetText("Sort");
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
        auto chip = Label2DView::CreateShared(CHIP_LAYOUTS[i].w - 10, 16, 22, fontRepository->GetFont(FontType::Medium7_5));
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
        self->CancelPinEntry(false);
        self->_focusedChip = -1;
        self->_themesFocused = false;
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
        self->CancelPinEntry(false);
        self->_focusedChip = -1;
        self->_themesFocused = false;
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
        _portraitVramOffset = objVramManager->Alloc(sizeof(_portrait.tiles));
        _portraitVram = objVramManager->GetVramAddress(_portraitVramOffset);
        _portraitDirty = _portrait.Ready();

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
        CopyCpu32ToVram(capBuf, objVramManager->GetVramAddress(_chipCapVramOffset), RoundedPillTiles::TILE32x16_BYTES);

        _chipMidVramOffset = objVramManager->Alloc(RoundedPillTiles::TILE32x16_BYTES);
        CopyCpu32ToVram(midBuf, objVramManager->GetVramAddress(_chipMidVramOffset), RoundedPillTiles::TILE32x16_BYTES);
    }
}

Rectangle DisplaySettingsBottomSheetView::GetThemesButtonRect() const
{
    return Rectangle(_position.x + THEMES_BTN_X, _position.y + THEMES_BTN_Y, THEMES_BTN_W, 18);
}

Rectangle DisplaySettingsBottomSheetView::GetChipRect(int idx) const
{
    const auto& c = CHIP_LAYOUTS[idx];
    return Rectangle(_position.x + c.x, _position.y + c.y, c.w, 16);
}

int DisplaySettingsBottomSheetView::HitTestChip(const Point& p) const
{
    if (ShowPortrait() && Rectangle(_position.x + PORTRAIT_X, _position.y + PORTRAIT_Y, 32, 32).Contains(p))
        return PROFILE_CHIP_IDX;
    for (int i = 0; i < CHIP_COUNT; ++i)
    {
        if (GetChipRect(i).Contains(p))
            return i;
    }
    return -1;
}

void DisplaySettingsBottomSheetView::CancelPinEntry(bool showToast)
{
    if (!_pinEntryActive)
        return;
    _pinEntryActive = false;
    _pinAttemptLen = 0;
    _pinAttempt[0] = '\0';
    _pendingPinUid[0] = '\0';
    if (showToast)
        _viewModel->ShowToast("PIN Cancelled");
    RefreshChipTexts(true);
}

void DisplaySettingsBottomSheetView::ActivateChip(int idx)
{
    if (idx != PROFILE_CHIP_IDX && _pinEntryActive)
        CancelPinEntry(false);

    switch (idx)
    {
        case 0: _viewModel->CycleThemeShuffle(); break;
        case 1: _viewModel->CycleAccentPreset(); break;
        case 2: _viewModel->CycleDarkModeOverride(); break;
        case 3: _viewModel->CycleGridZoom(); break;
        case 4: _viewModel->CycleBackdropFx(); break;
        case 5: _viewModel->ToggleGiftWrapMode(); break;
        case 6: _viewModel->ToggleCleanFilenames(); break;
        case 7: _viewModel->ToggleUiSounds(); break;
        case 8: _viewModel->ToggleBgm(); break;
        case PROFILE_CHIP_IDX:
        {
            if (_pinEntryActive)
            {
                CancelPinEntry(true);
                gUiSoundService.Play(UiSound::Cancel);
                break;
            }
            if (_viewModel->GetProfileCount() > 1 && _viewModel->NextProfileRequiresPin())
            {
                _pinEntryActive = true;
                _pinAttemptLen = 0;
                _pinAttempt[0] = '\0';
                StringUtil::Copy(_pendingPinUid, _viewModel->GetNextProfileUid(), sizeof(_pendingPinUid));
                char msg[40]{};
                mini_snprintf(msg, sizeof(msg), "PIN for %s", _viewModel->GetNextProfileName());
                _viewModel->ShowToast(msg);
                gUiSoundService.Play(UiSound::ScrollTick);
            }
            else
            {
                _viewModel->CycleProfile();
            }
            break;
        }
        default: break;
    }
    RefreshChipTexts(true);
}

void DisplaySettingsBottomSheetView::RefreshChipTexts(bool force)
{
    const auto& s = _viewModel->GetAppSettings();
    auto fxMode = ResolveDsBackdropFxFromCatalog(s.backdropFxId.GetString(), s.reducedMotion);
    u32 fxIdHash = 0;
    const char* fxIdStr = s.backdropFxId.GetString();
    for (int i = 0; fxIdStr && fxIdStr[i] != '\0'; ++i)
        fxIdHash = fxIdHash * 31u + static_cast<u8>(fxIdStr[i]);
    u32 nameHash = 0;
    const auto& player = _viewModel->GetActiveProfile();
    if (_portrait.Refresh(player.uid8, player.avatarId))
        _portraitDirty = true;
    const char* profName = player.displayName.c_str();
    for (int i = 0; profName && profName[i] != '\0'; ++i)
        nameHash = nameHash * 31u + static_cast<u8>(profName[i]);
    u32 sig = (static_cast<u32>(s.accentPreset & 7))
        | (static_cast<u32>(s.darkModeOverride & 3) << 3)
        | (static_cast<u32>(s.themeShuffleMode & 3) << 5)
        | (static_cast<u32>(s.gridRows & 3) << 7)
        | (static_cast<u32>(s.giftWrapMode ? 1 : 0) << 9)
        | (static_cast<u32>(static_cast<u8>(fxMode) & 3) << 10)
        | (static_cast<u32>(s.uiSoundsEnabled ? 1 : 0) << 12)
        | (static_cast<u32>(s.bgmEnabled ? 1 : 0) << 13)
        | (static_cast<u32>(s.cleanFilenames ? 1 : 0) << 14)
        | (static_cast<u32>(_pinEntryActive ? 1 : 0) << 15)
        | (static_cast<u32>(_pinAttemptLen & 7) << 16)
        | (static_cast<u32>(s.reducedMotion ? 1 : 0) << 19)
        | (((nameHash ^ fxIdHash) & 0xFFFu) << 20);
    if (!force && sig == _chipRefreshSig)
        return;
    _chipRefreshSig = sig;

    char buf[48];
    mini_snprintf(buf, sizeof(buf), "Shuf: %s", SakuraColorPalette::SHUFFLE_NAMES[s.themeShuffleMode % 3]);
    _chipLabels[0]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Accent: %s", SakuraColorPalette::PRESET_NAMES[s.accentPreset % 6]);
    _chipLabels[1]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Mode: %s", SakuraColorPalette::MODE_NAMES[s.darkModeOverride % 3]);
    _chipLabels[2]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Grid: %u %s", s.gridRows, s.gridRows == 1 ? "Row" : "Rows");
    _chipLabels[3]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Fx: %s",
        GetDsBackdropFxDisplayName(s.backdropFxId.GetString(), s.reducedMotion));
    _chipLabels[4]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Gifts: %s", s.giftWrapMode ? "On" : "Off");
    _chipLabels[5]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Names: %s", s.cleanFilenames ? "Clean" : "Raw");
    _chipLabels[6]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Sounds: %s", s.uiSoundsEnabled ? "On" : "Off");
    _chipLabels[7]->SetText(buf);

    mini_snprintf(buf, sizeof(buf), "Music: %s", s.bgmEnabled ? "On" : "Off");
    _chipLabels[8]->SetText(buf);

    // Keep instructions and a touch escape visible when the toast fades.
    _titleLabel->SetText(_pinEntryActive ? "4 keys" : "Display");
    _themesPillLabel->SetText(_pinEntryActive ? "Cancel" : "Themes \xE2\x80\xBA");
    if (_pinEntryActive)
    {
        char dots[5] = "____";
        for (u8 i = 0; i < _pinAttemptLen && i < 4; ++i)
            dots[i] = '*';
        mini_snprintf(buf, sizeof(buf), "PIN: %s", dots);
    }
    else
    {
        mini_snprintf(buf, sizeof(buf), "%s", profName ? profName : "Owner");
    }
    _chipLabels[PROFILE_CHIP_IDX]->SetText(buf);
}

void DisplaySettingsBottomSheetView::UpdateLabels()
{
    _titleLabel->SetPosition(_position.x + TITLE_LABEL_X, _position.y + TITLE_LABEL_Y);
    _themesPillLabel->SetPosition(_position.x + THEMES_BTN_X + 4, _position.y + THEMES_BTN_Y + 2);
    _layoutLabel->SetPosition(_position.x + LAYOUT_LABEL_X, _position.y + LAYOUT_LABEL_Y);
    _sortingLabel->SetPosition(_position.x + SORTING_LABEL_X, _position.y + SORTING_LABEL_Y);
    for (int i = 0; i < CHIP_COUNT; ++i)
    {
        _chipLabels[i]->SetPosition(_position.x + CHIP_LAYOUTS[i].x + 6, _position.y + CHIP_LAYOUTS[i].y + 1);
    }
}

void DisplaySettingsBottomSheetView::Update()
{
    BottomSheetView::Update();
    UpdateLabels();
    RefreshChipTexts(false);

    auto selectedDisplayMode = _viewModel->GetRomBrowserDisplayMode();
    int x = 66;
    u32 idx = 0;
    for (auto& layoutOption : _layoutOptions)
    {
        layoutOption->SetPosition(x, _position.y + 28);
        layoutOption->SetState(sRomBrowserDisplayModes[idx] == selectedDisplayMode
            ? IconButtonView::State::ToggleSelected
            : IconButtonView::State::ToggleUnselected);
        x += 34;
        idx++;
    }
    auto selectedSortMode = _viewModel->GetRomBrowserSortMode();
    x = 66;
    idx = 0;
    for (auto& sortOption : _sortOptions)
    {
        sortOption->SetPosition(x, _position.y + 56);
        sortOption->SetState(sRomBrowserSortModes[idx] == selectedSortMode
            ? IconButtonView::State::ToggleSelected
            : IconButtonView::State::ToggleUnselected);
        x += 32;
        idx++;
    }
}

void DisplaySettingsBottomSheetView::VBlank()
{
    BottomSheetView::VBlank();
    if (_portraitDirty && _portraitVram)
    {
        CopyCpu32ToVram(_portrait.tiles, _portraitVram, sizeof(_portrait.tiles));
        _portraitDirty = false;
    }
}

void DisplaySettingsBottomSheetView::DrawPortrait(GraphicsContext& graphicsContext)
{
    const int x = _position.x + PORTRAIT_X;
    const int y = _position.y + PORTRAIT_Y;
    auto& oam = graphicsContext.GetOamManager();
    if (!ShowPortrait() || !graphicsContext.IsVisible(Rectangle(x, y, 32, 32)) || !oam.HasFreeOam())
        return;

    const u32 row = graphicsContext.GetPaletteManager().AllocRow(DirectPalette(_portrait.palette), y, y + 32);
    if (row == PALETTE_MANAGER_ROW_IDX_INVALID)
        return;
    OamBuilder::OamWithSize<32, 32>(x, y, _portraitVramOffset >> 7)
        .WithPalette16(row)
        .WithPriority(graphicsContext.GetPriority())
        .Build(*oam.AllocOams(1));
}

void DisplaySettingsBottomSheetView::Draw(GraphicsContext& graphicsContext)
{
    graphicsContext.SetClipArea(GetBounds());
    u32 oldPrio = graphicsContext.SetPriority(1);
    {
        auto sheetBg = _materialColorScheme->GetColor(md::sys::color::surfaceContainerLow);
        auto chipRestBg = RgbMixer::Lerp(sheetBg, _materialColorScheme->onSurface, 7, 100);
        auto chipHiBg = RgbMixer::Lerp(sheetBg, _materialColorScheme->primary, 26, 100);
        bool themeHi = (_themesFocused || _themesPressed);
        auto themePillBg = themeHi ? _materialColorScheme->primary : chipHiBg;

        _titleLabel->SetBackgroundColor(sheetBg);
        _titleLabel->SetForegroundColor(_materialColorScheme->onSurface);

        _themesPillLabel->SetBackgroundColor(themePillBg);
        _themesPillLabel->SetForegroundColor(themeHi ? _materialColorScheme->onPrimary : _materialColorScheme->primary);
        if (_chipCapVramOffset != 0)
        {
            int ty = _position.y + THEMES_BTN_Y + 1;
            u32 palRow = graphicsContext.GetPaletteManager().AllocRow(
                GradientPalette(themePillBg, themePillBg), ty, ty + 16);
            RoundedPillTiles::DrawPill32x16(graphicsContext,
                _position.x + THEMES_BTN_X, ty, THEMES_BTN_W,
                _chipCapVramOffset, _chipMidVramOffset, palRow);
        }

        _layoutLabel->SetBackgroundColor(sheetBg);
        _layoutLabel->SetForegroundColor(_materialColorScheme->onSurfaceVariant);
        _sortingLabel->SetBackgroundColor(sheetBg);
        _sortingLabel->SetForegroundColor(_materialColorScheme->onSurfaceVariant);

        for (int i = 0; i < CHIP_COUNT; ++i)
        {
            bool hi = (i == _focusedChip || i == _pressedChip);
            auto cBg = hi ? chipHiBg : chipRestBg;
            _chipLabels[i]->SetBackgroundColor(cBg);
            _chipLabels[i]->SetForegroundColor(hi ? _materialColorScheme->primary : _materialColorScheme->onSurface);

            if (_chipCapVramOffset != 0)
            {
                const auto& c = CHIP_LAYOUTS[i];
                int cy = _position.y + c.y;
                u32 pillPalRow = graphicsContext.GetPaletteManager().AllocRow(
                    GradientPalette(cBg, cBg), cy, cy + 16);
                RoundedPillTiles::DrawPill32x16(graphicsContext,
                    _position.x + c.x, cy, c.w,
                    _chipCapVramOffset, _chipMidVramOffset, pillPalRow);
            }
        }

        BottomSheetView::Draw(graphicsContext);
        DrawPortrait(graphicsContext);
    }
    graphicsContext.SetPriority(oldPrio);
    graphicsContext.ResetClipArea();
}

bool DisplaySettingsBottomSheetView::HandleInput(
    const InputProvider& inputProvider, FocusManager& focusManager)
{
    (void)focusManager;
    if (_pinEntryActive)
    {
        if (inputProvider.Triggered(InputKey::Start | InputKey::Select))
        {
            CancelPinEntry(true);
            gUiSoundService.Play(UiSound::Cancel);
            return true;
        }
        char keyChar = 0;
        if (inputProvider.Triggered(InputKey::DpadUp)) keyChar = 'U';
        else if (inputProvider.Triggered(InputKey::DpadDown)) keyChar = 'D';
        else if (inputProvider.Triggered(InputKey::DpadLeft)) keyChar = 'L';
        else if (inputProvider.Triggered(InputKey::DpadRight)) keyChar = 'R';
        else if (inputProvider.Triggered(InputKey::A)) keyChar = 'A';
        else if (inputProvider.Triggered(InputKey::B)) keyChar = 'B';
        else if (inputProvider.Triggered(InputKey::X)) keyChar = 'X';
        else if (inputProvider.Triggered(InputKey::Y)) keyChar = 'Y';

        if (keyChar != 0)
        {
            _pinAttempt[_pinAttemptLen++] = keyChar;
            _pinAttempt[_pinAttemptLen] = '\0';
            gUiSoundService.Play(UiSound::ScrollTick);
            if (_pinAttemptLen >= 4)
            {
                char targetUid[9]{};
                char attempt[5]{};
                StringUtil::Copy(targetUid, _pendingPinUid, sizeof(targetUid));
                StringUtil::Copy(attempt, _pinAttempt, sizeof(attempt));
                _pinEntryActive = false;
                _pinAttemptLen = 0;
                _pinAttempt[0] = '\0';
                _pendingPinUid[0] = '\0';
                _viewModel->SwitchProfileWithPin(targetUid, attempt);
            }
            RefreshChipTexts(true);
            return true;
        }
        return true;
    }

    if (inputProvider.Triggered(InputKey::B) || inputProvider.Triggered(InputKey::Start))
    {
        _viewModel->Close();
        return true;
    }
    if (inputProvider.Triggered(InputKey::A))
    {
        if (_themesFocused)
        {
            _viewModel->GotoSettingsScreen();
            return true;
        }
        if (_focusedChip >= 0)
        {
            ActivateChip(_focusedChip);
            return true;
        }
    }
    return false;
}

void DisplaySettingsBottomSheetView::HandlePenDown(const Point& touchPoint, FocusManager& focusManager)
{
    BottomSheetView::HandlePenDown(touchPoint, focusManager);
    _themesPressed = GetThemesButtonRect().Contains(touchPoint);
    if (_themesPressed)
    {
        _themesFocused = true;
        _focusedChip = -1;
        focusManager.Focus(_themesPillLabel);
        return;
    }
    _pressedChip = HitTestChip(touchPoint);
    if (_pressedChip >= 0)
    {
        _themesFocused = false;
        _focusedChip = _pressedChip;
        focusManager.Focus(_chipLabels[_focusedChip]);
    }
    else
    {
        _themesFocused = false;
        _focusedChip = -1;
    }
}

void DisplaySettingsBottomSheetView::HandlePenMove(const Point& touchPoint, FocusManager& focusManager)
{
    BottomSheetView::HandlePenMove(touchPoint, focusManager);
    if (_themesPressed && !GetThemesButtonRect().Contains(touchPoint))
        _themesPressed = false;
    if (_pressedChip >= 0 && HitTestChip(touchPoint) != _pressedChip)
        _pressedChip = -1;
}

void DisplaySettingsBottomSheetView::HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager)
{
    if (_themesPressed && GetThemesButtonRect().Contains(lastTouchPoint))
    {
        _themesPressed = false;
        if (_pinEntryActive)
        {
            CancelPinEntry(true);
            gUiSoundService.Play(UiSound::Cancel);
        }
        else
            _viewModel->GotoSettingsScreen();
        BottomSheetView::HandlePenUp(lastTouchPoint, focusManager);
        return;
    }
    _themesPressed = false;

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
    if (currentFocus.GetPointer() == _themesPillLabel.GetPointer())
    {
        if (direction == FocusMoveDirection::Right)
        {
            _themesFocused = false;
            _focusedChip = PROFILE_CHIP_IDX;
            return _chipLabels[PROFILE_CHIP_IDX];
        }
        if (direction == FocusMoveDirection::Down)
        {
            _themesFocused = false;
            _focusedChip = -1;
            return _layoutOptions[0];
        }
        return nullptr;
    }

    int idx = 0;
    for (auto& layoutOption : _layoutOptions)
    {
        if (currentFocus.GetPointer() == layoutOption.GetPointer())
        {
            _focusedChip = -1;
            _themesFocused = false;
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
            {
                if (idx >= 2)
                {
                    _focusedChip = PROFILE_CHIP_IDX;
                    return _chipLabels[PROFILE_CHIP_IDX];
                }
                _themesFocused = true;
                return _themesPillLabel;
            }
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
            _themesFocused = false;
            if (direction == FocusMoveDirection::Left)
            {
                if (--idx < 0) idx += _sortOptions.size();
                return _sortOptions[idx];
            }
            if (direction == FocusMoveDirection::Right)
            {
                if (idx == (int)_sortOptions.size() - 1)
                {
                    _focusedChip = 0;
                    return _chipLabels[0];
                }
                return _sortOptions[idx + 1];
            }
            if (direction == FocusMoveDirection::Up)
            {
                _focusedChip = -1;
                return _layoutOptions[std::min<int>(idx, _layoutOptions.size() - 1)];
            }
            if (direction == FocusMoveDirection::Down)
            {
                _focusedChip = 1;
                return _chipLabels[1];
            }
        }
        idx++;
    }

    for (int i = 0; i < CHIP_COUNT; ++i)
    {
        if (currentFocus.GetPointer() == _chipLabels[i].GetPointer())
        {
            _themesFocused = false;
            if (i == PROFILE_CHIP_IDX)
            {
                if (direction == FocusMoveDirection::Left)
                {
                    _focusedChip = -1;
                    _themesFocused = true;
                    return _themesPillLabel;
                }
                if (direction == FocusMoveDirection::Down)
                {
                    _focusedChip = -1;
                    return _layoutOptions[3];
                }
                return nullptr;
            }
            constexpr int BODY_CHIPS = PROFILE_CHIP_IDX;
            if (direction == FocusMoveDirection::Left)
            {
                if (i == 0)
                {
                    _focusedChip = -1;
                    return _sortOptions[2];
                }
                _focusedChip = (i + BODY_CHIPS - 1) % BODY_CHIPS;
                return _chipLabels[_focusedChip];
            }
            if (direction == FocusMoveDirection::Right)
            {
                _focusedChip = (i + 1) % BODY_CHIPS;
                return _chipLabels[_focusedChip];
            }
            int row = CHIP_LAYOUTS[i].row;
            if (direction == FocusMoveDirection::Up)
            {
                if (row == 0)
                {
                    _focusedChip = -1;
                    return _layoutOptions[3];
                }
                if (row == 1)
                {
                    if (i == 2)
                    {
                        _focusedChip = 0;
                        return _chipLabels[0];
                    }
                    _focusedChip = -1;
                    return _sortOptions[1];
                }
                int targetRow = row - 1;
                int targetX = CHIP_LAYOUTS[i].x;
                int best = 0;
                int bestDist = 9999;
                for (int c = 0; c < BODY_CHIPS; ++c)
                {
                    if (CHIP_LAYOUTS[c].row != targetRow) continue;
                    int d = std::abs(static_cast<int>(CHIP_LAYOUTS[c].x) - targetX);
                    if (d < bestDist) { bestDist = d; best = c; }
                }
                _focusedChip = best;
                return _chipLabels[best];
            }
            if (direction == FocusMoveDirection::Down && row < 4)
            {
                int targetRow = row + 1;
                int targetX = CHIP_LAYOUTS[i].x;
                int best = 0;
                int bestDist = 9999;
                for (int c = 0; c < BODY_CHIPS; ++c)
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
    CancelPinEntry(false);
    _focusedChip = -1;
    _themesFocused = false;
    _viewModel->Close();
}

u32 DisplaySettingsBottomSheetView::LoadIcon(IVramManager& vramManager,
    const unsigned int* tiles, u32 tilesLength) const
{
    u32 vramOffset = vramManager.Alloc(tilesLength);
    dma_ntrCopy32(3, tiles, vramManager.GetVramAddress(vramOffset), tilesLength);
    return vramOffset;
}
