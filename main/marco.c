#include "marco.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "cJSON.h"
#include "config.h"
#include "config_manager.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "image_processor.h"
#include "jpeg_decoder.h"
#include "jpeg_header.h"
#include "marco_font.h"
#include "marco_schedule.h"
#include "board_hal.h"
#include "storage.h"
#include "wifi_manager.h"
#include "zlib.h"

#define PHOTO_BOX_W 360

static const char *TAG = "marco";

#define MARCO_JSON FS_MOUNT_POINT "/marco.json"
#define BIRTHDAYS_PATH FS_MOUNT_POINT "/cumpleanos.json"
#define STATE_PATH FS_MOUNT_POINT "/marco_state.txt"
#define FAVORITES FS_MOUNT_POINT "/favoritas.txt"
#define H_DIR FS_MOUNT_POINT "/images/horizontal"
#define V_DIR FS_MOUNT_POINT "/images/vertical"
#define H_DECK FS_MOUNT_POINT "/marco_h.txt"
#define V_DECK FS_MOUNT_POINT "/marco_v.txt"
#define WEATHER_CACHE FS_MOUNT_POINT "/marco_weather.json"
#define FOOTBALL_CACHE FS_MOUNT_POINT "/marco_futbol.json"
#define CHILE_TZ "CLT4CLST,M9.1.6/24,M4.1.6/24"

static marco_sched_t sched = {
    .dash_start_min = 21 * 60 + 30,
    .dash_end_min = 23 * 60,
    .button_min = 5,
    .photo_sec = 20 * 60,
    .dash_sec = 5 * 60,
};
static char held[384];
static char place_name[32] = "Quilpue";
static char football_url[192] =
    "https://raw.githubusercontent.com/JulioJulioso/marco-e1002/main/data/udechile.json";
static char ntfy_url[160];
static double latitude = -33.047;
static double longitude = -71.443;
static float temp_offset = 0;
static int shuffle_photos = 1;
static int ready = 0;
static int wifi_inited = 0;
static int dash_busy = 0;

RTC_DATA_ATTR static time_t rtc_override;
RTC_DATA_ATTR static int rtc_restore;
RTC_DATA_ATTR static int rtc_has_held;
RTC_DATA_ATTR static time_t rtc_phase_until;
RTC_DATA_ATTR static int rtc_phase_is_dash;
RTC_DATA_ATTR static char rtc_held[384];

static const char *WEEKDAYS[] = {"dom", "lun", "mar", "mie", "jue", "vie", "sab"};
static const char *MONTHS[] = {"ene", "feb", "mar", "abr", "may", "jun",
                               "jul", "ago", "sep", "oct", "nov", "dic"};

static void save_state(void)
{
    sched.has_held = held[0] ? 1 : 0;
    rtc_override = sched.override_until;
    rtc_restore = sched.restore_pending;
    rtc_has_held = sched.has_held;
    rtc_phase_until = sched.phase_until;
    rtc_phase_is_dash = sched.phase_is_dash;
    snprintf(rtc_held, sizeof(rtc_held), "%s", held);
    FILE *file = fopen(STATE_PATH, "w");
    if (!file) {
        return;
    }
    fprintf(file,
            "held=%s\noverride_until=%lld\nrestore_pending=%d\nhas_held=%d\nphase_until=%lld\nphase_"
            "is_dash=%d\n",
            held, (long long) sched.override_until, sched.restore_pending, sched.has_held,
            (long long) sched.phase_until, sched.phase_is_dash);
    fclose(file);
}

static void load_state(void)
{
    FILE *file = fopen(STATE_PATH, "r");
    if (!file) {
        sched.override_until = rtc_override;
        sched.restore_pending = rtc_restore;
        sched.has_held = rtc_has_held;
        sched.phase_until = rtc_phase_until;
        sched.phase_is_dash = rtc_phase_is_dash;
        snprintf(held, sizeof(held), "%s", rtc_held);
        return;
    }
    char line[320];
    while (fgets(line, sizeof(line), file)) {
        if (strncmp(line, "held=", 5) == 0) {
            snprintf(held, sizeof(held), "%s", line + 5);
            held[strcspn(held, "\r\n")] = '\0';
        } else if (strncmp(line, "override_until=", 15) == 0) {
            sched.override_until = (time_t) atoll(line + 15);
        } else if (strncmp(line, "restore_pending=", 16) == 0) {
            sched.restore_pending = atoi(line + 16);
        } else if (strncmp(line, "has_held=", 9) == 0) {
            sched.has_held = atoi(line + 9);
        } else if (strncmp(line, "phase_until=", 12) == 0) {
            sched.phase_until = (time_t) atoll(line + 12);
        } else if (strncmp(line, "phase_is_dash=", 14) == 0) {
            sched.phase_is_dash = atoi(line + 14);
        }
    }
    fclose(file);
}

static int parse_hhmm(const char *text, int fallback)
{
    int hour = 0, minute = 0;
    if (!text || sscanf(text, "%d:%d", &hour, &minute) != 2) {
        return fallback;
    }
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        return fallback;
    }
    return hour * 60 + minute;
}

