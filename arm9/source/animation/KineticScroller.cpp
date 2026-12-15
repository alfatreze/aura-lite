#include "common.h"
#include <algorithm>
#include "KineticScroller.h"

namespace
{
    constexpr int MAX_OVERSCROLL_PX = 28;
    constexpr int MAX_VELOCITY_PX = 28;
    constexpr int VELOCITY_HISTORY_LEN = 4;
}

void KineticScroller::SetBounds(int minOffset, int maxOffset)
{
    _minOffset = std::min(minOffset, maxOffset);
    _maxOffset = maxOffset;

    if (!_dragging && !_coasting && !_usingAnimator)
    {
        _position = _position.Clamp(fix32<12>(_minOffset), fix32<12>(_maxOffset));
    }
}

fix32<12> KineticScroller::ClampOverscroll(fix32<12> rawOffset) const
{
    fix32<12> minFx(_minOffset);
    fix32<12> maxFx(_maxOffset);
    if (_reducedMotion)
        return rawOffset.Clamp(minFx, maxFx);
    fix32<12> limit(MAX_OVERSCROLL_PX);

    if (rawOffset > maxFx)
    {
        fix32<12> over = (rawOffset - maxFx) / 3;
        if (over > limit)
            over = limit;
        return maxFx + over;
    }
    if (rawOffset < minFx)
    {
        fix32<12> over = (minFx - rawOffset) / 3;
        if (over > limit)
            over = limit;
        return minFx - over;
    }
    return rawOffset;
}

void KineticScroller::BeginDrag(int touchAxisPos)
{
    _dragging = true;
    _coasting = false;
    _usingAnimator = false;
    _velocity = 0;

    _dragStartTouch = touchAxisPos;
    _lastTouchPos = touchAxisPos;
    _dragStartPos = _position.Clamp(fix32<12>(_minOffset), fix32<12>(_maxOffset));

    _deltaCount = 0;
    _deltaIdx = 0;
    _staleFrames = 0;
}

void KineticScroller::UpdateDrag(int touchAxisPos)
{
    if (!_dragging)
        return;

    int delta = touchAxisPos - _lastTouchPos;
    _lastTouchPos = touchAxisPos;

    _deltas[_deltaIdx] = static_cast<s16>(delta);
    _deltaIdx = (_deltaIdx + 1) & (VELOCITY_HISTORY_LEN - 1);
    if (_deltaCount < VELOCITY_HISTORY_LEN)
        _deltaCount++;

    if (delta != 0)
        _staleFrames = 0;
    else if (_staleFrames < 255)
        _staleFrames++;

    fix32<12> rawOffset = _dragStartPos + fix32<12>(touchAxisPos - _dragStartTouch);
    _position = ClampOverscroll(rawOffset);
}

void KineticScroller::EndDrag()
{
    if (!_dragging)
        return;

    _dragging = false;

    if (_reducedMotion)
    {
        _velocity = 0;
        _coasting = false;
        _position = fix32<12>(GetValue()).Clamp(fix32<12>(_minOffset), fix32<12>(_maxOffset));
        return;
    }

    if (_deltaCount == 0 || _staleFrames >= 3)
    {
        _velocity = 0;
    }
    else
    {
        int sum = 0;
        for (u8 i = 0; i < _deltaCount; i++)
            sum += _deltas[i];

        fix32<12> avgVel = fix32<12>(sum) / static_cast<int>(_deltaCount);
        _velocity = avgVel.Clamp(fix32<12>(-MAX_VELOCITY_PX), fix32<12>(MAX_VELOCITY_PX));
    }

    bool outOfBounds = (_position < fix32<12>(_minOffset)) || (_position > fix32<12>(_maxOffset));
    if (outOfBounds || _velocity.Abs() >= fix32<12>(0.75))
    {
        _coasting = true;
    }
    else
    {
        _velocity = 0;
        _position = fix32<12>(GetValue()).Clamp(fix32<12>(_minOffset), fix32<12>(_maxOffset));
    }
}

