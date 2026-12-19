#include "phrase_job.h"
#include "owner_vault.h"
#include "mbedtls/platform_util.h"
#include "owner_pair.h"
#include "esp_random.h"
#include "mbedtls/constant_time.h"
#include "owner_credentials.h"
#include "agent_io.h"
#include "storage_sd.h"
#include "voice_local.h"
#include "device_push.h"
#include "device_api.h"
#include "mcp_tools.h"
#include "mcp_json.h"
// Bounded MCP and local web configuration share the HTTP server.
#include "standalone_mcp.h"
#include "mcp_rpc.h"
#include "mcp_http.h"
#include "mascot_api.h"
#include "app_internal.h"
#include "app_nvs.h"
#include "wifi.h"
#include "esp_http_server.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "nvs.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdatomic.h>

#define PORT 8080
#define REQUEST_DEADLINE_US 3000000
#define REJECT_DRAIN_LIMIT (2 * MCP_MAX_BODY)
static atomic_bool enabled;
static atomic_uint agent_generation=2;
static uint8_t agent_digest[32];
static httpd_handle_t server;
static atomic_bool listening;
static int64_t retry_at;
static size_t heap_before, heap_after;
static const char *TAG = "standalone_mcp";

bool standalone_mcp_enabled(void) { return enabled; }
bool standalone_web_ready(void) { return atomic_load(&listening); }
bool standalone_mcp_listening(void) { return enabled && standalone_web_ready(); }

void standalone_mcp_load(void) {
    if (KUBIK_CHARACTER!=CHARACTER_TESS) return;
    bool present=false;
    enabled=owner_load()==ESP_OK && owner_token_load(agent_digest,&present)==ESP_OK && present;
    // Standalone targets the modified Tess face, including older NVS profiles.
    g_settings.mascot_skin = true;
}

void standalone_mcp_config(cJSON *j, char *reply, size_t cap) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(j, "enabled");
    const char *key = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j, "token"));
    if (KUBIK_CHARACTER != CHARACTER_TESS || !cJSON_IsBool(item) || (cJSON_IsTrue(item) && !mcp_token_valid(key))) {
        snprintf(reply, cap, "{\"ok\":false,\"error\":\"enabled boolean and 64 lowercase hex token required\"}");
        return;
    }
    esp_err_t err=owner_token_usb(cJSON_IsTrue(item) ? key : NULL);
    snprintf(reply, cap, "{\"ok\":%s,\"reboot_required\":%s}", err == ESP_OK ? "true" : "false", err == ESP_OK ? "true" : "false");
}

static void discard_pending_input(httpd_req_t *req) {
    // Closing a TCP socket with unread data can reset the peer before it sees the response.
    // Discard only bytes already waiting in lwIP. Never wait for the rejected body.
    char pending[256];
    int fd = httpd_req_to_sockfd(req);
    for (size_t budget = REJECT_DRAIN_LIMIT; budget >= sizeof pending; budget -= sizeof pending) {
        if (lwip_recv(fd, pending, sizeof pending, MSG_DONTWAIT) <= 0) break;
    }
}

static esp_err_t status(httpd_req_t *req, const char *value, bool close) {
    httpd_resp_set_status(req, value);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    if (close) {
        discard_pending_input(req);
        httpd_resp_set_hdr(req, "Connection", "close");
    }
    esp_err_t err = httpd_resp_sendstr(req, "");
    return close ? ESP_FAIL : err;
}

typedef enum { ACCESS_DENIED, ACCESS_AGENT, ACCESS_OWNER } access_t;
static const char *owner_denial(httpd_req_t *req);

static access_t deny_access(httpd_req_t *req,const char *error) {
    status(req,error,true);
    return ACCESS_DENIED;
}

static bool verify_agent_header(esp_err_t found,const char *auth) {
    if (!enabled || found!=ESP_OK || strncmp(auth,"Bearer ",7) || !auth[7]) return false;
    uint8_t digest[32];
    bool accepted=vault_digest(auth+7,digest) && !mbedtls_ct_memcmp(digest,agent_digest,sizeof digest);
    if (!accepted) phrase_signal(PH_TOKEN);
    return accepted;
}

