#pragma once
#include "AppBarView.h"
#include "gui/views/View.h"
#include "gui/views/Label2DView.h"
#include "gui/views/RecyclerView.h"
#include "../FileRecyclerAdapter.h"
#include "../DisplayMode/RomBrowserDisplayMode.h"
#include "RomBrowserView.h"
#include "RomBrowserAppBarView.h"
#include "../viewModels/RomBrowserBottomScreenViewModel.h"

class IRomBrowserViewFactory;
class VBlankTextureLoader;
class IBgmService;
struct MaterialColorScheme;
class IFontRepository;

class RomBrowserBottomScreenView : public View
{
    SHARED_ONLY(RomBrowserBottomScreenView)

public:
    void InitVram(const VramContext& vramContext) override;
    void Update() override;
    void Draw(GraphicsContext& graphicsContext) override;
    void VBlank() override;

    Rectangle GetBounds() const override
    {
        return Rectangle(0, 0, 256, 192);
    }

    SharedPtr<View> MoveFocus(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source) override;

    void Focus(FocusManager& focusManager)
    {
        _lastFocusManager = &focusManager;
        if (!_romBrowserView || !_romBrowserView->Focus(focusManager))
        {
            _romBrowserAppBarView->Focus(focusManager);
        }
    }

    bool HandleInput(const InputProvider& inputProvider, FocusManager& focusManager) override;
    void HandlePenDown(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenMove(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager) override;

    void RomBrowserViewModelInvalidated(const VramContext& vramContext);

    bool IsAppBarFocused(const FocusManager& focusManager) const
    {
        return focusManager.IsFocusInside(_romBrowserAppBarView.GetPointer());
    }

    void SetBgmService(IBgmService* bgmService) { _bgmService = bgmService; }
    void SetFocusManager(FocusManager* focusManager) { _lastFocusManager = focusManager; }

private:
    RomBrowserBottomScreenViewModel* _viewModel;
    const IRomBrowserViewFactory* _romBrowserViewFactory;

    const RomBrowserDisplayMode* _romBrowserDisplayMode;
    const IThemeFileIconFactory* _themeFileIconFactory;
    const MaterialColorScheme* _materialColorScheme;
    SharedPtr<RomBrowserAppBarView> _romBrowserAppBarView;
    SharedPtr<RomBrowserView> _romBrowserView;
    SharedPtr<Label2DView> _playDockLabel;
    SharedPtr<Label2DView> _optionsDockLabel;
    const char* _lastPlayDockText = "";
    VBlankTextureLoader* _vblankTextureLoader;
    IBgmService* _bgmService = nullptr;
    FocusManager* _lastFocusManager = nullptr;
    bool _shoulderChordUsed = false;
    bool _bothShouldersHeld = false;
    s8 _pressedDockBtn = -1; // 0 = Play, 1 = Options

    Rectangle GetPlayDockRect() const;
    Rectangle GetOptionsDockRect() const;

    RomBrowserBottomScreenView(
        RomBrowserBottomScreenViewModel* viewModel,
        const RomBrowserDisplayMode* displayMode,
        const IThemeFileIconFactory* themeFileIconFactory,
        const IRomBrowserViewFactory* romBrowserViewFactory,
        VBlankTextureLoader* vblankTextureLoader,
        const MaterialColorScheme* materialColorScheme,
        const IFontRepository* fontRepository);
};
