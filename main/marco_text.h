#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// Pixel width of UTF-8 text using marco_font.h advances. Unknown glyphs use 8 px,
// matching draw_text in marco.c and tools/marco_render.py.
int marco_text_width(const char *text);

#ifdef __cplusplus
}
#endif
