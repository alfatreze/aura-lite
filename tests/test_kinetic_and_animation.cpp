#include "test_framework.h"
#include "animation/KineticScroller.h"
#include "animation/FlickVelocityTracker.h"
#include "animation/Animator.h"
#include "animation/LinearCurve.h"
#include "animation/CubicBezierCurve.h"
#include "animation/ThreePointCubicBezierCurve.h"
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

TEST_CASE(KineticAndAnimation, FlickVelocityAndCap)
{
    KineticScroller scroller;
    scroller.SetBounds(0, 1000);
    scroller.BeginDrag(0);

    // Feed extreme -50 px/frame deltas to ensure velocity cap at -28 px/frame
    for (int i = 1; i <= 5; i++)
        scroller.UpdateDrag(i * 50);

    scroller.EndDrag();
    EXPECT_TRUE(scroller.IsCoasting());

    int before = scroller.GetValue();
    scroller.Update();
    int step = scroller.GetValue() - before;
    EXPECT_TRUE(step >= -28 && step <= 28);
}

TEST_CASE(KineticAndAnimation, OverscrollResistanceAndSpringBack)
{
    KineticScroller scroller;
    scroller.SetBounds(0, 200);
    scroller.BeginDrag(0);
    // Drag past min bound (-60px finger pull -> 1/3 resistance capped at 28px -> value -20)
    scroller.UpdateDrag(-60);
    int v = scroller.GetValue();
    EXPECT_TRUE(v < 0 && v >= -28);

    scroller.EndDrag();
    EXPECT_TRUE(scroller.IsMoving());
    for (int f = 0; f < 90; f++)
        scroller.Update();

    EXPECT_FALSE(scroller.IsMoving());
    EXPECT_EQ(scroller.GetValue(), 0);
}

TEST_CASE(KineticAndAnimation, NegativeGetValueRoundingRegression)
{
    KineticScroller scroller;
    scroller.SetBounds(-200, 200);
    scroller.BeginDrag(0);
    scroller.UpdateDrag(-3); // 1:1 within bounds -> position == -3.0
    EXPECT_EQ(scroller.GetValue(), -3);

    scroller.UpdateDrag(-3);
    scroller.EndDrag();
    // Even after EndDrag snaps position to exact negative integer -3, GetValue() must stay -3 (not -4!)
    EXPECT_EQ(scroller.GetValue(), -3);
}

TEST_CASE(KineticAndAnimation, TapInterruptsFastCoasting)
{
    KineticScroller scroller;
    scroller.SetBounds(0, 1000);
    scroller.BeginDrag(0);
    scroller.UpdateDrag(15);
    scroller.UpdateDrag(30);
    scroller.EndDrag();
    EXPECT_TRUE(scroller.IsCoasting());
    EXPECT_TRUE(scroller.InterruptCoasting());
    EXPECT_FALSE(scroller.IsCoasting());
}

TEST_CASE(KineticAndAnimation, AnimatorZeroDurationAndNullCurveSafety)
{
    Animator<int> anim(10, 50, 0, nullptr);
    EXPECT_EQ(anim.GetDuration(), 0u);
    EXPECT_TRUE(anim.Update());
    EXPECT_EQ(anim.GetValue(), 50);

    LinearCurve linear;
    Animator<int> normal(0, 100, 10, &linear);
    for (int i = 0; i < 10; i++)
        normal.Update();
    EXPECT_TRUE(normal.IsFinished());
    EXPECT_EQ(normal.GetValue(), 100);
}

TEST_CASE(KineticAndAnimation, CubicBezierSteepCurveTerminatesSafely)
{
    // Fork child with short timeout so baseline infinite-loop hangs are caught cleanly without stalling suite
    pid_t pid = fork();
    if (pid == 0)
    {
        CubicBezierCurve steep(0.05, 0.7, 0.1, 1.0); // Material EmphasizedAccelerate segment
        for (int i = 0; i <= 100; i++)
        {
            fix32<26> t = fix32<26>(i) / 100;
            volatile fix32<26> y = steep.Compute(t);
            (void)y;
        }
        // Also probe boundary values slightly outside [0, 1]
        volatile fix32<26> y2 = steep.Compute(fix32<26>(1.002));
        (void)y2;
        _exit(0);
    }

    int status = 0;
    bool finished = false;
    for (int ms = 0; ms < 25; ms++)
    {
        pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid)
        {
            finished = true;
            break;
        }
        usleep(10000); // 10ms
    }
    if (!finished)
    {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
    }
    EXPECT_TRUE(finished);
    EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}
