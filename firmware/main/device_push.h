#pragma once
#include "esp_http_server.h"
#include <stdbool.h>
esp_err_t push_subscribe(httpd_req_t *req,unsigned generation);
bool push_active(void);
