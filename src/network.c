#include "camera_services.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_netif_ip_addr.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "nvs.h"
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include "freertos/event_groups.h"

typedef struct {
    char ssid[33], password[64], viewer[64];
    uint8_t mixed; // appended so old records retain their WPA2 minimum
} credentials_t;

static char viewer[64], session[37];
static SemaphoreHandle_t guard;
static esp_netif_t *station;
// The default ESP-IDF event loop serializes station and DHCP events.
#define STA_STARTED BIT0
#define STA_STOPPED BIT1
#define STA_DOWN    BIT2
#define STA_IP      BIT3
#define STA_LINK    BIT4
static EventGroupHandle_t state;
static bool running;

static void wifi_event(void *ctx, esp_event_base_t base, int32_t id, void *data)
{
    if (base==IP_EVENT) {
        if (id==IP_EVENT_STA_GOT_IP && (xEventGroupGetBits(state)&STA_LINK))
            xEventGroupSetBits(state,STA_IP);
        else if (id==IP_EVENT_STA_LOST_IP)
            xEventGroupClearBits(state,STA_IP);
        return;
    }
    switch (id) {
    case WIFI_EVENT_STA_START:
        xEventGroupSetBits(state,STA_STARTED);
        break;
    case WIFI_EVENT_STA_STOP:
        xEventGroupClearBits(state,STA_STARTED|STA_IP|STA_LINK|STA_DOWN);
        xEventGroupSetBits(state,STA_STOPPED);
        break;
    case WIFI_EVENT_STA_CONNECTED: {
        const wifi_event_sta_connected_t *e=data;
        xEventGroupClearBits(state,STA_DOWN);
        xEventGroupSetBits(state,STA_LINK);
        printf("CAM LINK %u\n",(unsigned)e->channel);
        const char *mode="OTHER";
        switch(e->authmode) {
        case WIFI_AUTH_WPA_PSK: mode="WPA"; break;
        case WIFI_AUTH_WPA2_PSK: mode="WPA2"; break;
        case WIFI_AUTH_WPA_WPA2_PSK: mode="WPA/WPA2"; break;
        case WIFI_AUTH_WPA3_PSK: mode="WPA3"; break;
        case WIFI_AUTH_WPA2_WPA3_PSK: mode="WPA2/WPA3"; break;
        default: break;
        }
        printf("CAM AP MODE %s\n",mode);
        fflush(stdout);
        break;
    }
    case WIFI_EVENT_STA_DISCONNECTED: {
        const wifi_event_sta_disconnected_t *e=data;
        xEventGroupClearBits(state,STA_IP|STA_LINK);
        xEventGroupSetBits(state,STA_DOWN);
        printf("CAM DISCONNECT %u\n",(unsigned)e->reason);
        if (e->rssi<0 && e->rssi>-127)
            printf("CAM RSSI %d\n",(int)e->rssi);
        fflush(stdout);
        break;
    }
    default: break;
    }
}

static void invalidate_session(void)
{
    xSemaphoreTake(guard, portMAX_DELAY);
    session[0] = viewer[0] = 0;
    xSemaphoreGive(guard);
}

bool signed_in(httpd_req_t *req)
{
    char cookies[256];
    if (httpd_req_get_hdr_value_str(req, "Cookie", cookies, sizeof cookies) != ESP_OK)
        return false;
    char *save = NULL;
    for (char *c = strtok_r(cookies, "; ", &save); c; c = strtok_r(NULL, "; ", &save)) {
        xSemaphoreTake(guard, portMAX_DELAY);
        bool ok = session[0] && strcmp(c, session) == 0;
        xSemaphoreGive(guard);
        if (ok) return true;
    }
    return false;
}

