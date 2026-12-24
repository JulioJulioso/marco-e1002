#include "marco_teams.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "marco_text.h"

typedef struct {
    const char *name;
    const char *code;
} marco_team_code_t;

// Source of truth for firmware and tools/marco_teams.py.
// Codes follow the short labels used in Chilean league tables, e.g. Emol 2026:
// CC, UCH, UC, EVE, COQ, LIM, LSE, ÑUB, CON, PAL, HUA, OHI, AUD, CBS, ULC, UDC.
static const marco_team_code_t TEAMS[] = {
    {"Colo-Colo", "CC"},
    {"Colo Colo", "CC"},
    {"Universidad de Chile", "UCH"},
    {"U. de Chile", "UCH"},
    {"Universidad Catolica", "UC"},
    {"Universidad Católica", "UC"},
    {"U. Catolica", "UC"},
    {"U. Católica", "UC"},
    {"Union Espanola", "UE"},
    {"Unión Española", "UE"},
    {"Palestino", "PAL"},
    {"Cobresal", "CBS"},
    {"Cobreloa", "CBL"},
    {"Everton", "EVE"},
    {"Everton de Vina del Mar", "EVE"},
    {"Everton de Viña del Mar", "EVE"},
    {"Coquimbo Unido", "COQ"},
    {"Audax Italiano", "AUD"},
    {"Huachipato", "HUA"},
    {"Nublense", "ÑUB"},
    {"Ñublense", "ÑUB"},
    {"O'Higgins", "OHI"},
    {"OHiggins", "OHI"},
    {"Union La Calera", "ULC"},
    {"Unión La Calera", "ULC"},
    {"Deportes Iquique", "IQQ"},
    {"Iquique", "IQQ"},
    {"Deportes La Serena", "LSE"},
    {"La Serena", "LSE"},
    {"Deportes Limache", "LIM"},
    {"Limache", "LIM"},
    {"Deportes Concepcion", "CON"},
    {"Deportes Concepción", "CON"},
    {"Universidad de Concepcion", "UDC"},
    {"Universidad de Concepción", "UDC"},
    {"Deportes Antofagasta", "ANT"},
    {"Antofagasta", "ANT"},
    {"Curico Unido", "CUR"},
    {"Curicó Unido", "CUR"},
    {"Union San Felipe", "USF"},
    {"Unión San Felipe", "USF"},
    {"Santiago Wanderers", "SW"},
    {"Magallanes", "MAG"},
    {"Rangers", "RAN"},
    {"Deportes Copiapo", "COP"},
    {"Deportes Copiapó", "COP"},
    {"Santiago Morning", "MOR"},
    {"Deportes Temuco", "TEM"},
};

static unsigned fold_cp(unsigned cp)
{
    switch (cp) {
    case 0xC1:
    case 0xE1:
        return 'A';
    case 0xC9:
    case 0xE9:
        return 'E';
    case 0xCD:
    case 0xED:
        return 'I';
    case 0xD3:
    case 0xF3:
        return 'O';
    case 0xDA:
    case 0xFA:
    case 0xDC:
    case 0xFC:
        return 'U';
    case 0xD1:
    case 0xF1:
        return 'N';
    default:
        if (cp < 128) {
            return (unsigned) toupper((int) cp);
        }
        return cp;
    }
}

static void fold_name(const char *in, char *out, size_t out_len)
{
    size_t n = 0;
    int space = 1;
    if (!in || out_len == 0) {
        return;
    }
    while (*in && n + 1 < out_len) {
        unsigned char c = (unsigned char) *in;
        unsigned cp = c;
        int step = 1;
        if ((c & 0xE0) == 0xC0 && in[1]) {
            cp = ((unsigned) (c & 0x1F) << 6) | (unsigned) (in[1] & 0x3F);
            step = 2;
        }
        unsigned folded = fold_cp(cp);
        if (folded == ' ' || folded == '-' || folded == '.' || folded == '\'') {
            if (!space && n + 1 < out_len) {
                out[n++] = ' ';
                space = 1;
            }
        } else if (folded < 128) {
            out[n++] = (char) folded;
            space = 0;
        }
        in += step;
    }
    if (n > 0 && out[n - 1] == ' ') {
        n--;
    }
    out[n] = '\0';
}

