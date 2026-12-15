#include "common.h"
#include "core/mini-printf.h"
#include "../viewModels/RomBrowserViewModel.h"
#include "../views/IconGridItemView.h"
#include "gui/GraphicsContext.h"
#include "gui/IVramManager.h"
#include "gui/input/InputProvider.h"
#include "bgm/IBgmService.h"
#include "bgm/UiSoundService.h"
#include "systemIpc.h"
#include "RomBrowserBottomScreenView.h"

RomBrowserBottomScreenView::RomBrowserBottomScreenView(
    RomBrowserBottomScreenViewModel* viewModel,
    const RomBrowserDisplayMode* displayMode,
    const IThemeFileIconFactory* themeFileIconFactory,
    const IRomBrowserViewFactory* romBrowserViewFactory,
    VBlankTextureLoader* vblankTextureLoader)
    : _viewModel(viewModel)
    , _romBrowserViewFactory(romBrowserViewFactory)
    , _romBrowserDisplayMode(displayMode)
    , _themeFileIconFactory(themeFileIconFactory)
    , _romBrowserAppBarView(RomBrowserAppBarView::CreateShared(_viewModel->GetRomBrowserAppBarViewModel(),
        *displayMode, romBrowserViewFactory))
    , _vblankTextureLoader(vblankTextureLoader)
{
    _romBrowserAppBarView->SetParent(this);
    _viewModel->GetRomBrowserAppBarViewModel()->SetRandomGameCallback([] (void* arg)
    {
        auto* self = static_cast<RomBrowserBottomScreenView*>(arg);
        if (self->_romBrowserView && self->_lastFocusManager)
        {
            self->_romBrowserView->SelectRandomGame(*self->_lastFocusManager);
        }
    }, this);
}

void RomBrowserBottomScreenView::InitVram(const VramContext& vramContext)
{
    _romBrowserAppBarView->InitVram(vramContext);
}

void RomBrowserBottomScreenView::Update()
{
    _romBrowserAppBarView->Update();
    if (_romBrowserView && _viewModel->IsRomBrowserVisible())
    {
        _romBrowserView->Update();
    }
}

void RomBrowserBottomScreenView::Draw(GraphicsContext& graphicsContext)
{
    _romBrowserAppBarView->Draw(graphicsContext);
    if (_romBrowserView && _viewModel->IsRomBrowserVisible())
    {
        _romBrowserView->Draw(graphicsContext);
    }
}

void RomBrowserBottomScreenView::VBlank()
{
    _romBrowserAppBarView->VBlank();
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

    // L + R + SELECT jumps directly to the DS Multi-Shell Switcher version picker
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
    _romBrowserAppBarView->HandlePenDown(touchPoint, focusManager);
    if (_romBrowserView && _viewModel->IsRomBrowserVisible())
    {
        _romBrowserView->HandlePenDown(touchPoint, focusManager);
    }
}

void RomBrowserBottomScreenView::HandlePenMove(const Point& touchPoint, FocusManager& focusManager)
{
    _romBrowserAppBarView->HandlePenMove(touchPoint, focusManager);
    if (_romBrowserView && _viewModel->IsRomBrowserVisible())
    {
        _romBrowserView->HandlePenMove(touchPoint, focusManager);
    }
}

void RomBrowserBottomScreenView::HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager)
{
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