static void load_config(void)
{
    FILE *file = fopen(MARCO_JSON, "rb");
    if (!file) {
        if (strcmp(config_manager_get_timezone(), "UTC0") == 0) {
            config_manager_set_timezone(CHILE_TZ);
            setenv("TZ", CHILE_TZ, 1);
            tzset();
        }
        return;
    }
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (size <= 0 || size > 8192) {
        fclose(file);
        return;
    }
    char *text = malloc((size_t) size + 1);
    if (!text) {
        fclose(file);
        return;
    }
    fread(text, 1, (size_t) size, file);
    text[size] = '\0';
    fclose(file);
    cJSON *root = cJSON_Parse(text);
    free(text);
    if (!root) {
        return;
    }
    cJSON *item = cJSON_GetObjectItem(root, "dash_start");
    if (cJSON_IsString(item)) {
        sched.dash_start_min = parse_hhmm(item->valuestring, sched.dash_start_min);
    }
    item = cJSON_GetObjectItem(root, "dash_end");
    if (cJSON_IsString(item)) {
        sched.dash_end_min = parse_hhmm(item->valuestring, sched.dash_end_min);
    }
    item = cJSON_GetObjectItem(root, "button_minutes");
    if (cJSON_IsNumber(item) && item->valueint > 0 && item->valueint < 240) {
        sched.button_min = item->valueint;
    }
    item = cJSON_GetObjectItem(root, "photo_mode");
    if (cJSON_IsString(item)) {
        shuffle_photos = strcmp(item->valuestring, "sequential") != 0;
    }
    item = cJSON_GetObjectItem(root, "place_name");
    if (cJSON_IsString(item) && item->valuestring[0]) {
        snprintf(place_name, sizeof(place_name), "%s", item->valuestring);
    }
    item = cJSON_GetObjectItem(root, "latitude");
    if (cJSON_IsNumber(item)) {
        latitude = item->valuedouble;
    }
    item = cJSON_GetObjectItem(root, "longitude");
    if (cJSON_IsNumber(item)) {
        longitude = item->valuedouble;
    }
    item = cJSON_GetObjectItem(root, "temp_offset_c");
    if (cJSON_IsNumber(item)) {
        temp_offset = (float) item->valuedouble;
    }
    item = cJSON_GetObjectItem(root, "football_url");
    if (cJSON_IsString(item) && item->valuestring[0]) {
        snprintf(football_url, sizeof(football_url), "%s", item->valuestring);
    }
    item = cJSON_GetObjectItem(root, "ntfy_url");
    if (cJSON_IsString(item)) {
        snprintf(ntfy_url, sizeof(ntfy_url), "%s", item->valuestring);
    }
    item = cJSON_GetObjectItem(root, "editor_password");
    if (cJSON_IsString(item) && item->valuestring[0]) {
        config_manager_set_http_password(item->valuestring);
    }
    item = cJSON_GetObjectItem(root, "timezone");
    if (cJSON_IsString(item) && item->valuestring[0]) {
        if (config_manager_set_timezone(item->valuestring) == ESP_OK) {
            setenv("TZ", item->valuestring, 1);
            tzset();
        }
    }
    cJSON_Delete(root);
}

void marco_init(void)
{
    load_config();
    load_state();
    config_manager_set_auto_update(false);
    config_manager_set_auto_rotate(true);
    if (storage_get_type() == STORAGE_TYPE_SDCARD) {
        mkdir(FS_MOUNT_POINT "/images", 0775);
        mkdir(H_DIR, 0775);
        mkdir(V_DIR, 0775);
    }
    ready = 1;
    ESP_LOGI(TAG, "Prueba: foto %d s, tablero %d s, boton %d min", sched.photo_sec, sched.dash_sec,
             sched.button_min);
}

bool marco_is_enabled(void)
{
    return ready;
}

void marco_note_wifi_inited(void)
{
    wifi_inited = 1;
}

int marco_seconds_until_wake(time_t now)
{
    if (!ready) {
        return 0;
    }
    struct tm local;
    localtime_r(&now, &local);
    return marco_sched_seconds_until(&sched, &local, now);
}

static void ensure_wifi(void)
{
    if (wifi_manager_is_connected()) {
        return;
    }
    if (!wifi_inited) {
        if (wifi_manager_init() != ESP_OK) {
            return;
        }
        wifi_inited = 1;
    }
    char ssid[WIFI_SSID_MAX_LEN] = {0};
    char password[WIFI_PASS_MAX_LEN] = {0};
    if (wifi_manager_load_credentials(ssid, password) != ESP_OK) {
        return;
    }
    wifi_manager_connect(ssid, password);
}

static char *http_get(const char *url)
{
    esp_http_client_config_t config = {
        .url = url,
        .timeout_ms = 15000,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client || esp_http_client_open(client, 0) != ESP_OK) {
        if (client) {
            esp_http_client_cleanup(client);
        }
        return NULL;
    }
    esp_http_client_fetch_headers(client);
    int code = esp_http_client_get_status_code(client);
    char *body = malloc(48000);
    if (!body) {
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
        return NULL;
    }
    int got = 0;
    while (got < 47999) {
        int n = esp_http_client_read(client, body + got, 47999 - got);
        if (n <= 0) {
            break;
        }
        got += n;
    }
    body[got] = '\0';
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    if (code != 200 || got == 0) {
        free(body);
        return NULL;
    }
    return body;
}

static int is_jpeg_name(const char *name)
{
    const char *ext = strrchr(name, '.');
    return ext && (strcasecmp(ext, ".jpg") == 0 || strcasecmp(ext, ".jpeg") == 0);
}

typedef struct {
    char **items;
    int count;
} name_list_t;

static void names_free(name_list_t *list)
{
    for (int i = 0; i < list->count; i++) {
        free(list->items[i]);
    }
    free(list->items);
    list->items = NULL;
    list->count = 0;
}

static void names_add(name_list_t *list, const char *path)
{
    char **grown = realloc(list->items, (size_t) (list->count + 1) * sizeof(char *));
    if (!grown) {
        return;
    }
    list->items = grown;
    size_t len = strlen(path);
    char *copy = malloc(len + 1);
    if (!copy) {
        return;
    }
    memcpy(copy, path, len + 1);
    list->items[list->count++] = copy;
}

static void scan_dir(const char *dir, name_list_t *list)
{
    DIR *handle = opendir(dir);
    if (!handle) {
        return;
    }
    struct dirent *entry;
    while ((entry = readdir(handle)) != NULL) {
        if (!is_jpeg_name(entry->d_name) || entry->d_name[0] == '.') {
            continue;
        }
        char full[320];
        snprintf(full, sizeof(full), "%s/%s", dir, entry->d_name);
        names_add(list, full);
    }
    closedir(handle);
}

