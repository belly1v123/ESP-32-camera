#include <stdatomic.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "lwip/tcp.h"
#include <string.h>
#include "driver/ledc.h"
#include <stdio.h>
#include "esp_camera.h"
#include "photo.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_psram.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

#define AP_NAME "ESP32-CAM"
#include "ap_local.h"
#define BOUNDARY "camframe876ab231"

// GPIO4 also carries SD_MMC D1 in four-bit mode. XCLK uses timer/channel 0.
static unsigned brightness;
static bool vga_available;

static void flash_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_1,
        .duty_resolution = LEDC_TIMER_8_BIT, .freq_hz = 5000, .clk_cfg = LEDC_AUTO_CLK,
    };
    const ledc_channel_config_t channel = {
        .gpio_num = 4, .speed_mode = LEDC_LOW_SPEED_MODE,
        .timer_sel = LEDC_TIMER_1, .channel = LEDC_CHANNEL_1, .duty = 0,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
}

static esp_err_t flash_set(httpd_req_t *req)
{
    char query[10]; // value=100 plus terminator
    if (req->content_len || httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
        strncmp(query, "value=", 6) || !query[6])
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Expected value=0..100");

    unsigned level = 0;
    for (const char *p = query + 6; *p; ++p) {
        if (*p < '0' || *p > '9')
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Digits only");
        level = level * 10 + (*p - '0');
    }
    if (level > 100)
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Maximum is 100");

    unsigned duty = (level * 255 + 50) / 100;
    // The control task is the only writer. Direct PWM needs no fade service.
    esp_err_t err = ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, duty);
    if (err == ESP_OK)
        err = ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
    if (err != ESP_OK) {
        ESP_LOGE("flash", "GPIO4 PWM at %u%% failed: %s", level, esp_err_to_name(err));
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, esp_err_to_name(err));
    }
    brightness = level;
    return httpd_resp_sendstr(req, "OK");
}

static esp_err_t redirect_stream(httpd_req_t *req)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1:81/stream");
    return httpd_resp_sendstr(req, "");
}

