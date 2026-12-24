#include "fs_dirent.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static bool stat_mode(const char *parent, const char *name, int want_dir)
{
    char path[512];
    struct stat st;
    if (!parent || !name) {
        return false;
    }
    if (snprintf(path, sizeof(path), "%s/%s", parent, name) >= (int) sizeof(path)) {
        return false;
    }
    if (stat(path, &st) != 0) {
        return false;
    }
    return want_dir ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode);
}

bool fs_dirent_is_dir(const char *parent, const struct dirent *entry)
{
    if (!entry || entry->d_name[0] == '.') {
        return false;
    }
#ifdef DT_DIR
    if (entry->d_type == DT_DIR) {
        return true;
    }
    if (entry->d_type != DT_UNKNOWN) {
        return false;
    }
#endif
    return stat_mode(parent, entry->d_name, 1);
}

bool fs_dirent_is_reg(const char *parent, const struct dirent *entry)
{
    if (!entry || entry->d_name[0] == '.') {
        return false;
    }
#ifdef DT_REG
    if (entry->d_type == DT_REG) {
        return true;
    }
    if (entry->d_type != DT_UNKNOWN) {
        return false;
    }
#endif
    return stat_mode(parent, entry->d_name, 0);
}
