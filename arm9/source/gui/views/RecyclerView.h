#pragma once
#include <algorithm>
#include <memory>
#include "View.h"
#include "RecyclerAdapter.h"
#include "gui/FocusManager.h"
#include "animation/KineticScroller.h"
#include "core/math/Rgb.h"
#include "RecyclerViewBase.h"

class RecyclerView : public RecyclerViewBase
{
    SHARED_ONLY(RecyclerView)

public:
    typedef void (*swipe_left_callback_t)(int itemIndex, void* arg);

    enum class Mode
    {
        /// @brief A single row that grows horizontally.
        HorizontalList,
        /// @brief A multi-row grid that grows horizontally.
        HorizontalGrid,
        /// @brief A single column that grows vertically.
        VerticalList,
        /// @brief A multi-column grid that grows vertically.
        VerticalGrid
    };

    ~RecyclerView() override;

    void SetAdapter(SharedPtr<const RecyclerAdapter> adapter, int initialSelectedIndex = 0) override;
    void InitVram(const VramContext& vramContext) override;
    void Update() override;
    void Draw(GraphicsContext& graphicsContext) override;
    void VBlank() override;

    Rectangle GetBounds() const override
    {
        return Rectangle(_position, _width, _height);
    }

    SharedPtr<View> MoveFocus(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source) override;

    bool HandleInput(const InputProvider& inputProvider, FocusManager& focusManager) override;
    void HandlePenDown(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenMove(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager) override;

    void Focus(FocusManager& focusManager) override
    {
        if (_selectedItem)
        {
            focusManager.Focus(_selectedItem->view);
        }
        else
        {
            focusManager.Focus(SharedFromThis());
        }
    }

    int GetSelectedItem() const override
    {
        return _selectedItem ? _selectedItem->itemIdx : -1;
    }

    void SelectItem(int itemIdx, FocusManager& focusManager) override
    {
        if (_itemCount == 0)
            return;
        SetSelectedItem(std::clamp(itemIdx, 0, static_cast<int>(_itemCount) - 1));
        Focus(focusManager);
    }

    constexpr Mode GetMode() const { return _mode; }

    void SetPadding(int x, int y)
    {
        _xPadding = x;
        _yPadding = y;
    }

    void SetItemSpacing(int x, int y)
    {
        _xSpacing = x;
        _ySpacing = y;
    }

    void SetScrollbarColors(const Rgb<5, 5, 5>& trackColor, const Rgb<5, 5, 5>& thumbColor)
    {
        _scrollbarTrackColor = trackColor;
        _scrollbarThumbColor = thumbColor;
    }

    void SetSwipeLeftCallback(swipe_left_callback_t callback, void* arg) override
    {
        _swipeLeftCallback = callback;
        _swipeLeftArg = arg;
    }

    void SetMaxRows(int maxRows) override
    {
        _maxRows = maxRows;
    }

    void SetReducedMotion(bool reducedMotion) override
    {
        RecyclerViewBase::SetReducedMotion(reducedMotion);
        _kineticScroller.SetReducedMotion(reducedMotion);
    }

private:
    struct ViewPoolEntry
    {
        SharedPtr<View> view;
        int itemIdx;
    };

    int _width;
    int _height;
    Mode _mode;
    int _rows;
    int _columns;
    int _maxRows = 0;
    std::unique_ptr<ViewPoolEntry[]> _viewPool;
    u32 _viewPoolFreeCount;
    u32 _viewPoolTotalCount;
    int _xOffset;
    int _yOffset;
    int _xPadding;
    int _yPadding;
    int _xSpacing;
    int _ySpacing;
    int _itemWidth;
    int _itemHeight;
    u32 _itemCount;
    ViewPoolEntry* _selectedItem;
    int _curRangeStart;
    int _curRangeLength;
    KineticScroller _kineticScroller;
    bool _penDown = false;
    Point _penDownPosition = Point(0, 0);
    bool _hasScrollStarted = false;
    bool _wasCoastingOnPenDown = false;
    bool _scrollbarDragging = false;
    int _scrollbarIdleFrames = 45;
    int _scrollbarAlpha = 8;
    int _lastTickSlot = 0;
    Rgb<5, 5, 5> _scrollbarTrackColor = Rgb<5, 5, 5>(14, 12, 16);
    Rgb<5, 5, 5> _scrollbarThumbColor = Rgb<5, 5, 5>(30, 17, 23);
    swipe_left_callback_t _swipeLeftCallback = nullptr;
    void* _swipeLeftArg = nullptr;

    RecyclerView(int x, int y, int width, int height, Mode mode);

    bool IsHorizontal() const
    {
        return _mode == Mode::HorizontalList || _mode == Mode::HorizontalGrid;
    }

    void GetScrollbarGeometry(Rectangle& hitRect, Rectangle& trackRect, Rectangle& thumbRect) const;
    int ComputeScrollOffsetFromTouch(const Point& touchPoint) const;
    int FindItemIndexAtPoint(const Point& touchPoint) const;
    void DrawScrollbar(GraphicsContext& graphicsContext) const;

    void UpdatePosition(ViewPoolEntry& viewPoolEntry);
    ViewPoolEntry* GetViewPoolEntryByItemIndex(int itemIdx);
    void BindRange(int start, int end);
    ViewPoolEntry* BindViewPoolEntry(int itemIdx);
    void ReleaseRange(int start, int end);
    void ReleaseViewPoolEntry(int itemIdx);
    void SetSelectedItem(int itemIdx);
    int GetMaxScrollOffset() const;
    void SetScrollOffset(int offset, bool animate);
    void EnsureVisible(int itemIdx, bool animate);
    Point GetItemPosition(int itemIdx);

    SharedPtr<View> MoveFocusHorizontal(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source);
    SharedPtr<View> MoveFocusVertical(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source);
};
