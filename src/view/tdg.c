/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */

/* Jane's F/A-18 .3DG meshes.
   The layout is the one walked by F18.exe at 0x5aaa50 (header) and
   0x5aae10 / 0x5ab160 (the chunk stream after the vertex block).
   docs/assets.md records what this reader understands and what it skips. */

#include "tdg.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t ru16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t ru32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static float rf32(const uint8_t *p) {
    float v;
    memcpy(&v, p, 4);
    return v;
}

static void set_err(char *err, size_t n, const char *msg) {
    if (err && n) {
        snprintf(err, n, "%s", msg);
    }
}

/* One 0x40000 rest placement: v' = pivot + M * v, row-major M. */
typedef struct {
    float m[9];
    float x, y, z;
} Xform;

typedef struct {
    const uint8_t *b;
    size_t n;
    uint16_t stored;
    const uint32_t *table;
    uint32_t ntable;
    TdgVec *verts;
    uint32_t nverts;
    uint32_t capverts;
    uint32_t src_nverts; /* vertices stored in the file, before placements */
    uint32_t ntex;
    TdgFace *faces;
    uint32_t nfaces, capfaces;
    TdgCorner *corners;
    uint32_t ncorners, capcorners;
    TdgLine *lines;
    uint32_t nlines, caplines;
    TdgPoint *points;
    uint32_t npoints, cappoints;
    TdgSocket *sockets;
    uint32_t nsockets, capsockets;
    uint32_t *seen;
    uint32_t seen_mask; /* capacity - 1, capacity is a power of two */
    uint32_t seenn;
    Xform xform[8];
    int nxform;
    const uint8_t *normals; /* section C, 16 bytes each */
    uint32_t nnormals;
    const uint8_t *drecs; /* section D, 8 bytes each */
    uint32_t ndrecs;
    float *acolors; /* section A, three floats, loader expansion applied */
    uint32_t nacolors;
    const int16_t *anim_state; /* optional 256-entry state (<0 = neutral) */
    TdgSpinner spinners[8];
    uint32_t nspinners;
    int cur_spin;
    uint32_t dropped;
    int failed;
} Parse;

static int seen_grow(Parse *p) {
    uint32_t cap = p->seen ? (p->seen_mask + 1) * 2 : 1024;
    uint32_t *next = malloc((size_t)cap * sizeof *next);
    uint32_t i;
    if (!next) {
        return -1;
    }
    for (i = 0; i < cap; i++) {
        next[i] = 0xffffffffu;
    }
    if (p->seen) {
        uint32_t old = p->seen_mask + 1;
        for (i = 0; i < old; i++) {
            uint32_t key = p->seen[i];
            uint32_t slot;
            if (key == 0xffffffffu) {
                continue;
            }
            slot = key & (cap - 1);
            while (next[slot] != 0xffffffffu) {
                slot = (slot + 1) & (cap - 1);
            }
            next[slot] = key;
        }
        free(p->seen);
    }
    p->seen = next;
    p->seen_mask = cap - 1;
    return 0;
}

/* Returns 1 if this offset is new, 0 if it was already visited, -1 on OOM. */
static int seen_add(Parse *p, uint32_t off) {
    uint32_t slot;
    if (!p->seen || p->seenn * 2 > p->seen_mask) {
        if (seen_grow(p)) {
            return -1;
        }
    }
    slot = off & p->seen_mask;
    for (;;) {
        if (p->seen[slot] == 0xffffffffu) {
            p->seen[slot] = off;
            p->seenn++;
            return 1;
        }
        if (p->seen[slot] == off) {
            return 0;
        }
        slot = (slot + 1) & p->seen_mask;
    }
}

static int add_face(Parse *p, uint16_t kind, uint16_t tex, int color_idx,
                    const TdgCorner *corners, uint16_t count) {
    TdgFace *f;
    uint32_t i;
    if (count < 3) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        if (corners[i].vertex >= p->nverts) {
            p->dropped++;
            return 0;
        }
    }
    if (p->nfaces + 1 > p->capfaces) {
        uint32_t cap = p->capfaces ? p->capfaces * 2 : 256;
        TdgFace *grown = realloc(p->faces, (size_t)cap * sizeof *grown);
        if (!grown) {
            return -1;
        }
        p->faces = grown;
        p->capfaces = cap;
    }
    if (p->ncorners + count > p->capcorners) {
        uint32_t cap = p->capcorners ? p->capcorners * 2 : 1024;
        TdgCorner *grown;
        while (cap < p->ncorners + count) {
            cap *= 2;
        }
        grown = realloc(p->corners, (size_t)cap * sizeof *grown);
        if (!grown) {
            return -1;
        }
        p->corners = grown;
        p->capcorners = cap;
    }
    f = &p->faces[p->nfaces++];
    f->kind = kind;
    f->tex = tex;
    f->has_color = (uint8_t)(color_idx >= 0 ? 1 : 0);
    f->color_idx = (uint8_t)(color_idx >= 0 ? (color_idx & 0xff) : 0);
    f->spin_idx = (int8_t)p->cur_spin;
    f->first = p->ncorners;
    f->count = count;
    memcpy(p->corners + p->ncorners, corners, (size_t)count * sizeof *corners);
    p->ncorners += count;
    return 0;
}

static int in_range(const Parse *p, uint32_t off, uint32_t len) {
    return off <= p->n && len <= p->n - off;
}

static uint32_t resolve(const Parse *p, uint32_t base, uint16_t val) {
    if (p->stored >= 0x8001 && (val & 0x8000)) {
        uint32_t idx = (uint32_t)(val & 0x7fff);
        if (idx >= p->ntable) {
            return 0xffffffffu;
        }
        return base + p->table[idx] * 4u;
    }
    return base + (uint32_t)val * 4u;
}

/* Payload size for a chunk whose type dword sits at typ_at.
   Returns 0 if the type is unknown or the payload would leave the file. */
