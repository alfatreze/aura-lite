#pragma once
#include <nds/ndstypes.h>
#include "core/math/fixed.h"

/// @brief Lightweight 4-frame drag delta sampler for smooth flick-inertia calculations.
class FlickVelocityTracker
{
public:
    void Reset()
    {
        _count = 0;
        _idx = 0;
        _staleFrames = 0;
    }

    void PushDelta(int delta)
    {
        _deltas[_idx] = static_cast<s16>(delta);
        _idx = static_cast<u8>((_idx + 1) & 3);
        if (_count < 4)
            _count++;

        if (delta != 0)
            _staleFrames = 0;
        else if (_staleFrames < 255)
            _staleFrames++;
    }

    fix32<12> ComputeAverageVelocity() const
    {
        if (_count == 0 || _staleFrames >= 3)
            return 0;

        int sum = 0;
        for (u8 i = 0; i < _count; ++i)
            sum += _deltas[i];

        return fix32<12>(sum) / static_cast<int>(_count);
    }

private:
    s16 _deltas[4] = { 0, 0, 0, 0 };
    u8 _count = 0;
    u8 _idx = 0;
    u8 _staleFrames = 0;
};