static access_t access_allowed(httpd_req_t *req, bool browser) {
    if (!standalone_web_ready()) return deny_access(req,"503 Service Unavailable");
    char origin[48], auth[MCP_TOKEN_LEN + 8];
    esp_err_t found=httpd_req_get_hdr_value_str(req,"Origin",origin,sizeof origin);
    if (found!=ESP_ERR_NOT_FOUND && !(browser && found==ESP_OK && device_origin(origin)))
        return deny_access(req,"403 Forbidden");

    // A supplied Authorization header always selects the Bearer path, even
    // when it is empty, invalid or too long for the buffer.
    found=httpd_req_get_hdr_value_str(req,"Authorization",auth,sizeof auth);
    if (browser && found==ESP_ERR_NOT_FOUND) {
        char cookie[2];
        if (httpd_req_get_hdr_value_str(req,"Cookie",cookie,sizeof cookie)!=ESP_ERR_NOT_FOUND) {
            const char *error=owner_denial(req);
            return error ? deny_access(req,error) : ACCESS_OWNER;
        }
    }
    bool accepted=verify_agent_header(found,auth);
    mbedtls_platform_zeroize(auth,sizeof auth);
    if (accepted) return ACCESS_AGENT;
    httpd_resp_set_hdr(req,"WWW-Authenticate","Bearer");
    return deny_access(req,"401 Unauthorized");
}

static bool headers_allowed(httpd_req_t *req) {
    char value[192];
    if (httpd_req_get_hdr_value_str(req, "MCP-Protocol-Version", value, sizeof value) != ESP_ERR_NOT_FOUND) {
        if (httpd_req_get_hdr_value_str(req, "MCP-Protocol-Version", value, sizeof value) != ESP_OK || !mcp_version_supported(value)) {
            status(req, "400 Bad Request", true);
            return false;
        }
    }
    if (httpd_req_get_hdr_value_str(req, "Content-Type", value, sizeof value) != ESP_OK ||
        !mcp_media_contains(value, "application/json") || strchr(value, ',')) {
        status(req, "415 Unsupported Media Type", true);
        return false;
    }
    if (httpd_req_get_hdr_value_str(req, "Accept", value, sizeof value) != ESP_OK ||
        !mcp_media_contains(value, "application/json") || !mcp_media_contains(value, "text/event-stream")) {
        status(req, "406 Not Acceptable", true);
        return false;
    }
    return true;
}

static bool call_tool(const char *name, cJSON *args, char *out, size_t cap, void *ctx) {
    (void)ctx;
    if (!strcmp(name,"kubik_storage_status")) { sd_card_info(out,cap); return true; }
    if (!strcmp(name, "kubik_get_status")) {
        char fields[200];
        device_status_fields(fields, sizeof fields);
        snprintf(out, cap, "{%s,\"device\":\"%s\",\"mode\":\"standalone\",\"heap\":%u,\"heap_min\":%u,\"largest\":%u,\"heap_before_server\":%u,\"heap_after_server\":%u,\"stack_min_bytes\":%u,\"uptime_ms\":%lld,\"wifi\":%s,\"rssi\":%d}",
                 fields, g_device_id, (unsigned)esp_get_free_heap_size(), (unsigned)esp_get_minimum_free_heap_size(),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                 (unsigned)heap_before, (unsigned)heap_after, (unsigned)uxTaskGetStackHighWaterMark(NULL),
                 (long long)(esp_timer_get_time() / 1000), wifi_sta_connected() ? "true" : "false",
                 wifi_signal());
        return true;
    }
    const char *type = NULL;
    if (!strcmp(name, "kubik_animate")) type = "mascot.animate";
    else if (!strcmp(name, "kubik_cancel")) {
        // With an id this cancels an animation; without arguments it cancels voice.
        const cJSON *id = cJSON_GetObjectItemCaseSensitive(args, "id");
        if (!id) return device_command(name, args, out, cap);
        type = "mascot.cancel";
    }
    else if (!strcmp(name, "kubik_capabilities")) type = "mascot.capabilities";
    else if (!strcmp(name, "kubik_animation_status")) type = "mascot.status";
    if (!type) return device_command(name, args, out, cap);
    mascot_api_command(args, type, 0, out, cap);
    if (!strcmp(type, "mascot.animate")) return strstr(out, "\"status\":\"queued\"") != NULL;
    if (!strcmp(type, "mascot.cancel")) return strstr(out, "\"status\":\"cancel_requested\"") != NULL;
    return true;
}