static uint32_t payload_size(const Parse *p, uint32_t payload, uint32_t typ) {
    const uint8_t *b = p->b;
    if (typ == 0x100) {
        return 8;
    }
    if (typ == 0x200) {
        return 0x10u + (p->stored ? 4u : 0u);
    }
    if (typ == 0x300) {
        uint32_t cnt, odd;
        if (!in_range(p, payload + 0x0c, 1)) {
            return 0;
        }
        cnt = b[payload + 0x0c];
        odd = cnt & 1 ? cnt : cnt + 1;
        return 0x0eu + odd * 2u;
    }
    if (typ == 0x301 || typ == 0x400 || typ == 0x504 || typ == 0xf00) {
        if (!in_range(p, payload + 0x0a, 1)) {
            return 0;
        }
        return 0x0cu + (uint32_t)b[payload + 0x0a] * 4u;
    }
    if (typ == 0x8000) {
        uint32_t dl;
        if (!in_range(p, payload + 0x13, 1)) {
            return 0;
        }
        dl = b[payload + 0x13];
        return (dl * 5u + 0x0au + (dl & 1u)) * 2u;
    }
    if (typ == 0x8001) {
        if (!in_range(p, payload + 0x13, 1)) {
            return 0;
        }
        return 0x14u + (uint32_t)b[payload + 0x13] * 12u;
    }
    if (typ == 0x10000) {
        return 8;
    }
    if (typ == 0x20000 || typ == 0x50000) {
        return 0x0c;
    }
    if (typ == 0x30000 || typ == 0x80000) {
        return 0x1c;
    }
    if (typ == 0x40000) {
        return 0x38;
    }
    if (typ == 0x60000) {
        return 2;
    }
    if (typ == 0x70000) {
        return 0x2c;
    }
    if (typ == 0xd0000) {
        return 0x14;
    }
    if (typ == 0xe0000 || typ == 0xf0000) {
        return 4;
    }
    return 0;
}

static int walk(Parse *p, uint32_t start, int depth);

static int follow(Parse *p, uint32_t target, int depth) {
    if (target == 0xffffffffu || target >= p->n) {
        return 0;
    }
    return walk(p, target, depth + 1);
}

static void euler_from_u16(const uint16_t ang[3], double e[9]) {
    const double turn = 6.28318530717958647692 / 65536.0;
    double a0 = (double)ang[0] * turn;
    double a1 = (double)ang[1] * turn;
    double a2 = (double)ang[2] * turn;
    double sP = sin(a2), cP = cos(a2);
    double sQ = sin(a1), cQ = cos(a1);
    double sR = sin(a0), cR = cos(a0);
    e[0] = cP * cR + sR * sP * sQ;
    e[1] = sR * sQ * cP - cR * sP;
    e[2] = cQ * sR;
    e[3] = cQ * sP;
    e[4] = cQ * cP;
    e[5] = -sQ;
    e[6] = sP * sQ * cR - sR * cP;
    e[7] = cR * cP * sQ + sR * sP;
    e[8] = cQ * cR;
}

static void interp_angles(const uint8_t *payload, const int16_t *anim_state,
                          uint16_t out[3]) {
    static const uint32_t offs[3] = {0x08u, 0x0cu, 0x10u};
    static const uint16_t mbits[3] = {0x04u, 0x01u, 0x02u};
    uint16_t mode = ru16(payload + 4);
    uint16_t slot = ru16(payload + 6);
    float t = (anim_state && slot < 256u && anim_state[slot] >= 0)
              ? (float)anim_state[slot] * (1.f / 255.f) : -1.f;
    int i;
    for (i = 0; i < 3; i++) {
        uint16_t s = ru16(payload + offs[i]);
        uint16_t e = ru16(payload + offs[i] + 2u);
        if (t >= 0.f) {
            int32_t d = (int32_t)e - (int32_t)s;
            if (mode & mbits[i]) {
                d ^= (int32_t)0xffff0000u;
            }
            out[i] = (uint16_t)((int32_t)s + (int32_t)lrintf((float)d * t));
        } else if ((mode & mbits[i]) && s != 0 && (uint16_t)(s + e) == 0u) {
            out[i] = 0u;
        } else {
            out[i] = s;
        }
    }
}

/* Rest matrix of a 0x40000 node (handler 0x5af920): the stored 3x3 hinge
   frame S at +0x14 times Euler(a0, a1, a2). When anim_state is NULL,
   symmetric mode&7 pairs (e.g. +/-40 deg rudders, +/-45 deg ailerons)
   are centered at 0 deg (neutral flight pose, state = 128). */
static void rest_matrix(const uint8_t *payload, const int16_t *anim_state, float m[9]) {
    uint16_t ang[3];
    double e[9];
    float s[9];
    int i, r, c;
    interp_angles(payload, anim_state, ang);
    for (i = 0; i < 9; i++) {
        s[i] = rf32(payload + 0x14u + (uint32_t)i * 4u);
    }
    if (ang[0] == 0 && ang[1] == 0 && ang[2] == 0) {
        memcpy(m, s, sizeof s);
        return;
    }
    euler_from_u16(ang, e);
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            m[r * 3 + c] = (float)(s[r * 3] * e[c] +
                                   s[r * 3 + 1] * e[3 + c] +
                                   s[r * 3 + 2] * e[6 + c]);
        }
    }
}

/* 0 = wrote *out, 1 = skip this face, -1 = out of memory.
   With no 0x40000 ancestor the file index is kept. Otherwise the vertex
   is copied so the shared hull can keep the original. */
