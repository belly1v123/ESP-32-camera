#include "camera_services.h"
#include "esp_vfs_fat.h"
#include "driver/sdmmc_host.h"
#include "sdmmc_cmd.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include <stdatomic.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

// The video task alone acquires camera buffers. Copy only a requested JPEG.
static atomic_bool requested;
static SemaphoreHandle_t lock, ready;
static uint8_t *jpeg;
static size_t length;
static sdmmc_card_t *card;

void photo_offer(const camera_fb_t *frame)
{
    if (!atomic_load(&requested)) return;
    xSemaphoreTake(lock,portMAX_DELAY);
    if (atomic_exchange(&requested,false)) {
        length=frame->len;
        jpeg=heap_caps_malloc(length,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if (!jpeg) jpeg=malloc(length);
        if (jpeg) memcpy(jpeg,frame->buf,length);
        xSemaphoreGive(ready);
    }
    xSemaphoreGive(lock);
}

static bool mount_card(void)
{
    if (card) return true;
    sdmmc_host_t host=SDMMC_HOST_DEFAULT();
    sdmmc_slot_config_t slot=SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width=1; // GPIO14 CLK, GPIO15 CMD, GPIO2 D0. GPIO4 stays on the LED.
    slot.flags|=SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    esp_vfs_fat_sdmmc_mount_config_t cfg={
        .format_if_mount_failed=false, .max_files=2,
    };
    esp_err_t result=esp_vfs_fat_sdmmc_mount("/sd",&host,&slot,&cfg,&card);
    if (result!=ESP_OK) {
        card=NULL;
        ESP_LOGW("photo","SD mount failed: %s",esp_err_to_name(result));
    }
    return result==ESP_OK;
}

static esp_err_t photo(httpd_req_t *req)
{
    if (!signed_in(req)) return httpd_resp_send_err(req,HTTPD_401_UNAUTHORIZED,"Sign in again");
    if (!mount_card())
        return httpd_resp_send_err(req,HTTPD_500_INTERNAL_SERVER_ERROR,"Cannot mount SD. Check FAT32 card and restart. Nothing formatted.");
    xSemaphoreTake(ready,0);
    atomic_store(&requested,true);
    xSemaphoreTake(ready,pdMS_TO_TICKS(2500));
    xSemaphoreTake(lock,portMAX_DELAY);
    bool timeout=atomic_exchange(&requested,false);
    uint8_t *data=jpeg;
    size_t bytes=length;
    jpeg=NULL;
    xSemaphoreGive(lock);
    if (!data)
        return httpd_resp_send_err(req,HTTPD_500_INTERNAL_SERVER_ERROR,
            timeout ? "Wait for live video and try again" : "No memory for photo");
    char path[32];
    int fd=-1;
    for (int attempt=0; attempt<10; ++attempt) {
        snprintf(path,sizeof path,"/sd/P%07X.JPG",(unsigned)(esp_random()&0xfffffff));
        fd=open(path,O_WRONLY|O_CREAT|O_EXCL,0644);
        if (fd>=0 || errno!=EEXIST) break;
    }
    bool ok=false;
    if (fd>=0) {
        ok=write(fd,data,bytes)==(ssize_t)bytes && fsync(fd)==0;
        if (close(fd)!=0) ok=false;
        if (!ok) unlink(path); // exclusively created by this request
    }
    free(data);
    if (!ok) return httpd_resp_send_err(req,HTTPD_500_INTERNAL_SERVER_ERROR,"SD write failed. Check free space and card.");
    httpd_resp_set_type(req,"text/plain");
    return httpd_resp_sendstr(req,path+4);
}

void photo_start(httpd_handle_t server)
{
    lock=xSemaphoreCreateMutex();
    ready=xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(lock && ready ? ESP_OK : ESP_ERR_NO_MEM);
    const httpd_uri_t route={.uri="/photo",.method=HTTP_POST,.handler=photo};
    ESP_ERROR_CHECK(httpd_register_uri_handler(server,&route));
}

