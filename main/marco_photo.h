#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool marco_photo_is_portrait(int width, int height);

// Album uploads are .png / .epdgz / .jpeg. A .jpg next to them is the thumbnail.
bool marco_photo_album_name(const char *name);

bool marco_photo_png_size(const uint8_t *data, size_t size, int *width, int *height);

// Reads a small header from path. EPDGZ counts as landscape (full panel).
bool marco_photo_file_portrait(const char *path, bool *portrait);

#ifdef __cplusplus
}
#endif
