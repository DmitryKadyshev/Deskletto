#pragma once

#include "render.h"

extern float s_extent[R_MAX_PRIMS];
extern uint32_t image_us, shapes_us, glass_us;

uint32_t render_raster_prepare(scene_t *s, bool swap);
void render_raster_window(const scene_t *s, uint16_t *buf, int x0, int x1, int y0, int y1);
void render_raster_get_timings(render_state_t *st);
void render_dots_prepare(const scene_t *s);
void render_raster_dots(const scene_t *s, uint16_t *buf, int x0, int x1, int y0, int y1);
void render_raster_primitive(const scene_t *s, const prim_t *p, uint16_t *buf, int x0, int width, int y0, int y1);
