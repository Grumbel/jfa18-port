/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef FA18_GLVIEW_H
#define FA18_GLVIEW_H

#include "image.h"
#include "tdg.h"
#include "terrain.h"
#include "world.h"

#include <stddef.h>

typedef struct GlView GlView;

/* An OpenGL 3.3 core context must already be current. */
GlView *gl_create(char *err, size_t err_size);
void gl_destroy(GlView *view);

/* 0 on success. Draws land in this framebuffer, then blit to the window. */
int gl_resize(GlView *view, int width, int height, char *err, size_t err_size);

void gl_set_mesh(GlView *view, const TdgMesh *mesh, const Image *textures);
/* Adds a rigidly attached sub-model (e.g. a .LOT weapon at a 0x70000 socket)
   to the currently loaded standalone mesh. */
void gl_add_attachment(GlView *view, const TdgMesh *mesh, const Image *textures,
                       float x, float y, float z, const float m_row[9]);
void gl_set_terrain(GlView *view, const TerrainPatch *terrain, const WorldScene *world);
/* Updates instance transforms in-place after world_update_mission(). */
void gl_update_instances(GlView *view, const WorldScene *world);
/* Sets simulation time (seconds) for continuous 0x30000 spinners. */
void gl_set_sim_time(GlView *view, float sim_time_sec);
/* Sets mission time-of-day (HH:MM) and weather (0 clear .. 4 storm) for sky/fog/lighting. */
void gl_set_atmosphere(GlView *view, int has_env, int hour, int min, int weather);
/* Overrides sky/fog horizon and zenith RGB (e.g. sampled from SKYPAL/OVERCAST/STORMY.PCX). */
void gl_set_sky_colors(GlView *view, const float horizon[3], const float zenith[3]);
void gl_set_focus(GlView *view, float x, float y, float z, float extent);
void gl_set_image(GlView *view, const Image *image);

/* which: bit 0 draws 0x8001 faces, bit 1 draws 0x300 faces.
   wire draws edges instead of filled triangles. */
void gl_draw(GlView *view, float yaw, float pitch, float zoom, int which, int wire);
/* Free-fly camera draw for terrain/mission scenes (eye at cam_x,y,z). */
void gl_draw_free(GlView *view, float cam_x, float cam_y, float cam_z,
                  float yaw, float pitch, float roll, int which, int wire);

typedef struct {
    char label[64];
    char loadout[32];
    float alt_ft;
    float speed_kts;
    float hdg_deg;
    float pitch_deg;
    float roll_deg;
    float sim_time;
    int is_air;
    int has_wp;
    int wp_idx, wp_total;
    float wp_dist_nm;
    float wp_brg_deg;
    int has_clock;
    int clock_h, clock_m, clock_s;
    char area_name[32];
    float area_dist_nm;
} HudData;

/* Loads a Cockpits .FNT BBF2 1-bpp bitmap font for the HUD overlay. */
int gl_load_hud_font(GlView *view, const char *fnt_path);
/* Draws a phosphor-green F/A-18E HUD overlay on top of the current FBO. */
void gl_draw_hud(GlView *view, const HudData *hud);

/* Top row first, tightly packed RGB. The buffer is width * height * 3. */
int gl_read_rgb(const GlView *view, uint8_t *rgb);
void gl_present(const GlView *view, int window_w, int window_h);

#endif