static int push_placed(Parse *p, uint16_t src, uint16_t *out) {
    float x, y, z;
    int i;
    if (p->nxform == 0) {
        *out = src;
        return 0;
    }
    if (src >= p->src_nverts) {
        p->dropped++;
        return 1;
    }
    x = p->verts[src].x;
    y = p->verts[src].y;
    z = p->verts[src].z;
    for (i = p->nxform - 1; i >= 0; i--) {
        const Xform *xf = &p->xform[i];
        float nx = xf->x + xf->m[0] * x + xf->m[1] * y + xf->m[2] * z;
        float ny = xf->y + xf->m[3] * x + xf->m[4] * y + xf->m[5] * z;
        float nz = xf->z + xf->m[6] * x + xf->m[7] * y + xf->m[8] * z;
        x = nx;
        y = ny;
        z = nz;
    }
    if (p->nverts >= 65535u) {
        p->dropped++;
        return 1;
    }
    if (p->nverts + 1 > p->capverts) {
        uint32_t cap = p->capverts ? p->capverts * 2 : 256;
        TdgVec *grown;
        while (cap < p->nverts + 1) {
            cap *= 2;
        }
        grown = realloc(p->verts, (size_t)cap * sizeof *grown);
        if (!grown) {
            return -1;
        }
        p->verts = grown;
        p->capverts = cap;
    }
    *out = (uint16_t)p->nverts;
    p->verts[p->nverts].x = x;
    p->verts[p->nverts].y = y;
    p->verts[p->nverts].z = z;
    p->nverts++;
    return 0;
}

/* Section D index -> section C xyz. 0x5b1bc0 reads byte 0 bit 0x08 as
   "do not use this record", the u16 at +4 as a vertex, and the u16 at +6
   as the normal. The light callbacks that consume it are not in the file.
   0 = wrote the normal, 1 = none. */
static int normal_from_d(const Parse *p, uint16_t di, float *x, float *y, float *z) {
    const uint8_t *d;
    uint16_t ni;
    float nx, ny, nz, len2;
    if (!p->drecs || di >= p->ndrecs) {
        return 1;
    }
    d = p->drecs + (uint32_t)di * 8u;
    if (d[0] & 0x08) {
        return 1;
    }
    ni = ru16(d + 6);
    if (ni >= p->nnormals) {
        return 1;
    }
    nx = rf32(p->normals + (uint32_t)ni * 16u);
    ny = rf32(p->normals + (uint32_t)ni * 16u + 4u);
    nz = rf32(p->normals + (uint32_t)ni * 16u + 8u);
    len2 = nx * nx + ny * ny + nz * nz;
    if (len2 < 1e-12f) {
        return 1;
    }
    *x = nx;
    *y = ny;
    *z = nz;
    return 0;
}

static void corner_clear(TdgCorner *c, uint16_t vertex, float u, float v) {
    c->vertex = vertex;
    c->has_n = 0;
    c->has_rgb = 0;
    c->u = u;
    c->v = v;
    c->nx = c->ny = c->nz = 0;
    c->r = c->g = c->b = 0;
}

/* Byte 12 == 0xff: the loader at 0x5aab00 writes byte15, byte14, byte13
   each times the double at 0x5f8c40 (1/255). Otherwise the three floats
   are already the color. */
static void section_a_rgb(const uint8_t *rec, float *r, float *g, float *b) {
    if (rec[12] == 0xff) {
        *r = (float)rec[15] * (1.f / 255.f);
        *g = (float)rec[14] * (1.f / 255.f);
        *b = (float)rec[13] * (1.f / 255.f);
    } else {
        *r = rf32(rec);
        *g = rf32(rec + 4);
        *b = rf32(rec + 8);
    }
}

static void corner_set_d(const Parse *p, TdgCorner *c, uint16_t di) {
    float x, y, z;
    if (normal_from_d(p, di, &x, &y, &z)) {
        return;
    }
    c->has_n = 1;
    c->nx = x;
    c->ny = y;
    c->nz = z;
}

/* 0 = corners rewritten, 1 = face skipped, -1 = out of memory.
   A stored normal is rotated by the same 0x40000 matrices as the
   position, without the pivot translation. */
static int place_corners(Parse *p, TdgCorner *corners, uint32_t count) {
    uint32_t i;
    for (i = 0; i < count; i++) {
        uint16_t placed;
        int rc, k;
        rc = push_placed(p, corners[i].vertex, &placed);
        if (rc) {
            return rc;
        }
        corners[i].vertex = placed;
        if (!corners[i].has_n || p->nxform == 0) {
            continue;
        }
        {
            float x = corners[i].nx, y = corners[i].ny, z = corners[i].nz;
            for (k = p->nxform - 1; k >= 0; k--) {
                const Xform *xf = &p->xform[k];
                float nx = xf->m[0] * x + xf->m[1] * y + xf->m[2] * z;
                float ny = xf->m[3] * x + xf->m[4] * y + xf->m[5] * z;
                float nz = xf->m[6] * x + xf->m[7] * y + xf->m[8] * z;
                x = nx;
                y = ny;
                z = nz;
            }
            corners[i].nx = x;
            corners[i].ny = y;
            corners[i].nz = z;
        }
    }
    return 0;
}

static int take_face_300(Parse *p, uint32_t payload) {
    uint32_t cnt, i, nslots;
    TdgCorner tmp[256];
    if (!in_range(p, payload + 0x0c, 1)) {
        return 0;
    }
    cnt = p->b[payload + 0x0c];
    if (cnt > 256) {
        p->dropped++;
        return 0;
    }
    nslots = cnt & 1 ? cnt : cnt + 1;
    if (!in_range(p, payload + 0x0e, nslots * 2)) {
        return 0;
    }
    for (i = 0; i < cnt; i++) {
        uint16_t v = ru16(p->b + payload + 0x0e + i * 2);
        if (v & 0x8000) {
            break;
        }
        corner_clear(&tmp[i], v, 0, 0);
    }
    /* Flag bit 0x01 skips the lighting lookup. Otherwise the u16 at
       +0x0a is one section-D index for the whole face (0x5abb4c). */
    if (i && !(p->b[payload] & 0x01) && in_range(p, payload + 0x0a, 2)) {
        uint16_t di = ru16(p->b + payload + 0x0a);
        uint32_t k;
        for (k = 0; k < i; k++) {
            corner_set_d(p, &tmp[k], di);
        }
    }
    {
        int rc = place_corners(p, tmp, i);
        if (rc) {
            return rc < 0 ? -1 : 0;
        }
    }
    return add_face(p, 0x300, 0xffff, (int)p->b[payload + 1], tmp, (uint16_t)i);
}

