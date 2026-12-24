#pragma once

// Single source of layout numbers for firmware (marco.c) and the host preview
// (tools/marco_render.py). Change here — do not invent a second set of metrics.

#define MARCO_PANEL_W 800
#define MARCO_PANEL_H 480
#define MARCO_PHOTO_W 360
#define MARCO_PHOTO_GAP_X 360
#define MARCO_TEXT_X 376
#define MARCO_TEXT_MAX_X 792

// Font cell is MARCO_FONT_HEIGHT; use full cell so lines never overlap.
#include "marco_font.h"
#define MARCO_LINE_STEP MARCO_FONT_HEIGHT

// Date: font has 4 px empty pad at top of each glyph; y=-3 => first ink ~1 px.
#define MARCO_DATE_Y (-3)
#define MARCO_FONT_PAD_TOP 4

#define MARCO_WEATHER_ICON_GAP_Y 4
#define MARCO_CAKE_SIZE 28
#define MARCO_CAKE_GAP_X 6
#define MARCO_LOGO_INFO_X 56
#define MARCO_VS_GAP_X 44
