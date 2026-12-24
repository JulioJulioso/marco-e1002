#include "marco.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "album_manager.h"
#include "board_hal.h"
#include "cJSON.h"
#include "cake_icon.h"
#include "config.h"
#include "config_manager.h"
#include "display_manager.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fs_dirent.h"
#include "image_processor.h"
#include "jpeg_decoder.h"
#include "jpeg_header.h"
#include "marco_font.h"
#include "marco_info.h"
#include "marco_ink.h"
#include "marco_layout.h"
#include "marco_photo.h"
#include "marco_schedule.h"
#include "marco_teams.h"
#include "processing_settings.h"
#include "storage.h"
#include "udechile_logo.h"
#include "weather_icons.h"
#include "wifi_manager.h"

#define PHOTO_BOX_W MARCO_PHOTO_W
#define PHOTO_GAP_X MARCO_PHOTO_GAP_X
#define TEXT_X MARCO_TEXT_X
#define INK_BLUE_R 0
#define INK_BLUE_G 0
#define INK_BLUE_B 255
#define INK_RED_R 255
#define INK_RED_G 0
#define INK_RED_B 0
#define INK_YELLOW_R 255
#define INK_YELLOW_G 255
#define INK_YELLOW_B 0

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
static char place_name[32] = "Quilpué";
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

static const char *WEEKDAYS_FULL[] = {"Domingo", "Lunes",   "Martes", "Miércoles",
                                      "Jueves",  "Viernes", "Sábado"};
static const char *MONTHS_FULL[] = {"Enero",      "Febrero", "Marzo",     "Abril",
                                    "Mayo",       "Junio",   "Julio",     "Agosto",
                                    "Septiembre", "Octubre", "Noviembre", "Diciembre"};

typedef struct {
    int code;
    int high;
    int low;
    int rain_pct;  // -1 if unknown
    int ok;
} weather_day_t;

extern const uint8_t marco_vertical_jpg_start[] asm("_binary_marco_vertical_jpg_start");
extern const uint8_t marco_vertical_jpg_end[] asm("_binary_marco_vertical_jpg_end");
extern const uint8_t marco_horizontal_jpg_start[] asm("_binary_marco_horizontal_jpg_start");
extern const uint8_t marco_horizontal_jpg_end[] asm("_binary_marco_horizontal_jpg_end");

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
    fprintf(
        file,
        "held=%s\noverride_until=%lld\nrestore_pending=%d\nhas_held=%d\nphase_until=%lld\nphase_"
        "is_dash=%d\n",
        held, (long long) sched.override_until, sched.restore_pending, sched.has_held,
        (long long) sched.phase_until, sched.phase_is_dash);
    fclose(file);
}

static void load_state(void)
{
    int from_file = 0;
    FILE *file = fopen(STATE_PATH, "r");
    if (file) {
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
        from_file = 1;
    }
    // RTC keeps the phase across deep sleep even when the SD write lagged.
    if (rtc_phase_until != 0) {
        sched.phase_until = rtc_phase_until;
        sched.phase_is_dash = rtc_phase_is_dash;
        sched.override_until = rtc_override;
        sched.restore_pending = rtc_restore;
        sched.has_held = rtc_has_held;
        if (rtc_held[0]) {
            snprintf(held, sizeof(held), "%s", rtc_held);
        }
    } else if (!from_file) {
        sched.override_until = rtc_override;
        sched.restore_pending = rtc_restore;
        sched.has_held = rtc_has_held;
        snprintf(held, sizeof(held), "%s", rtc_held);
    }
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
        .user_agent = "marco-e1002",
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        return NULL;
    }
    esp_http_client_set_header(client, "Cache-Control", "no-cache");
    if (esp_http_client_open(client, 0) != ESP_OK) {
        esp_http_client_cleanup(client);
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
        if (!fs_dirent_is_reg(dir, entry) || !is_jpeg_name(entry->d_name)) {
            continue;
        }
        char full[512];
        int n = snprintf(full, sizeof(full), "%s/%s", dir, entry->d_name);
        if (n < 0 || n >= (int) sizeof(full)) {
            continue;
        }
        names_add(list, full);
    }
    closedir(handle);
}

