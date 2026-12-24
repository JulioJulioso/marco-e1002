#include "marco_schedule.h"

static int in_window(const marco_sched_t *state, int local_min)
{
    return local_min >= state->dash_start_min && local_min < state->dash_end_min;
}

static int at_photo_slot(const marco_sched_t *state, int local_min)
{
    return local_min >= state->dash_end_min && local_min < state->dash_end_min + 2;
}

static int duration_mode(const marco_sched_t *state)
{
    return state->photo_sec > 0 && state->dash_sec > 0;
}

static marco_act_t duration_decide(marco_sched_t *state, time_t now, marco_wake_t wake)
{
    if (wake == MARCO_WAKE_LEFT_HOLD) {
        return MARCO_ACT_NOTIFY;
    }
    if (wake == MARCO_WAKE_LEFT) {
        state->override_until = 0;
        state->restore_pending = 0;
        state->has_held = 1;
        state->phase_is_dash = 0;
        state->phase_until = now + state->photo_sec;
        return MARCO_ACT_NEXT_PHOTO;
    }
    if (wake == MARCO_WAKE_RIGHT) {
        state->override_until = now + (time_t) state->button_min * 60;
        state->restore_pending = 1;
        state->phase_is_dash = 1;
        state->phase_until = state->override_until;
        return MARCO_ACT_DASHBOARD;
    }
    if (state->restore_pending && state->override_until > 0 && now >= state->override_until) {
        state->restore_pending = 0;
        state->override_until = 0;
        state->phase_is_dash = 0;
        state->phase_until = now + state->photo_sec;
        return MARCO_ACT_HELD_PHOTO;
    }
    if (state->phase_until == 0 || now >= state->phase_until) {
        if (state->phase_until != 0 && state->phase_is_dash) {
            state->phase_is_dash = 0;
            state->phase_until = now + state->photo_sec;
            state->has_held = 1;
            return MARCO_ACT_NEXT_PHOTO;
        }
        if (state->phase_until != 0) {
            state->phase_is_dash = 1;
            state->phase_until = now + state->dash_sec;
            return MARCO_ACT_DASHBOARD;
        }
        state->phase_is_dash = 0;
        state->phase_until = now + state->photo_sec;
        state->has_held = 1;
        return MARCO_ACT_NEXT_PHOTO;
    }
    // Still inside the phase: keep the panel as-is. Redrawing the dashboard
    // on an early timer wake is the "blink without changing" the family saw.
    return MARCO_ACT_NONE;
}

marco_act_t marco_sched_decide(marco_sched_t *state, time_t now, int local_min, marco_wake_t wake)
{
    if (duration_mode(state)) {
        return duration_decide(state, now, wake);
    }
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
    if (duration_mode(state)) {
        int best = state->phase_until > now ? (int) (state->phase_until - now) : 15;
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
