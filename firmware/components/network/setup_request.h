#pragma once
#include "cJSON.h"
#include "esp_http_server.h"

const char *setup_validate_credentials(const char *ssid, const char *password);
cJSON *setup_read_request(httpd_req_t *request);