static int take_face_8001(Parse *p, uint32_t payload) {
    uint32_t cnt, i;
    uint16_t slot, tex;
    TdgCorner *tmp;
    int rc;
    if (!in_range(p, payload + 0x13, 1)) {
        return 0;
    }
    cnt = p->b[payload + 0x13];
    slot = p->b[payload + 0x12];
    tex = slot < p->ntex ? slot : 0xffff;
    if (cnt < 3) {
        return 0;
    }
    if (!in_range(p, payload + 0x14, cnt * 12)) {
        return 0;
    }
    tmp = malloc((size_t)cnt * sizeof *tmp);
    if (!tmp) {
        return -1;
    }
    for (i = 0; i < cnt; i++) {
        const uint8_t *c = p->b + payload + 0x14 + i * 12;
        corner_clear(&tmp[i], ru16(c), rf32(c + 4), rf32(c + 8));
        /* The second u16 is a section-D index. Both emit loops in
           0x5ace00 pass it to 0x5b1bc0. */
        corner_set_d(p, &tmp[i], ru16(c + 2));
    }
    rc = place_corners(p, tmp, cnt);
    if (rc == 0) {
        rc = add_face(p, 0x8001, tex, -1, tmp, (uint16_t)cnt);
    } else if (rc > 0) {
        rc = 0;
    }
    free(tmp);
    return rc;
}

/* Untextured polygon. Each corner is a vertex u16 and a section-D index.
   Flag bit 0x01 skips the lighting lookup (0x5ac344 / 0x5ac582). */
static int take_face_301(Parse *p, uint32_t payload) {
    uint32_t cnt, i;
    TdgCorner *tmp;
    int rc;
    if (!in_range(p, payload + 0x0a, 1)) {
        return 0;
    }
    cnt = p->b[payload + 0x0a];
    if (cnt < 3) {
        return 0;
    }
    if (!in_range(p, payload + 0x0c, cnt * 4u)) {
        return 0;
    }
    tmp = malloc((size_t)cnt * sizeof *tmp);
    if (!tmp) {
        return -1;
    }
    for (i = 0; i < cnt; i++) {
        const uint8_t *c = p->b + payload + 0x0c + i * 4u;
        corner_clear(&tmp[i], ru16(c), 0, 0);
        if (!(p->b[payload] & 0x01)) {
            corner_set_d(p, &tmp[i], ru16(c + 2));
        }
    }
    rc = place_corners(p, tmp, cnt);
    if (rc == 0) {
        rc = add_face(p, 0x301, 0xffff, (int)p->b[payload + 1], tmp, (uint16_t)cnt);
    } else if (rc > 0) {
        rc = 0;
    }
    free(tmp);
    return rc;
}

/* Textured polygon. Corners start at +0x14, ten bytes each: vertex, u, v.
   The byte at +0x12 is the texture slot. */
static int take_face_8000(Parse *p, uint32_t payload) {
    uint32_t cnt, i;
    uint16_t slot, tex;
    TdgCorner *tmp;
    int rc;
    if (!in_range(p, payload + 0x13, 1)) {
        return 0;
    }
    cnt = p->b[payload + 0x13];
    slot = p->b[payload + 0x12];
    tex = slot < p->ntex ? slot : 0xffff;
    if (cnt < 3) {
        return 0;
    }
    if (!in_range(p, payload + 0x14, cnt * 10u)) {
        return 0;
    }
    tmp = malloc((size_t)cnt * sizeof *tmp);
    if (!tmp) {
        return -1;
    }
    for (i = 0; i < cnt; i++) {
        const uint8_t *c = p->b + payload + 0x14 + i * 10u;
        corner_clear(&tmp[i], ru16(c), rf32(c + 2), rf32(c + 6));
    }
    /* Flag bit 0x01 skips lighting. Otherwise the u16 at +0x0e is one
       section-D index for the whole face (0x5ac9ac). Corners have no
       normal of their own. */
    if (!(p->b[payload] & 0x01) && in_range(p, payload + 0x0e, 2)) {
        uint16_t di = ru16(p->b + payload + 0x0e);
        for (i = 0; i < cnt; i++) {
            corner_set_d(p, &tmp[i], di);
        }
    }
    rc = place_corners(p, tmp, cnt);
    if (rc == 0) {
        rc = add_face(p, 0x8000, tex, -1, tmp, (uint16_t)cnt);
    } else if (rc > 0) {
        rc = 0;
    }
    free(tmp);
    return rc;
}

/* 0xf00 (0x5ad730). Flag bit 0x80 only widens a bounds box.
   Otherwise the record is an untextured polygon. Corners at +0x0c,
   four bytes each: a vertex and a scalar. The scalar is multiplied by
   the float at 0x5f8a34 (1/255). These files set flag 0x02 on every
   drawn record, which blends s * sectionA + (1 - s) * white. Byte +1
   indexes section A. There is no section-D normal. A record with flag
   bit 0x20 would be skipped while bit 0 of the mode dword is set.
   None of these files set that bit, so the polygon is drawn. */