static char *read_body(httpd_req_t *req) {
    char *buf = malloc(req->content_len + 1);
    if (!buf) { status(req, "500 Internal Server Error", true); return NULL; }
    size_t off = 0;
    int64_t deadline = esp_timer_get_time() + REQUEST_DEADLINE_US;
    while (off < req->content_len) {
        if (esp_timer_get_time() >= deadline) break;
        int n = httpd_req_recv(req, buf + off, req->content_len - off);
        if (n <= 0) break;
        off += n;
    }
    if (off != req->content_len || esp_timer_get_time() > deadline) {
        mbedtls_platform_zeroize(buf,off);
        free(buf);
        status(req, "408 Request Timeout", true);
        return NULL;
    }
    buf[off] = 0;
    return buf;
}

static esp_err_t post(httpd_req_t *req) {
    if (!access_allowed(req, false) || !headers_allowed(req)) return ESP_FAIL;
    if (!req->content_len) return status(req, "400 Bad Request", true);
    if (req->content_len > MCP_MAX_BODY) return status(req, "413 Payload Too Large", true);
    int64_t start = esp_timer_get_time();
    char *body = read_body(req);
    if (!body) return ESP_FAIL;
    mcp_reply_t reply = mcp_rpc_process(body, req->content_len, call_tool, NULL);
    mbedtls_platform_zeroize(body,req->content_len);
    free(body);
    if (!reply.body) return status(req, reply.status == 202 ? "202 Accepted" :
                                  reply.status == 400 ? "400 Bad Request" : "500 Internal Server Error", reply.status != 202);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    if (reply.status == 400) httpd_resp_set_status(req, "400 Bad Request");
    esp_err_t err = httpd_resp_sendstr(req, reply.body);
    cJSON_free(reply.body);
    ESP_LOGD(TAG, "phase=request status=%d elapsed_us=%lld", reply.status, (long long)(esp_timer_get_time() - start));
    return err;
}

static esp_err_t other(httpd_req_t *req) {
    if (!access_allowed(req, false)) return ESP_FAIL;
    httpd_resp_set_hdr(req, "Allow", "POST");
    return status(req, "405 Method Not Allowed", true);
}

static esp_err_t dashboard(httpd_req_t *req) {
    extern const char page[] __asm__("_binary_dashboard_html_start");
    extern const char styles[] __asm__("_binary_dashboard_css_start");
    extern const char app[] __asm__("_binary_dashboard_js_start");
    extern const char script[] __asm__("_binary_phrases_js_start");
    if (req->user_ctx) {
        bool css=!strcmp(req->user_ctx,"css");
        httpd_resp_set_type(req,css ? "text/css" : "application/javascript");
        httpd_resp_set_hdr(req,"Cache-Control","no-store");
        return httpd_resp_sendstr(req,css ? styles : !strcmp(req->user_ctx,"app") ? app : script);
    }
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Content-Security-Policy",
        "default-src 'none'; script-src 'self'; style-src 'self' 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'; form-action 'none'");
    return httpd_resp_sendstr(req, page);
}

