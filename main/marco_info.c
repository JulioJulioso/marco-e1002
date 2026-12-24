#include "marco_info.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"

static const char *MONTHS[] = {"ene", "feb", "mar", "abr", "may", "jun",
                               "jul", "ago", "sep", "oct", "nov", "dic"};

static int leap_year(int year)
{
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

static int days_in_month(int year, int month)
{
    static const int length[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) {
        return 0;
    }
    if (month == 2 && leap_year(year)) {
        return 29;
    }
    return length[month];
}

static int valid_day(int year, int month, int day)
{
    int dim = days_in_month(year, month);
    return dim > 0 && day >= 1 && day <= dim;
}

// Days from civil date a to b. Howard Hinnant’s civil-from-days inverse.
static int civil_days(int year, int month, int day)
{
    year -= month <= 2;
    const int era = (year >= 0 ? year : year - 399) / 400;
    const unsigned yoe = (unsigned) (year - era * 400);
    const unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int) doe - 719468;
}

static time_t parse_local(const char *text)
{
    int year, month, day, hour = 0, minute = 0;
    if (!text || sscanf(text, "%d-%d-%dT%d:%d", &year, &month, &day, &hour, &minute) < 3) {
        return 0;
    }
    struct tm when = {.tm_year = year - 1900,
                      .tm_mon = month - 1,
                      .tm_mday = day,
                      .tm_hour = hour,
                      .tm_min = minute,
                      .tm_isdst = -1};
    return mktime(&when);
}

static void football_stale(marco_football_t *out)
{
    memset(out, 0, sizeof(*out));
    out->status = MARCO_FOOTBALL_STALE;
    snprintf(out->lines[0], MARCO_FOOTBALL_LINE, "Sin datos del partido");
    out->count = 1;
}

static int parse_pair(const char *text, int *left, int *right)
{
    return text && sscanf(text, "%d-%d", left, right) == 2;
}

static void add_line(marco_football_t *out, const char *text)
{
    if (!text || !text[0] || out->count >= MARCO_FOOTBALL_MAX_LINES) {
        return;
    }
    snprintf(out->lines[out->count], MARCO_FOOTBALL_LINE, "%s", text);
    out->count++;
}

static void add_previous(marco_football_t *out, cJSON *previous)
{
    const char *score = cJSON_GetStringValue(cJSON_GetObjectItem(previous, "score"));
    const char *opponent = cJSON_GetStringValue(cJSON_GetObjectItem(previous, "opponent"));
    const char *competition = cJSON_GetStringValue(cJSON_GetObjectItem(previous, "competition"));
    const char *penalties = cJSON_GetStringValue(cJSON_GetObjectItem(previous, "penalties"));
    int champion = cJSON_IsTrue(cJSON_GetObjectItem(previous, "champion"));
    char line[MARCO_FOOTBALL_LINE];
    int ours = 0, theirs = 0, our_pens = 0, their_pens = 0;

    if (!score || !opponent || !opponent[0]) {
        return;
    }
    if (parse_pair(score, &ours, &theirs) && parse_pair(penalties, &our_pens, &their_pens)) {
        snprintf(line, sizeof(line), "Previo: U %d(%d) - %d(%d) %s", ours, our_pens, theirs,
                 their_pens, opponent);
        add_line(out, line);
    } else if (parse_pair(score, &ours, &theirs)) {
        snprintf(line, sizeof(line), "Previo: U %d - %d %s", ours, theirs, opponent);
        add_line(out, line);
    } else {
        snprintf(line, sizeof(line), "Previo: U %s %s", score, opponent);
        add_line(out, line);
    }
    if (competition && competition[0]) {
        if (champion) {
            snprintf(line, sizeof(line), "%s Campeón", competition);
            add_line(out, line);
        } else {
            add_line(out, competition);
        }
    } else if (champion) {
        add_line(out, "Campeón");
    }
}

time_t marco_football_updated(const char *json)
{
    if (!json || !json[0]) {
        return 0;
    }
    cJSON *root = cJSON_Parse(json);
    if (!root) {
        return 0;
    }
    time_t updated = parse_local(cJSON_GetStringValue(cJSON_GetObjectItem(root, "updated")));
    cJSON_Delete(root);
    return updated;
}

static int football_fresh(const char *json, time_t now)
{
    time_t updated = marco_football_updated(json);
    if (!updated) {
        return 0;
    }
    if (now > updated && now - updated > MARCO_FOOTBALL_STALE_SEC) {
        return 0;
    }
    return 1;
}

const char *marco_football_choose(const char *fetched, const char *cached, time_t now)
{
    int fetched_ok = football_fresh(fetched, now);
    int cached_ok = football_fresh(cached, now);
    if (fetched_ok && cached_ok) {
        return marco_football_updated(fetched) >= marco_football_updated(cached) ? fetched : cached;
    }
    if (fetched_ok) {
        return fetched;
    }
    if (cached_ok) {
        return cached;
    }
    if (fetched && fetched[0]) {
        return fetched;
    }
    return cached;
}