esp_err_t login_page(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
    return httpd_resp_sendstr(req,
        "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
        "<title>Camera sign in</title><body style='font:18px system-ui;background:#10171e;color:white;text-align:center;margin:12vh auto'>"
        "<h1>ESP32-CAM</h1><form><label>Camera password <input type=password required></label>"
        "<button>Open preview</button></form><p role=status></p>"
        "<script>document.querySelector('form').onsubmit=async e=>{e.preventDefault();"
        "try{const r=await fetch('/login',{method:'POST',body:document.querySelector('input').value});"
        "if(r.ok)location.reload();else document.querySelector('p').textContent=await r.text()}"
        "catch{document.querySelector('p').textContent='Camera unreachable'}}</script>");
}

static esp_err_t login(httpd_req_t *req)
{
    char input[64]={0}, cookie[100];
    if (req->content_len < 8 || req->content_len >= sizeof input)
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Check camera password");
    for (size_t n=0; n<req->content_len;) {
        int got = httpd_req_recv(req, input+n, req->content_len-n);
        if (got <= 0) return ESP_FAIL;
        n += got;
    }
    xSemaphoreTake(guard, portMAX_DELAY);
    bool ok = viewer[0] && strlen(viewer)==req->content_len && !memcmp(viewer,input,req->content_len);
    if (ok) {
        if (!session[0]) {
            uint8_t random[16];
            esp_fill_random(random, sizeof random);
            strcpy(session, "cam=");
            for (int i=0; i<16; i++) sprintf(session+4+2*i,"%02x",random[i]);
        }
        snprintf(cookie,sizeof cookie,"%s; HttpOnly; SameSite=Strict; Path=/",session);
    }
    xSemaphoreGive(guard);
    if (!ok) {
        vTaskDelay(pdMS_TO_TICKS(500));
        return httpd_resp_send_err(req,HTTPD_401_UNAUTHORIZED,"Check camera password");
    }
    httpd_resp_set_hdr(req,"Set-Cookie",cookie);
    return httpd_resp_sendstr(req,"OK");
}

static int nibble(char c)
{
    if (c>='0' && c<='9') return c-'0';
    if (c>='a' && c<='f') return c-'a'+10;
    return -1;
}

// Hex keeps spaces, Unicode, and punctuation intact over the USB serial console.
static bool decode(char *src, char *dest, size_t min, size_t capacity)
{
    if (!src) return false;
    size_t n=strlen(src);
    if ((n&1) || n/2<min || n/2>=capacity) return false;
    for (size_t i=0;i<n;i+=2) {
        int hi=nibble(src[i]), lo=nibble(src[i+1]);
        if (hi<0 || lo<0 || !(hi|lo)) return false;
        dest[i/2]=(char)(hi*16+lo);
    }
    dest[n/2]=0;
    return true;
}