bool KineticScroller::InterruptCoasting()
{
    if (!_coasting)
        return false;

    bool wasFast = _velocity.Abs() > fix32<12>(1.5);
    _velocity = 0;
    if (_position >= fix32<12>(_minOffset) && _position <= fix32<12>(_maxOffset))
    {
        _coasting = false;
        _position = fix32<12>(GetValue());
    }
    return wasFast;
}

void KineticScroller::AnimateTo(int targetOffset, u32 duration, const Curve* curve)
{
    if (_reducedMotion)
    {
        SetImmediate(targetOffset);
        return;
    }
    targetOffset = std::clamp(targetOffset, _minOffset, _maxOffset);
    _dragging = false;
    _coasting = false;
    _velocity = 0;
    _usingAnimator = true;
    _animator = Animator<int>(GetValue());
    _animator.Goto(targetOffset, duration, curve);
}

void KineticScroller::SetImmediate(int offset)
{
    offset = std::clamp(offset, _minOffset, _maxOffset);
    _dragging = false;
    _coasting = false;
    _usingAnimator = false;
    _velocity = 0;
    _position = fix32<12>(offset);
    _animator = Animator<int>(offset);
}

void KineticScroller::SetReducedMotion(bool reducedMotion)
{
    _reducedMotion = reducedMotion;
    if (_reducedMotion && _coasting)
    {
        _velocity = 0;
        _coasting = false;
        _position = fix32<12>(GetValue()).Clamp(fix32<12>(_minOffset), fix32<12>(_maxOffset));
    }
    if (_reducedMotion && _usingAnimator)
    {
        SetImmediate(_animator.GetTargetValue());
    }
}

bool KineticScroller::Update()
{
    if (_dragging)
        return true;

    if (_usingAnimator)
    {
        bool finished = _animator.Update();
        _position = fix32<12>(_animator.GetValue());
        if (finished)
            _usingAnimator = false;
        return !finished;
    }

    if (_coasting)
    {
        fix32<12> minFx(_minOffset);
        fix32<12> maxFx(_maxOffset);

        if (_position > maxFx)
        {
            _velocity = _velocity * fix32<12>(0.55);
            fix32<12> pull = (maxFx - _position) * fix32<12>(0.22);
            _position = _position + _velocity + pull;
            if (_position > maxFx + fix32<12>(MAX_OVERSCROLL_PX))
            {
                _position = maxFx + fix32<12>(MAX_OVERSCROLL_PX);
                _velocity = 0;
            }
            if ((_position - maxFx).Abs() < fix32<12>(0.35) && _velocity.Abs() < fix32<12>(0.35))
            {
                _position = maxFx;
                _velocity = 0;
                _coasting = false;
            }
        }
        else if (_position < minFx)
        {
            _velocity = _velocity * fix32<12>(0.55);
            fix32<12> pull = (minFx - _position) * fix32<12>(0.22);
            _position = _position + _velocity + pull;
            if (_position < minFx - fix32<12>(MAX_OVERSCROLL_PX))
            {
                _position = minFx - fix32<12>(MAX_OVERSCROLL_PX);
                _velocity = 0;
            }
            if ((_position - minFx).Abs() < fix32<12>(0.35) && _velocity.Abs() < fix32<12>(0.35))
            {
                _position = minFx;
                _velocity = 0;
                _coasting = false;
            }
        }
        else
        {
            _position = _position + _velocity;
            _velocity = _velocity * fix32<12>(0.925);

            if (_position >= minFx && _position <= maxFx && _velocity.Abs() < fix32<12>(0.15))
            {
                _position = fix32<12>(GetValue()).Clamp(minFx, maxFx);
                _velocity = 0;
                _coasting = false;
            }
        }

        return _coasting;
    }

    return false;
}

int KineticScroller::GetValue() const
{
    return (_position + fix32<12>(0.5)).Int();
}

int KineticScroller::GetTargetValue() const
{
    if (_usingAnimator)
        return _animator.GetTargetValue();
    return std::clamp(GetValue(), _minOffset, _maxOffset);
}