static int path_cmp(const void *a, const void *b)
{
    return strcmp(*(char *const *) a, *(char *const *) b);
}

static void shuffle_list(name_list_t *list)
{
    for (int i = list->count - 1; i > 0; i--) {
        int j = (int) (esp_random() % (uint32_t) (i + 1));
        char *swap = list->items[i];
        list->items[i] = list->items[j];
        list->items[j] = swap;
    }
}

static void write_deck(const char *path, name_list_t *list, int index)
{
    FILE *file = fopen(path, "w");
    if (!file) {
        return;
    }
    fprintf(file, "%d\n", index);
    for (int i = 0; i < list->count; i++) {
        fprintf(file, "%s\n", list->items[i]);
    }
    fclose(file);
}

static void load_deck(const char *path, int *index, name_list_t *list)
{
    FILE *file = fopen(path, "r");
    if (!file) {
        return;
    }
    char line[320];
    if (fgets(line, sizeof(line), file)) {
        *index = atoi(line);
    }
    while (fgets(line, sizeof(line), file)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0]) {
            names_add(list, line);
        }
    }
    fclose(file);
}

static esp_err_t pick_photo(const char *dir, const char *deck, int advance, char *out, size_t out_len)
{
    name_list_t files = {0};
    scan_dir(dir, &files);
    if (files.count == 0) {
        return ESP_ERR_NOT_FOUND;
    }
    int index = 0;
    name_list_t saved = {0};
    load_deck(deck, &index, &saved);
    int rebuild = saved.count != files.count;
    if (!rebuild) {
        for (int i = 0; i < saved.count; i++) {
            struct stat st;
            if (stat(saved.items[i], &st) != 0) {
                rebuild = 1;
                break;
            }
        }
    }
    name_list_t *use = &saved;
    if (rebuild) {
        if (!shuffle_photos) {
            qsort(files.items, (size_t) files.count, sizeof(char *), path_cmp);
        } else {
            shuffle_list(&files);
        }
        index = 0;
        use = &files;
        names_free(&saved);
    } else if (advance) {
        index++;
    }
    if (index < 0 || index >= use->count) {
        if (shuffle_photos) {
            shuffle_list(use);
        }
        index = 0;
    }
    snprintf(out, out_len, "%s", use->items[index]);
    write_deck(deck, use, index);
    names_free(&files);
    if (use == &saved) {
        names_free(&saved);
    }
    return ESP_OK;
}

static esp_err_t show_file(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        return ESP_ERR_NOT_FOUND;
    }
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (size <= 0 || size > 2 * 1024 * 1024) {
        fclose(file);
        return ESP_ERR_INVALID_SIZE;
    }
    uint8_t *data = heap_caps_malloc((size_t) size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!data) {
        data = malloc((size_t) size);
    }
    if (!data || fread(data, 1, (size_t) size, file) != (size_t) size) {
        free(data);
        fclose(file);
        return ESP_ERR_NO_MEM;
    }
    fclose(file);
    image_format_t format = image_processor_detect_format_buffer(data, (size_t) size);
    esp_err_t err = image_processor_process_to_display(data, (size_t) size, format,
                                                       DITHER_FLOYD_STEINBERG, NULL);
    heap_caps_free(data);
    if (err == ESP_ERR_NOT_FINISHED) {
        return ESP_OK;
    }
    return err;
}

static esp_err_t show_next_horizontal(void)
{
    char path[320];
    esp_err_t err = pick_photo(H_DIR, H_DECK, 1, path, sizeof(path));
    if (err != ESP_OK) {
        return err;
    }
    err = show_file(path);
    if (err == ESP_OK) {
        snprintf(held, sizeof(held), "%s", path);
        sched.has_held = 1;
        save_state();
    }
    return err;
}

static esp_err_t show_held(void)
{
    if (held[0] && show_file(held) == ESP_OK) {
        return ESP_OK;
    }
    return show_next_horizontal();
}

static const marco_glyph_t *find_glyph(uint32_t cp)
{
    for (int i = 0; i < MARCO_FONT_COUNT; i++) {
        if (marco_font[i].cp == cp) {
            return &marco_font[i];
        }
    }
    return NULL;
}

static uint32_t utf8_next(const char **text)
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
        uint32_t cp = ((uint32_t) (*p & 0x1F) << 6) | (p[1] & 0x3F);
        *text += 2;
        return cp;
    }
    if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) {
        uint32_t cp = ((uint32_t) (*p & 0x0F) << 12) | ((uint32_t) (p[1] & 0x3F) << 6) | (p[2] & 0x3F);
        *text += 3;
        return cp;
    }
    *text += 1;
    return '?';
}

static void draw_text(uint8_t *canvas, int width, int height, int x, int y, const char *text,
                      uint8_t r, uint8_t g, uint8_t b, int max_x)
{
    const char *cursor = text;
    int pen = x;
    while (*cursor) {
        uint32_t cp = utf8_next(&cursor);
        if (cp == 0) {
            break;
        }
        const marco_glyph_t *glyph = find_glyph(cp);
        int advance = glyph ? glyph->advance : 8;
        if (pen + advance > max_x) {
            break;
        }
        if (glyph) {
            int bytes_per_row = (glyph->w + 7) / 8;
            for (int row = 0; row < glyph->h && y + row < height; row++) {
                for (int col = 0; col < glyph->w && pen + col < width; col++) {
                    uint8_t byte = glyph->bits[row * bytes_per_row + col / 8];
                    if (byte & (0x80 >> (col % 8))) {
                        uint8_t *px = canvas + ((y + row) * width + pen + col) * 3;
                        px[0] = r;
                        px[1] = g;
                        px[2] = b;
                    }
                }
            }
        }
        pen += advance;
    }
}

