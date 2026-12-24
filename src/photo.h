#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_camera.h"
#include "esp_http_server.h"

void photo_start(httpd_handle_t server);
void photo_offer(const camera_fb_t *frame);

