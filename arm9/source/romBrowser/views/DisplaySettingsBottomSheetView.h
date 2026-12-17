#pragma once
#include <array>
#include "services/settings/ProfilePortrait.h"
#include "BottomSheetView.h"
#include "gui/views/Label2DView.h"
#include "IconButton2DView.h"
#include "../viewModels/DisplaySettingsViewModel.h"

class MaterialColorScheme;
class IFontRepository;

class DisplaySettingsBottomSheetView : public BottomSheetView
{
    SHARED_ONLY(DisplaySettingsBottomSheetView)

public:
    void InitVram(const VramContext& vramContext) override;
    void Update() override;
    void VBlank() override;
    void Draw(GraphicsContext& graphicsContext) override;
    bool HandleInput(const InputProvider& inputProvider, FocusManager& focusManager) override;
    void HandlePenDown(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenMove(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager) override;
    SharedPtr<View> MoveFocus(const SharedPtr<View>& currentFocus,
        FocusMoveDirection direction, View* source) override;

    void SetGraphics(const IconButton2DView::VramToken& iconButtonVramToken);

    void Focus(FocusManager& focusManager) override
    {
        _focusedChip = -1;
        focusManager.Focus(_layoutOptions[0]);
    }

protected:
    void Close() override;

private:
    static constexpr int CHIP_COUNT = 10;
    static constexpr int PROFILE_CHIP_IDX = 9;

    DisplaySettingsViewModel* _viewModel;

    SharedPtr<Label2DView> _titleLabel;
    SharedPtr<Label2DView> _themesPillLabel;
    SharedPtr<Label2DView> _layoutLabel;
    SharedPtr<Label2DView> _sortingLabel;

    std::array<SharedPtr<IconButton2DView>, 4> _layoutOptions;
    std::array<SharedPtr<IconButton2DView>, 3> _sortOptions;
    std::array<SharedPtr<Label2DView>, CHIP_COUNT> _chipLabels;

    const MaterialColorScheme* _materialColorScheme;
    int _focusedChip = -1;
    int _pressedChip = -1;
    bool _themesPressed = false;
    bool _themesFocused = false;
    bool _pinEntryActive = false;
    char _pendingPinUid[9] = {};
    char _pinAttempt[5] = {};
    u8 _pinAttemptLen = 0;
    ProfilePortrait _portrait;
    u32 _portraitVramOffset = 0;
    vu16* _portraitVram = nullptr;
    bool _portraitDirty = false;
    bool ShowPortrait() const { return !_pinEntryActive && _portraitVram && _portrait.Ready(); }
    void DrawPortrait(GraphicsContext& graphicsContext);

    u32 _chipCapVramOffset = 0;
    u32 _chipMidVramOffset = 0;
    u32 _chipRefreshSig = 0xFFFFFFFF;

    SharedPtr<IconButton2DView> CreateLayoutOptionIconButton();
    SharedPtr<IconButton2DView> CreateSortOptionIconButton();

    DisplaySettingsBottomSheetView(DisplaySettingsViewModel* viewModel,
        const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository);

    Rectangle GetThemesButtonRect() const;
    Rectangle GetChipRect(int idx) const;
    int HitTestChip(const Point& p) const;
    void ActivateChip(int idx);
    void CancelPinEntry(bool showToast);
    void RefreshChipTexts(bool force);
    void UpdateLabels();

    u32 LoadIcon(IVramManager& vramManager, const unsigned int* tiles, u32 tilesLength) const;
};