static void blit_contain(uint8_t *canvas, int width, int height, const uint8_t *src, int sw, int sh)
{
    if (sw <= 0 || sh <= 0) {
        return;
    }
    float scale = (float) PHOTO_BOX_W / (float) sw;
    float scale_h = (float) height / (float) sh;
    if (scale_h < scale) {
        scale = scale_h;
    }
    int dw = (int) (sw * scale);
    int dh = (int) (sh * scale);
    if (dw < 1) {
        dw = 1;
    }
    if (dh < 1) {
        dh = 1;
    }
    int ox = (PHOTO_BOX_W - dw) / 2;
    int oy = (height - dh) / 2;
    for (int y = 0; y < dh; y++) {
        int sy = y * sh / dh;
        for (int x = 0; x < dw; x++) {
            int sx = x * sw / dw;
            const uint8_t *from = src + (sy * sw + sx) * 3;
            uint8_t *to = canvas + ((oy + y) * width + ox + x) * 3;
            to[0] = from[0];
            to[1] = from[1];
            to[2] = from[2];
        }
    }
}

static int contains_ci(const char *text, const char *needle)
{
    if (!text || !needle) {
        return 0;
    }
    size_t nlen = strlen(needle);
    for (const char *p = text; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char) p[i]) == tolower((unsigned char) needle[i])) {
            i++;
        }
        if (i == nlen) {
            return 1;
        }
    }
    return 0;
}

static esp_err_t decode_jpeg(const uint8_t *data, size_t size, uint8_t **rgb, int *width, int *height)
{
    int original_w = 0, original_h = 0;
    esp_jpeg_image_cfg_t cfg = {.indata = (uint8_t *) data,
                                .indata_size = size,
                                .out_format = JPEG_IMAGE_FORMAT_RGB888,
                                .out_scale = JPEG_IMAGE_SCALE_0};
    esp_jpeg_image_output_t info = {0};
    if (esp_jpeg_get_image_info(&cfg, &info) != ESP_OK ||
        !jpeg_header_frame_size(data, size, &original_w, &original_h)) {
        return ESP_FAIL;
    }
    if (original_w > 1000 || original_h > 1000) {
        cfg.out_scale = JPEG_IMAGE_SCALE_1_2;
    }
    int div = 1 << cfg.out_scale;
    size_t bytes = (size_t) (original_w / div) * (original_h / div) * 3;
    *rgb = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!*rgb) {
        return ESP_ERR_NO_MEM;
    }
    cfg.outbuf = *rgb;
    cfg.outbuf_size = bytes;
    if (esp_jpeg_decode(&cfg, &info) != ESP_OK) {
        heap_caps_free(*rgb);
        *rgb = NULL;
        return ESP_FAIL;
    }
    *width = info.width;
    *height = info.height;
    return ESP_OK;
}

static void be32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t) (value >> 24);
    out[1] = (uint8_t) (value >> 16);
    out[2] = (uint8_t) (value >> 8);
    out[3] = (uint8_t) value;
}

static esp_err_t rgb_to_png(const uint8_t *rgb, int width, int height, uint8_t **out, size_t *out_len)
{
    size_t raw_len = (size_t) (width * 3 + 1) * (size_t) height;
    uint8_t *raw = heap_caps_malloc(raw_len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!raw) {
        return ESP_ERR_NO_MEM;
    }
    for (int y = 0; y < height; y++) {
        uint8_t *row = raw + (size_t) y * (width * 3 + 1);
        row[0] = 0;
        memcpy(row + 1, rgb + (size_t) y * width * 3, (size_t) width * 3);
    }
    uLongf bound = compressBound((uLong) raw_len);
    uint8_t *zbuf = heap_caps_malloc(bound, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!zbuf || compress2(zbuf, &bound, raw, (uLong) raw_len, 1) != Z_OK) {
        heap_caps_free(raw);
        heap_caps_free(zbuf);
        return ESP_FAIL;
    }
    heap_caps_free(raw);
    size_t total = 8 + 12 + 13 + 12 + bound + 12;
    uint8_t *png = malloc(total);
    if (!png) {
        heap_caps_free(zbuf);
        return ESP_ERR_NO_MEM;
    }
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    memcpy(png, sig, 8);
    uint8_t *cursor = png + 8;
    uint8_t ihdr[13];
    be32(ihdr, (uint32_t) width);
    be32(ihdr + 4, (uint32_t) height);
    ihdr[8] = 8;
    ihdr[9] = 2;
    ihdr[10] = 0;
    ihdr[11] = 0;
    ihdr[12] = 0;
    uint8_t *chunk = cursor;
    be32(chunk, 13);
    memcpy(chunk + 4, "IHDR", 4);
    memcpy(chunk + 8, ihdr, 13);
    be32(chunk + 21, (uint32_t) crc32(0, chunk + 4, 17));
    cursor += 25;
    chunk = cursor;
    be32(chunk, (uint32_t) bound);
    memcpy(chunk + 4, "IDAT", 4);
    memcpy(chunk + 8, zbuf, bound);
    be32(chunk + 8 + bound, (uint32_t) crc32(0, chunk + 4, 4 + bound));
    cursor += 12 + bound;
    heap_caps_free(zbuf);
    chunk = cursor;
    be32(chunk, 0);
    memcpy(chunk + 4, "IEND", 4);
    be32(chunk + 8, (uint32_t) crc32(0, chunk + 4, 4));
    *out = png;
    *out_len = (size_t) (cursor + 12 - png);
    return ESP_OK;
}

static const char *weather_word(int code)
{
    if (code == 0) {
        return "despejado";
    }
    if (code == 45 || code == 48) {
        return "niebla";
    }
    if (code >= 71 && code <= 77) {
        return "nieve";
    }
    if (code >= 80 && code <= 82) {
        return "chubascos";
    }
    if (code >= 95) {
        return "tormenta";
    }
    if (code >= 51 && code <= 67) {
        return "lluvia";
    }
    return "nublado";
}

