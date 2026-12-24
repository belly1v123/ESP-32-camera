#include "photo.h"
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

#include <dirent.h>

// The control server serializes all SD access. Video uses a separate task.
static bool snapshot_name(const char *name)
{
    return strlen(name)==12 && name[0]=='P' &&
           strspn(name+1,"0123456789ABCDEF")==7 && !strcmp(name+8,".JPG");
}

static esp_err_t card_error(httpd_req_t *req)
{
    return httpd_resp_send_err(req,HTTPD_500_INTERNAL_SERVER_ERROR,
        "Cannot read SD. Check the FAT32 card and restart.");
}

static esp_err_t album(httpd_req_t *req)
{
    char query[24];
    if (httpd_req_get_url_query_str(req,query,sizeof query)!=ESP_OK ||
        strncmp(query,"offset=",7) || !query[7] ||
        strspn(query+7,"0123456789")!=strlen(query+7) || strlen(query+7)>5)
        return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid page");
    unsigned offset=atoi(query+7);
    if (offset>65535) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid page");
    if (!mount_card()) return card_error(req);
    DIR *dir=opendir("/sd");
    if (!dir) return card_error(req);
    char page[192];
    unsigned pos=0, count=0, used=0;
    bool more=false, failed=false;
    for (;;) {
        errno=0;
        struct dirent *entry=readdir(dir);
        if (!entry) { failed=errno!=0; break; }
        if (pos<offset) { ++pos; continue; }
        if (count==10 || pos-offset==128) { more=true; break; }
        ++pos;
        if (entry->d_type!=DT_REG || !snapshot_name(entry->d_name)) continue;
        used+=snprintf(page+used,sizeof page-used,"%s\n",entry->d_name);
        ++count;
    }
    closedir(dir);
    if (failed) return card_error(req);
    snprintf(page+used,sizeof page-used,"%u",more ? pos : 0);
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    httpd_resp_set_type(req,"text/plain");
    return httpd_resp_sendstr(req,page);
}

static esp_err_t serve_jpeg(httpd_req_t *req)
{
    char query[32], path[20], disposition[56];
    if (httpd_req_get_url_query_str(req,query,sizeof query)!=ESP_OK)
        return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Missing photo");
    bool download=!strncmp(query,"download=",9);
    if (!download && strncmp(query,"view=",5))
        return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid action");
    const char *name=query+(download ? 9 : 5);
    if (!snapshot_name(name))
        return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid photo");
    if (!mount_card()) return card_error(req);
    snprintf(path,sizeof path,"/sd/%.12s",name);
    int fd=open(path,O_RDONLY);
    if (fd<0) return httpd_resp_send_err(req,HTTPD_404_NOT_FOUND,"Photo unavailable");
    unsigned char buf[1024];
    off_t size=lseek(fd,0,SEEK_END);
    if (size<5 || size>1024*1024 || lseek(fd,size-2,SEEK_SET)!=size-2 ||
        read(fd,buf,2)!=2 || buf[0]!=0xff || buf[1]!=0xd9 ||
        lseek(fd,0,SEEK_SET)!=0 || read(fd,buf,3)!=3 ||
        buf[0]!=0xff || buf[1]!=0xd8 || buf[2]!=0xff) {
        close(fd);
        return httpd_resp_send_err(req,HTTPD_404_NOT_FOUND,"Unreadable camera JPEG");
    }
    snprintf(disposition,sizeof disposition,"%s; filename=%.12s",download?"attachment":"inline",name);
    httpd_resp_set_hdr(req,"Content-Disposition",disposition);
    httpd_resp_set_hdr(req,"X-Content-Type-Options","nosniff");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    httpd_resp_set_type(req,"image/jpeg");
    esp_err_t status=httpd_resp_send_chunk(req,(char *)buf,3);
    while (status==ESP_OK) {
        ssize_t n=read(fd,buf,sizeof buf);
        if (n<=0) {
            status=n==0 ? httpd_resp_send_chunk(req,NULL,0) : ESP_FAIL;
            break;
        }
        status=httpd_resp_send_chunk(req,(char *)buf,n);
    }
    close(fd);
    return status;
}

void photo_start(httpd_handle_t server)
{
    lock=xSemaphoreCreateMutex();
    ready=xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(lock && ready ? ESP_OK : ESP_ERR_NO_MEM);
    const httpd_uri_t list={.uri="/photos",.method=HTTP_GET,.handler=album};
    const httpd_uri_t image={.uri="/image",.method=HTTP_GET,.handler=serve_jpeg};
    ESP_ERROR_CHECK(httpd_register_uri_handler(server,&list));
    ESP_ERROR_CHECK(httpd_register_uri_handler(server,&image));
    const httpd_uri_t route={.uri="/photo",.method=HTTP_POST,.handler=photo};
    ESP_ERROR_CHECK(httpd_register_uri_handler(server,&route));
}

