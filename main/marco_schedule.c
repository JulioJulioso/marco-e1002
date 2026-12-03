#include "marco_schedule.h"

static int in_window(const marco_sched_t *state, int local_min)
{
    return local_min >= state->dash_start_min && local_min < state->dash_end_min;
}

static int at_photo_slot(const marco_sched_t *state, int local_min)
{
    return local_min >= state->dash_end_min && local_min < state->dash_end_min + 2;
}

marco_act_t marco_sched_decide(marco_sched_t *state, time_t now, int local_min, marco_wake_t wake)
{
    if (wake == MARCO_WAKE_LEFT_HOLD) {
        return MARCO_ACT_NOTIFY;
    }
    if (wake == MARCO_WAKE_LEFT) {
        state->override_until = 0;
        state->restore_pending = 0;
        state->has_held = 1;
        return MARCO_ACT_NEXT_PHOTO;
    }
    if (wake == MARCO_WAKE_RIGHT) {
        if (in_window(state, local_min)) {
            return MARCO_ACT_DASHBOARD;
        }
        state->override_until = now + (time_t) state->button_min * 60;
        state->restore_pending = 1;
        return MARCO_ACT_DASHBOARD;
    }

    if (in_window(state, local_min)) {
        state->override_until = 0;
        state->restore_pending = 0;
        return MARCO_ACT_DASHBOARD;
    }
    if (at_photo_slot(state, local_min)) {
        state->override_until = 0;
        state->restore_pending = 0;
        state->has_held = 1;
        return MARCO_ACT_NEXT_PHOTO;
    }
    if (state->restore_pending && state->override_until > 0 && now >= state->override_until) {
        state->restore_pending = 0;
        state->override_until = 0;
        return MARCO_ACT_HELD_PHOTO;
    }
    if (state->has_held) {
        return MARCO_ACT_HELD_PHOTO;
    }
    state->has_held = 1;
    return MARCO_ACT_NEXT_PHOTO;
}

static int seconds_until_minute(const struct tm *local, int target_min)
{
    int now_s = local->tm_hour * 3600 + local->tm_min * 60 + local->tm_sec;
    int target_s = target_min * 60;
    if (target_s > now_s) {
        return target_s - now_s;
    }
    return 86400 - now_s + target_s;
}

int marco_sched_seconds_until(const marco_sched_t *state, const struct tm *local, time_t now)
{
    int best = seconds_until_minute(local, state->dash_start_min);
    int end = seconds_until_minute(local, state->dash_end_min);
    if (end < best) {
        best = end;
    }
    if (state->override_until > now) {
        int left = (int) (state->override_until - now);
        if (left < best) {
            best = left;
        }
    }
    if (best < 1) {
        return 1;
    }
    return best;
}
