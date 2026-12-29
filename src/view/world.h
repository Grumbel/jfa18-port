/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef FA18_WORLD_H
#define FA18_WORLD_H

#include "image.h"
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
} WorldInstance;

typedef struct {
    WorldModel *models;
    int nmodels;
    WorldInstance *instances;
    int ninstances;
} WorldScene;

/* Loads NCAPE.FAM and NCAPE.INS next to smp_path, keeps all concrete
   instances inside the loaded terrain patch bounds, flattens terrain
   corners under kind==1 runway/airfield slabs, and loads their .3dg
   meshes (and textures) from Ncape/OBJECTS/. Returns 0 on success. */
int world_load_for_patch(const char *smp_path, TerrainPatch *patch,
                         WorldScene *out, char *err, size_t err_size);
void world_free(WorldScene *scene);

#endif
