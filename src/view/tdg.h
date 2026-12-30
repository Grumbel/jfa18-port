/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef FA18_TDG_H
#define FA18_TDG_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    float x, y, z;
} TdgVec;

/* One corner of a face. u and v are present on textured faces.
   When has_n is 1, nx, ny, nz is the section-C normal the draw path
   hands to lighting. Otherwise the viewer uses the polygon normal.
   When has_rgb is 1, r, g, b is the corner color. 0xf00 sets it. */
typedef struct {
    uint16_t vertex;
    uint8_t has_n;
    uint8_t has_rgb;
    float u, v;
    float nx, ny, nz;
    float r, g, b;
} TdgCorner;

typedef struct {
    uint16_t kind; /* 0x301 and 0x8001 carry a normal per corner.
                      0x300 and 0x8000 carry one normal for the face.
                      0xf00 carries a color per corner and no stored normal. */
    uint16_t tex;      /* index into textures, or 0xffff */
    uint8_t has_color; /* 1 if color_idx holds an OBJPAL.PCX index (0x300/0x301) */
    uint8_t color_idx;
    int8_t spin_idx;   /* -1 static, else index into TdgMesh.spinners */
    uint32_t first;
    uint16_t count;
} TdgFace;

typedef struct {
    uint16_t v0, v1;
    uint8_t color_idx;
    int8_t spin_idx;   /* -1 static, else index into TdgMesh.spinners */
    float r, g, b;
} TdgLine;

typedef struct {
    uint16_t v;
    uint8_t color_idx;
    float r, g, b;
} TdgPoint;

typedef struct {
    uint16_t slot;
    uint16_t flags;
    float x, y, z;
    float m[9];
} TdgSocket;

typedef struct {
    uint16_t slot;
    float x, y, z;     /* model-space rotation pivot around +Y */
} TdgSpinner;

typedef struct {
    float radius;
    uint16_t flags; /* low word of the dword at file offset 0x10 */
    TdgVec *verts;
    uint32_t nverts;
    uint32_t src_nverts; /* file vertices; later entries are 0x40000 copies */
    char (*textures)[32];
    uint32_t ntex;
    TdgFace *faces;
    uint32_t nfaces;
    TdgCorner *corners;
    uint32_t ncorners;
    TdgLine *lines;
    uint32_t nlines;
    TdgPoint *points;
    uint32_t npoints;
    TdgSocket *sockets;
    uint32_t nsockets;
    TdgSpinner spinners[8];
    uint32_t nspinners;
    uint32_t dropped; /* faces rejected because an index was out of range */
} TdgMesh;

/* Returns 0 on success. On failure err receives a short reason. */
int tdg_load(const uint8_t *bytes, size_t size, TdgMesh *mesh, char *err, size_t err_size);
/* Loads a .3dg with an optional 256-entry anim_state array matching
   draw_ctx+0x108 (0..255 explicit, <0 leaves that slot at neutral pose). */
int tdg_load_state(const uint8_t *bytes, size_t size, const int16_t *anim_state,
                   TdgMesh *mesh, char *err, size_t err_size);
/* Applies a 256-entry RGB palette (OBJPAL.PCX) to 0x300/0x301 plain faces. */
void tdg_apply_palette(TdgMesh *mesh, const uint8_t pal[768]);
void tdg_free(TdgMesh *mesh);

#endif
