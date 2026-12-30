/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef FA18_TERRAIN_H
#define FA18_TERRAIN_H

#include "image.h"

#include <stddef.h>
#include <stdint.h>

/* A square patch of NCAPE.SMP terrain (grid_w * grid_h vertices),
   paired with the 32x32 tiles from NCAPE.TIL repacked into a 32x33
   RGBA atlas (1024x1056). */
typedef struct {
    int size;        /* cells per side (e.g. 128) */
    int origin_x;    /* top-left cell X in the 2880x2880 SMP grid */
    int origin_y;    /* top-left cell Y in the 2880x2880 SMP grid */
    int grid_w;      /* SMP width (2880) */
    int grid_h;      /* SMP height (2880) */
    float cell_size; /* world units per cell (285.61328) */
    int16_t *height; /* size * size vertex elevations */
    uint16_t *tile;  /* size * size tile indices into NCAPE.TIL */
    uint8_t *attr;   /* size * size attribute/flag bytes (+0x00) */
    uint8_t *shade;  /* size * size baked slope-shade bytes (+0x01, 0xe0=flat) */
    uint16_t *roads; /* size * size 4x4 sub-cell LSB row-major masks from .RDU */
    Image atlas;     /* 1024 x 1056 RGBA8 (32 cols x 33 rows of 32x32 tiles) */
    int outer_size;      /* coarse horizon grid vertices per side */
    int outer_stride;    /* SMP cells per outer vertex */
    int outer_ox;        /* top-left SMP cell X */
    int outer_oy;        /* top-left SMP cell Y */
    int16_t *outer_h;    /* outer_size * outer_size elevations */
    uint8_t *outer_rgb;  /* outer_size * outer_size * 3 vertex colors */
} TerrainPatch;

/* Loads a size x size patch centered on (cx, cy) from smp_path, looking for
   the matching .til file and LANDPAL.PCX in the same directory.
   Returns 0 on success. */
int terrain_load_patch(const char *smp_path, int cx, int cy, int size,
                       TerrainPatch *out, char *err, size_t err_size);
void terrain_free(TerrainPatch *t);

#endif
