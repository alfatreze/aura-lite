#pragma once
#include <array>
#include "BottomSheetView.h"
#include "gui/views/Label2DView.h"
#include "../IRomBrowserController.h"

class MaterialColorScheme;
class IFontRepository;
class IVramManager;

/// @brief One-tap Aura 2.0 Utilities Hub displaying 6 core tools with bespoke 16x16 icons.
class ToolsHubDialogView : public BottomSheetView
{
    SHARED_ONLY(ToolsHubDialogView)

public:
    typedef void (*random_cb_t)(void* arg);

    void InitVram(const VramContext& vramContext) override;
    void Update() override;
    void Draw(GraphicsContext& graphicsContext) override;
    bool HandleInput(const InputProvider& inputProvider, FocusManager& focusManager) override;
    void HandlePenDown(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenMove(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager) override;
    SharedPtr<View> MoveFocus(const SharedPtr<View>& currentFocus,
        FocusMoveDirection direction, View* source) override;

    void Focus(FocusManager& focusManager) override
    {
        focusManager.Focus(_tileLabels[_focusedIdx]);
    }

    void SetRandomGameCallback(random_cb_t cb, void* arg)
    {
        _randomCb = cb;
        _randomArg = arg;
    }

protected:
    void Close() override;

private:
    static constexpr int TILE_COUNT = 6;

    IRomBrowserController* _controller;
    const MaterialColorScheme* _materialColorScheme;
    SharedPtr<Label2DView> _titleLabel;
    SharedPtr<Label2DView> _hintLabel;
    std::array<SharedPtr<Label2DView>, TILE_COUNT> _tileLabels;
    std::array<SharedPtr<Label2DView>, TILE_COUNT> _tileSubLabels;
    u32 _iconVramOffsets[TILE_COUNT] { };
    u32 _pillCapVram = 0;
    u32 _pillMidVram = 0;
    int _focusedIdx = 0;
    int _pressedIdx = -1;
    u8 _brightness = 2;
    u8 _maxBrightness = 3;
    random_cb_t _randomCb = nullptr;
    void* _randomArg = nullptr;

    ToolsHubDialogView(IRomBrowserController* controller,
        const MaterialColorScheme* materialColorScheme,
        const IFontRepository* fontRepository);

    Rectangle GetTileRect(int idx) const;
    int HitTestTile(const Point& p) const;
    void ActivateTile(int idx);
    void RefreshTileTexts();
};