static void write_bytes(const char *path, const uint8_t *data, size_t size)
{
    FILE *file = fopen(path, "wb");
    if (!file) {
        return;
    }
    fwrite(data, 1, size, file);
    fclose(file);
}

static void seed_sd_photo(const char *dir, const char *name, const uint8_t *data, size_t size)
{
    name_list_t files = {0};
    char path[320];
    scan_dir(dir, &files);
    if (files.count == 0 && data && size > 100) {
        snprintf(path, sizeof(path), "%s/%s", dir, name);
        write_bytes(path, data, size);
    }
    names_free(&files);
}

static void ensure_sd_layout(void)
{
    FILE *cfg;
    if (storage_get_type() != STORAGE_TYPE_SDCARD) {
        return;
    }
    mkdir(FS_MOUNT_POINT "/images", 0775);
    mkdir(H_DIR, 0775);
    mkdir(V_DIR, 0775);
    cfg = fopen(MARCO_JSON, "rb");
    if (!cfg) {
        cfg = fopen(MARCO_JSON, "wb");
        if (cfg) {
            fputs(
                "{\n"
                "  \"timezone\": \"CLT4CLST,M9.1.6/24,M4.1.6/24\",\n"
                "  \"dash_start\": \"21:30\",\n"
                "  \"dash_end\": \"23:00\",\n"
                "  \"button_minutes\": 5,\n"
                "  \"photo_mode\": \"shuffle\",\n"
                "  \"place_name\": \"Quilpué\",\n"
                "  \"latitude\": -33.047,\n"
                "  \"longitude\": -71.443,\n"
                "  \"temp_offset_c\": 0.0,\n"
                "  \"football_url\": "
                "\"https://raw.githubusercontent.com/JulioJulioso/marco-e1002/main/data/"
                "udechile.json\",\n"
                "  \"ntfy_url\": \"\"\n"
                "}\n",
                cfg);
            fclose(cfg);
        }
    } else {
        fclose(cfg);
    }
    seed_sd_photo(H_DIR, "familia.jpg", marco_horizontal_jpg_start,
                  (size_t) (marco_horizontal_jpg_end - marco_horizontal_jpg_start));
    seed_sd_photo(V_DIR, "familia.jpg", marco_vertical_jpg_start,
                  (size_t) (marco_vertical_jpg_end - marco_vertical_jpg_start));
}

void marco_init(void)
{
    ensure_sd_layout();
    load_config();
    load_state();
    config_manager_set_auto_update(false);
    config_manager_set_auto_rotate(true);
    ready = 1;
    ESP_LOGI(TAG, "Prueba: foto %d s, tablero %d s, boton %d min", sched.photo_sec, sched.dash_sec,
             sched.button_min);
}

static void scan_album_photos(int want_portrait, name_list_t *list)
{
    char **albums = NULL;
    int count = 0;
    if (album_manager_list_albums(&albums, &count) != ESP_OK) {
        return;
    }
    for (int i = 0; i < count; i++) {
        char album_path[256];
        DIR *handle;
        struct dirent *entry;
        if (!albums[i] || strcmp(albums[i], "horizontal") == 0 ||
            strcmp(albums[i], "vertical") == 0) {
            continue;
        }
        if (album_manager_get_album_path(albums[i], album_path, sizeof(album_path)) != ESP_OK) {
            continue;
        }
        handle = opendir(album_path);
        if (!handle) {
            continue;
        }
        while ((entry = readdir(handle)) != NULL) {
            char full[512];
            bool portrait = false;
            int n;
            if (!fs_dirent_is_reg(album_path, entry) || !marco_photo_album_name(entry->d_name)) {
                continue;
            }
            n = snprintf(full, sizeof(full), "%s/%s", album_path, entry->d_name);
            if (n < 0 || n >= (int) sizeof(full)) {
                continue;
            }
            if (!marco_photo_file_portrait(full, &portrait) || portrait != want_portrait) {
                continue;
            }
            names_add(list, full);
        }
        closedir(handle);
    }
    album_manager_free_album_list(albums, count);
}

