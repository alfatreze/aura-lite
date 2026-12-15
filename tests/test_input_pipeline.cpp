#include "test_framework.h"
#include "gui/input/SampledInputProvider.h"
#include "gui/input/InputRepeater.h"

class MockKeyInputSource : public IKeyInputSource
{
public:
    InputKey nextKeys = InputKey::None;
    InputKey Sample() const override { return nextKeys; }
};

class MockTouchInputSource : public ITouchInputSource
{
public:
    bool penDown = false;
    Point point{ 0, 0 };
    bool Sample(Point& dst) const override
    {
        dst = point;
        return penDown;
    }
};

TEST_CASE(InputPipeline, BasicKeyEdgesAndTouchAverage)
{
    MockKeyInputSource keySrc;
    MockTouchInputSource touchSrc;
    SampledInputProvider provider(&keySrc, &touchSrc);

    keySrc.nextKeys = InputKey::A | InputKey::Touch;
    touchSrc.penDown = true;
    touchSrc.point = Point(100, 80);
    provider.Sample();
    touchSrc.point = Point(104, 84);
    provider.Sample();
    provider.Update();

    EXPECT_TRUE(provider.Triggered(InputKey::A));
    EXPECT_TRUE(provider.Current(InputKey::A));
    EXPECT_FALSE(provider.Released(InputKey::A));
    EXPECT_TRUE(provider.Triggered(InputKey::Touch));

    Point pt(0, 0);
    EXPECT_TRUE(provider.GetCurrentTouchPoint(pt));
    EXPECT_EQ(pt.x, 102);
    EXPECT_EQ(pt.y, 82);

    // Release on next frame
    keySrc.nextKeys = InputKey::None;
    touchSrc.penDown = false;
    provider.Sample();
    provider.Update();
    EXPECT_FALSE(provider.Current(InputKey::A));
    EXPECT_TRUE(provider.Released(InputKey::A));
    EXPECT_TRUE(provider.Released(InputKey::Touch));
}

TEST_CASE(InputPipeline, EmptyFrameDoesNotSpuriouslyReleaseHeldTouch)
{
    MockKeyInputSource keySrc;
    MockTouchInputSource touchSrc;
    SampledInputProvider provider(&keySrc, &touchSrc);

    keySrc.nextKeys = InputKey::Touch;
    touchSrc.penDown = true;
    touchSrc.point = Point(50, 60);
    provider.Sample();
    provider.Update();
    EXPECT_TRUE(provider.Current(InputKey::Touch));

    // Suppose a frame Update() runs when 0 new hardware IRQ samples queued
    provider.Update();
    EXPECT_TRUE(provider.Current(InputKey::Touch));
    EXPECT_FALSE(provider.Released(InputKey::Touch));
}

TEST_CASE(InputPipeline, RepeaterHeldKeyNeverFiresSpuriousReleased)
{
    MockKeyInputSource keySrc;
    MockTouchInputSource touchSrc;
    SampledInputProvider sampled(&keySrc, &touchSrc);
    InputRepeater repeater(&sampled, InputKey::DpadUp | InputKey::DpadDown, 10, 4);

    keySrc.nextKeys = InputKey::DpadDown;

    // Frame 0: initial trigger (caller updates outer InputRepeater, which drives sampled.Update())
    sampled.Sample();
    repeater.Update();
    EXPECT_TRUE(repeater.Triggered(InputKey::DpadDown));
    EXPECT_TRUE(repeater.Current(InputKey::DpadDown));
    EXPECT_FALSE(repeater.Released(InputKey::DpadDown));

    // Frames 1..9: button physically STILL HELD DOWN -> must NEVER fire Released!
    int spuriousReleases = 0;
    for (int f = 1; f <= 9; f++)
    {
        sampled.Sample();
        repeater.Update();
        EXPECT_TRUE(repeater.Current(InputKey::DpadDown));
        if (repeater.Released(InputKey::DpadDown))
            spuriousReleases++;
    }
    EXPECT_EQ(spuriousReleases, 0);

    // Physical release
    keySrc.nextKeys = InputKey::None;
    sampled.Sample();
    repeater.Update();
    EXPECT_FALSE(repeater.Current(InputKey::DpadDown));
    EXPECT_TRUE(repeater.Released(InputKey::DpadDown));
}

TEST_CASE(InputPipeline, RepeaterResetsDelayOnDirectionRoll)
{
    MockKeyInputSource keySrc;
    MockTouchInputSource touchSrc;
    SampledInputProvider sampled(&keySrc, &touchSrc);
    InputRepeater repeater(&sampled, InputKey::DpadUp | InputKey::DpadDown | InputKey::DpadLeft | InputKey::DpadRight, 15, 4);

    // Hold DpadDown long enough to enter fast repeat phase (>15 frames)
    keySrc.nextKeys = InputKey::DpadDown;
    for (int f = 0; f < 22; f++)
    {
        sampled.Sample();
        repeater.Update();
    }

    // Roll thumb directly onto DpadRight (without releasing to None)
    keySrc.nextKeys = InputKey::DpadRight;
    sampled.Sample();
    repeater.Update();
    EXPECT_TRUE(repeater.Triggered(InputKey::DpadRight));

    // Next 6 frames should NOT immediately repeat DpadRight at 4-frame cadence; should wait 15f initial delay
    int earlyRepeats = 0;
    for (int f = 1; f <= 6; f++)
    {
        sampled.Sample();
        repeater.Update();
        if (repeater.Triggered(InputKey::DpadRight))
            earlyRepeats++;
    }
    EXPECT_EQ(earlyRepeats, 0);
}
