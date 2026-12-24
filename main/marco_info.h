#pragma once

#include <stddef.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MARCO_FOOTBALL_MAX_LINES 7
#define MARCO_FOOTBALL_LINE 96
#define MARCO_FOOTBALL_STALE_SEC (14 * 86400)

typedef enum {
    MARCO_FOOTBALL_STALE = 0,
    MARCO_FOOTBALL_NO_NEXT = 1,
    MARCO_FOOTBALL_HAS_NEXT = 2,
} marco_football_status_t;

typedef struct {
    marco_football_status_t status;
    char opponent[48];
    char previous_opponent[48];
    char lines[MARCO_FOOTBALL_MAX_LINES][MARCO_FOOTBALL_LINE];
    int count;
} marco_football_t;

// Parse udechile.json. Missing, invalid or older than 14 days => STALE
// with a single "Sin datos del partido" line. Never invents a fallback match.
void marco_football_from_json(const char *json, time_t now, marco_football_t *out);

// `updated` as a local timestamp, or 0 if the JSON is missing or unreadable.
time_t marco_football_updated(const char *json);

// Prefer a fresh download. If the download is missing or stale, keep a
// fresher cache so a stuck GitHub JSON cannot wipe a newer SD copy.
const char *marco_football_choose(const char *fetched, const char *cached, time_t now);

// Next birthday on or after (year, month, day), wrapping into later months
// and the next year. Several people on the same date are joined with ", ".
// Empty output when the JSON is missing or nobody is listed.
void marco_birthday_line(const char *json, int year, int month, int day, char *out, size_t out_len);

#ifdef __cplusplus
}
#endif