static time_t parse_local(const char *text)
{
    int year, month, day, hour = 0, minute = 0;
    if (!text || sscanf(text, "%d-%d-%dT%d:%d", &year, &month, &day, &hour, &minute) < 3) {
        return 0;
    }
    struct tm when = {.tm_year = year - 1900,
                      .tm_mon = month - 1,
                      .tm_mday = day,
                      .tm_hour = hour,
                      .tm_min = minute};
    return mktime(&when);
}

static int valid_day(int month, int day)
{
    static const int length[] = {0, 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return month >= 1 && month <= 12 && day >= 1 && day <= length[month];
}

static void birthday_line(char *out, size_t out_len)
{
    out[0] = '\0';
    FILE *file = fopen(BIRTHDAYS_PATH, "rb");
    if (!file) {
        return;
    }
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (size <= 0 || size > 16384) {
        fclose(file);
        return;
    }
    char *text = malloc((size_t) size + 1);
    if (!text) {
        fclose(file);
        return;
    }
    fread(text, 1, (size_t) size, file);
    text[size] = '\0';
    fclose(file);
    cJSON *root = cJSON_Parse(text);
    free(text);
    if (!cJSON_IsArray(root)) {
        cJSON_Delete(root);
        return;
    }
    time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    int soon = 32;
    cJSON *item;
    cJSON_ArrayForEach(item, root)
    {
        cJSON *month = cJSON_GetObjectItem(item, "month");
        cJSON *day = cJSON_GetObjectItem(item, "day");
        if (!cJSON_IsNumber(month) || !cJSON_IsNumber(day)) {
            continue;
        }
        if (month->valueint == local.tm_mon + 1 && day->valueint >= local.tm_mday &&
            day->valueint < soon) {
            soon = day->valueint;
        }
    }
    if (soon == 32) {
        cJSON_Delete(root);
        return;
    }
    char names[120] = {0};
    cJSON_ArrayForEach(item, root)
    {
        cJSON *month = cJSON_GetObjectItem(item, "month");
        cJSON *day = cJSON_GetObjectItem(item, "day");
        cJSON *name = cJSON_GetObjectItem(item, "name");
        if (!cJSON_IsNumber(month) || !cJSON_IsNumber(day) || !cJSON_IsString(name)) {
            continue;
        }
        if (month->valueint == local.tm_mon + 1 && day->valueint == soon) {
            if (names[0]) {
                strncat(names, ", ", sizeof(names) - strlen(names) - 1);
            }
            strncat(names, name->valuestring, sizeof(names) - strlen(names) - 1);
        }
    }
    const char *when = soon == local.tm_mday ? "hoy" : MONTHS[soon > 0 && soon <= 31 ? local.tm_mon : 0];
    if (soon == local.tm_mday) {
        snprintf(out, out_len, "Cumple  %s  hoy", names);
    } else {
        snprintf(out, out_len, "Cumple  %s  %d %s", names, soon, MONTHS[local.tm_mon]);
    }
    (void) when;
    cJSON_Delete(root);
}

static int load_weather(char *tomorrow, size_t tomorrow_len, char *today, size_t today_len)
{
    tomorrow[0] = '\0';
    today[0] = '\0';
    char url[256];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=2",
             latitude, longitude);
    char *body = NULL;
    if (wifi_manager_is_connected()) {
        body = http_get(url);
        if (body) {
            FILE *cache = fopen(WEATHER_CACHE, "w");
            if (cache) {
                fputs(body, cache);
                fclose(cache);
            }
        }
    }
    if (!body) {
        FILE *cache = fopen(WEATHER_CACHE, "rb");
        if (!cache) {
            return 0;
        }
        fseek(cache, 0, SEEK_END);
        long size = ftell(cache);
        fseek(cache, 0, SEEK_SET);
        if (size <= 0 || size > 48000) {
            fclose(cache);
            return 0;
        }
        body = malloc((size_t) size + 1);
        if (!body) {
            fclose(cache);
            return 0;
        }
        fread(body, 1, (size_t) size, cache);
        body[size] = '\0';
        fclose(cache);
    }
    cJSON *root = cJSON_Parse(body);
    free(body);
    cJSON *daily = cJSON_GetObjectItem(root, "daily");
    cJSON *high = cJSON_GetObjectItem(daily, "temperature_2m_max");
    cJSON *low = cJSON_GetObjectItem(daily, "temperature_2m_min");
    cJSON *codes = cJSON_GetObjectItem(daily, "weather_code");
    if (!cJSON_IsArray(high) || cJSON_GetArraySize(high) < 2) {
        cJSON_Delete(root);
        return 0;
    }
    cJSON *h0 = cJSON_GetArrayItem(high, 0);
    cJSON *h1 = cJSON_GetArrayItem(high, 1);
    cJSON *n0 = cJSON_GetArrayItem(low, 0);
    cJSON *n1 = cJSON_GetArrayItem(low, 1);
    cJSON *c0 = cJSON_GetArrayItem(codes, 0);
    cJSON *c1 = cJSON_GetArrayItem(codes, 1);
    if (!h0 || !h1 || !n0 || !n1 || !c0 || !c1) {
        cJSON_Delete(root);
        return 0;
    }
    snprintf(tomorrow, tomorrow_len, "Manana  %d / %d  %s", (int) (h1->valuedouble + 0.5),
             (int) (n1->valuedouble + 0.5), weather_word(c1->valueint));
    snprintf(today, today_len, "Hoy  %d / %d  %s", (int) (h0->valuedouble + 0.5),
             (int) (n0->valuedouble + 0.5), weather_word(c0->valueint));
    cJSON_Delete(root);
    return 1;
}