static void collect_photos(int want_portrait, name_list_t *list)
{
    scan_dir(want_portrait ? V_DIR : H_DIR, list);
    scan_album_photos(want_portrait, list);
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

static esp_err_t pick_photo(int want_portrait, const char *deck, int advance, char *out,
                            size_t out_len)
{
    name_list_t files = {0};
    collect_photos(want_portrait, &files);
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
    esp_err_t err = image_processor_process_to_display(
        data, (size_t) size, format, processing_settings_get_dithering_algorithm(), NULL);
    heap_caps_free(data);
    if (err == ESP_ERR_NOT_FINISHED) {
        return ESP_OK;
    }
    return err;
}

static void draw_text(uint8_t *canvas, int width, int height, int x, int y, const char *text,
                      uint8_t r, uint8_t g, uint8_t b, int max_x);

static esp_err_t show_embedded_horizontal(void)
{
    size_t size = (size_t) (marco_horizontal_jpg_end - marco_horizontal_jpg_start);
    if (size < 100) {
        return ESP_ERR_NOT_FOUND;
    }
    esp_err_t err =
        image_processor_process_to_display(marco_horizontal_jpg_start, size, IMAGE_FORMAT_JPG,
                                           processing_settings_get_dithering_algorithm(), NULL);
    if (err == ESP_ERR_NOT_FINISHED) {
        err = ESP_OK;
    }
    if (err == ESP_OK) {
        held[0] = '\0';
        sched.has_held = 1;
    }
    return err;
}

static esp_err_t show_pattern_photo(void)
{
    int width = epaper_get_width();
    int height = epaper_get_height();
    if (width < 100 || height < 100) {
        width = 800;
        height = 480;
    }
    size_t bytes = (size_t) width * (size_t) height * 3;
    uint8_t *canvas = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!canvas) {
        return ESP_ERR_NO_MEM;
    }
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            int band = (x / 40) & 1;
            uint8_t *px = canvas + ((size_t) y * (size_t) width + (size_t) x) * 3;
            if (band) {
                px[0] = INK_BLUE_R;
                px[1] = INK_BLUE_G;
                px[2] = INK_BLUE_B;
            } else {
                px[0] = 255;
                px[1] = 255;
                px[2] = 255;
            }
        }
    }
    draw_text(canvas, width, height, 40, height / 2 - MARCO_FONT_HEIGHT, "Foto horizontal", 0, 0, 0,
              width - 8);
    draw_text(canvas, width, height, 40, height / 2 + 8, "Pon JPEGs en images/horizontal", 0, 0, 0,
              width - 8);
    esp_err_t err = display_manager_show_rgb_buffer(canvas, width, height);
    heap_caps_free(canvas);
    held[0] = '\0';
    sched.has_held = 1;
    return err;
}