static cJSON *rest_args(httpd_req_t *req) {
    char media[96];
    if (httpd_req_get_hdr_value_str(req, "Content-Type", media, sizeof media) != ESP_OK ||
        !mcp_media_contains(media, "application/json") || strchr(media, ',')) {
        status(req, "415 Unsupported Media Type", true);
        return NULL;
    }
    if (!req->content_len || req->content_len > MCP_MAX_BODY) {
        status(req, req->content_len ? "413 Payload Too Large" : "400 Bad Request", true);
        return NULL;
    }
    char *body = read_body(req);
    if (!body) return NULL;
    cJSON *args = mcp_json_valid(body, req->content_len) ? cJSON_Parse(body) : NULL;
    mbedtls_platform_zeroize(body,req->content_len);
    free(body);
    if (cJSON_IsObject(args) && mcp_json_unique(args)) return args;
    cJSON_Delete(args);
    status(req, "400 Bad Request", true);
    return NULL;
}

#include "owner_http.h"

static esp_err_t rest(httpd_req_t *req) {
    if (!access_allowed(req, true)) return ESP_FAIL;
    const char *name = req->user_ctx;
    cJSON *args = NULL;
    if (req->method == HTTP_POST) {
        // Voice cancel posts with no body; an empty body means "no arguments".
        args = !req->content_len && !strcmp(name,"kubik_cancel") ? cJSON_CreateObject() : rest_args(req);
        if (!args) return ESP_FAIL;
    } else if (req->content_len) return status(req, "400 Bad Request", true);
    if (!mcp_tool_arguments_valid(name, args)) {
        cJSON_Delete(args);
        return status(req, "400 Bad Request", true);
    }
    char *result=calloc(1,MCP_RESULT_CAP);
    if (!result) { cJSON_Delete(args); return status(req,"503 Service Unavailable",true); }
    bool ok = call_tool(name, args, result, MCP_RESULT_CAP, NULL);
    cJSON_Delete(args);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    if (!ok) {
        if (!strcmp(name,"kubik_speak") || !strcmp(name,"kubik_say")) {
            int64_t age;
            const char *activity=voice_activity(&age);
            if (activity) snprintf(result,MCP_RESULT_CAP,
                "{\"error\":\"busy\",\"voice_state\":\"%s\",\"stuck_age_ms\":%lld}",
                activity,(long long)age);
        }
        httpd_resp_set_status(req, "409 Conflict");
    }
    esp_err_t sent=httpd_resp_sendstr(req,result);
    free(result);
    return sent;
}

static esp_err_t subscribe(httpd_req_t *req) {
    access_t access=access_allowed(req,true);
    if (!access) return ESP_FAIL;
    if (req->content_len) return status(req,"400 Bad Request",true);
    unsigned generation=access==ACCESS_OWNER ? atomic_load(&owner_generation) : atomic_load(&agent_generation);
    return push_subscribe(req,generation);
}

static esp_err_t voice_settings(httpd_req_t *req) {
    if (!access_allowed(req,true)) return ESP_FAIL;
    if (req->method==HTTP_POST) {
        cJSON *args=rest_args(req);
        if (!args) return ESP_FAIL;
        bool ok=voice_save(args);
        cJSON_Delete(args);
        if (!ok) return status(req,voice_busy() ? "409 Conflict" : "400 Bad Request",true);
    } else if (req->content_len) return status(req,"400 Bad Request",true);
    char *config=voice_public_config();
    if (!config) return status(req,"500 Internal Server Error",true);
    httpd_resp_set_type(req,"application/json");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    esp_err_t err=httpd_resp_sendstr(req,config);
    cJSON_free(config);
    return err;
}

static esp_err_t storage_action(httpd_req_t *req) {
    if (!access_allowed(req,true)) return ESP_FAIL;
    cJSON *args=rest_args(req);
    if (!args) return ESP_FAIL;
    int code=storage_command(req->user_ctx,args);
    cJSON_Delete(args);
    if (code==400) return status(req,"400 Bad Request",true);
    if (code==409) return status(req,"409 Conflict",true);
    if (code>=500) return status(req,"503 Service Unavailable",true);
    char out[448];
    sd_card_info(out,sizeof out);
    if (code==202) httpd_resp_set_status(req,"202 Accepted");
    httpd_resp_set_type(req,"application/json");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    return httpd_resp_sendstr(req,out);
}