static void load_football(char lines[][96], int *count)
{
    *count = 0;
    char *body = NULL;
    if (wifi_manager_is_connected() && football_url[0]) {
        body = http_get(football_url);
        if (body) {
            FILE *cache = fopen(FOOTBALL_CACHE, "w");
            if (cache) {
                fputs(body, cache);
                fclose(cache);
            }
        }
    }
    if (!body) {
        FILE *cache = fopen(FOOTBALL_CACHE, "rb");
        if (!cache) {
            return;
        }
        fseek(cache, 0, SEEK_END);
        long size = ftell(cache);
        fseek(cache, 0, SEEK_SET);
        if (size <= 0 || size > 48000) {
            fclose(cache);
            return;
        }
        body = malloc((size_t) size + 1);
        if (!body) {
            fclose(cache);
            return;
        }
        fread(body, 1, (size_t) size, cache);
        body[size] = '\0';
        fclose(cache);
    }
    cJSON *root = cJSON_Parse(body);
    free(body);
    time_t updated = parse_local(cJSON_GetStringValue(cJSON_GetObjectItem(root, "updated")));
    time_t now = time(NULL);
    if (updated == 0 || now - updated > 3 * 86400) {
        cJSON_Delete(root);
        return;
    }
    cJSON *next = cJSON_GetObjectItem(root, "next");
    cJSON *previous = cJSON_GetObjectItem(root, "previous");
    time_t kick = 0;
    if (cJSON_IsObject(next)) {
        kick = parse_local(cJSON_GetStringValue(cJSON_GetObjectItem(next, "kickoff")));
    }
    if (cJSON_IsObject(next) && kick > now) {
        const char *opponent = cJSON_GetStringValue(cJSON_GetObjectItem(next, "opponent"));
        const char *competition = cJSON_GetStringValue(cJSON_GetObjectItem(next, "competition"));
        struct tm when;
        localtime_r(&kick, &when);
        snprintf(lines[(*count)++], 96, "Universidad de Chile");
        if (*count >= 6) {
            cJSON_Delete(root);
            return;
        }
        snprintf(lines[(*count)++], 96, "vs %s", opponent ? opponent : "");
        if (*count >= 6) {
            cJSON_Delete(root);
            return;
        }
        snprintf(lines[(*count)++], 96, "%s %d %s %02d:%02d", WEEKDAYS[when.tm_wday], when.tm_mday,
                 MONTHS[when.tm_mon], when.tm_hour, when.tm_min);
        if (competition && competition[0] && *count < 6) {
            snprintf(lines[(*count)++], 96, "%s", competition);
        }
    }
    char tail[96] = {0};
    if (cJSON_IsObject(previous)) {
        const char *score = cJSON_GetStringValue(cJSON_GetObjectItem(previous, "score"));
        const char *opponent = cJSON_GetStringValue(cJSON_GetObjectItem(previous, "opponent"));
        if (score && opponent) {
            snprintf(tail, sizeof(tail), "Anterior %s vs %s", score, opponent);
        }
    }
    cJSON *rank_src = (kick > now) ? next : previous;
    cJSON *rank = cJSON_GetObjectItem(rank_src, "position");
    cJSON *competition = cJSON_GetObjectItem(rank_src, "competition");
    const char *league = cJSON_GetStringValue(competition);
    if (cJSON_IsNumber(rank) && contains_ci(league, "primera")) {
        char pos[16];
        snprintf(pos, sizeof(pos), "  %d", rank->valueint);
        strncat(tail, pos, sizeof(tail) - strlen(tail) - 1);
    }
    if (tail[0] && *count < 6) {
        if (*count == 0) {
            snprintf(lines[(*count)++], 96, "Universidad de Chile");
        }
        snprintf(lines[(*count)++], 96, "%s", tail);
    }
    cJSON_Delete(root);
}

