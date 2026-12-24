#include <gtest/gtest.h>

extern "C" {
#include "marco_schedule.h"
}

static marco_sched_t test_sched()
{
    marco_sched_t s = {};
    s.dash_start_min = 21 * 60 + 30;
    s.dash_end_min = 23 * 60;
    s.button_min = 5;
    s.photo_sec = 20 * 60;
    s.dash_sec = 5 * 60;
    return s;
}

TEST(MarcoSchedule, DurationCyclesPhotoThenDashboardWithoutMidPhaseRedraw)
{
    marco_sched_t s = test_sched();
    time_t now = 1'700'000'000;

    EXPECT_EQ(marco_sched_decide(&s, now, 0, MARCO_WAKE_TIMER), MARCO_ACT_NEXT_PHOTO);
    EXPECT_EQ(s.phase_is_dash, 0);
    EXPECT_EQ(s.phase_until, now + 20 * 60);

    EXPECT_EQ(marco_sched_decide(&s, now + 60, 0, MARCO_WAKE_TIMER), MARCO_ACT_NONE);

    EXPECT_EQ(marco_sched_decide(&s, now + 20 * 60, 0, MARCO_WAKE_TIMER), MARCO_ACT_DASHBOARD);
    EXPECT_EQ(s.phase_is_dash, 1);
    EXPECT_EQ(s.phase_until, now + 20 * 60 + 5 * 60);

    EXPECT_EQ(marco_sched_decide(&s, now + 20 * 60 + 30, 0, MARCO_WAKE_TIMER), MARCO_ACT_NONE);

    EXPECT_EQ(marco_sched_decide(&s, now + 25 * 60, 0, MARCO_WAKE_TIMER), MARCO_ACT_NEXT_PHOTO);
}

TEST(MarcoSchedule, RightButtonForcesDashboard)
{
    marco_sched_t s = test_sched();
    time_t now = 1'700'000'000;
    EXPECT_EQ(marco_sched_decide(&s, now, 0, MARCO_WAKE_RIGHT), MARCO_ACT_DASHBOARD);
    EXPECT_EQ(s.phase_is_dash, 1);
}
