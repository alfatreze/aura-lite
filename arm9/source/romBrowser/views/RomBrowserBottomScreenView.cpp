#include "common.h"
#include "core/mini-printf.h"
#include "core/math/RgbMixer.h"
#include "../viewModels/RomBrowserViewModel.h"
#include "../views/IconGridItemView.h"
#include "gui/GraphicsContext.h"
#include "gui/Gx.h"
#include "gui/IVramManager.h"
#include "gui/input/InputProvider.h"
#include "themes/IFontRepository.h"
#include "themes/material/MaterialColorScheme.h"
#include "bgm/IBgmService.h"
#include "bgm/UiSoundService.h"
#include "systemIpc.h"
#include "RomBrowserBottomScreenView.h"

namespace
{
    constexpr int DOCK_TOP_Y = 166;
    constexpr int DOCK_BTN_Y = 168;
    constexpr int DOCK_BTN_H = 20;

    void drawDockCapsule(int x, int y, int w, int h, s16 z, const Rgb<5, 5, 5>& fill, const Rgb<5, 5, 5>& border, u8 fillAlpha)
    {
        Gx::MtxIdentity();
        Gx::TexImageParam(0, false, false, false, false, GX_TEXSIZE_8,
            GX_TEXSIZE_8, GX_TEXFMT_NONE, false, GX_TEXGEN_NONE);

        auto emitQ = [&](int x0, int y0, int x1, int y1, const Rgb<5, 5, 5>& c, u8 a, s16 qz)
        {
            Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_FRONT,
                false, false, false, GX_DEPTH_FUNC_LESS, false, a, 24);
            Gx::Begin(GX_PRIMITIVE_QUAD);
            Gx::Color(c);
            gx_vtx16(static_cast<s16>(x0 << 6), static_cast<s16>(y0 << 3), static_cast<s16>(qz << 6));
            gx_vtx16(static_cast<s16>(x0 << 6), static_cast<s16>(y1 << 3), static_cast<s16>(qz << 6));
            gx_vtx16(static_cast<s16>(x1 << 6), static_cast<s16>(y1 << 3), static_cast<s16>(qz << 6));
            gx_vtx16(static_cast<s16>(x1 << 6), static_cast<s16>(y0 << 3), static_cast<s16>(qz << 6));
            Gx::End();
        };

        // Main chamfered pill body
        emitQ(x + 2, y + 1, x + w - 2, y + h - 1, fill, fillAlpha, z);
        emitQ(x + 1, y + 2, x + 2, y + h - 2, fill, fillAlpha, z);
        emitQ(x + w - 2, y + 2, x + w - 1, y + h - 2, fill, fillAlpha, z);
        // Subtle crisp 1px rim
        emitQ(x + 3, y, x + w - 3, y + 1, border, 28, z - 2);
        emitQ(x + 3, y + h - 1, x + w - 3, y + h, border, 28, z - 2);
        emitQ(x, y + 3, x + 1, y + h - 3, border, 28, z - 2);
        emitQ(x + w - 1, y + 3, x + w, y + h - 3, border, 28, z - 2);
        Gx::Color(31, 31, 31);
    }
}

