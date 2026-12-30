/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef FA18_WORLD_H
#define FA18_WORLD_H

#include "image.h"
#include "mission.h"
#include "tdg.h"
#include "terrain.h"

#include <stddef.h>
#include <stdint.h>

typedef struct {
    char name[32];    /* filename stem from NCAPE.FAM */
    TdgMesh mesh;
    Image *textures;
    int valid;        /* 1 if mesh loaded and has faces */
    int is_runway;    /* 1 if NCAPE.FAM kind == 1 (runway/airfield slab) */
} WorldModel;

typedef struct {
    int model_idx;
    float x, y, z;    /* local patch coordinates (centered at patch center) */
    float rot[3];     /* Euler angles in radians (u16 * 2*pi/65536) */
    int anim_kind;    /* 0 = static, 1 = flight, 2 = mobile unit */
    int anim_idx;     /* index into mission->flights or mission->units */
    int focus_idx;    /* index into WorldScene.focuses, or -1 */
    float form_right, form_up, form_back; /* local formation offset */
    int parent_idx;   /* -1 for root instances, else parent WorldInstance index */
    float attach_x, attach_y, attach_z;
    float attach_rot[9]; /* row-major 3x3 socket orientation */
    int has_attach_rot;
    float mat[9];     /* column-major 3x3 world rotation when has_mat is set */
    int has_mat;
} WorldInstance;

typedef struct {
    float x0, y0, z0;
    float x1, y1, z1;
    float r, g, b;
} WorldLine;

typedef struct {
    char label[64];
    float x, y, z, extent;
    float wx, wz;     /* absolute world coordinates for patch recentering */
    float yaw;        /* entity heading (radians, -Z forward) for chase camera */
} WorldFocus;

typedef struct {
    WorldModel *models;
    int nmodels;
    WorldInstance *instances;
    int ninstances;
    WorldLine *lines;
    int nlines;
    WorldFocus *focuses;
    int nfocuses;
    int has_focus;
    float focus_x, focus_y, focus_z, focus_extent;
} WorldScene;

/* Loads NCAPE.FAM and NCAPE.INS next to smp_path, keeps all concrete
   instances inside the loaded terrain patch bounds, flattens terrain
   corners under kind==1 runway/airfield slabs, and loads their .3dg
   meshes (and textures) from Ncape/OBJECTS/. Returns 0 on success. */
int world_load_for_patch(const char *smp_path, TerrainPatch *patch,
                         WorldScene *out, char *err, size_t err_size);
/* Places lead + wingmen aircraft .3dg models for each mission flight over the
   loaded terrain patch (using waypoint 0/1 heading when available). */
int world_add_mission(WorldScene *scene, const Mission *mission,
                      const TerrainPatch *patch, const char *smp_path);
/* Advances animated flights and mobile units along their SMF routes. */
void world_update_mission(WorldScene *scene, const Mission *mission,
                          const TerrainPatch *patch, float sim_time_sec);
void world_free(WorldScene *scene);

#endif
