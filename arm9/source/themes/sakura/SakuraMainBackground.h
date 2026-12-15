#pragma once
#include <array>
#include "core/math/fixed.h"
#include "../background/IThemeBackground.h"

class MaterialColorScheme;

/// @brief M3 Sakura-inspired main-screen 3D background with an atmospheric
/// 2-stop color gradient and gently drifting translucent sakura petals.
class SakuraMainBackground : public IThemeBackground
{
public:
    explicit SakuraMainBackground(const MaterialColorScheme* materialColorScheme);

    void Update() override;
    void Draw(GraphicsContext& graphicsContext) override;
    void LoadResources(const ITheme& theme, const VramContext& vramContext) override;

private:
    static constexpr int PETAL_COUNT = 12;

    struct Petal
    {
        fix32<12> x;
        fix32<12> y;
        fix32<12> vx;
        fix32<12> vy;
        u16 angle;
        s16 angularVel;
        u16 swayPhase;
        u16 swayFreq;
        s16 size;
        u8 alpha;
        bool tintAlt;
    };

    const MaterialColorScheme* _materialColorScheme;
    std::array<Petal, PETAL_COUNT> _petals;

    void SpawnPetal(Petal& petal, bool initialSpread);
};
