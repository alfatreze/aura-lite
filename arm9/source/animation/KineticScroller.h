#pragma once
#include "animation/Animator.h"
#include "core/math/fixed.h"

/// @brief 60 Hz fixed-point kinetic touch scroller with velocity smoothing,
///        rubber-band edge resistance, and spring recovery.
class KineticScroller
{
public:
    KineticScroller() = default;

    void SetBounds(int minOffset, int maxOffset);

    void BeginDrag(int touchAxisPos);
    void UpdateDrag(int touchAxisPos);
    void EndDrag();

    /// @brief Stops inertial coasting if moving quickly on a tap.
    /// @return True if active fast coasting was interrupted (caller should suppress tap).
    bool InterruptCoasting();

    void AnimateTo(int targetOffset, u32 duration, const Curve* curve);
    void SetImmediate(int offset);

    void SetReducedMotion(bool reducedMotion);
    bool IsReducedMotion() const { return _reducedMotion; }

    /// @brief Advances physics/animation by one 60 Hz frame.
    /// @return True while dragging, coasting, or animating.
    bool Update();

    int GetValue() const;
    int GetTargetValue() const;

    bool IsDragging() const { return _dragging; }
    bool IsCoasting() const { return _coasting; }
    bool IsMoving() const { return _dragging || _coasting || _usingAnimator; }

private:
    fix32<12> _position = 0;
    fix32<12> _velocity = 0;
    int _minOffset = 0;
    int _maxOffset = 0;

    bool _dragging = false;
    bool _coasting = false;
    bool _usingAnimator = false;
    bool _reducedMotion = false;
    Animator<int> _animator = Animator<int>(0);

    int _dragStartTouch = 0;
    int _lastTouchPos = 0;
    fix32<12> _dragStartPos = 0;

    s16 _deltas[4] = { 0, 0, 0, 0 };
    u8 _deltaCount = 0;
    u8 _deltaIdx = 0;
    u8 _staleFrames = 0;

    fix32<12> ClampOverscroll(fix32<12> rawOffset) const;
};
