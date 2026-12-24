#include "marco_photo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "jpeg_header.h"

bool marco_photo_is_portrait(int width, int height)
{
    return width > 0 && height > width;
}

bool marco_photo_album_name(const char *name)
{
    const char *ext;
    if (!name || name[0] == '.') {
        return false;
    }
    ext = strrchr(name, '.');
    if (!ext) {
        return false;
    }
    return strcasecmp(ext, ".png") == 0 || strcasecmp(ext, ".epdgz") == 0 ||
           strcasecmp(ext, ".jpeg") == 0;
}

bool marco_photo_png_size(const uint8_t *data, size_t size, int *width, int *height)
{
    if (!data || size < 24 || !width || !height) {
        return false;
    }
    if (data[0] != 0x89 || data[1] != 0x50 || data[2] != 0x4E || data[3] != 0x47) {
        return false;
    }
    *width = ((int) data[16] << 24) | ((int) data[17] << 16) | ((int) data[18] << 8) | data[19];
    *height = ((int) data[20] << 24) | ((int) data[21] << 16) | ((int) data[22] << 8) | data[23];
    return *width > 0 && *height > 0;
}

bool marco_photo_file_portrait(const char *path, bool *portrait)
{
    uint8_t header[64];
    size_t n;
    FILE *file;
    int width = 0, height = 0;
    if (!path || !portrait) {
        return false;
    }
    file = fopen(path, "rb");
    if (!file) {
        return false;
    }
    n = fread(header, 1, sizeof(header), file);
    if (n >= 2 && header[0] == 0x1F && header[1] == 0x8B) {
        fclose(file);
        *portrait = false;
        return true;
    }
    if (marco_photo_png_size(header, n, &width, &height)) {
        fclose(file);
        *portrait = marco_photo_is_portrait(width, height);
        return true;
    }
    if (n >= 2 && header[0] == 0xFF && header[1] == 0xD8) {
        uint8_t *jpeg = malloc(65536);
        size_t jpeg_n = 0;
        int ok = 0;
        if (jpeg) {
            rewind(file);
            jpeg_n = fread(jpeg, 1, 65536, file);
            ok = jpeg_header_frame_size(jpeg, jpeg_n, &width, &height);
            free(jpeg);
        }
        fclose(file);
        if (ok) {
            *portrait = marco_photo_is_portrait(width, height);
            return true;
        }
        return false;
    }
    fclose(file);
    return false;
}
