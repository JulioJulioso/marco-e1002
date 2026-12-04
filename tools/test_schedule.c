#include <stdio.h>
#include <time.h>

#include "../main/marco_schedule.h"

static int fails = 0;

static void expect(const char *name, int got, int want)
{
    if (got != want) {
        printf("FAIL %s got %d want %d\n", name, got, want);
        fails++;
    }
}

int main(void)
{
    marco_sched_t state = {
        .dash_start_min = 21 * 60 + 30,
        .dash_end_min = 23 * 60,
        .button_min = 20,
        .override_until = 0,
        .restore_pending = 0,
        .has_held = 1,
    };
    time_t evening = 1700000000;
    expect("window", marco_sched_decide(&state, evening, 22 * 60, MARCO_WAKE_TIMER), MARCO_ACT_DASHBOARD);
    expect("photo slot", marco_sched_decide(&state, evening, 23 * 60, MARCO_WAKE_TIMER),
           MARCO_ACT_NEXT_PHOTO);
    expect("day keeps photo", marco_sched_decide(&state, evening, 15 * 60, MARCO_WAKE_TIMER),
           MARCO_ACT_HELD_PHOTO);

    expect("right", marco_sched_decide(&state, 1000, 15 * 60, MARCO_WAKE_RIGHT), MARCO_ACT_DASHBOARD);
    expect("override set", state.restore_pending, 1);
    expect("restore", marco_sched_decide(&state, 1000 + 20 * 60, 15 * 60 + 20, MARCO_WAKE_TIMER),
           MARCO_ACT_HELD_PHOTO);
    expect("cleared", state.restore_pending, 0);

    expect("hold", marco_sched_decide(&state, 1000, 15 * 60, MARCO_WAKE_LEFT_HOLD), MARCO_ACT_NOTIFY);
    expect("next", marco_sched_decide(&state, 1000, 15 * 60, MARCO_WAKE_LEFT), MARCO_ACT_NEXT_PHOTO);

    struct tm local = {.tm_hour = 10, .tm_min = 0, .tm_sec = 0};
    state.override_until = 0;
    int seconds = marco_sched_seconds_until(&state, &local, 0);
    expect("until evening", seconds, (21 * 60 + 30) * 60 - 10 * 3600);

    local.tm_hour = 22;
    seconds = marco_sched_seconds_until(&state, &local, 0);
    expect("until 23", seconds, 3600);

    marco_sched_t test = {
        .photo_sec = 20 * 60,
        .dash_sec = 5 * 60,
        .button_min = 5,
    };
    time_t t0 = 5000;
    expect("test first photo", marco_sched_decide(&test, t0, 0, MARCO_WAKE_TIMER), MARCO_ACT_NEXT_PHOTO);
    expect("photo hold", (int) (test.phase_until - t0), 20 * 60);
    expect("still photo", marco_sched_decide(&test, t0 + 60, 0, MARCO_WAKE_TIMER), MARCO_ACT_HELD_PHOTO);
    expect("then dashboard", marco_sched_decide(&test, test.phase_until, 0, MARCO_WAKE_TIMER),
           MARCO_ACT_DASHBOARD);
    expect("dash hold", (int) (test.phase_until - (t0 + 20 * 60)), 5 * 60);
    expect("then next photo", marco_sched_decide(&test, test.phase_until, 0, MARCO_WAKE_TIMER),
           MARCO_ACT_NEXT_PHOTO);

    if (fails) {
        printf("%d failed\n", fails);
        return 1;
    }
    printf("ok\n");
    return 0;
}