static esp_err_t reboot(httpd_req_t *req) {
    if (!access_allowed(req,true)) return ESP_FAIL;
    cJSON *args=rest_args(req);
    if (!args) return ESP_FAIL;
    bool confirmed=cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(args,"confirm")) && !args->child->next;
    cJSON_Delete(args);
    if (!confirmed) return status(req,"400 Bad Request",true);
    if (voice_busy() || device_speech_busy() || storage_bus_requested() || agent_pending())
        return status(req,"409 Conflict",true);
    httpd_resp_set_type(req,"application/json");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    esp_err_t sent=httpd_resp_sendstr(req,"{\"rebooting\":true}");
    if (sent==ESP_OK) app_post(EV_BOOT_LONG,1,0);
    return sent;
}

static const httpd_uri_t routes[] = {
    {.uri="/dashboard.css",.method=HTTP_GET,.handler=dashboard,.user_ctx="css"},
    {.uri="/dashboard.js",.method=HTTP_GET,.handler=dashboard,.user_ctx="app"},
    {.uri="/phrases.js",.method=HTTP_GET,.handler=dashboard,.user_ctx="js"},
    {.uri="/api/v1/owner/phrases",.method=HTTP_GET,.handler=owner_phrases},
    {.uri="/api/v1/owner/phrases",.method=HTTP_POST,.handler=owner_phrases},
    {.uri="/api/v1/owner/token",.method=HTTP_POST,.handler=owner_token},
    {.uri="/api/v1/owner/password",.method=HTTP_POST,.handler=owner_password},
    {.uri="/api/v1/owner/logout",.method=HTTP_POST,.handler=owner_logout},
    {.uri="/api/v1/owner/session",.method=HTTP_GET,.handler=owner_session_status},
    {.uri="/api/v1/owner/session",.method=HTTP_POST,.handler=owner_session_status},
    {.uri="/api/v1/owner/login",.method=HTTP_POST,.handler=owner_login},
    {.uri="/api/v1/owner/pair/status",.method=HTTP_GET,.handler=owner_pair_status},
    {.uri="/api/v1/reboot",.method=HTTP_POST,.handler=reboot},
    {.uri="/api/v1/storage",.method=HTTP_GET,.handler=rest,.user_ctx="kubik_storage_status"},
    {.uri="/api/v1/storage/settings",.method=HTTP_POST,.handler=storage_action,.user_ctx="settings"},
    {.uri="/api/v1/storage/test",.method=HTTP_POST,.handler=storage_action,.user_ctx="test"},
    {.uri="/api/v1/storage/cleanup",.method=HTTP_POST,.handler=storage_action,.user_ctx="cleanup"},
    {.uri="/api/v1/storage/unmount",.method=HTTP_POST,.handler=storage_action,.user_ctx="unmount"},
    {.uri="/api/v1/storage/rescan",.method=HTTP_POST,.handler=storage_action,.user_ctx="rescan"},
    {.uri="/api/v1/agent/status", .method=HTTP_POST, .handler=rest, .user_ctx="kubik_set_status"},
    {.uri="/api/v1/agent/status", .method=HTTP_GET, .handler=rest, .user_ctx="kubik_agent_status"},
    {.uri="/api/v1/speak", .method=HTTP_POST, .handler=rest, .user_ctx="kubik_speak"},
    {.uri="/api/v1/messages/next", .method=HTTP_GET, .handler=rest, .user_ctx="kubik_next_message"},
    {.uri="/api/v1/messages/ack", .method=HTTP_POST, .handler=rest, .user_ctx="kubik_ack_message"},
    {.uri="/api/v1/events/stream", .method=HTTP_GET, .handler=subscribe},
    {.uri="/api/v1/voice", .method=HTTP_GET, .handler=voice_settings},
    {.uri="/api/v1/voice", .method=HTTP_POST, .handler=voice_settings},
    {.uri="/api/v1/voice/status", .method=HTTP_GET, .handler=rest, .user_ctx="kubik_voice_status"},
    {.uri="/api/v1/say", .method=HTTP_POST, .handler=rest, .user_ctx="kubik_say"},
    {.uri="/", .method=HTTP_GET, .handler=dashboard},
    {.uri="/mcp", .method=HTTP_POST, .handler=post},
    {.uri="/mcp", .method=HTTP_GET, .handler=other},
    {.uri="/mcp", .method=HTTP_DELETE, .handler=other},
    {.uri="/api/v1/status", .method=HTTP_GET, .handler=rest, .user_ctx="kubik_get_status"},
    {.uri="/api/v1/capabilities", .method=HTTP_GET, .handler=rest, .user_ctx="kubik_capabilities"},
    {.uri="/api/v1/animation", .method=HTTP_GET, .handler=rest, .user_ctx="kubik_animation_status"},
    {.uri="/api/v1/events", .method=HTTP_GET, .handler=rest, .user_ctx="kubik_events"},
    {.uri="/api/v1/animate", .method=HTTP_POST, .handler=rest, .user_ctx="kubik_animate"},
    {.uri="/api/v1/cancel", .method=HTTP_POST, .handler=rest, .user_ctx="kubik_cancel"},
    {.uri="/api/v1/card", .method=HTTP_POST, .handler=rest, .user_ctx="kubik_card"},
    {.uri="/api/v1/speech", .method=HTTP_POST, .handler=rest, .user_ctx="kubik_speech"},
    {.uri="/api/v1/settings", .method=HTTP_POST, .handler=rest, .user_ctx="kubik_settings"},
    {.uri="/api/v1/screen", .method=HTTP_POST, .handler=rest, .user_ctx="kubik_screen"},
};