static int take_face_f00(Parse *p, uint32_t payload, uint16_t kind) {
    uint32_t cnt, i, ai;
    uint8_t flags;
    float ar, ag, ab;
    int have_a;
    TdgCorner *tmp;
    int rc;
    if (!in_range(p, payload + 0x0a, 1)) {
        return 0;
    }
    flags = p->b[payload];
    if (flags & 0x80) {
        return 0;
    }
    cnt = p->b[payload + 0x0a];
    if (cnt < 3) {
        return 0;
    }
    if (!in_range(p, payload + 0x0c, cnt * 4u)) {
        return 0;
    }
    have_a = 0;
    ar = ag = ab = 1.f;
    ai = p->b[payload + 1];
    if (ai < p->nacolors) {
        ar = p->acolors[ai * 3];
        ag = p->acolors[ai * 3 + 1];
        ab = p->acolors[ai * 3 + 2];
        have_a = 1;
    }
    tmp = malloc((size_t)cnt * sizeof *tmp);
    if (!tmp) {
        return -1;
    }
    for (i = 0; i < cnt; i++) {
        const uint8_t *c = p->b + payload + 0x0c + i * 4u;
        float s = (float)ru16(c + 2) * (1.f / 255.f);
        corner_clear(&tmp[i], ru16(c), 0, 0);
        if (!have_a) {
            continue;
        }
        tmp[i].has_rgb = 1;
        if (kind == 0x504) {
            /* On 0x504, corner +2 is a section-D index, not a blend scalar. */
            tmp[i].r = ar;
            tmp[i].g = ag;
            tmp[i].b = ab;
            corner_set_d(p, &tmp[i], ru16(c + 2));
        } else if (flags & 0x08) {
            tmp[i].r = s * ar;
            tmp[i].g = s * ag;
            tmp[i].b = s * ab;
        } else if (flags & 0x02) {
            tmp[i].r = s * ar + (1.f - s);
            tmp[i].g = s * ag + (1.f - s);
            tmp[i].b = s * ab + (1.f - s);
        } else {
            tmp[i].r = ar;
            tmp[i].g = ag;
            tmp[i].b = ab;
        }
    }
    rc = place_corners(p, tmp, cnt);
    if (rc == 0) {
        rc = add_face(p, kind, 0xffff, -1, tmp, (uint16_t)cnt);
    } else if (rc > 0) {
        rc = 0;
    }
    free(tmp);
    return rc;
}

static int add_line(Parse *p, uint16_t v0, uint16_t v1, uint8_t color_idx) {
    uint16_t p0, p1;
    TdgLine *l;
    if (push_placed(p, v0, &p0) != 0 || push_placed(p, v1, &p1) != 0) {
        return 0;
    }
    if (p0 >= p->nverts || p1 >= p->nverts) {
        return 0;
    }
    if (p->nlines == p->caplines) {
        uint32_t cap = p->caplines ? p->caplines * 2 : 64;
        TdgLine *grown = realloc(p->lines, (size_t)cap * sizeof *grown);
        if (!grown) return -1;
        p->lines = grown;
        p->caplines = cap;
    }
    l = &p->lines[p->nlines++];
    l->v0 = p0;
    l->v1 = p1;
    l->color_idx = color_idx;
    l->spin_idx = (int8_t)p->cur_spin;
    l->r = 0.7f;
    l->g = 0.7f;
    l->b = 0.7f;
    return 0;
}

static int add_point(Parse *p, uint16_t v, uint8_t color_idx) {
    uint16_t pv;
    TdgPoint *pt;
    if (push_placed(p, v, &pv) != 0 || pv >= p->nverts) {
        return 0;
    }
    if (p->npoints == p->cappoints) {
        uint32_t cap = p->cappoints ? p->cappoints * 2 : 64;
        TdgPoint *grown = realloc(p->points, (size_t)cap * sizeof *grown);
        if (!grown) return -1;
        p->points = grown;
        p->cappoints = cap;
    }
    pt = &p->points[p->npoints++];
    pt->v = pv;
    pt->color_idx = color_idx;
    pt->r = 1.0f;
    pt->g = 1.0f;
    pt->b = 0.9f;
    return 0;
}

static int add_socket(Parse *p, const uint8_t *payload) {
    uint16_t piv = ru16(payload + 2);
    uint16_t slot = ru16(payload + 4);
    uint16_t flags = ru16(payload + 6);
    uint16_t ppiv;
    uint32_t i;
    TdgSocket *sk;
    for (i = 0; i < p->nsockets; i++) {
        if (p->sockets[i].slot == slot) {
            return 0;
        }
    }
    if (push_placed(p, piv, &ppiv) != 0 || ppiv >= p->nverts) {
        return 0;
    }
    if (p->nsockets == p->capsockets) {
        uint32_t cap = p->capsockets ? p->capsockets * 2 : 16;
        TdgSocket *grown = realloc(p->sockets, (size_t)cap * sizeof *grown);
        if (!grown) return -1;
        p->sockets = grown;
        p->capsockets = cap;
    }
    sk = &p->sockets[p->nsockets++];
    sk->slot = slot;
    sk->flags = flags;
    sk->x = p->verts[ppiv].x;
    sk->y = p->verts[ppiv].y;
    sk->z = p->verts[ppiv].z;
    for (i = 0; i < 9; i++) {
        sk->m[i] = rf32(payload + 8u + i * 4u);
    }
    return 0;
}