static esp_err_t preview(httpd_req_t *req)
{
    char initial[4];
    snprintf(initial, sizeof(initial), "%u", brightness);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_type(req, "text/html");
    if (httpd_resp_sendstr_chunk(req,
        "<!doctype html><meta name=viewport content='width=device-width, initial-scale=1'>"
        "<title>ESP32-CAM</title><style>body{background:#10171e;color:white;"
        "font:16px system-ui;text-align:center;margin:8vh auto}img, input{display:block;"
        "width:min(94vw,640px);border-radius:10px;margin:16px auto}input{height:36px;"
        "accent-color:#ffc458}</style><h1>ESP32-CAM</h1>"
        "<label>Preview <select id=mode autocomplete=off>"
        "<option value=fast>320 x 240 Fast</option>") != ESP_OK ||
        (vga_available && httpd_resp_sendstr_chunk(req,
        "<option value=balanced selected>640 x 480 Balanced</option><option value=steady15>640 x 480 Steady (15 fps target)</option><option value=auto>Auto (640 or 320)</option>") != ESP_OK) ||
        httpd_resp_sendstr_chunk(req,
        "</select></label><div id=state role=status></div><img id=video alt='Stream unavailable. Try Fast or refresh.'>"
        "<label for=flash>Flash brightness </label><output id=level></output>"
        "<input type=range min=0 max=100 id=flash autocomplete=off value=") != ESP_OK ||
        httpd_resp_sendstr_chunk(req, initial) != ESP_OK ||
        httpd_resp_sendstr_chunk(req,
        "><div role=status id=msg></div>"
        "<button id=snap style='font:inherit;padding:12px 22px;border:0;border-radius:10px;background:#ffc458'>Save photo to SD</button>"
        "<p role=status id=result></p>"
        "<section style=\"max-width:560px;margin:24px auto;padding:12px;background:#192630;border-radius:14px\">\n"
        "<style>section button,section a{font:inherit;color:#ffd382;padding:9px;border:0;background:none;cursor:pointer}section button:disabled{opacity:.4}#files div{display:flex;align-items:center;border-top:1px solid #344550;font-size:14px}#files span{margin-right:auto}</style>\n"
        "<h2>SD Photos</h2><button id=refresh>Load photos</button><div id=note role=status></div>\n"
        "<div id=files></div><button id=prev hidden>Previous</button><button id=next hidden>Next</button></section>\n"
        "<script>\n"
        "const el=id=>document.getElementById(id), back=[], refresh=el('refresh'),prev=el('prev'),next=el('next'),files=el('files'),note=el('note');\n"
        "let offset=0,after=0;\n"
        "async function album(start,action){\n"
        "refresh.disabled=next.disabled=prev.disabled=true;\n"
        "note.textContent='Reading SD card...';\n"
        "try{\n"
        "const res=await fetch('/photos?offset='+start,{cache:'no-store',signal:AbortSignal.timeout(12000)});\n"
        "const body=await res.text();\n"
        "if(!res.ok){note.textContent=body;return}\n"
        "const names=body.trim().split('\\n');\n"
        "after=Number(names.pop());\n"
        "if(action==='next')back.push(offset);\n"
        "else if(action==='prev')back.pop();\n"
        "else back.length=0;\n"
        "offset=start;\n"
        "files.replaceChildren();\n"
        "for(const name of names){\n"
        "const row=document.createElement('div'),label=document.createElement('span');\n"
        "label.textContent=name;row.append(label);\n"
        "for(const op of ['View','Download']){\n"
        "const a=document.createElement('a');a.textContent=op;\n"
        "a.href='/image?'+op.toLowerCase()+'='+encodeURIComponent(name);\n"
        "if(op==='View'){a.target='_blank';a.rel='noopener'}else a.download=name;\n"
        "row.append(a)}\n"
        "files.append(row)}\n"
        "note.textContent=names.length?'Page '+(back.length+1):after?'No photos here. Try Next.':'No saved photos on this page.';\n"
        "prev.hidden=!back.length;next.hidden=!after;refresh.textContent='Refresh';\n"
        "}catch{note.textContent='Could not load photos. Try again.'}\n"
        "finally{refresh.disabled=next.disabled=prev.disabled=false}}\n"
        "refresh.onclick=()=>album(0);prev.onclick=()=>album(back[back.length-1],'prev');next.onclick=()=>album(after,'next');\n"
        "const snap=document.querySelector('#snap'),result=document.querySelector('#result');"
        "snap.onclick=async()=>{snap.disabled=true;result.textContent='Saving next frame...';"
        "try{const r=await fetch('/photo',{method:'POST',signal:AbortSignal.timeout(12000)});const body=await r.text();"
        "result.textContent=r.ok?'Saved on SD: '+body:body}"
        "catch{result.textContent='Could not confirm save. Check card before retrying.'}"
        "finally{snap.disabled=false}};"
        "const mode=document.querySelector('#mode'),video=document.querySelector('#video');"
        "const state=document.querySelector('#state');"
        "let retry,delay=1000,started=0,epoch=0;"
        "function connect(){"
        "clearTimeout(retry);retry=null;epoch++;started=Date.now();"
        "state.textContent='Connecting...';video.removeAttribute('src');"
        "video.src='http://192.168.4.1:81/stream?mode='+mode.value;"
        "}"
        "function reconnect(){"
        "if(retry)return;epoch++;video.removeAttribute('src');"
        "state.textContent='Reconnecting in '+delay/1000+'s...';"
        "retry=setTimeout(connect,delay);delay=Math.min(delay*2,8000);"
        "}"
        "video.onerror=()=>{if(video.hasAttribute('src'))reconnect()};"
        "mode.onchange=()=>{delay=1000;connect()};mode.onchange();"
        "async function check(){"
        "if(!retry){"
        "const id=epoch,c=new AbortController(),timeout=setTimeout(()=>c.abort(),3000);"
        "try{"
        "const r=await fetch('/health',{cache:'no-store',signal:c.signal});"
        "const live=r.ok&&(await r.text())==='live';"
        "if(id===epoch){"
        "if(live&&video.naturalWidth){state.textContent='Live '+video.naturalWidth+' x '+video.naturalHeight;delay=1000}"
        "else if(Date.now()-started>7500)reconnect();"
        "}"
        "}catch(e){if(id===epoch&&Date.now()-started>7500)reconnect()}"
        "finally{clearTimeout(timeout)}"
        "}"
        "setTimeout(check,2000);"
        "}"
        "setTimeout(check,2000);"
        "const slider=document.querySelector('#flash'),label=document.querySelector('#level'),"
        "msg=document.querySelector('#msg');let timer,queue=Promise.resolve();"
        "label.textContent=slider.value+'%';"
        "slider.oninput=()=>{const v=slider.value;label.textContent=v+'%';clearTimeout(timer);"
        "timer=setTimeout(()=>{queue=queue.then(async()=>{"
        "if(v!==slider.value)return;"
        "const r=await fetch('/flash?value='+v,{method:'POST'});"
        "const reply=await r.text();if(!r.ok)throw Error('HTTP '+r.status+' '+reply);msg.textContent='';"
        "}).catch(e=>msg.textContent='Flash update failed: '+e.message);},100);};"
        "</script>") != ESP_OK)
        return ESP_FAIL;
    return httpd_resp_sendstr_chunk(req, NULL);
}