static bool parse(char *line, credentials_t *c)
{
    char *save=NULL;
    char *cmd=strtok_r(line," ",&save);
    if (!cmd) return false;
    c->mixed = !strcmp(cmd,"CAMSETMIXED");
    return (c->mixed || !strcmp(cmd,"CAMSET")) &&
        decode(strtok_r(NULL," ",&save),c->ssid,1,sizeof c->ssid) &&
        decode(strtok_r(NULL," ",&save),c->password,8,sizeof c->password) &&
        decode(strtok_r(NULL," ",&save),c->viewer,8,sizeof c->viewer) &&
        strcmp(c->viewer,c->password) && !strtok_r(NULL," ",&save);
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


static esp_err_t stop_station(void)
{
    if (!running) return ESP_OK;
    xEventGroupClearBits(state,STA_STOPPED);
    esp_err_t err=esp_wifi_stop();
    if (err!=ESP_OK) return err;
    running=false;
    if (!(xEventGroupWaitBits(state,STA_STOPPED,pdTRUE,pdFALSE,pdMS_TO_TICKS(2000))&STA_STOPPED))
        return ESP_ERR_TIMEOUT;
    return ESP_OK;
}

static esp_err_t begin_connection(const credentials_t *c)
{
    esp_err_t err=stop_station();
    if (err!=ESP_OK) return err;
    xEventGroupClearBits(state,STA_DOWN|STA_IP|STA_LINK|STA_STARTED);
    wifi_config_t cfg={0};
    memcpy(cfg.sta.ssid,c->ssid,strlen(c->ssid));
    memcpy(cfg.sta.password,c->password,strlen(c->password));
    // This is a minimum, not a forced authentication mode. WPA_WPA2 as
    // the threshold would still require WPA2. Never accept open or WEP.
    cfg.sta.threshold.authmode=c->mixed ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_WPA2_PSK;
    cfg.sta.pmf_cfg.capable=true;
    cfg.sta.sae_pwe_h2e=WPA3_SAE_PWE_BOTH;
    cfg.sta.scan_method=WIFI_ALL_CHANNEL_SCAN;
    cfg.sta.sort_method=c->mixed ? WIFI_CONNECT_AP_BY_SECURITY : WIFI_CONNECT_AP_BY_SIGNAL;
    err=esp_wifi_set_config(WIFI_IF_STA,&cfg);
    if (err!=ESP_OK) return err;
    // Confirm the exact credentials survived the driver handoff, without logging them.
    wifi_config_t applied={0};
    err=esp_wifi_get_config(WIFI_IF_STA,&applied);
    if (err!=ESP_OK) return err;
    if (cfg.sta.threshold.authmode!=applied.sta.threshold.authmode ||
        memcmp(cfg.sta.ssid,applied.sta.ssid,sizeof cfg.sta.ssid) ||
        memcmp(cfg.sta.password,applied.sta.password,sizeof cfg.sta.password))
        return ESP_ERR_INVALID_RESPONSE;
    err=esp_wifi_start();
    if (err!=ESP_OK) return err;
    running=true;
    if (!(xEventGroupWaitBits(state,STA_STARTED,pdTRUE,pdFALSE,pdMS_TO_TICKS(2000))&STA_STARTED))
        return ESP_ERR_TIMEOUT;
    // A 20 MHz station channel also avoids HT40 negotiation on older APs.
    err=esp_wifi_set_bandwidth(WIFI_IF_STA,c->mixed ? WIFI_BW20 : WIFI_BW40);
    if (err!=ESP_OK) return err;
    printf("CAM PROFILE %s\n",c->mixed ? "MIXED" : "STANDARD");
    report_radio();
    printf("CAM CONFIG OK\n");
    fflush(stdout);
    return esp_wifi_connect();
}

static void connection_error(esp_err_t err)
{
    printf("CAM ERROR %s\n",esp_err_to_name(err));
    fflush(stdout);
}

void network_start(httpd_handle_t server)
{
    guard=xSemaphoreCreateMutex();
    ESP_ERROR_CHECK(guard ? ESP_OK : ESP_ERR_NO_MEM);
    const httpd_uri_t route={.uri="/login",.method=HTTP_POST,.handler=login};
    ESP_ERROR_CHECK(httpd_register_uri_handler(server,&route));
    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_0,2048,0,0,NULL,0));
    station=esp_netif_create_default_wifi_sta();
    ESP_ERROR_CHECK(station ? ESP_OK : ESP_FAIL);
    ESP_ERROR_CHECK(esp_netif_set_hostname(station,"esp32cam"));
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_country_code("01",false));
    state=xEventGroupCreate();
    ESP_ERROR_CHECK(state ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event,NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_event,NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_LOST_IP,wifi_event,NULL));
    esp_log_level_set("wifi", ESP_LOG_WARN);

}

static bool address(esp_netif_ip_info_t *ip)
{
    return (xEventGroupGetBits(state)&STA_IP) && esp_netif_is_netif_up(station) &&
        esp_netif_get_ip_info(station,ip)==ESP_OK && ip->ip.addr;
}

static void report_ip(esp_netif_ip_info_t *ip)
{
    printf("CAM IP " IPSTR "\n",IP2STR(&ip->ip));
    fflush(stdout);
}

