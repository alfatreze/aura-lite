#pragma once
#include <array>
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
    static constexpr int CHIP_COUNT = 12;

    DisplaySettingsViewModel* _viewModel;

    SharedPtr<Label2DView> _titleLabel;
    SharedPtr<IconButton2DView> _slot2Button;
    SharedPtr<IconButton2DView> _notesButton;
    SharedPtr<IconButton2DView> _activityButton;
    SharedPtr<IconButton2DView> _themeButton;
    SharedPtr<Label2DView> _layoutLabel;
    SharedPtr<Label2DView> _sortingLabel;

    std::array<SharedPtr<IconButton2DView>, 4> _layoutOptions;
    std::array<SharedPtr<IconButton2DView>, 3> _sortOptions;
    std::array<SharedPtr<Label2DView>, CHIP_COUNT> _chipLabels;

    const MaterialColorScheme* _materialColorScheme;
    bool _hasSlot2Gba = false;
    u8 _brightness = 2;
    u8 _maxBrightness = 3;
    int _focusedChip = -1;
    int _pressedChip = -1;
    u32 _chipCapVramOffset = 0;
    u32 _chipMidVramOffset = 0;
    u32 _chipRefreshSig = 0xFFFFFFFF;

    SharedPtr<IconButton2DView> CreateLayoutOptionIconButton();
    SharedPtr<IconButton2DView> CreateSortOptionIconButton();

    DisplaySettingsBottomSheetView(DisplaySettingsViewModel* viewModel,
        const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository);

    Rectangle GetChipRect(int idx) const;
    int HitTestChip(const Point& p) const;
    void ActivateChip(int idx);
    void RefreshChipTexts(bool force);
    void UpdateLabels();

    u32 LoadIcon(IVramManager& vramManager, const unsigned int* tiles, u32 tilesLength) const;
};