static atomic_uint last_frame_ms;

static esp_err_t health(httpd_req_t *req)
{
    unsigned last = atomic_load(&last_frame_ms);
    unsigned elapsed = (unsigned)(esp_timer_get_time() / 1000) - last;
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, last && elapsed < 4500 ? "live" : "stalled");
}

// Only the video task changes the sensor, with no application frame held.
static bool set_size(sensor_t *sensor, framesize_t size)
{
    if (sensor->status.framesize == size) return true;
    if (sensor->set_framesize(sensor, size) != 0) return false;
    for (int i = 0; i < 2; ++i) {
        camera_fb_t *old = esp_camera_fb_get();
        if (!old) return false;
        esp_camera_fb_return(old);
    }
    return true;
}

// Close-delimited multipart stream. Retry short writes, never queue a second JPEG.
static bool write_all(httpd_req_t *req, const char *data, size_t len)
{
    int64_t deadline = esp_timer_get_time() + 4000000;
    while (len) {
        if (esp_timer_get_time() > deadline) return false;
        int sent = httpd_send(req, data, len);
        if (sent <= 0) return false;
        data += sent;
        len -= sent;
    }
    return true;
}

// One video task owns this reusable timer. A 100 Hz tick alone rounds 66.67 ms up.
static SemaphoreHandle_t pace_ready;
static esp_timer_handle_t pace_timer;

static void frame_slot_ready(void *arg)
{
    xSemaphoreGive(pace_ready);
}

static void wait_for_frame_slot(int64_t deadline)
{
    int64_t remaining;
    while ((remaining = deadline - esp_timer_get_time()) > 0) {
        if (pace_timer && esp_timer_start_once(pace_timer, remaining) == ESP_OK) {
            if (!xSemaphoreTake(pace_ready, pdMS_TO_TICKS(200)))
                esp_timer_stop(pace_timer);
        } else {
            // Fall back to scheduler ticks if the high-resolution timer is unavailable.
            TickType_t ticks = (TickType_t)(remaining * configTICK_RATE_HZ / 1000000);
            vTaskDelay(ticks ? ticks : 1);
        }
    }
}

