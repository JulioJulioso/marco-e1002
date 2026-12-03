#pragma once

#include <time.h>

typedef enum {
    MARCO_WAKE_TIMER = 0,
    MARCO_WAKE_LEFT,
    MARCO_WAKE_LEFT_HOLD,
    MARCO_WAKE_RIGHT,
} marco_wake_t;

typedef enum {
    MARCO_ACT_NONE = 0,
    MARCO_ACT_NEXT_PHOTO,
    MARCO_ACT_HELD_PHOTO,
    MARCO_ACT_DASHBOARD,
    MARCO_ACT_NOTIFY,
} marco_act_t;

typedef struct {
    int dash_start_min;
    int dash_end_min;
    int button_min;
    time_t override_until;
    int restore_pending;
    int has_held;
} marco_sched_t;

// local_min is minutes from local midnight. The state flags change in place.
marco_act_t marco_sched_decide(marco_sched_t *state, time_t now, int local_min, marco_wake_t wake);

// Seconds until the next dashboard edge or the end of a button override.
int marco_sched_seconds_until(const marco_sched_t *state, const struct tm *local, time_t now);
