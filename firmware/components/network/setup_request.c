#include "setup_request.h"
#include "setup_json.h"
#include "mbedtls/platform_util.h"
#include <string.h>

const char *setup_validate_credentials(const char *ssid, const char *password) {
    if (!ssid || !ssid[0] || strlen(ssid) > 32) return "ssid";
    if (password && (strlen(password) > 64 || (password[0] && strlen(password) < 8))) return "password_format";
    return NULL;
}

cJSON *setup_read_request(httpd_req_t *request) {
    char body[512] = {0};
    if (request->content_len <= 0 || request->content_len >= (int)sizeof body) return NULL;
    int received = 0;
    while (received < request->content_len) {
        int count = httpd_req_recv(request, body + received, request->content_len - received);
        if (count <= 0) { mbedtls_platform_zeroize(body, sizeof body); return NULL; }
        received += count;
    }
    cJSON *object = setup_json_parse(body, received);
    mbedtls_platform_zeroize(body, sizeof body); return object;
}
