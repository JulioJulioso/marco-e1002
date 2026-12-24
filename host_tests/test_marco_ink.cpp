#include <gtest/gtest.h>

#include <cstring>

extern "C" {
#include "marco_ink.h"
}

TEST(MarcoInk, MapsExactSpectraColors)
{
    EXPECT_EQ(marco_nearest_ink(0, 0, 0), MARCO_INK_BLACK);
    EXPECT_EQ(marco_nearest_ink(255, 255, 255), MARCO_INK_WHITE);
    EXPECT_EQ(marco_nearest_ink(255, 255, 0), MARCO_INK_YELLOW);
    EXPECT_EQ(marco_nearest_ink(255, 0, 0), MARCO_INK_RED);
    EXPECT_EQ(marco_nearest_ink(0, 255, 0), MARCO_INK_GREEN);
    EXPECT_EQ(marco_nearest_ink(0, 0, 255), MARCO_INK_BLUE);
}

TEST(MarcoInk, DitherWritesOnlyExactPalette)
{
    const int width = 8;
    const int height = 8;
    uint8_t canvas[width * height * 3];
    for (int i = 0; i < width * height; i++) {
        canvas[i * 3 + 0] = 40;
        canvas[i * 3 + 1] = 80;
        canvas[i * 3 + 2] = 200;
    }
    marco_dither_rect(canvas, width, 0, 0, width, height);
    for (int i = 0; i < width * height; i++) {
        uint8_t r = canvas[i * 3 + 0];
        uint8_t g = canvas[i * 3 + 1];
        uint8_t b = canvas[i * 3 + 2];
        int ok = (r == 0 && g == 0 && b == 0) || (r == 255 && g == 255 && b == 255) ||
                 (r == 255 && g == 255 && b == 0) || (r == 255 && g == 0 && b == 0) ||
                 (r == 0 && g == 255 && b == 0) || (r == 0 && g == 0 && b == 255);
        EXPECT_TRUE(ok) << (int) r << "," << (int) g << "," << (int) b;
    }
}

TEST(MarcoInk, LeavesTextRegionAlone)
{
    const int width = 4;
    uint8_t canvas[4 * 2 * 3];
    memset(canvas, 255, sizeof(canvas));
    canvas[0] = 20;
    canvas[1] = 40;
    canvas[2] = 160;
    marco_dither_rect(canvas, width, 0, 0, 2, 1);
    uint8_t r = canvas[0], g = canvas[1], b = canvas[2];
    int ink = (r == 0 && g == 0 && b == 0) || (r == 255 && g == 255 && b == 255) ||
              (r == 255 && g == 255 && b == 0) || (r == 255 && g == 0 && b == 0) ||
              (r == 0 && g == 255 && b == 0) || (r == 0 && g == 0 && b == 255);
    EXPECT_TRUE(ink);
    EXPECT_EQ(canvas[6], 255);
    EXPECT_EQ(canvas[7], 255);
    EXPECT_EQ(canvas[8], 255);
}
