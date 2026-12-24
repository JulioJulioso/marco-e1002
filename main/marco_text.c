#include "marco_text.h"

#include "marco_font.h"

static const marco_glyph_t *find_glyph(unsigned cp)
{
    for (int i = 0; i < MARCO_FONT_COUNT; i++) {
        if (marco_font[i].cp == cp) {
            return &marco_font[i];
        }
    }
    return 0;
}

static unsigned utf8_next(const char **text)
{
    const unsigned char *p = (const unsigned char *) *text;
    if (*p == 0) {
        return 0;
    }
    if (*p < 0x80) {
        *text += 1;
        return *p;
    }
    if ((*p & 0xE0) == 0xC0 && p[1]) {
        unsigned cp = ((unsigned) (*p & 0x1F) << 6) | (unsigned) (p[1] & 0x3F);
        *text += 2;
        return cp;
    }
    if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) {
        unsigned cp = ((unsigned) (*p & 0x0F) << 12) | ((unsigned) (p[1] & 0x3F) << 6) |
                      (unsigned) (p[2] & 0x3F);
        *text += 3;
        return cp;
    }
    *text += 1;
    return *p;
}

int marco_text_width(const char *text)
{
    int width = 0;
    if (!text) {
        return 0;
    }
    while (*text) {
        unsigned cp = utf8_next(&text);
        const marco_glyph_t *glyph = find_glyph(cp);
        width += glyph ? glyph->advance : 8;
    }
    return width;
}