// App task only. Drain the HTTP server before erasing preferences so an
// already accepted configuration write cannot restore them after the reset.
static bool paused;
bool standalone_mcp_pause(bool value) {
    paused=value;
    if (paused) atomic_store(&listening,false);
    return !server && !push_active();
}

static bool station_ready(void) {
    return wifi_sta_connected() && !wifi_ap_active() && !s_setup;
}

static void start_http_server(void) {
    if (server || esp_timer_get_time() < retry_at) return;
    retry_at = esp_timer_get_time() + 10000000;
    heap_before = esp_get_free_heap_size();
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = PORT;
    cfg.ctrl_port = 32771;
    cfg.stack_size = 6144;
    cfg.max_open_sockets = 3;
    cfg.max_uri_handlers = sizeof routes / sizeof *routes;
    cfg.recv_wait_timeout = 1;
    cfg.send_wait_timeout = 3;
    cfg.lru_purge_enable = true;
    if (httpd_start(&server, &cfg) != ESP_OK) { server = NULL; return; }
    for (unsigned i = 0; i < cfg.max_uri_handlers; i++) {
        if (httpd_register_uri_handler(server, &routes[i]) == ESP_OK) continue;
        httpd_stop(server);
        server = NULL;
        return;
    }
    heap_after = esp_get_free_heap_size();
    atomic_store(&listening, true);
    ESP_LOGI(TAG, "phase=start port=%d heap_before=%u heap_after=%u", PORT, (unsigned)heap_before, (unsigned)heap_after);
}

void standalone_mcp_tick(void) {
    if (KUBIK_CHARACTER != CHARACTER_TESS) return;
    bool ready = !paused && station_ready();
    if (!ready || (server && !atomic_load(&listening))) {
        owner_pair_cancel();
        atomic_store(&listening, false);
        if (push_active()) return;
        if (server && httpd_stop(server)==ESP_OK) { server = NULL; owner_revoke(); }
        return;
    }
    start_http_server();
}
