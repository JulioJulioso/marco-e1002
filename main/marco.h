#pragma once

#include <stdbool.h>
#include <time.h>

#include "esp_err.h"
#include "esp_http_server.h"

void marco_init(void);
bool marco_is_enabled(void);
void marco_note_wifi_inited(void);
int marco_seconds_until_wake(time_t now);

esp_err_t marco_on_timer(void);
esp_err_t marco_on_left(void);
esp_err_t marco_on_left_hold(void);
esp_err_t marco_on_right(void);

esp_err_t marco_http_page(httpd_req_t *req);
esp_err_t marco_http_birthdays(httpd_req_t *req);
esp_err_t marco_http_show(httpd_req_t *req);