void marco_football_from_json(const char *json, time_t now, marco_football_t *out)
{
    football_stale(out);
    if (!json || !json[0]) {
        return;
    }
    cJSON *root = cJSON_Parse(json);
    if (!root) {
        return;
    }
    time_t updated = parse_local(cJSON_GetStringValue(cJSON_GetObjectItem(root, "updated")));
    if (updated == 0 || now - updated > MARCO_FOOTBALL_STALE_SEC) {
        cJSON_Delete(root);
        return;
    }

    memset(out, 0, sizeof(*out));
    cJSON *next = cJSON_GetObjectItem(root, "next");
    cJSON *previous = cJSON_GetObjectItem(root, "previous");
    time_t kick = 0;
    if (cJSON_IsObject(next)) {
        kick = parse_local(cJSON_GetStringValue(cJSON_GetObjectItem(next, "kickoff")));
    }
    if (cJSON_IsObject(next) && kick > now) {
        const char *opponent = cJSON_GetStringValue(cJSON_GetObjectItem(next, "opponent"));
        const char *competition = cJSON_GetStringValue(cJSON_GetObjectItem(next, "competition"));
        struct tm when;
        localtime_r(&kick, &when);
        out->status = MARCO_FOOTBALL_HAS_NEXT;
        if (opponent) {
            snprintf(out->opponent, sizeof(out->opponent), "%s", opponent);
        }
        snprintf(out->lines[out->count++], MARCO_FOOTBALL_LINE, "%s", opponent ? opponent : "");
        if (out->count < MARCO_FOOTBALL_MAX_LINES) {
            snprintf(out->lines[out->count++], MARCO_FOOTBALL_LINE, "%02d/%02d/%04d", when.tm_mday,
                     when.tm_mon + 1, when.tm_year + 1900);
        }
        if (out->count < MARCO_FOOTBALL_MAX_LINES) {
            snprintf(out->lines[out->count++], MARCO_FOOTBALL_LINE, "%02d:%02dhrs", when.tm_hour,
                     when.tm_min);
        }
        if (competition && competition[0] && out->count < MARCO_FOOTBALL_MAX_LINES) {
            snprintf(out->lines[out->count++], MARCO_FOOTBALL_LINE, "%s", competition);
        }
    } else {
        out->status = MARCO_FOOTBALL_NO_NEXT;
    }

    if (cJSON_IsObject(previous)) {
        const char *previous_opponent =
            cJSON_GetStringValue(cJSON_GetObjectItem(previous, "opponent"));
        if (previous_opponent) {
            snprintf(out->previous_opponent, sizeof(out->previous_opponent), "%s",
                     previous_opponent);
        }
        add_previous(out, previous);
    }
    cJSON_Delete(root);
}

void marco_birthday_line(const char *json, int year, int month, int day, char *out, size_t out_len)
{
    out[0] = '\0';
    if (!json || !out_len) {
        return;
    }
    cJSON *root = cJSON_Parse(json);
    if (!cJSON_IsArray(root)) {
        cJSON_Delete(root);
        return;
    }

    int today = civil_days(year, month, day);
    int best = 1 << 30;
    int best_month = 0;
    int best_day = 0;
    cJSON *item;
    cJSON_ArrayForEach(item, root)
    {
        cJSON *m = cJSON_GetObjectItem(item, "month");
        cJSON *d = cJSON_GetObjectItem(item, "day");
        if (!cJSON_IsNumber(m) || !cJSON_IsNumber(d)) {
            continue;
        }
        for (int add = 0; add <= 4; add++) {
            int y = year + add;
            if (!valid_day(y, m->valueint, d->valueint)) {
                continue;
            }
            int delta = civil_days(y, m->valueint, d->valueint) - today;
            if (delta >= 0 && delta < best) {
                best = delta;
                best_month = m->valueint;
                best_day = d->valueint;
            }
            if (delta >= 0) {
                break;
            }
        }
    }
    if (best_month == 0) {
        cJSON_Delete(root);
        return;
    }

    char names[120] = {0};
    cJSON_ArrayForEach(item, root)
    {
        cJSON *m = cJSON_GetObjectItem(item, "month");
        cJSON *d = cJSON_GetObjectItem(item, "day");
        cJSON *name = cJSON_GetObjectItem(item, "name");
        if (!cJSON_IsNumber(m) || !cJSON_IsNumber(d) || !cJSON_IsString(name)) {
            continue;
        }
        if (m->valueint == best_month && d->valueint == best_day) {
            if (names[0]) {
                strncat(names, ", ", sizeof(names) - strlen(names) - 1);
            }
            strncat(names, name->valuestring, sizeof(names) - strlen(names) - 1);
        }
    }
    if (best == 0) {
        snprintf(out, out_len, "Cumple  %s  hoy", names);
    } else {
        snprintf(out, out_len, "Cumple  %s  %d %s", names, best_day, MONTHS[best_month - 1]);
    }
    cJSON_Delete(root);
}
