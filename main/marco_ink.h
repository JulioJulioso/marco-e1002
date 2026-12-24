#pragma once

#include <stdint.h>

// Exact Spectra 6 theoretical colors. Unknown RGB collapses to white on the
// panel mapper, so UI ink must land on these values exactly.
enum {
    MARCO_INK_BLACK = 0,
    MARCO_INK_WHITE = 1,
    MARCO_INK_YELLOW = 2,
    MARCO_INK_RED = 3,
    MARCO_INK_GREEN = 4,
    MARCO_INK_BLUE = 5,
};

int marco_nearest_ink(int r, int g, int b);
void marco_ink_rgb(int index, uint8_t *r, uint8_t *g, uint8_t *b);
void marco_dither_rect(uint8_t *canvas, int width, int x0, int y0, int x1, int y1);