RomBrowserBottomScreenView::RomBrowserBottomScreenView(
    RomBrowserBottomScreenViewModel* viewModel,
    const RomBrowserDisplayMode* displayMode,
    const IThemeFileIconFactory* themeFileIconFactory,
    const IRomBrowserViewFactory* romBrowserViewFactory,
    VBlankTextureLoader* vblankTextureLoader,
    const MaterialColorScheme* materialColorScheme,
    const IFontRepository* fontRepository)
    : _viewModel(viewModel)
    , _romBrowserViewFactory(romBrowserViewFactory)
    , _romBrowserDisplayMode(displayMode)
    , _themeFileIconFactory(themeFileIconFactory)
    , _materialColorScheme(materialColorScheme)
    , _romBrowserAppBarView(RomBrowserAppBarView::CreateShared(_viewModel->GetRomBrowserAppBarViewModel(),
        *displayMode, romBrowserViewFactory))
    , _playDockLabel(Label2DView::CreateShared(96, 16, 24, fontRepository->GetFont(FontType::Medium10)))
    , _optionsDockLabel(Label2DView::CreateShared(90, 16, 24, fontRepository->GetFont(FontType::Medium10)))
    , _vblankTextureLoader(vblankTextureLoader)
{
    _romBrowserAppBarView->SetParent(this);
    _playDockLabel->SetHorizontalAlignment(Alignment::Center);
    _optionsDockLabel->SetHorizontalAlignment(Alignment::Center);
    _playDockLabel->SetText("Play");
    _optionsDockLabel->SetText("Options \xC2\xB7 Y");
    _lastPlayDockText = "Play";

    _viewModel->GetRomBrowserAppBarViewModel()->SetRandomGameCallback([] (void* arg)
    {
        auto* self = static_cast<RomBrowserBottomScreenView*>(arg);
        if (self->_romBrowserView && self->_lastFocusManager)
        {
            self->_romBrowserView->SelectRandomGame(*self->_lastFocusManager);
        }
    }, this);
}

Rectangle RomBrowserBottomScreenView::GetPlayDockRect() const
{
    if (_romBrowserDisplayMode->IsVertical())
        return Rectangle(40, DOCK_BTN_Y, 108, DOCK_BTN_H);
    return Rectangle(10, DOCK_BTN_Y, 134, DOCK_BTN_H);
}

Rectangle RomBrowserBottomScreenView::GetOptionsDockRect() const
{
    if (_romBrowserDisplayMode->IsVertical())
        return Rectangle(154, DOCK_BTN_Y, 94, DOCK_BTN_H);
    return Rectangle(150, DOCK_BTN_Y, 96, DOCK_BTN_H);
}

void RomBrowserBottomScreenView::InitVram(const VramContext& vramContext)
{
    _romBrowserAppBarView->InitVram(vramContext);
    _playDockLabel->InitVram(vramContext);
    _optionsDockLabel->InitVram(vramContext);
}

void RomBrowserBottomScreenView::Update()
{
    _romBrowserAppBarView->Update();
    if (_romBrowserView && _viewModel->IsRomBrowserVisible())
    {
        _romBrowserView->Update();
    }

    const char* playTxt = _viewModel->GetSelectedPrimaryActionLabel();
    if (playTxt != _lastPlayDockText && strcmp(playTxt, _lastPlayDockText) != 0)
    {
        _lastPlayDockText = playTxt;
        _playDockLabel->SetText(playTxt);
    }

    Rectangle playR = GetPlayDockRect();
    Rectangle optR = GetOptionsDockRect();
    _playDockLabel->SetPosition(playR.GetLeft() + (playR.GetWidth() - 96) / 2, playR.GetTop() + 3);
    _optionsDockLabel->SetPosition(optR.GetLeft() + (optR.GetWidth() - 90) / 2, optR.GetTop() + 3);
    _playDockLabel->Update();
    _optionsDockLabel->Update();
}