static esp_err_t show_next_horizontal(void)
{
    char path[320];
    esp_err_t err = pick_photo(0, H_DECK, 1, path, sizeof(path));
    if (err == ESP_OK) {
        err = show_file(path);
        if (err == ESP_OK) {
            snprintf(held, sizeof(held), "%s", path);
            sched.has_held = 1;
            save_state();
            return ESP_OK;
        }
    }
    if (show_embedded_horizontal() == ESP_OK) {
        return ESP_OK;
    }
    // Without SD photos the cycle still has to leave the dashboard so the
    // 5/20 minute test is visible.
    return show_pattern_photo();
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
        uint32_t cp =
            ((uint32_t) (*p & 0x0F) << 12) | ((uint32_t) (p[1] & 0x3F) << 6) | (p[2] & 0x3F);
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
                if (y + row < 0) {
                    continue;
                }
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

static esp_err_t decode_jpeg(const uint8_t *data, size_t size, uint8_t **rgb, int *width,
                             int *height)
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
    // Keep the same decode headroom as PhotoFrame (2x / 4x the panel), so a
    // 1600 px SD photo is not halved before the cover crop.
    if (original_w > 800 * 4 || original_h > 480 * 4) {
        cfg.out_scale = JPEG_IMAGE_SCALE_1_4;
    } else if (original_w > 800 * 2 || original_h > 480 * 2) {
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

static int valid_day(int month, int day)
{
    static const int length[] = {0, 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return month >= 1 && month <= 12 && day >= 1 && day <= length[month];
}

static char *read_file(const char *path, long max_size)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        return NULL;
    }
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (size <= 0 || size > max_size) {
        fclose(file);
        return NULL;
    }
    char *text = malloc((size_t) size + 1);
    if (!text) {
        fclose(file);
        return NULL;
    }
    if (fread(text, 1, (size_t) size, file) != (size_t) size) {
        free(text);
        fclose(file);
        return NULL;
    }
    text[size] = '\0';
    fclose(file);
    return text;
}

static void birthday_line(char *out, size_t out_len)
{
    out[0] = '\0';
    char *text = read_file(BIRTHDAYS_PATH, 16384);
    if (!text) {
        return;
    }
    time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    marco_birthday_line(text, local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, out, out_len);
    free(text);
}

static void fill_weather_day(weather_day_t *day, cJSON *high, cJSON *low, cJSON *code, cJSON *rain)
{
    day->ok = 0;
    day->rain_pct = -1;
    day->code = 3;
    if (!high || !low || !code) {
        return;
    }
    day->high = (int) (high->valuedouble + 0.5);
    day->low = (int) (low->valuedouble + 0.5);
    day->code = code->valueint;
    if (cJSON_IsNumber(rain)) {
        day->rain_pct = (int) (rain->valuedouble + 0.5);
    }
    day->ok = 1;
}

static int load_weather(weather_day_t *today, weather_day_t *tomorrow)
{
    memset(today, 0, sizeof(*today));
    memset(tomorrow, 0, sizeof(*tomorrow));
    today->rain_pct = tomorrow->rain_pct = -1;
    char url[320];
    snprintf(
        url, sizeof(url),
        "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
        "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
        "&timezone=auto&forecast_days=2",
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
    cJSON *rain = cJSON_GetObjectItem(daily, "precipitation_probability_max");
    if (!cJSON_IsArray(high) || cJSON_GetArraySize(high) < 2) {
        cJSON_Delete(root);
        return 0;
    }
    fill_weather_day(today, cJSON_GetArrayItem(high, 0), cJSON_GetArrayItem(low, 0),
                     cJSON_GetArrayItem(codes, 0),
                     cJSON_IsArray(rain) ? cJSON_GetArrayItem(rain, 0) : NULL);
    fill_weather_day(tomorrow, cJSON_GetArrayItem(high, 1), cJSON_GetArrayItem(low, 1),
                     cJSON_GetArrayItem(codes, 1),
                     cJSON_IsArray(rain) ? cJSON_GetArrayItem(rain, 1) : NULL);
    cJSON_Delete(root);
    return today->ok || tomorrow->ok;
}

static void load_football(marco_football_t *out)
{
    char *fetched = NULL;
    char *cached = read_file(FOOTBALL_CACHE, 48000);
    if (wifi_manager_is_connected() && football_url[0]) {
        char url[240];
        const char *sep = strchr(football_url, '?') ? "&" : "?";
        snprintf(url, sizeof(url), "%s%smarco=%ld", football_url, sep, (long) time(NULL));
        fetched = http_get(url);
    }
    time_t now = time(NULL);
    const char *chosen = marco_football_choose(fetched, cached, now);
    if (chosen && chosen == fetched) {
        FILE *cache = fopen(FOOTBALL_CACHE, "w");
        if (cache) {
            fputs(fetched, cache);
            fclose(cache);
        }
    }
    marco_football_from_json(chosen, now, out);
    marco_football_fit(out, MARCO_TEXT_MAX_X - (MARCO_TEXT_X + MARCO_LOGO_INFO_X + MARCO_VS_GAP_X),
                       MARCO_TEXT_MAX_X - MARCO_TEXT_X);
    free(fetched);
    free(cached);
}

static void paint(uint8_t *canvas, int width, int x, int y, uint8_t r, uint8_t g, uint8_t b)
{
    uint8_t *px = canvas + ((size_t) y * (size_t) width + (size_t) x) * 3;
    px[0] = r;
    px[1] = g;
    px[2] = b;
}

static void rule(uint8_t *canvas, int width, int x, int y, int x1)
{
    for (int i = x; i < x1; i++) {
        paint(canvas, width, i, y, 0, 0, 0);
    }
}

static void paint_divider(uint8_t *canvas, int width, int height)
{
    for (int y = 0; y < height; y++) {
        paint(canvas, width, PHOTO_GAP_X, y, INK_BLUE_R, INK_BLUE_G, INK_BLUE_B);
        if (PHOTO_GAP_X + 1 < width) {
            paint(canvas, width, PHOTO_GAP_X + 1, y, INK_BLUE_R, INK_BLUE_G, INK_BLUE_B);
        }
    }
}

static void fill_rect(uint8_t *canvas, int width, int x0, int y0, int x1, int y1, uint8_t r,
                      uint8_t g, uint8_t b)
{
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            paint(canvas, width, x, y, r, g, b);
        }
    }
}

