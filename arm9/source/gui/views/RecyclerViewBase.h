#pragma once
#include "View.h"
#include "RecyclerAdapter.h"
#include "gui/FocusManager.h"
#include "core/SharedPtr.h"

/// @brief Abstract base class for a recycler view that displays a possibly large collection of items
///        provided by an adapter in an efficient way.
class RecyclerViewBase : public View
{
public:
    virtual void SetAdapter(SharedPtr<const RecyclerAdapter> adapter, int initialSelectedIndex = 0) = 0;
    virtual void Focus(FocusManager& focusManager) = 0;
    virtual int GetSelectedItem() const = 0;
    virtual void SelectItem(int itemIdx, FocusManager& focusManager) { }
    virtual void SetSwipeLeftCallback(void (*callback)(int itemIndex, void* arg), void* arg) { }
    virtual void SetMaxRows(int maxRows) { (void)maxRows; }
    virtual void SetReducedMotion(bool reducedMotion) { _reducedMotion = reducedMotion; }
    bool IsReducedMotion() const { return _reducedMotion; }
    void SetShoulderPagingEnabled(bool enabled) { _shoulderPagingEnabled = enabled; }

protected:
    SharedPtr<const RecyclerAdapter> _adapter;
    bool _shoulderPagingEnabled = true;
    bool _reducedMotion = false;
};
