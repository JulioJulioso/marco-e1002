#include "marco_ink.h"

#include <stddef.h>

static const uint8_t k_ink[6][3] = {
    {0, 0, 0}, {255, 255, 255}, {255, 255, 0}, {255, 0, 0}, {0, 255, 0}, {0, 0, 255},
};

int marco_nearest_ink(int r, int g, int b)
{
    int best = MARCO_INK_WHITE;
    int best_d = 1 << 30;
    for (int i = 0; i < 6; i++) {
        int dr = r - (int) k_ink[i][0];
        int dg = g - (int) k_ink[i][1];
        int db = b - (int) k_ink[i][2];
        int d = dr * dr + dg * dg + db * db;
        if (d < best_d) {
            best_d = d;
            best = i;
        }
    }
    return best;
}

void marco_ink_rgb(int index, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (index < 0 || index > 5) {
        index = MARCO_INK_WHITE;
    }
    *r = k_ink[index][0];
    *g = k_ink[index][1];
    *b = k_ink[index][2];
}

void marco_dither_rect(uint8_t *canvas, int width, int x0, int y0, int x1, int y1)
{
    static const int bayer[4][4] = {
        {0, 8, 2, 10},
        {12, 4, 14, 6},
        {3, 11, 1, 9},
        {15, 7, 13, 5},
    };
    if (!canvas || width <= 0 || x1 <= x0 || y1 <= y0) {
        return;
    }
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            uint8_t *px = canvas + ((size_t) y * (size_t) width + (size_t) x) * 3;
            int bias = (bayer[y & 3][x & 3] - 8) * 12;
            int idx = marco_nearest_ink(px[0] + bias, px[1] + bias, px[2] + bias);
            px[0] = k_ink[idx][0];
            px[1] = k_ink[idx][1];
            px[2] = k_ink[idx][2];
        }
    }
}
