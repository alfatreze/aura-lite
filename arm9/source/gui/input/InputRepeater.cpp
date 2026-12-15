#include "common.h"
#include "InputRepeater.h"

void InputRepeater::Update()
{
    _inputProvider->Update();
    InputKey curKeys = _inputProvider->GetCurrentKeys();
    InputKey heldRepKeys = curKeys & _repeatMask;
    InputKey newlyHeldRep = heldRepKeys & ~_prevRepeatHeldKeys;
    InputKey repKeys = InputKey::None;

    if (!static_cast<bool>(heldRepKeys))
    {
        _state = State::Idle;
        _frameCounter = 0;
    }
    else if (static_cast<bool>(newlyHeldRep))
    {
        // A new repeatable key was pressed (or direction rolled): restart initial repeat delay.
        _state = State::FirstRepeat;
        _frameCounter = 0;
        repKeys = newlyHeldRep;
    }
    else if (_state == State::FirstRepeat)
    {
        if (++_frameCounter >= _firstRepeatDelayFrames)
        {
            _state = State::NextRepeat;
            _frameCounter = 0;
            repKeys = heldRepKeys;
        }
    }
    else if (_state == State::NextRepeat)
    {
        if (++_frameCounter >= _nextRepeatDelayFrames)
        {
            _frameCounter = 0;
            repKeys = heldRepKeys;
        }
    }

    _prevRepeatHeldKeys = heldRepKeys;
    _currentKeys = curKeys;
    _triggeredKeys = _inputProvider->GetTriggeredKeys() | repKeys;
    _releasedKeys = _inputProvider->GetReleasedKeys();
    Point touchPoint;
    if (_inputProvider->GetCurrentTouchPoint(touchPoint))
    {
        _currentTouchPoint = touchPoint;
    }
    else
    {
        _currentTouchPoint = Point(0, 0);
    }
}

void InputRepeater::Reset()
{
    InputProvider::Reset();
    _inputProvider->Reset();
    _state = State::Idle;
    _frameCounter = 0;
    _prevRepeatHeldKeys = InputKey::None;
}
