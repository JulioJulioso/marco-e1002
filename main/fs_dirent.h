#pragma once

#include <dirent.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// FAT on ESP-IDF often reports d_type DT_UNKNOWN. Fall back to stat().
bool fs_dirent_is_dir(const char *parent, const struct dirent *entry);
bool fs_dirent_is_reg(const char *parent, const struct dirent *entry);

#ifdef __cplusplus
}
#endif
