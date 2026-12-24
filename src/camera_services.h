#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_camera.h"
#include "esp_http_server.h"

bool signed_in(httpd_req_t *req);
esp_err_t login_page(httpd_req_t *req);
void network_start(httpd_handle_t server);
void network_loop(void *unused);
void photo_start(httpd_handle_t server);
void photo_offer(const camera_fb_t *frame);