static esp_err_t stream(httpd_req_t *req)
{
    atomic_store(&last_frame_ms, 0);
    unsigned period_us = 0;
    bool automatic = false;
    framesize_t target = vga_available ? FRAMESIZE_VGA : FRAMESIZE_QVGA;
    if (httpd_req_get_url_query_len(req)) {
        char query[14];
        if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK)
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid mode");
        if (!strcmp(query, "mode=fast"))
            target = FRAMESIZE_QVGA;
        else if (vga_available && (!strcmp(query, "mode=steady") || !strcmp(query, "mode=steady15")))
            period_us = 66667;
        else if (vga_available && !strcmp(query, "mode=auto"))
            automatic = true;
        else if (!vga_available || strcmp(query, "mode=balanced"))
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Unsupported mode");
    }
    sensor_t *sensor = esp_camera_sensor_get();
    if (!sensor || !set_size(sensor, target))
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Mode failed");

    int one = 1;
    if (setsockopt(httpd_req_to_sockfd(req), IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one)))
        ESP_LOGW("cam", "TCP_NODELAY unavailable");
    static const char response[] =
        "HTTP/1.1 200 OK\r\nConnection: close\r\nCache-Control: no-store\r\n"
        "Content-Type: multipart/x-mixed-replace; boundary=" BOUNDARY "\r\n\r\n"
        "--" BOUNDARY "\r\n";
    if (!write_all(req, response, sizeof(response)-1)) return ESP_FAIL;

    unsigned streak = 0, count = 0;
    int64_t start = esp_timer_get_time(), total_send = 0, total_age = 0;
    int64_t next_us = 0, previous_done = 0, max_gap = 0;
    while (true) {
        // Sleep without holding a camera buffer. The latest-frame queue stays bounded.
        if (period_us) wait_for_frame_slot(next_us);
        camera_fb_t *frame = esp_camera_fb_get();
        if (!frame) return ESP_FAIL;
        photo_offer(frame);
        int64_t age = esp_timer_get_time() - (frame->timestamp.tv_sec * 1000000LL +
                                              frame->timestamp.tv_usec);
        char header[96];
        int n = snprintf(header, sizeof(header),
                         "Content-Type: image/jpeg\r\nContent-Length: %zu\r\n\r\n", frame->len);
        int64_t before = esp_timer_get_time();
        // Anchor to the actual start, so a late frame never creates catch-up debt.
        if (period_us) next_us = before + period_us;
        bool ok = write_all(req, header, n) && write_all(req, (const char *)frame->buf, frame->len);
        esp_camera_fb_return(frame);
        static const char boundary[] = "\r\n--" BOUNDARY "\r\n";
        if (!ok || !write_all(req, boundary, sizeof(boundary)-1)) return ESP_FAIL;

        int64_t now = esp_timer_get_time();
        atomic_store(&last_frame_ms, (unsigned)(now / 1000));
        if (previous_done && now - previous_done > max_gap)
            max_gap = now - previous_done;
        previous_done = now;
        total_age += age;
        total_send += now - before;
        ++count;
        if (now - start < 2000000) continue;
        unsigned send_ms = total_send / count / 1000;
        ESP_LOGI("cam", "%s %u fps, capture age %u ms, send %u ms, longest send gap %u ms",
                 target == FRAMESIZE_VGA ? "VGA" : "QVGA",
                 (unsigned)(count * 1000000LL / (now - start)),
                 (unsigned)(total_age / count / 1000), send_ms, (unsigned)(max_gap / 1000));
        max_gap = 0;
        if (automatic) {
            bool vga = target == FRAMESIZE_VGA;
            bool change = vga ? send_ms >= 110 : (send_ms <= 25 && count >= 16);
            streak = change ? streak + 1 : 0;
            if (streak >= (vga ? 2 : 6)) {
                target = vga ? FRAMESIZE_QVGA : FRAMESIZE_VGA;
                if (!set_size(sensor, target)) return ESP_FAIL;
                streak = 0;
            }
        }
        start = esp_timer_get_time();
        total_age = total_send = count = 0;
    }
}

static void report_radio(void)
{
    wifi_country_t region = {0};
    int8_t power = 0;
    if (esp_wifi_get_country(&region) == ESP_OK &&
        esp_wifi_get_max_tx_power(&power) == ESP_OK) {
        ESP_LOGI("cam", "Region %.2s, PHY ceiling %d dBm, driver TX cap %d x 0.25 dBm",
                 region.cc, CONFIG_ESP_PHY_MAX_TX_POWER, (int)power);
    } else {
        ESP_LOGW("cam", "Wi-Fi power readback unavailable");
    }
}