static int names_equal(const char *a, const char *b)
{
    char fa[64];
    char fb[64];
    fold_name(a, fa, sizeof(fa));
    fold_name(b, fb, sizeof(fb));
    return strcmp(fa, fb) == 0;
}

const char *marco_team_diminutive(const char *name)
{
    if (!name || !name[0]) {
        return "";
    }
    for (size_t i = 0; i < sizeof(TEAMS) / sizeof(TEAMS[0]); i++) {
        if (names_equal(name, TEAMS[i].name)) {
            return TEAMS[i].code;
        }
    }
    return 0;
}

static void derive_initials(const char *name, char *out, size_t out_len)
{
    char folded[64];
    size_t n = 0;
    fold_name(name, folded, sizeof(folded));
    if (out_len == 0) {
        return;
    }
    for (size_t i = 0; folded[i] && n + 1 < out_len && n < 4; i++) {
        if (i == 0 || folded[i - 1] == ' ') {
            if (folded[i] == 'D' && strncmp(folded + i, "DE ", 3) == 0) {
                continue;
            }
            if (folded[i] == 'L' && strncmp(folded + i, "LA ", 3) == 0) {
                continue;
            }
            out[n++] = folded[i];
        }
    }
    if (n < 2 && folded[0]) {
        n = 0;
        for (size_t i = 0; folded[i] && n + 1 < out_len && n < 3; i++) {
            if (folded[i] != ' ') {
                out[n++] = folded[i];
            }
        }
    }
    out[n] = '\0';
}

static void trim_to_width(const char *text, int max_px, char *out, size_t out_len)
{
    snprintf(out, out_len, "%s", text ? text : "");
    while (out[0] && marco_text_width(out) > max_px) {
        size_t len = strlen(out);
        if (len == 0) {
            break;
        }
        len--;
        while (len > 0 && ((unsigned char) out[len] & 0xC0) == 0x80) {
            len--;
        }
        out[len] = '\0';
    }
}

void marco_fit_team_name(const char *name, int max_px, char *out, size_t out_len)
{
    const char *code;
    char derived[8];
    if (!out || out_len == 0) {
        return;
    }
    out[0] = '\0';
    if (!name) {
        return;
    }
    if (marco_text_width(name) <= max_px) {
        snprintf(out, out_len, "%s", name);
        return;
    }
    code = marco_team_diminutive(name);
    if (!code) {
        derive_initials(name, derived, sizeof(derived));
        code = derived;
    }
    if (code[0] && marco_text_width(code) <= max_px) {
        snprintf(out, out_len, "%s", code);
        return;
    }
    trim_to_width(code[0] ? code : name, max_px, out, out_len);
}

static void replace_suffix(char *line, size_t line_len, const char *old, const char *fit)
{
    size_t line_n = strlen(line);
    size_t old_n = strlen(old);
    if (old_n == 0 || line_n < old_n || strcmp(line + line_n - old_n, old) != 0) {
        return;
    }
    line[line_n - old_n] = '\0';
    strncat(line, fit, line_len - strlen(line) - 1);
}

void marco_football_fit(marco_football_t *view, int next_max_px, int prev_max_px)
{
    char fitted[48];
    if (!view) {
        return;
    }
    if (view->status == MARCO_FOOTBALL_HAS_NEXT && view->opponent[0]) {
        marco_fit_team_name(view->opponent, next_max_px, fitted, sizeof(fitted));
        snprintf(view->opponent, sizeof(view->opponent), "%s", fitted);
        if (view->count > 0) {
            snprintf(view->lines[0], MARCO_FOOTBALL_LINE, "%s", fitted);
        }
    }
    if (!view->previous_opponent[0]) {
        return;
    }
    for (int i = 0; i < view->count; i++) {
        int prefix_w;
        if (strncmp(view->lines[i], "Previo:", 7) != 0) {
            continue;
        }
        if (marco_text_width(view->lines[i]) <= prev_max_px) {
            continue;
        }
        prefix_w = marco_text_width(view->lines[i]) - marco_text_width(view->previous_opponent);
        marco_fit_team_name(view->previous_opponent, prev_max_px - prefix_w, fitted,
                            sizeof(fitted));
        replace_suffix(view->lines[i], MARCO_FOOTBALL_LINE, view->previous_opponent, fitted);
        snprintf(view->previous_opponent, sizeof(view->previous_opponent), "%s", fitted);
    }
}