static void paint_photo_placeholder(uint8_t *canvas, int width, int height)
{
    // Soft edge-to-edge field (no thick passe-partout). Family dashboards like
    // Joan / Pixari keep the photo plane flush with the panel edge.
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < PHOTO_BOX_W && x < width; x++) {
            int band = ((x / 24) + (y / 24)) & 1;
            paint(canvas, width, x, y, band ? 255 : 230, band ? 255 : 230, band ? 255 : 240);
        }
    }
    marco_dither_rect(canvas, width, 0, 0, PHOTO_BOX_W, height);
    draw_text(canvas, width, height, 24, height - MARCO_FONT_HEIGHT - 16, "Foto vertical", 0, 0, 0,
              PHOTO_BOX_W - 8);
}

static void blit_rgb_icon(uint8_t *canvas, int width, int x, int y, const uint8_t *rgb, int iw,
                          int ih)
{
    for (int row = 0; row < ih; row++) {
        for (int col = 0; col < iw; col++) {
            const uint8_t *px = rgb + ((size_t) row * (size_t) iw + (size_t) col) * 3;
            paint(canvas, width, x + col, y + row, px[0], px[1], px[2]);
        }
    }
}

static void draw_weather_icon(uint8_t *canvas, int width, int height, int x, int y, int code)
{
    (void) height;
    // MIT Meteocons flat icons, quantized to Spectra.
    blit_rgb_icon(canvas, width, x, y, weather_icon_rgb_for_code(code), WEATHER_ICON_W,
                  WEATHER_ICON_H);
}

// Official U. de Chile mark (PNG quantized to Spectra), 48x48.
static void draw_u_logo(uint8_t *canvas, int width, int x, int y)
{
    for (int row = 0; row < UDECHILE_LOGO_H; row++) {
        for (int col = 0; col < UDECHILE_LOGO_W; col++) {
            const uint8_t *px = udechile_logo_rgb + ((size_t) row * UDECHILE_LOGO_W + col) * 3;
            paint(canvas, width, x + col, y + row, px[0], px[1], px[2]);
        }
    }
}

static int blit_portrait_jpeg(uint8_t *canvas, int width, int height, const uint8_t *jpg,
                              size_t size)
{
    uint8_t *rgb = NULL;
    int sw = 0, sh = 0;
    if (decode_jpeg(jpg, size, &rgb, &sw, &sh) != ESP_OK) {
        return 0;
    }
    size_t box_bytes = (size_t) PHOTO_BOX_W * (size_t) height * 3;
    uint8_t *box = heap_caps_malloc(box_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!box) {
        heap_caps_free(rgb);
        return 0;
    }
    // Same cover crop, resample, CDR and error diffusion as full-screen photos.
    esp_err_t dither_err = image_processor_cover_dither_rgb(
        rgb, sw, sh, box, PHOTO_BOX_W, height, processing_settings_get_dithering_algorithm());
    heap_caps_free(rgb);
    if (dither_err != ESP_OK) {
        heap_caps_free(box);
        return 0;
    }
    for (int y = 0; y < height; y++) {
        memcpy(canvas + (size_t) y * (size_t) width * 3, box + (size_t) y * PHOTO_BOX_W * 3,
               (size_t) PHOTO_BOX_W * 3);
    }
    heap_caps_free(box);
    return 1;
}

