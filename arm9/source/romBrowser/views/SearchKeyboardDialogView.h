#pragma once
#include <array>
#include "BottomSheetView.h"
#include "gui/views/Label2DView.h"
#include "../IRomBrowserController.h"

class MaterialColorScheme;
class IFontRepository;

/// @brief M3 Sakura / TWiLight-style compact touch QWERTY overlay for live ROM search.
class SearchKeyboardDialogView : public BottomSheetView
{
    SHARED_ONLY(SearchKeyboardDialogView)

public:
    void InitVram(const VramContext& vramContext) override;
    void Update() override;
    void Draw(GraphicsContext& graphicsContext) override;
    void VBlank() override;

    bool HandleInput(const InputProvider& inputProvider, FocusManager& focusManager) override;
    SharedPtr<View> MoveFocus(const SharedPtr<View>& currentFocus,
        FocusMoveDirection direction, View* source) override;
    void HandlePenDown(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenMove(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager) override;

    void Focus(FocusManager& focusManager) override
    {
        focusManager.Focus(_keyLabels[_focusedKey]);
    }

protected:
    void Close() override;

private:
    static constexpr int KEY_COUNT = 28; // 10 + 9 + 9

    IRomBrowserController* _controller;
    const MaterialColorScheme* _materialColorScheme;
    char _query[40] = "";

    SharedPtr<Label2DView> _queryLabel;
    SharedPtr<Label2DView> _modeLabel;
    SharedPtr<Label2DView> _clearLabel;
    SharedPtr<Label2DView> _doneLabel;
    SharedPtr<Label2DView> _hintLabel;
    std::array<SharedPtr<Label2DView>, KEY_COUNT> _keyLabels;

    int _focusedKey = 0; // 0..27 = key, 100 = CLR, 101 = OK, 102 = 123/ABC
    int _pressedKey = -1;
    bool _numericMode = false;
    u32 _keyCap21VramOffset = 0;
    u32 _keyCap32VramOffset = 0;
    int _lastQueryVersion = -1;
    int _queryVersion = 0;

    SearchKeyboardDialogView(IRomBrowserController* controller,
        const MaterialColorScheme* materialColorScheme,
        const IFontRepository* fontRepository);

    Rectangle GetKeyRect(int keyIdx) const;
    Rectangle GetModeRect() const;
    Rectangle GetClearRect() const;
    Rectangle GetDoneRect() const;
    int HitTest(const Point& p) const;
    void ActivateKey(int hitIdx);
    void ToggleNumericMode();
    void UpdateQueryText();
};