void RomBrowserBottomScreenView::Draw(GraphicsContext& graphicsContext)
{
    _romBrowserAppBarView->Draw(graphicsContext);
    if (_romBrowserView && _viewModel->IsRomBrowserVisible())
    {
        _romBrowserView->Draw(graphicsContext);

        if (_viewModel->HasSelectedItem() && _materialColorScheme)
        {
            Rectangle playR = GetPlayDockRect();
            Rectangle optR = GetOptionsDockRect();

            auto playFill8 = (_pressedDockBtn == 0)
                ? RgbMixer::Lerp(_materialColorScheme->primary, _materialColorScheme->onPrimary, 16, 100)
                : _materialColorScheme->primary;
            auto optBase8 = RgbMixer::Lerp(_materialColorScheme->surfaceBright, _materialColorScheme->primary, 14, 100);
            auto optFill8 = (_pressedDockBtn == 1)
                ? RgbMixer::Lerp(optBase8, _materialColorScheme->primary, 24, 100)
                : optBase8;
            auto optBorder8 = RgbMixer::Lerp(optFill8, _materialColorScheme->primary, 36, 100);

            if (graphicsContext.IsVisible(playR))
            {
                drawDockCapsule(playR.GetLeft(), playR.GetTop(), playR.GetWidth(), playR.GetHeight(), 415,
                    Rgb<5, 5, 5>(playFill8), Rgb<5, 5, 5>(_materialColorScheme->primary), 31);
                _playDockLabel->SetBackgroundColor(playFill8);
                _playDockLabel->SetForegroundColor(_materialColorScheme->onPrimary);
                _playDockLabel->Draw(graphicsContext);
            }

            if (graphicsContext.IsVisible(optR))
            {
                drawDockCapsule(optR.GetLeft(), optR.GetTop(), optR.GetWidth(), optR.GetHeight(), 415,
                    Rgb<5, 5, 5>(optFill8), Rgb<5, 5, 5>(optBorder8), 29);
                _optionsDockLabel->SetBackgroundColor(optFill8);
                _optionsDockLabel->SetForegroundColor(_materialColorScheme->onSurface);
                _optionsDockLabel->Draw(graphicsContext);
            }
        }
    }
}

void RomBrowserBottomScreenView::VBlank()
{
    _romBrowserAppBarView->VBlank();
    _playDockLabel->VBlank();
    _optionsDockLabel->VBlank();
    if (_romBrowserView && _viewModel->IsRomBrowserVisible())
    {
        _romBrowserView->VBlank();
    }
}

SharedPtr<View> RomBrowserBottomScreenView::MoveFocus(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source)
{
    if (!currentFocus)
    {
        return nullptr;
    }
    if (source == _romBrowserAppBarView.GetPointer())
    {
        if (_romBrowserDisplayMode->IsVertical())
        {
            if (direction == FocusMoveDirection::Right)
            {
                return _romBrowserView->MoveFocus(currentFocus, direction, this);
            }
        }
        else
        {
            if (direction == FocusMoveDirection::Down)
            {
                return _romBrowserView->MoveFocus(currentFocus, direction, this);
            }
        }
        return nullptr;
    }
    else if (source == _romBrowserView.GetPointer())
    {
        if (_romBrowserDisplayMode->IsVertical())
        {
            if (direction == FocusMoveDirection::Left)
            {
                return _romBrowserAppBarView->MoveFocus(currentFocus, direction, this);
            }
        }
        else
        {
            if (direction == FocusMoveDirection::Up)
            {
                return _romBrowserAppBarView->MoveFocus(currentFocus, direction, this);
            }
        }
        return nullptr;
    }
    return nullptr;
}

