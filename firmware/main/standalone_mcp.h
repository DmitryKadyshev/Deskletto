#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "cJSON.h"
void standalone_mcp_load(void);
bool standalone_mcp_enabled(void);
bool standalone_web_ready(void);
bool standalone_stream_allowed(unsigned generation);
bool standalone_mcp_listening(void);
void standalone_mcp_tick(void);
bool standalone_mcp_pause(bool paused);
void standalone_mcp_config(cJSON *j,char *reply,size_t cap);
