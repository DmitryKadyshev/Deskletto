#pragma once
#include <stdint.h>
typedef struct {
    int active, emotion, action, gaze, progress;
    int agent_status; // Index in the MCP status list, zero for idle or an animation.
    float phase;
    char text[97];
} mascot_overlay_t;