bool RomBrowserBottomScreenView::HandleInput(const InputProvider& inputProvider, FocusManager& focusManager)
{
    _lastFocusManager = &focusManager;

    const bool lHeld = inputProvider.Current(InputKey::L);
    const bool rHeld = inputProvider.Current(InputKey::R);

    if (lHeld && rHeld)
    {
        _bothShouldersHeld = true;
    }

    // L + R + START toggles Kiosk Lock even while locked
    if (lHeld && rHeld && inputProvider.Triggered(InputKey::Start))
    {
        _shoulderChordUsed = true;
        auto* controller = _viewModel->GetRomBrowserViewModel().IsValid()
            ? _viewModel->GetRomBrowserViewModel()->GetRomBrowserController()
            : nullptr;
        if (controller)
        {
            auto& settings = controller->GetMutableAppSettings();
            settings.kioskMode = !settings.kioskMode;
            controller->SaveSettingsAsync();
            controller->ShowToast(settings.kioskMode ? "Kiosk ON (L+R+START)" : "Kiosk Lock: OFF");
            gUiSoundService.Play(UiSound::FavoriteToggle);
        }
        return true;
    }

    // L + R + SELECT jumps directly to the Hydra Switcher version picker
    if (lHeld && rHeld && inputProvider.Triggered(InputKey::Select))
    {
        _shoulderChordUsed = true;
        _viewModel->LaunchMultiShellSwitcher();
        return true;
    }

    if (lHeld && !rHeld)
    {
        if (inputProvider.Triggered(InputKey::DpadUp))
        {
            _shoulderChordUsed = true;
            _viewModel->StepGridZoom(-1);
            return true;
        }
        if (inputProvider.Triggered(InputKey::DpadDown))
        {
            _shoulderChordUsed = true;
            _viewModel->StepGridZoom(1);
            return true;
        }
        if (inputProvider.Triggered(InputKey::Y))
        {
            _shoulderChordUsed = true;
            u8 maxLvl = 3;
            u8 curLvl = sys_cycleBacklightLevel(&maxLvl);
            if (_viewModel->GetRomBrowserViewModel().IsValid())
            {
                char msg[24];
                mini_snprintf(msg, sizeof(msg), "Brightness %u/%u", curLvl + 1, maxLvl + 1);
                _viewModel->GetRomBrowserViewModel()->GetRomBrowserController()->ShowToast(msg);
            }
            gUiSoundService.Play(UiSound::ScrollTick);
            return true;
        }
        if (inputProvider.Triggered(InputKey::X))
        {
            _shoulderChordUsed = true;
            _viewModel->OpenSelectedGameNotes();
            return true;
        }
        if (inputProvider.Triggered(InputKey::A))
        {
            _shoulderChordUsed = true;
            _viewModel->OpenActivityLog();
            return true;
        }
        if (inputProvider.Triggered(InputKey::Select))
        {
            _shoulderChordUsed = true;
            _viewModel->ShowSearch();
            return true;
        }
    }

    if (rHeld && !lHeld)
    {
        if (inputProvider.Triggered(InputKey::X))
        {
            _shoulderChordUsed = true;
            if (_romBrowserView)
                _romBrowserView->SelectRandomGame(focusManager);
            return true;
        }
        if (inputProvider.Triggered(InputKey::Y))
        {
            _shoulderChordUsed = true;
            _viewModel->ShuffleThemeNow();
            return true;
        }
    }

    // Fire shoulder-release actions only after chord opportunity ends
    if (!lHeld && !rHeld)
    {
        if (_bothShouldersHeld && !_shoulderChordUsed)
        {
            _bothShouldersHeld = false;
            _shoulderChordUsed = false;
            if (_bgmService)
            {
                _bgmService->NextTrack();
                if (_viewModel->GetRomBrowserViewModel().IsValid())
                    _viewModel->GetRomBrowserViewModel()->GetRomBrowserController()->ShowToast("BGM: Next Track");
                gUiSoundService.Play(UiSound::Confirm);
            }
            return true;
        }

        if (_romBrowserView && !_shoulderChordUsed)
        {
            if (inputProvider.Released(InputKey::L))
            {
                _bothShouldersHeld = false;
                _romBrowserView->JumpByLetter(-1, focusManager);
                return true;
            }
            if (inputProvider.Released(InputKey::R))
            {
                _bothShouldersHeld = false;
                _romBrowserView->JumpByLetter(1, focusManager);
                return true;
            }
        }
        _shoulderChordUsed = false;
        _bothShouldersHeld = false;
    }
    else if ((inputProvider.Released(InputKey::L) || inputProvider.Released(InputKey::R)) &&
             _bothShouldersHeld && !_shoulderChordUsed)
    {
        _shoulderChordUsed = true;
        _bothShouldersHeld = false;
        if (_bgmService)
        {
            _bgmService->NextTrack();
            if (_viewModel->GetRomBrowserViewModel().IsValid())
                _viewModel->GetRomBrowserViewModel()->GetRomBrowserController()->ShowToast("BGM: Next Track");
            gUiSoundService.Play(UiSound::Confirm);
        }
        return true;
    }

    if (lHeld || rHeld)
    {
        return true;
    }

    if (inputProvider.Triggered(InputKey::B))
    {
        _viewModel->NavigateUp();
        return true;
    }
    if (inputProvider.Triggered(InputKey::Start))
    {
        _viewModel->ShowDisplaySettings();
        return true;
    }
    if (inputProvider.Triggered(InputKey::Select))
    {
        _viewModel->CycleLayout();
        return true;
    }
    if (inputProvider.Triggered(InputKey::X))
    {
        _viewModel->ToggleSelectedFavorite();
        return true;
    }
    if (inputProvider.Triggered(InputKey::Y))
    {
        _viewModel->ShowSelectedGameInfo();
        return true;
    }
    return View::HandleInput(inputProvider, focusManager);
}

