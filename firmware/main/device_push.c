#include "agent_io.h"
#include "mcp_rpc.h"
#include <stdlib.h>
#include "device_push.h"
#include "standalone_mcp.h"
#include "voice_local.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <stdio.h>
#include "lwip/sockets.h"
#include <errno.h>

typedef struct { const char *name; unsigned seq; } item_t;
static QueueHandle_t events;
static atomic_bool active;
// One subscriber at a time. Written before xTaskCreate, immutable until
// the worker clears active after closing the connection.
static unsigned subscriber_generation;

bool push_active(void) { return atomic_load(&active); }

void push_event(const char *type, unsigned seq) {
    if (!push_active()) return;
    item_t item = {type,seq};
    if (!xQueueSend(events,&item,0)) {
        item_t oldest;
        xQueueReceive(events,&oldest,0);
        xQueueSend(events,&item,0);
    }
}

static bool stream_connected(int fd) {
    char byte;
    int n=recv(fd,&byte,1,MSG_DONTWAIT | MSG_PEEK);
    return n<0 && (errno==EAGAIN || errno==EWOULDBLOCK);
}

static esp_err_t send_chunk(httpd_req_t *req,const char *data) {
    if (!standalone_stream_allowed(subscriber_generation)) return ESP_FAIL;
    return httpd_resp_sendstr_chunk(req,data);
}

static void stream(void *arg) {
    httpd_req_t *req = arg;
    httpd_resp_set_type(req,"text/event-stream");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    int fd = httpd_req_to_sockfd(req);
    esp_err_t ok = send_chunk(req,"event: ready\ndata: {}\n\n");
    int idle = 0;
    while (ok == ESP_OK && standalone_stream_allowed(subscriber_generation)) {
        item_t item;
        if (!xQueueReceive(events,&item,pdMS_TO_TICKS(250))) {
            if (!stream_connected(fd)) break;
            if (++idle >= 12) { ok = send_chunk(req,": keepalive\n\n"); idle=0; }
            continue;
        }
        idle=0;
        if (!strcmp(item.name,"voice_input")) {
            char *payload=malloc(MCP_RESULT_CAP);
            if (!payload) break;
            if (agent_message(item.seq,payload,MCP_RESULT_CAP)) {
                ok=send_chunk(req,"event: voice_input\ndata: ");
                if (ok==ESP_OK) ok=send_chunk(req,payload);
                if (ok==ESP_OK) ok=send_chunk(req,"\n\n");
            }
            free(payload);
            continue;
        }
        char line[128];
        snprintf(line,sizeof line,"event: %s\ndata: {\"type\":\"%s\",\"seq\":%u}\n\n",
                 item.seq ? "input" : !strcmp(item.name,"agent_status") ? "agent" : "voice",item.name,item.seq);
        ok = send_chunk(req,line);
    }
    httpd_handle_t server = req->handle;
    httpd_req_async_handler_complete(req);
    httpd_sess_trigger_close(server,fd);
    atomic_store(&active,false);
    vTaskDelete(NULL);
}

esp_err_t push_subscribe(httpd_req_t *req,unsigned generation) {
    if (!events) events = xQueueCreate(16,sizeof(item_t));
    if (!events || push_active()) {
        httpd_resp_set_hdr(req,"Cache-Control","no-store");
        httpd_resp_set_status(req,"503 Service Unavailable");
        return httpd_resp_sendstr(req,"Subscriber busy");
    }
    subscriber_generation=generation;
    xQueueReset(events);
    httpd_req_t *copy = NULL;
    atomic_store(&active,true);
    if (!standalone_stream_allowed(generation) || httpd_req_async_handler_begin(req,&copy)!=ESP_OK) {
        atomic_store(&active,false);
        return ESP_FAIL;
    }
    if (xTaskCreate(stream,"events",5120,copy,4,NULL)==pdPASS) return ESP_OK;
    httpd_req_async_handler_complete(copy);
    atomic_store(&active,false);
    return ESP_FAIL;
}