void app_main(void)
{
    flash_init();
    ESP_ERROR_CHECK(nvs_flash_init());
    bool psram = esp_psram_is_initialized();
    // AI-Thinker ESP32-CAM, sensor Y2 through Y9 in increasing order.
    camera_config_t camera = {
        .pin_pwdn = 32, .pin_reset = -1, .pin_xclk = 0,
        .pin_sccb_sda = 26, .pin_sccb_scl = 27,
        .pin_d0 = 5, .pin_d1 = 18, .pin_d2 = 19, .pin_d3 = 21,
        .pin_d4 = 36, .pin_d5 = 39, .pin_d6 = 34, .pin_d7 = 35,
        .pin_vsync = 25, .pin_href = 23, .pin_pclk = 22,
        .xclk_freq_hz = 20000000, .ledc_timer = LEDC_TIMER_0,
        .ledc_channel = LEDC_CHANNEL_0, .pixel_format = PIXFORMAT_JPEG,
        .frame_size = psram ? FRAMESIZE_VGA : FRAMESIZE_QVGA, .jpeg_quality = 12,
        .fb_count = psram ? 2 : 1,
        .fb_location = psram ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM,
        .grab_mode = psram ? CAMERA_GRAB_LATEST : CAMERA_GRAB_WHEN_EMPTY,
    };
    esp_err_t result = esp_camera_init(&camera);
    vga_available = psram && result == ESP_OK;
    if (psram && result != ESP_OK) {
        ESP_LOGW("cam", "VGA initialization failed, trying QVGA");
        camera.frame_size = FRAMESIZE_QVGA;
        camera.jpeg_quality = 13;
        camera.fb_count = 1;
        camera.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
        result = esp_camera_init(&camera);
    }
    ESP_ERROR_CHECK(result);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(esp_netif_create_default_wifi_ap() ? ESP_OK : ESP_FAIL);
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    wifi_config_t config = {.ap = {
        .ssid = AP_NAME, .password = AP_PASSWORD, .channel = 6,
        .max_connection = 1, .authmode = WIFI_AUTH_WPA2_PSK,
    }};
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &config));
    // Nepal is not in this IDF country table. Keep the world-safe limits.
    ESP_ERROR_CHECK(esp_wifi_set_country_code("01", false));
    ESP_ERROR_CHECK(esp_wifi_start());
    report_radio();
    ESP_LOGI("cam", "PSRAM %u bytes, buffers %u, JPEG setting %d",
             (unsigned)esp_psram_get_size(), (unsigned)camera.fb_count, camera.jpeg_quality);

    httpd_handle_t server = NULL;
    httpd_config_t settings = HTTPD_DEFAULT_CONFIG();
    settings.lru_purge_enable = true;
    const httpd_uri_t page = {.uri = "/", .method = HTTP_GET, .handler = preview};
    const httpd_uri_t feed = {.uri = "/stream", .method = HTTP_GET, .handler = stream};
    const httpd_uri_t control = {.uri = "/flash", .method = HTTP_POST, .handler = flash_set};
    const httpd_uri_t redirect = {.uri = "/stream", .method = HTTP_GET, .handler = redirect_stream};
    const httpd_uri_t heartbeat = {.uri = "/health", .method = HTTP_GET, .handler = health};
    settings.max_open_sockets = 3;
    size_t original_stack = settings.stack_size;
    settings.stack_size = 8192;
    ESP_ERROR_CHECK(httpd_start(&server, &settings));
    photo_start(server);
    settings.stack_size = original_stack;
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &page));
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &control));
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &redirect));

    // A long-lived MJPEG request must not block the slider's HTTP task.
    httpd_handle_t video = NULL;
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &heartbeat));
    settings.send_wait_timeout = 3;
    pace_ready = xSemaphoreCreateBinary();
    const esp_timer_create_args_t pace_args = {.callback = frame_slot_ready, .name = "frame_slot"};
    if (!pace_ready || esp_timer_create(&pace_args, &pace_timer) != ESP_OK)
        ESP_LOGW("cam", "Using tick-based frame pacing");
    settings.server_port = 81;
    settings.ctrl_port++;
    settings.max_open_sockets = 1;
    ESP_ERROR_CHECK(httpd_start(&video, &settings));
    ESP_ERROR_CHECK(httpd_register_uri_handler(video, &feed));
    ESP_LOGI("cam", "Join " AP_NAME " and open http://192.168.4.1/");
}