static int walk(Parse *p, uint32_t start, int depth) {
    uint32_t at = start;
    int fresh;
    uint32_t steps = 0;
    if (depth > 12) {
        return 0;
    }
    fresh = seen_add(p, start);
    if (fresh <= 0) {
        return fresh;
    }
    while (in_range(p, at, 4) && steps++ < 200000) {
        uint32_t typ = ru32(p->b + at) & 0xffffffu;
        uint32_t payload, size, i;
        if (typ == 0) {
            return 0;
        }
        payload = at + 4;
        size = payload_size(p, payload, typ);
        if (!size || !in_range(p, payload, size)) {
            return 0;
        }
        if (typ == 0x100) {
            if (in_range(p, payload + 4, 2) &&
                add_point(p, ru16(p->b + payload + 4), p->b[payload + 1])) {
                return -1;
            }
        } else if (typ == 0x200) {
            if (in_range(p, payload + 8, 6) &&
                add_line(p, ru16(p->b + payload + 8), ru16(p->b + payload + 12),
                         p->b[payload + 1])) {
                return -1;
            }
        } else if (typ == 0x300) {
            if (take_face_300(p, payload)) {
                return -1;
            }
        } else if (typ == 0x301) {
            if (take_face_301(p, payload)) {
                return -1;
            }
        } else if (typ == 0x8000) {
            if (take_face_8000(p, payload)) {
                return -1;
            }
        } else if (typ == 0x8001) {
            if (take_face_8001(p, payload)) {
                return -1;
            }
        } else if (typ == 0xf00 || typ == 0x504) {
            if (take_face_f00(p, payload, (uint16_t)typ)) {
                return -1;
            }
        }
        if (typ == 0x40000) {
            int saved = p->nxform;
            uint16_t piv = ru16(p->b + payload + 2);
            uint16_t val = ru16(p->b + payload);
            if (p->nxform < 8 && piv < p->src_nverts) {
                Xform *x = &p->xform[p->nxform++];
                rest_matrix(p->b + payload, p->anim_state, x->m);
                x->x = p->verts[piv].x;
                x->y = p->verts[piv].y;
                x->z = p->verts[piv].z;
            }
            if (val && follow(p, resolve(p, payload, val), depth)) {
                p->nxform = saved;
                return -1;
            }
            p->nxform = saved;
        } else if (typ == 0x100 || typ == 0x200 || typ == 0x300 || typ == 0x301 ||
            typ == 0x400 || typ == 0x504 || typ == 0xf00 || typ == 0x8000 ||
            typ == 0x8001) {
            uint16_t val;
            if (in_range(p, payload + 2, 2) && (val = ru16(p->b + payload + 2)) != 0) {
                if (follow(p, resolve(p, payload, val), depth)) {
                    return -1;
                }
            }
        } else if (typ == 0x10000) {
            /* 0x5b0020 draws +6, +0, +4 when 0x5b1f00 returns nonzero,
               and swaps the two sides when it returns zero. */
            static const uint32_t offs[3] = {6, 0, 4};
            for (i = 0; i < 3; i++) {
                uint16_t val;
                if (!in_range(p, payload + offs[i], 2)) {
                    continue;
                }
                val = ru16(p->b + payload + offs[i]);
                if (val && follow(p, resolve(p, payload, val), depth)) {
                    return -1;
                }
            }
        } else if (typ == 0xe0000) {
            uint32_t d = ru32(p->b + payload);
            if (d && follow(p, payload + d * 4u, depth)) {
                return -1;
            }
        } else if (typ == 0x50000) {
            /* 0x5afc90 selects the first LOD whose max_dist covers the view
               and returns 0, stopping sibling LODs. Take the highest-detail
               entry so fa18view does not stack every LOD on top of each other. */
            uint16_t val = ru16(p->b + payload);
            if (val) {
                if (follow(p, resolve(p, payload, val), depth)) {
                    return -1;
                }
                return 0;
            }
        } else if (typ == 0x70000) {
            uint16_t val = ru16(p->b + payload);
            if (add_socket(p, p->b + payload)) {
                return -1;
            }
            if (val && follow(p, resolve(p, payload, val), depth)) {
                return -1;
            }
        } else if (typ == 0x20000) {
            /* 0x20000 (0x5af2e0) is a binary state switch: +4 u16 slot,
               +6 u16 invert (0x8000). Default to state=0 when anim_state==NULL. */
            uint16_t val = ru16(p->b + payload);
            uint16_t slot = ru16(p->b + payload + 4) & 0x7fffu;
            uint16_t inv = ru16(p->b + payload + 6) & 0x8000u;
            int active = (p->anim_state && slot < 256u && p->anim_state[slot] >= 0)
                         ? (p->anim_state[slot] != 0) : 0;
            if (((!inv && !active) || (inv && active)) &&
                val && follow(p, resolve(p, payload, val), depth)) {
                return -1;
            }
        } else if (typ == 0x30000) {
            /* Handler 0x5af460 places descendants at pivot + M * v with optional
               row scaling (flags & 0x38, float range at +0x14/+0x18). */
            int saved = p->nxform;
            int saved_spin = p->cur_spin;
            uint16_t val = ru16(p->b + payload);
            uint16_t piv = ru16(p->b + payload + 2);
            uint16_t mode = ru16(p->b + payload + 4);
            uint16_t slot = ru16(p->b + payload + 6);
            if (p->nxform < 8 && piv < p->src_nverts) {
                Xform *x = &p->xform[p->nxform++];
                uint16_t ang[3];
                double e[9];
                int k;
                interp_angles(p->b + payload, p->anim_state, ang);
                euler_from_u16(ang, e);
                for (k = 0; k < 9; k++) x->m[k] = (float)e[k];
                if (p->anim_state && slot < 256u && p->anim_state[slot] >= 0 && (mode & 0x38u)) {
                    float t = (float)p->anim_state[slot] * (1.f / 255.f);
                    float s0 = rf32(p->b + payload + 0x14u);
                    float s1 = rf32(p->b + payload + 0x18u);
                    float sc = s0 + t * (s1 - s0);
                    if (sc != 0.f) {
                        uint16_t sm = mode & 0x38u;
                        int row = (sm == 0x10u) ? 1 : (sm == 0x20u) ? 2 : 0;
                        x->m[row * 3 + 0] *= sc;
                        x->m[row * 3 + 1] *= sc;
                        x->m[row * 3 + 2] *= sc;
                    }
                }
                x->x = p->verts[piv].x;
                x->y = p->verts[piv].y;
                x->z = p->verts[piv].z;
                /* Tag continuous 360-deg +Y spinners (0x0000..0xff00) for live rotation. */
                if (!p->anim_state && mode == 0 && p->nspinners < 8 &&
                    ru16(p->b + payload + 0x08) == 0 && ru16(p->b + payload + 0x0a) == 0xff00u &&
                    ru16(p->b + payload + 0x0c) == 0 && ru16(p->b + payload + 0x0e) == 0 &&
                    ru16(p->b + payload + 0x10) == 0 && ru16(p->b + payload + 0x12) == 0) {
                    TdgSpinner *sp = &p->spinners[p->nspinners];
                    sp->slot = slot;
                    sp->x = p->verts[piv].x;
                    sp->y = p->verts[piv].y;
                    sp->z = p->verts[piv].z;
                    p->cur_spin = (int)p->nspinners++;
                }
            }
            if (val && follow(p, resolve(p, payload, val), depth)) {
                p->nxform = saved;
                p->cur_spin = saved_spin;
                return -1;
            }
            p->nxform = saved;
            p->cur_spin = saved_spin;
        } else if (typ == 0x80000 || typ == 0x60000 ||
                   typ == 0xd0000 || typ == 0xf0000) {
            uint16_t val = ru16(p->b + payload);
            if (val && follow(p, resolve(p, payload, val), depth)) {
                return -1;
            }
        }
        at = payload + size;
    }
    return 0;
}

