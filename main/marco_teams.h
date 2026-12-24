#pragma once

#include <stddef.h>

#include "marco_info.h"

#ifdef __cplusplus
extern "C" {
#endif

// Official short codes used by Chilean tables (Emol / ANFP coverage).
// 2 to 4 letters. Unknown clubs get documented initials.
const char *marco_team_diminutive(const char *name);

// Keep the full name when it fits in max_px. Otherwise use the diminutive.
// If even that is too wide, trim UTF-8 characters from the end.
void marco_fit_team_name(const char *name, int max_px, char *out, size_t out_len);

// Fit the next-match rival and the previous-match rival to the dashboard widths.
void marco_football_fit(marco_football_t *view, int next_max_px, int prev_max_px);

#ifdef __cplusplus
}
#endif