void RomBrowserBottomScreenView::HandlePenDown(const Point& touchPoint, FocusManager& focusManager)
{
    _lastFocusManager = &focusManager;
    _pressedDockBtn = -1;
    if (_viewModel->IsRomBrowserVisible() && _viewModel->HasSelectedItem() && touchPoint.y >= DOCK_TOP_Y)
    {
        if (GetPlayDockRect().Contains(touchPoint))
        {
            _pressedDockBtn = 0;
            return;
        }
        if (GetOptionsDockRect().Contains(touchPoint))
        {
            _pressedDockBtn = 1;
            return;
        }
    }
    _romBrowserAppBarView->HandlePenDown(touchPoint, focusManager);
    if (_romBrowserView && _viewModel->IsRomBrowserVisible())
    {
        _romBrowserView->HandlePenDown(touchPoint, focusManager);
    }
}

void RomBrowserBottomScreenView::HandlePenMove(const Point& touchPoint, FocusManager& focusManager)
{
    if (_pressedDockBtn >= 0)
    {
        if ((_pressedDockBtn == 0 && !GetPlayDockRect().Contains(touchPoint)) ||
            (_pressedDockBtn == 1 && !GetOptionsDockRect().Contains(touchPoint)))
        {
            _pressedDockBtn = -1;
        }
        return;
    }
    _romBrowserAppBarView->HandlePenMove(touchPoint, focusManager);
    if (_romBrowserView && _viewModel->IsRomBrowserVisible())
    {
        _romBrowserView->HandlePenMove(touchPoint, focusManager);
    }
}

void RomBrowserBottomScreenView::HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager)
{
    if (_pressedDockBtn >= 0)
    {
        int btn = _pressedDockBtn;
        _pressedDockBtn = -1;
        if (btn == 0 && GetPlayDockRect().Contains(lastTouchPoint))
        {
            _viewModel->LaunchSelected();
            return;
        }
        if (btn == 1 && GetOptionsDockRect().Contains(lastTouchPoint))
        {
            _viewModel->ShowSelectedGameInfo();
            return;
        }
        return;
    }
    _romBrowserAppBarView->HandlePenUp(lastTouchPoint, focusManager);
    if (_romBrowserView && _viewModel->IsRomBrowserVisible())
    {
        _romBrowserView->HandlePenUp(lastTouchPoint, focusManager);
    }
}

void RomBrowserBottomScreenView::RomBrowserViewModelInvalidated(const VramContext& vramContext)
{
    if (_viewModel->GetRomBrowserViewModel().IsValid())
    {
        _romBrowserView = RomBrowserView::CreateShared(
            _viewModel->GetRomBrowserViewModel(), *_romBrowserDisplayMode,
            _themeFileIconFactory, _romBrowserViewFactory, _vblankTextureLoader);
        _romBrowserView->SetParent(this);
        _romBrowserView->InitVram(vramContext);
    }
    else
    {
        _romBrowserView.Reset();
    }
}