static int load_portrait(uint8_t *canvas, int width, int height)
{
    char portrait[320];
    if (pick_photo(1, V_DECK, 1, portrait, sizeof(portrait)) == ESP_OK) {
        FILE *file = fopen(portrait, "rb");
        if (file) {
            fseek(file, 0, SEEK_END);
            long size = ftell(file);
            fseek(file, 0, SEEK_SET);
            uint8_t *jpg =
                size > 0 && size < 2 * 1024 * 1024
                    ? heap_caps_malloc((size_t) size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
                    : NULL;
            int ok = 0;
            if (jpg && fread(jpg, 1, (size_t) size, file) == (size_t) size) {
                ok = blit_portrait_jpeg(canvas, width, height, jpg, (size_t) size);
            }
            heap_caps_free(jpg);
            fclose(file);
            if (ok) {
                return 1;
            }
        }
    }
    size_t embedded = (size_t) (marco_vertical_jpg_end - marco_vertical_jpg_start);
    if (embedded > 100) {
        return blit_portrait_jpeg(canvas, width, height, marco_vertical_jpg_start, embedded);
    }
    return 0;
}

static void format_today_date(char *out, size_t out_len)
{
    time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    snprintf(out, out_len, "%s %d de %s %d", WEEKDAYS_FULL[local.tm_wday], local.tm_mday,
             MONTHS_FULL[local.tm_mon], local.tm_year + 1900);
}

#define LINE_STEP MARCO_LINE_STEP

static void draw_weather_column(uint8_t *canvas, int width, int height, int x, int y, int max_x,
                                const char *label, const weather_day_t *day)
{
    draw_weather_icon(canvas, width, height, x + 4, y, day && day->ok ? day->code : 3);
    int ty = y + WEATHER_ICON_H + MARCO_WEATHER_ICON_GAP_Y;
    draw_text(canvas, width, height, x, ty, label, 0, 0, 0, max_x);
    ty += LINE_STEP;
    if (day && day->ok) {
        char temps[32];
        // Column is ~208 px; "min 15 / max 32" overflows the bitmap font.
        snprintf(temps, sizeof(temps), "min%d / max%d", day->low, day->high);
        draw_text(canvas, width, height, x, ty, temps, 0, 0, 0, max_x);
        ty += LINE_STEP;
        if (day->rain_pct >= 0) {
            char rain[24];
            snprintf(rain, sizeof(rain), "Lluvia %d%%", day->rain_pct);
            draw_text(canvas, width, height, x, ty, rain, 0, 0, 0, max_x);
        }
    } else {
        draw_text(canvas, width, height, x, ty, "sin datos", 0, 0, 0, max_x);
    }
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

    if (!load_portrait(canvas, width, height)) {
        paint_photo_placeholder(canvas, width, height);
    }
    paint_divider(canvas, width, height);

    weather_day_t today = {0};
    weather_day_t tomorrow = {0};
    load_weather(&today, &tomorrow);
    char birth[140] = {0};
    birthday_line(birth, sizeof(birth));
    marco_football_t football;
    load_football(&football);

    int text_x = TEXT_X;
    int max_x = MARCO_TEXT_MAX_X < width ? MARCO_TEXT_MAX_X : width - 8;
    int y = MARCO_DATE_Y;

    // C: fecha + Hoy | Mañana (sin nombre de ciudad)
    char date_line[64];
    format_today_date(date_line, sizeof(date_line));
    draw_text(canvas, width, height, text_x, y, date_line, INK_BLUE_R, INK_BLUE_G, INK_BLUE_B,
              max_x);
    y += LINE_STEP;

    int col_w = (max_x - text_x) / 2;
    int left = text_x;
    int right = text_x + col_w;
    draw_weather_column(canvas, width, height, left, y, left + col_w - 4, "Hoy", &today);
    draw_weather_column(canvas, width, height, right, y, max_x, "Mañana", &tomorrow);
    y += WEATHER_ICON_H + MARCO_WEATHER_ICON_GAP_Y + LINE_STEP * 3 + 4;

    rule(canvas, width, text_x, y, max_x);
    y += 6;

    // D: cumpleaños. OpenMoji cake, quantized to Spectra, left of the blue title.
    {
        int cake_y = y + (MARCO_FONT_HEIGHT - CAKE_ICON_H) / 2;
        blit_rgb_icon(canvas, width, text_x, cake_y, cake_icon_rgb, CAKE_ICON_W, CAKE_ICON_H);
        draw_text(canvas, width, height, text_x + CAKE_ICON_W + MARCO_CAKE_GAP_X, y, "Cumpleaños",
                  INK_BLUE_R, INK_BLUE_G, INK_BLUE_B, max_x);
    }
    y += LINE_STEP;
    if (birth[0]) {
        draw_text(canvas, width, height, text_x, y, birth, 0, 0, 0, max_x);
        y += LINE_STEP + 2;
    } else {
        draw_text(canvas, width, height, text_x, y, "-", 0, 0, 0, max_x);
        y += LINE_STEP + 2;
    }

    rule(canvas, width, text_x, y, max_x);
    y += 6;

    // E: logo oficial U + vs + rival / fecha / hora; Previo al borde inferior
    draw_u_logo(canvas, width, text_x, y);
    int info_x = text_x + MARCO_LOGO_INFO_X;
    int row = y;
    draw_text(canvas, width, height, info_x, row, "vs", 0, 0, 0, max_x);
    int consumed = 0;
    if (football.status == MARCO_FOOTBALL_HAS_NEXT && football.opponent[0]) {
        draw_text(canvas, width, height, info_x + MARCO_VS_GAP_X, row, football.lines[0], 0, 0, 0,
                  max_x);
        consumed = 1;
        for (int i = 1; i < football.count && i < 3; i++) {
            row += LINE_STEP;
            draw_text(canvas, width, height, info_x + MARCO_VS_GAP_X, row, football.lines[i], 0, 0,
                      0, max_x);
            consumed = i + 1;
        }
    } else if (football.status == MARCO_FOOTBALL_STALE) {
        draw_text(canvas, width, height, info_x + MARCO_VS_GAP_X, row, "Sin datos", 0, 0, 0, max_x);
        consumed = football.count;
    } else {
        draw_text(canvas, width, height, info_x + MARCO_VS_GAP_X, row, "Sin partido", 0, 0, 0,
                  max_x);
    }
    int block_bottom = y + UDECHILE_LOGO_H;
    if (row + MARCO_FONT_HEIGHT > block_bottom) {
        block_bottom = row + MARCO_FONT_HEIGHT;
    }
    y = block_bottom + 4;

    // Next-match competition under the block; Previo + its competition at the bottom.
    int bottom_from = -1;
    for (int i = consumed; i < football.count; i++) {
        if (strncmp(football.lines[i], "Previo:", 7) == 0) {
            bottom_from = i;
            break;
        }
        draw_text(canvas, width, height, text_x, y, football.lines[i], 0, 0, 0, max_x);
        y += LINE_STEP;
    }
    if (bottom_from >= 0) {
        int n = football.count - bottom_from;
        int py = height - n * LINE_STEP + 2;
        if (py < y) {
            py = y;
        }
        for (int i = bottom_from; i < football.count; i++) {
            draw_text(canvas, width, height, text_x, py, football.lines[i], 0, 0, 0, max_x);
            py += LINE_STEP;
        }
    }

    (void) place_name;
    esp_err_t err = display_manager_show_rgb_buffer(canvas, width, height);
    heap_caps_free(canvas);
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
    if (action == MARCO_ACT_NONE) {
        ESP_LOGI(TAG, "Misma fase, sin refrescar el panel");
    } else if (action == MARCO_ACT_DASHBOARD) {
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
    "<title>Cumpleaños</title>"
    "<style>body{font:20px sans-serif;margin:16px;max-width:36rem}input,button{font:18px "
    "sans-serif;"
    "margin:4px 0}li{margin:8px 0}button{padding:8px}label{display:block;margin-top:8px}</style>"
    "<h1>Cumpleaños</h1>"
    "<p>El marco tiene que estar despierto. Completa nombre, día y mes, y pulsa Agregar. "
    "Queda guardado en el marco. El tablero muestra el próximo, aunque sea el mes siguiente.</p>"
    "<p id=net></p><p id=sd></p><p id=msg></p><ul id=list></ul>"
    "<form id=f><label>Nombre <input id=bname required maxlength=40></label>"
    "<label>Día <input id=bday inputmode=numeric min=1 max=31 required></label>"
    "<label>Mes <input id=bmonth inputmode=numeric min=1 max=12 required></label>"
    "<button>Agregar</button></form>"
    "<p><button id=see type=button>Ver tablero ahora</button></p>"
    "<p><a href=\"/\">Volver a las fotos</a></p>"
    "<script>"
    "const list=document.querySelector('#list');"
    "const msg=document.querySelector('#msg');"
    "async function load(){const r=await fetch('/api/cumpleanos');"
    "const data=await r.json(); list.innerHTML='';"
    "(data.items||[]).forEach((b,i)=>{const li=document.createElement('li');"
    "li.textContent=b.name+'  '+b.day+'/'+b.month+' ';"
    "const d=document.createElement('button'); d.textContent='Borrar'; d.type='button';"
    "d.onclick=async()=>{await "
    "fetch('/api/cumpleanos',{method:'POST',headers:{'Content-Type':'application/json'},"
    "body:JSON.stringify({delete:i})}); load();}; li.append(d); list.append(li);});"
    "document.querySelector('#net').textContent=data.ip?('IP '+data.ip):'';"
    "document.querySelector('#sd').textContent=data.sd?'Almacenamiento listo.':'No hay "
    "almacenamiento. "
    "Sin él no se pueden guardar cumpleaños.';}"
    "document.querySelector('#f').onsubmit=async(e)=>{e.preventDefault();"
    "const r=await "
    "fetch('/api/cumpleanos',{method:'POST',headers:{'Content-Type':'application/json'},"
    "body:JSON.stringify({name:bname.value,day:+bday.value,month:+bmonth.value})});"
    "if(!r.ok){msg.textContent='No se pudo guardar. Revisa nombre, día, mes y el "
    "almacenamiento.';return;}"
    "msg.textContent='Guardado.'; f.reset(); load();};"
    "document.querySelector('#see').onclick=async()=>{msg.textContent='Dibujando el tablero…';"
    "await fetch('/api/marco/ver',{method:'POST'});};"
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
    // "sd" means persistent storage is ready: this E1002 can keep birthdays on
    // internal flash when the microSD slot is empty. The HTTP worker only has
    // a few KB of stack, so the JSON file is read onto the heap.
    int sd = storage_has_persistent_storage();
    if (req->method == HTTP_GET) {
        char ip[20];
        local_ip(ip, sizeof(ip));
        cJSON *root = cJSON_CreateObject();
        cJSON_AddBoolToObject(root, "sd", sd);
        cJSON_AddStringToObject(root, "ip", ip);
        cJSON *items = cJSON_CreateArray();
        char *saved_text = read_file(BIRTHDAYS_PATH, 16384);
        if (saved_text) {
            cJSON *saved = cJSON_Parse(saved_text);
            free(saved_text);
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
        return httpd_resp_sendstr(req, "{\"error\":\"no hay almacenamiento\"}");
    }
    char body[2048];
    read_body(req, body, sizeof(body));
    cJSON *change = cJSON_Parse(body);
    cJSON *items = NULL;
    char *saved_text = read_file(BIRTHDAYS_PATH, 16384);
    if (saved_text) {
        items = cJSON_Parse(saved_text);
        free(saved_text);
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
        if (!cJSON_IsString(name) || strlen(name->valuestring) == 0 ||
            strlen(name->valuestring) > 40 || !cJSON_IsNumber(day) || !cJSON_IsNumber(month) ||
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
    FILE *file = fopen(BIRTHDAYS_PATH, "w");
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
        if (xTaskCreate(dash_task, "marco_dash", 20480, NULL, 5, NULL) != pdPASS) {
            dash_busy = 0;
            marco_on_right();
        }
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}
