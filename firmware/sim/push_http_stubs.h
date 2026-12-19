// Run the real SSE worker deterministically on the host. The test decides
// when the next queued message or clock transition reaches the worker.
typedef void *QueueHandle_t;
static void (*pending_stream)(void *);
static httpd_req_t *stream_request;
static unsigned char queue_slot[64];
static size_t queue_size;
static bool queued, pool_closed, revoke_before_payload;

static QueueHandle_t xQueueCreate(int depth,size_t size) {
    assert(depth==16 && size<=sizeof queue_slot);
    queue_size=size;
    return queue_slot;
}
static void xQueueReset(QueueHandle_t q) { assert(q==queue_slot); queued=false; }
static bool xQueueSend(QueueHandle_t q,const void *item,int timeout) {
    assert(q==queue_slot && !timeout);
    if (queued) return false;
    memcpy(queue_slot,item,queue_size);
    return queued=true;
}
static bool xQueueReceive(QueueHandle_t q,void *item,int timeout) {
    assert(q==queue_slot && (timeout==0 || timeout==250));
    if (!queued) return false;
    memcpy(item,queue_slot,queue_size);
    queued=false;
    return true;
}
#define pdMS_TO_TICKS(t) (t)
#define pdPASS 1
static int xTaskCreate(void (*run)(void *),const char *name,int stack,void *arg,int priority,void *task) {
    assert(!pending_stream && name && stack && priority && !task);
    pending_stream=run;
    stream_request=arg;
    return pdPASS;
}
static void vTaskDelete(void *task) { assert(!task); pending_stream=NULL; }
static esp_err_t httpd_req_async_handler_begin(httpd_req_t *req,httpd_req_t **copy) {
    *copy=req;
    pool_closed=false;
    return ESP_OK;
}
static void httpd_req_async_handler_complete(httpd_req_t *req) { assert(req==stream_request); }
static void httpd_sess_trigger_close(httpd_handle_t handle,int fd) {
    assert(handle==server && fd==42);
    pool_closed=true;
}
static esp_err_t httpd_resp_sendstr_chunk(httpd_req_t *req,const char *chunk) {
    assert(strlen(req->response)+strlen(chunk)<sizeof req->response);
    strcat(req->response,chunk);
    if (revoke_before_payload && strstr(chunk,"event: voice_input")) owner_revoke();
    return ESP_OK;
}
static bool agent_message(unsigned seq,char *out,size_t cap) {
    assert(seq==7);
    snprintf(out,cap,"private-test-payload");
    return true;
}
static int stream_recv(int fd,void *dst,size_t bytes,int flags) {
    assert(fd==42 && dst && bytes==1 && flags==(MSG_DONTWAIT|MSG_PEEK));
    return 0;
}
#define recv stream_recv