int tdg_load(const uint8_t *bytes, size_t size, TdgMesh *mesh, char *err, size_t err_size) {
    return tdg_load_state(bytes, size, NULL, mesh, err, err_size);
}

int tdg_load_state(const uint8_t *bytes, size_t size, const int16_t *anim_state,
                   TdgMesh *mesh, char *err, size_t err_size) {
    Parse parse;
    uint32_t at, ntex, nverts, i, table_count = 0;
    uint32_t nnormals = 0, ndrecs = 0, nseca = 0;
    const uint8_t *normals = NULL, *drecs = NULL, *seca = NULL;
    uint16_t flags, stored;
    uint32_t *table = NULL;
    TdgVec *verts = NULL;
    char (*names)[32] = NULL;
    memset(mesh, 0, sizeof *mesh);
    if (size < 0x14) {
        set_err(err, err_size, "file is shorter than a 3DG header");
        return -1;
    }
    mesh->radius = rf32(bytes);
    flags = ru16(bytes + 0x10);
    mesh->flags = flags;
    at = 0x10;
    if (flags == 0x8000) {
        at += 4;
        stored = flags;
    } else if (flags == 0x8001) {
        at += 4;
        if (!((at + 4) <= size)) {
            set_err(err, err_size, "truncated indirection table");
            return -1;
        }
        table_count = ru32(bytes + at);
        at += 4;
        if (table_count > 100000 || table_count > (size - at) / 4) {
            set_err(err, err_size, "indirection table does not fit");
            return -1;
        }
        table = malloc((size_t)table_count * sizeof *table);
        if (table_count && !table) {
            set_err(err, err_size, "out of memory");
            return -1;
        }
        for (i = 0; i < table_count; i++) {
            table[i] = ru32(bytes + at + i * 4);
        }
        at += table_count * 4;
        stored = flags;
    } else {
        stored = 0;
    }
    if (at + 4 > size) {
        free(table);
        set_err(err, err_size, "truncated texture count");
        return -1;
    }
    ntex = ru32(bytes + at);
    at += 4;
    if (ntex > 4096 || ntex > (size - at) / 32) {
        free(table);
        set_err(err, err_size, "texture table does not fit");
        return -1;
    }
    if (ntex) {
        names = calloc(ntex, 32);
        if (!names) {
            free(table);
            set_err(err, err_size, "out of memory");
            return -1;
        }
        for (i = 0; i < ntex; i++) {
            memcpy(names[i], bytes + at, 31);
            names[i][31] = 0;
            at += 32;
        }
    }
    if (stored) {
        uint32_t na;
        if (at + 4 > size) {
            free(table);
            free(names);
            set_err(err, err_size, "truncated section A");
            return -1;
        }
        na = ru32(bytes + at);
        at += 4;
        if (na > (size - at) / 16) {
            free(table);
            free(names);
            set_err(err, err_size, "section A does not fit");
            return -1;
        }
        nseca = na;
        seca = bytes + at;
        at += na * 16;
    }
    if (at + 4 > size) {
        free(table);
        free(names);
        set_err(err, err_size, "truncated vertex count");
        return -1;
    }
    nverts = ru32(bytes + at);
    at += 4;
    if (nverts > 200000 || nverts > (size - at) / 12) {
        free(table);
        free(names);
        set_err(err, err_size, "vertex block does not fit");
        return -1;
    }
    verts = malloc((size_t)nverts * sizeof *verts);
    if (nverts && !verts) {
        free(table);
        free(names);
        set_err(err, err_size, "out of memory");
        return -1;
    }
    for (i = 0; i < nverts; i++) {
        verts[i].x = rf32(bytes + at);
        verts[i].y = rf32(bytes + at + 4);
        verts[i].z = rf32(bytes + at + 8);
        at += 12;
    }
    /* One byte per vertex, padded up to a multiple of 4.
       The draw path scales it onto an emit float. It is not a part id. */
    {
        uint32_t pad = (nverts + 3u) & ~3u;
        if (pad > size - at) {
            free(verts);
            free(table);
            free(names);
            set_err(err, err_size, "vertex attribute bytes do not fit");
            return -1;
        }
        at += pad;
    }
    if (at + 4 > size) {
        free(verts);
        free(table);
        free(names);
        set_err(err, err_size, "truncated normal count");
        return -1;
    }
    {
        uint32_t nc = ru32(bytes + at);
        at += 4;
        if (nc > (size - at) / 16) {
            free(verts);
            free(table);
            free(names);
            set_err(err, err_size, "normal block does not fit");
            return -1;
        }
        nnormals = nc;
        normals = bytes + at;
        at += nc * 16;
    }
    if (at + 4 > size) {
        free(verts);
        free(table);
        free(names);
        set_err(err, err_size, "truncated corner count");
        return -1;
    }
    {
        uint32_t nd = ru32(bytes + at);
        at += 4;
        if (nd > (size - at) / 8) {
            free(verts);
            free(table);
            free(names);
            set_err(err, err_size, "corner block does not fit");
            return -1;
        }
        ndrecs = nd;
        drecs = bytes + at;
        at += nd * 8;
    }

    memset(&parse, 0, sizeof parse);
    parse.b = bytes;
    parse.n = size;
    parse.anim_state = anim_state;
    parse.cur_spin = -1;
    parse.stored = stored;
    parse.table = table;
    parse.ntable = table_count;
    parse.verts = verts;
    parse.nverts = nverts;
    parse.capverts = nverts;
    parse.src_nverts = nverts;
    parse.ntex = ntex;
    parse.normals = normals;
    parse.nnormals = nnormals;
    parse.drecs = drecs;
    parse.ndrecs = ndrecs;
    if (nseca) {
        parse.acolors = malloc((size_t)nseca * 3u * sizeof *parse.acolors);
        if (!parse.acolors) {
            free(parse.verts);
            free(table);
            free(names);
            set_err(err, err_size, "out of memory");
            return -1;
        }
        parse.nacolors = nseca;
        for (i = 0; i < nseca; i++) {
            section_a_rgb(seca + i * 16u,
                          &parse.acolors[i * 3u],
                          &parse.acolors[i * 3u + 1u],
                          &parse.acolors[i * 3u + 2u]);
        }
    }
    if (walk(&parse, at, 0)) {
        free(parse.faces);
        free(parse.corners);
        free(parse.lines);
        free(parse.points);
        free(parse.sockets);
        free(parse.seen);
        free(parse.verts);
        free(parse.acolors);
        free(table);
        free(names);
        set_err(err, err_size, "out of memory");
        return -1;
    }
    free(parse.seen);
    free(parse.acolors);
    free(table);

    /* A splat such as BUCAMELB is four vertices and no face chunk.
       The positions are the quad, in order. */
    if (parse.nfaces == 0 && parse.nlines == 0 && parse.npoints == 0 &&
        (nverts == 3 || nverts == 4)) {
        TdgCorner quad[4];
        for (i = 0; i < nverts; i++) {
            corner_clear(&quad[i], (uint16_t)i,
                         (i == 1 || i == 2) ? 1.f : 0.f,
                         (i >= 2) ? 1.f : 0.f);
        }
        if (add_face(&parse, 0x300, ntex ? 0 : 0xffff, -1, quad, (uint16_t)nverts)) {
            free(parse.faces);
            free(parse.corners);
            free(parse.verts);
            free(names);
            set_err(err, err_size, "out of memory");
            return -1;
        }
    }

    mesh->verts = parse.verts;
    mesh->nverts = parse.nverts;
    mesh->src_nverts = parse.src_nverts;
    mesh->textures = names;
    mesh->ntex = ntex;
    mesh->faces = parse.faces;
    mesh->nfaces = parse.nfaces;
    mesh->corners = parse.corners;
    mesh->ncorners = parse.ncorners;
    mesh->lines = parse.lines;
    mesh->nlines = parse.nlines;
    mesh->points = parse.points;
    mesh->npoints = parse.npoints;
    mesh->sockets = parse.sockets;
    mesh->nsockets = parse.nsockets;
    memcpy(mesh->spinners, parse.spinners, sizeof mesh->spinners);
    mesh->nspinners = parse.nspinners;
    mesh->dropped = parse.dropped;
    return 0;
}

