/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef FA18_TDG_H
#define FA18_TDG_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    float x, y, z;
} TdgVec;

/* One corner of a face. u and v are present for 0x8001 faces. */
typedef struct {
    uint16_t vertex;
    float u, v;
} TdgCorner;

typedef struct {
    uint16_t kind; /* 0x300 has no UVs. 0x8001 carries UVs and a texture slot. */
    uint16_t tex;  /* index into textures, or 0xffff */
    uint32_t first;
    uint16_t count;
} TdgFace;

typedef struct {
    float radius;
    uint16_t flags; /* low word of the dword at file offset 0x10 */
    TdgVec *verts;
    uint32_t nverts;
    char (*textures)[32];
    uint32_t ntex;
    TdgFace *faces;
    uint32_t nfaces;
    TdgCorner *corners;
    uint32_t ncorners;
    uint32_t dropped; /* faces rejected because an index was out of range */
} TdgMesh;

/* Returns 0 on success. On failure err receives a short reason. */
int tdg_load(const uint8_t *bytes, size_t size, TdgMesh *mesh, char *err, size_t err_size);
void tdg_free(TdgMesh *mesh);

#endif