// One task owns provisioning. A failed trial leaves the last successful NVS record intact.
void network_loop(void *unused)
{
    nvs_handle_t nv;
    ESP_ERROR_CHECK(nvs_open("camera_net",NVS_READWRITE,&nv));
    credentials_t saved={0}, current={0};
    size_t size=sizeof saved;
    bool have=nvs_get_blob(nv,"v1",&saved,&size)==ESP_OK &&
        (size==sizeof saved || size==offsetof(credentials_t,mixed)) && saved.mixed<=1;
    if (!have) memset(&saved,0,sizeof saved);
    bool trial=false, online=false, restart=have;
    int64_t deadline=0, retry_at=0, attempt_end=0;
    current=saved;
    char line[360];
    size_t used=0;
    printf("CAM READY\n");
    fflush(stdout);
    for (;;) {
        unsigned char ch;
        if (uart_read_bytes(UART_NUM_0,&ch,1,pdMS_TO_TICKS(100))==1) {
            if (ch=='\r') continue;
            if (ch!='\n') {
                if (used<sizeof line-1) line[used++]=ch;
                continue;
            }
            line[used]=0;
            used=0;
            if (!strcmp(line,"CAMIP")) {
                esp_netif_ip_info_t ip;
                if (online && address(&ip)) report_ip(&ip);
                else printf("CAM WAIT\n");
            } else if (*line) {
                credentials_t candidate={0};
                if (!parse(line,&candidate)) printf("CAM INVALID\n");
                else {
                    invalidate_session();
                    current=candidate;
                    online=false;
                    trial=restart=true;
                    deadline=esp_timer_get_time()+30000000;
                    retry_at=0;
                    printf("CAM TRY\n");
                }
            }
            memset(line,0,sizeof line);
            fflush(stdout);
        }
        if (!have && !trial) continue;
        int64_t now=esp_timer_get_time();
        if (restart) {
            if (now<retry_at) continue;
            esp_err_t err=begin_connection(&current);
            restart=err!=ESP_OK;
            attempt_end=now+30000000;
            retry_at=0;
            if (restart) {
                connection_error(err);
                if (!trial) { retry_at=now+5000000; continue; }
                deadline=now;
            }
        }
        // Process a disconnect once. Do not delay USB input or query an unassociated AP.
        EventBits_t bits=xEventGroupClearBits(state,STA_DOWN);
        if (bits&STA_DOWN) {
            if (online) attempt_end=now+30000000;
            online=false;
            retry_at=now+1000000;
        }
        if (!(bits&STA_IP)) {
            if (online) attempt_end=now+30000000;
            online=false;
        }
        esp_netif_ip_info_t ip;
        if (!restart && !online && (bits&STA_IP) && address(&ip)) {
            if (trial) {
                if (nvs_set_blob(nv,"v1",&current,sizeof current)!=ESP_OK || nvs_commit(nv)!=ESP_OK) {
                    printf("CAM STORAGE\n");
                    fflush(stdout);
                    trial=false;
                    stop_station();
                    current=saved;
                    restart=have;
                    retry_at=0;
                    continue;
                }
                saved=current;
                have=true;
                trial=false;
                printf("CAM SAVED\n");
            }
            xSemaphoreTake(guard,portMAX_DELAY);
            memcpy(viewer,current.viewer,sizeof viewer);
            xSemaphoreGive(guard);
            online=true;
            retry_at=0;
            report_ip(&ip);
        } else if (trial && now>=deadline) {
            if (bits&STA_LINK) printf("CAM DHCP TIMEOUT\n");
            printf("CAM FAILED\n");
            fflush(stdout);
            trial=false;
            stop_station();
            current=saved;
            restart=have;
            retry_at=0;
        } else if (!online && !trial && now>=attempt_end) {
            restart=true;
            retry_at=now+1000000;
        } else if (!online && retry_at && now>=retry_at && !(bits&STA_LINK)) {
            retry_at=0;
            esp_err_t err=esp_wifi_connect();
            if (err!=ESP_OK) {
                connection_error(err);
                restart=true;
                retry_at=now+1500000;
            }
        }
    }
}