void tdg_apply_palette(TdgMesh *mesh, const uint8_t pal[768]) {
    uint32_t i, k;
    if (!mesh || !pal) {
        return;
    }
    for (i = 0; i < mesh->nfaces; i++) {
        const TdgFace *f = &mesh->faces[i];
        float r, g, b;
        if (!f->has_color) {
            continue;
        }
        r = (float)pal[f->color_idx * 3 + 0] * (1.f / 255.f);
        g = (float)pal[f->color_idx * 3 + 1] * (1.f / 255.f);
        b = (float)pal[f->color_idx * 3 + 2] * (1.f / 255.f);
        for (k = 0; k < f->count; k++) {
            TdgCorner *c = &mesh->corners[f->first + k];
            if (!c->has_rgb) {
                c->has_rgb = 1;
                c->r = r;
                c->g = g;
                c->b = b;
            }
        }
    }
    for (i = 0; i < mesh->nlines; i++) {
        uint8_t ci = mesh->lines[i].color_idx;
        mesh->lines[i].r = (float)pal[ci * 3 + 0] * (1.f / 255.f);
        mesh->lines[i].g = (float)pal[ci * 3 + 1] * (1.f / 255.f);
        mesh->lines[i].b = (float)pal[ci * 3 + 2] * (1.f / 255.f);
    }
    for (i = 0; i < mesh->npoints; i++) {
        uint8_t ci = mesh->points[i].color_idx;
        mesh->points[i].r = (float)pal[ci * 3 + 0] * (1.f / 255.f);
        mesh->points[i].g = (float)pal[ci * 3 + 1] * (1.f / 255.f);
        mesh->points[i].b = (float)pal[ci * 3 + 2] * (1.f / 255.f);
    }
}

void tdg_free(TdgMesh *mesh) {
    free(mesh->verts);
    free(mesh->textures);
    free(mesh->faces);
    free(mesh->corners);
    free(mesh->lines);
    free(mesh->points);
    free(mesh->sockets);
    memset(mesh, 0, sizeof *mesh);
}