static esp_err_t show_dashboard(void)
{
    ensure_wifi();
    int width = epaper_get_width();
    int height = epaper_get_height();
    if (width < 100 || height < 100) {
        width = 800;
        height = 480;
    }
    size_t canvas_bytes = (size_t) width * (size_t) height * 3;
    uint8_t *canvas = heap_caps_malloc(canvas_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!canvas) {
        return ESP_ERR_NO_MEM;
    }
    memset(canvas, 255, canvas_bytes);

    char portrait[320];
    int text_x = 24;
    if (pick_photo(V_DIR, V_DECK, 1, portrait, sizeof(portrait)) == ESP_OK) {
        FILE *file = fopen(portrait, "rb");
        if (file) {
            fseek(file, 0, SEEK_END);
            long size = ftell(file);
            fseek(file, 0, SEEK_SET);
            uint8_t *jpg = size > 0 && size < 2 * 1024 * 1024
                               ? heap_caps_malloc((size_t) size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
                               : NULL;
            if (jpg && fread(jpg, 1, (size_t) size, file) == (size_t) size) {
                uint8_t *rgb = NULL;
                int sw = 0, sh = 0;
                if (decode_jpeg(jpg, (size_t) size, &rgb, &sw, &sh) == ESP_OK) {
                    blit_contain(canvas, width, height, rgb, sw, sh);
                    heap_caps_free(rgb);
                    for (int y = 0; y < height; y++) {
                        for (int x = 368; x < 372 && x < width; x++) {
                            uint8_t *px = canvas + (y * width + x) * 3;
                            px[0] = 20;
                            px[1] = 40;
                            px[2] = 160;
                        }
                    }
                    text_x = 384;
                }
            }
            heap_caps_free(jpg);
            fclose(file);
        }
    }

    char tomorrow[80] = {0};
    char today[80] = {0};
    load_weather(tomorrow, sizeof(tomorrow), today, sizeof(today));
    char birth[140] = {0};
    birthday_line(birth, sizeof(birth));
    char football[6][96];
    int football_count = 0;
    load_football(football, &football_count);

    int y = 16;
    int max_x = width - 8;
    draw_text(canvas, width, height, text_x, y, place_name, 20, 40, 160, max_x);
    y += MARCO_FONT_HEIGHT + 10;
    if (tomorrow[0]) {
        draw_text(canvas, width, height, text_x, y, tomorrow, 0, 0, 0, max_x);
        y += MARCO_FONT_HEIGHT + 6;
    }
    if (today[0]) {
        draw_text(canvas, width, height, text_x, y, today, 0, 0, 0, max_x);
        y += MARCO_FONT_HEIGHT + 8;
    }
    float temperature = 0, humidity = 0;
    if (board_hal_get_temperature(&temperature) == ESP_OK) {
        char here[48];
        temperature += temp_offset;
        if (board_hal_get_humidity(&humidity) == ESP_OK) {
            snprintf(here, sizeof(here), "Aca  %.1f  %d%%", temperature, (int) (humidity + 0.5f));
        } else {
            snprintf(here, sizeof(here), "Aca  %.1f", temperature);
        }
        draw_text(canvas, width, height, text_x, y, here, 0, 0, 0, max_x);
        y += MARCO_FONT_HEIGHT + 10;
    }
    if (birth[0]) {
        draw_text(canvas, width, height, text_x, y, birth, 0, 0, 0, max_x);
        y += MARCO_FONT_HEIGHT + 10;
    }
    for (int i = 0; i < football_count; i++) {
        int blue = i == 0;
        draw_text(canvas, width, height, text_x, y, football[i], blue ? 20 : 0, blue ? 40 : 0,
                  blue ? 160 : 0, max_x);
        y += MARCO_FONT_HEIGHT + 4;
    }

    uint8_t *png = NULL;
    size_t png_len = 0;
    esp_err_t err = rgb_to_png(canvas, width, height, &png, &png_len);
    heap_caps_free(canvas);
    if (err != ESP_OK) {
        return err;
    }
    err = image_processor_process_to_display(png, png_len, IMAGE_FORMAT_PNG, DITHER_FLOYD_STEINBERG,
                                             NULL);
    free(png);
    if (err == ESP_ERR_NOT_FINISHED) {
        return ESP_OK;
    }
    return err;
}

static esp_err_t render_err;

static void render_task(void *arg)
{
    render_err = show_dashboard();
    xSemaphoreGive((SemaphoreHandle_t) arg);
    vTaskDelete(NULL);
}

static esp_err_t show_dashboard_waiting(void)
{
    SemaphoreHandle_t done = xSemaphoreCreateBinary();
    if (!done) {
        return show_dashboard();
    }
    if (xTaskCreate(render_task, "marco_draw", 20480, done, 5, NULL) != pdPASS) {
        vSemaphoreDelete(done);
        return show_dashboard();
    }
    xSemaphoreTake(done, portMAX_DELAY);
    vSemaphoreDelete(done);
    return render_err;
}

static esp_err_t act(marco_wake_t wake)
{
    time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    marco_act_t action = marco_sched_decide(&sched, now, local.tm_hour * 60 + local.tm_min, wake);
    esp_err_t err = ESP_OK;
    if (action == MARCO_ACT_DASHBOARD) {
        err = show_dashboard_waiting();
    } else if (action == MARCO_ACT_NEXT_PHOTO) {
        err = show_next_horizontal();
    } else if (action == MARCO_ACT_HELD_PHOTO) {
        err = show_held();
    } else if (action == MARCO_ACT_NOTIFY) {
        err = marco_on_left_hold();
    }
    save_state();
    return err;
}

esp_err_t marco_on_timer(void)
{
    return act(MARCO_WAKE_TIMER);
}

esp_err_t marco_on_left(void)
{
    return act(MARCO_WAKE_LEFT);
}

static void favorite_and_notify(void)
{
    if (!held[0]) {
        return;
    }
    FILE *note = fopen(FAVORITES, "a");
    if (note) {
        time_t now = time(NULL);
        struct tm local;
        localtime_r(&now, &local);
        fprintf(note, "%04d-%02d-%02d %02d:%02d %s\n", local.tm_year + 1900, local.tm_mon + 1,
                local.tm_mday, local.tm_hour, local.tm_min, held);
        fclose(note);
    }
    if (!ntfy_url[0]) {
        return;
    }
    ensure_wifi();
    if (!wifi_manager_is_connected()) {
        return;
    }
    FILE *image = fopen(held, "rb");
    if (!image) {
        return;
    }
    fseek(image, 0, SEEK_END);
    long size = ftell(image);
    fseek(image, 0, SEEK_SET);
    if (size <= 0 || size > 1500000) {
        fclose(image);
        return;
    }
    const char *base = strrchr(held, '/');
    base = base ? base + 1 : held;
    esp_http_client_config_t config = {
        .url = ntfy_url,
        .method = HTTP_METHOD_PUT,
        .timeout_ms = 20000,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        fclose(image);
        return;
    }
    esp_http_client_set_header(client, "Content-Type", "image/jpeg");
    esp_http_client_set_header(client, "Filename", base);
    esp_http_client_set_header(client, "Title", "Foto del marco");
    if (esp_http_client_open(client, size) == ESP_OK) {
        char buf[1024];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), image)) > 0) {
            esp_http_client_write(client, buf, (int) n);
        }
        esp_http_client_fetch_headers(client);
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    fclose(image);
}

esp_err_t marco_on_left_hold(void)
{
    favorite_and_notify();
    return ESP_OK;
}

esp_err_t marco_on_right(void)
{
    return act(MARCO_WAKE_RIGHT);
}

static const char *PAGE =
    "<!doctype html><meta charset=utf-8>"
    "<meta name=viewport content=\"width=device-width,initial-scale=1\">"
    "<title>Cumpleanos</title>"
    "<style>body{font:20px sans-serif;margin:16px}input,button{font:18px sans-serif;margin:4px 0}"
    "li{margin:8px 0}button{padding:8px}</style>"
    "<h1>Cumpleanos</h1><p id=net></p><p id=sd></p><ul id=list></ul>"
    "<form id=f><input id=bname placeholder=Nombre required><br>"
    "<input id=bday inputmode=numeric placeholder=Dia size=4> "
    "<input id=bmonth inputmode=numeric placeholder=Mes size=4><br>"
    "<button>Agregar</button></form>"
    "<button id=see type=button>Ver tablero ahora</button>"
    "<script>"
    "const list=document.querySelector('#list');"
    "async function load(){const r=await fetch('/api/cumpleanos');"
    "const data=await r.json(); list.innerHTML='';"
    "(data.items||[]).forEach((b,i)=>{const li=document.createElement('li');"
    "li.textContent=b.name+'  '+b.day+'/'+b.month+' ';"
    "const d=document.createElement('button'); d.textContent='Borrar'; d.type='button';"
    "d.onclick=async()=>{await fetch('/api/cumpleanos',{method:'POST',headers:{'Content-Type':'application/json'},"
    "body:JSON.stringify({delete:i})}); load();}; li.append(d); list.append(li);});"
    "document.querySelector('#net').textContent=data.ip?('IP '+data.ip):'';"
    "document.querySelector('#sd').textContent=data.sd?'':'No hay micro SD.';}"
    "document.querySelector('#f').onsubmit=async(e)=>{e.preventDefault();"
    "await fetch('/api/cumpleanos',{method:'POST',headers:{'Content-Type':'application/json'},"
    "body:JSON.stringify({name:bname.value,day:+bday.value,month:+bmonth.value})}); f.reset(); load();};"
    "document.querySelector('#see').onclick=()=>fetch('/api/marco/ver',{method:'POST'});"
    "setInterval(()=>fetch('/api/keep_alive',{method:'POST'}),15000); load();"
    "</script>";

static int read_body(httpd_req_t *req, char *buf, size_t cap)
{
    int got = 0;
    while (got < (int) cap - 1) {
        int n = httpd_req_recv(req, buf + got, cap - 1 - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (n <= 0) {
            break;
        }
        got += n;
    }
    buf[got] = '\0';
    return got;
}

static void local_ip(char *out, size_t out_len)
{
    out[0] = '\0';
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t info;
    if (netif && esp_netif_get_ip_info(netif, &info) == ESP_OK) {
        snprintf(out, out_len, IPSTR, IP2STR(&info.ip));
    }
}

esp_err_t marco_http_page(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE, HTTPD_RESP_USE_STRLEN);
}

esp_err_t marco_http_birthdays(httpd_req_t *req)
{
    int sd = storage_get_type() == STORAGE_TYPE_SDCARD;
    if (req->method == HTTP_GET) {
        char ip[20];
        local_ip(ip, sizeof(ip));
        cJSON *root = cJSON_CreateObject();
        cJSON_AddBoolToObject(root, "sd", sd);
        cJSON_AddStringToObject(root, "ip", ip);
        cJSON *items = cJSON_CreateArray();
        FILE *file = fopen(BIRTHDAYS_PATH, "rb");
        if (file) {
            char buf[8192];
            size_t n = fread(buf, 1, sizeof(buf) - 1, file);
            buf[n] = '\0';
            fclose(file);
            cJSON *saved = cJSON_Parse(buf);
            if (cJSON_IsArray(saved)) {
                cJSON_Delete(items);
                items = saved;
            } else {
                cJSON_Delete(saved);
            }
        }
        cJSON_AddItemToObject(root, "items", items);
        char *text = cJSON_PrintUnformatted(root);
        cJSON_Delete(root);
        httpd_resp_set_type(req, "application/json");
        esp_err_t err = httpd_resp_send(req, text ? text : "{}", HTTPD_RESP_USE_STRLEN);
        free(text);
        return err;
    }
    if (!sd) {
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, "{\"error\":\"no hay micro SD\"}");
    }
    char body[2048];
    read_body(req, body, sizeof(body));
    cJSON *change = cJSON_Parse(body);
    cJSON *items = NULL;
    FILE *file = fopen(BIRTHDAYS_PATH, "rb");
    if (file) {
        char buf[8192];
        size_t n = fread(buf, 1, sizeof(buf) - 1, file);
        buf[n] = '\0';
        fclose(file);
        items = cJSON_Parse(buf);
    }
    if (!cJSON_IsArray(items)) {
        cJSON_Delete(items);
        items = cJSON_CreateArray();
    }
    cJSON *del = cJSON_GetObjectItem(change, "delete");
    if (cJSON_IsNumber(del)) {
        cJSON_DeleteItemFromArray(items, del->valueint);
    } else {
        cJSON *name = cJSON_GetObjectItem(change, "name");
        cJSON *day = cJSON_GetObjectItem(change, "day");
        cJSON *month = cJSON_GetObjectItem(change, "month");
        if (!cJSON_IsString(name) || strlen(name->valuestring) == 0 || strlen(name->valuestring) > 40 ||
            !cJSON_IsNumber(day) || !cJSON_IsNumber(month) ||
            !valid_day(month->valueint, day->valueint)) {
            cJSON_Delete(change);
            cJSON_Delete(items);
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "{\"error\":\"datos\"}");
        }
        cJSON *row = cJSON_CreateObject();
        cJSON_AddStringToObject(row, "name", name->valuestring);
        cJSON_AddNumberToObject(row, "month", month->valueint);
        cJSON_AddNumberToObject(row, "day", day->valueint);
        cJSON_AddItemToArray(items, row);
    }
    cJSON_Delete(change);
    char *text = cJSON_PrintUnformatted(items);
    cJSON_Delete(items);
    file = fopen(BIRTHDAYS_PATH, "w");
    if (!file || !text) {
        free(text);
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    fputs(text, file);
    fclose(file);
    free(text);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static void dash_task(void *arg)
{
    (void) arg;
    marco_on_right();
    dash_busy = 0;
    vTaskDelete(NULL);
}

esp_err_t marco_http_show(httpd_req_t *req)
{
    if (!dash_busy) {
        dash_busy = 1;
        if (xTaskCreate(dash_task, "marco_dash", 12288, NULL, 5, NULL) != pdPASS) {
            dash_busy = 0;
            marco_on_right();
        }
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}
