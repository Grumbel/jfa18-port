/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */

/* Jane's F/A-18 .3DG meshes.
   The layout is the one walked by F18.exe at 0x5aaa50 (header) and
   0x5aae10 / 0x5ab160 (the chunk stream after the vertex block).
   docs/assets.md records what this reader understands and what it skips. */

#include "tdg.h"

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

typedef struct {
    const uint8_t *b;
    size_t n;
    uint16_t stored;
    const uint32_t *table;
    uint32_t ntable;
    uint32_t nverts;
    uint32_t ntex;
    TdgFace *faces;
    uint32_t nfaces, capfaces;
    TdgCorner *corners;
    uint32_t ncorners, capcorners;
    uint32_t *seen;
    uint32_t seen_mask; /* capacity - 1, capacity is a power of two */
    uint32_t seenn;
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

static int add_face(Parse *p, uint16_t kind, uint16_t tex,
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
        tmp[i].vertex = v;
        tmp[i].u = 0;
        tmp[i].v = 0;
    }
    return add_face(p, 0x300, 0xffff, tmp, (uint16_t)i);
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
        tmp[i].vertex = ru16(c);
        tmp[i].u = rf32(c + 4);
        tmp[i].v = rf32(c + 8);
    }
    rc = add_face(p, 0x8001, tex, tmp, (uint16_t)cnt);
    free(tmp);
    return rc;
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
        if (typ == 0x300) {
            if (take_face_300(p, payload)) {
                return -1;
            }
        } else if (typ == 0x8001) {
            if (take_face_8001(p, payload)) {
                return -1;
            }
        }
        if (typ == 0x100 || typ == 0x200 || typ == 0x300 || typ == 0x301 ||
            typ == 0x400 || typ == 0x504 || typ == 0xf00 || typ == 0x8000 ||
            typ == 0x8001) {
            uint16_t val;
            if (in_range(p, payload + 2, 2) && (val = ru16(p->b + payload + 2)) != 0) {
                if (follow(p, resolve(p, payload, val), depth)) {
                    return -1;
                }
            }
        } else if (typ == 0x10000) {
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
        } else if (typ == 0x20000 || typ == 0x50000 || typ == 0x30000 ||
                   typ == 0x80000 || typ == 0x40000 || typ == 0x60000 ||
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
    Parse parse;
    uint32_t at, ntex, nverts, i, table_count = 0;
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
    /* One byte per vertex, padded up to a multiple of 4. Role unknown. */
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
        at += nd * 8;
    }

    memset(&parse, 0, sizeof parse);
    parse.b = bytes;
    parse.n = size;
    parse.stored = stored;
    parse.table = table;
    parse.ntable = table_count;
    parse.nverts = nverts;
    parse.ntex = ntex;
    if (walk(&parse, at, 0)) {
        free(parse.faces);
        free(parse.corners);
        free(parse.seen);
        free(verts);
        free(table);
        free(names);
        set_err(err, err_size, "out of memory");
        return -1;
    }
    free(parse.seen);
    free(table);

    /* A splat such as BUCAMELB is four vertices and no face chunk.
       The positions are the quad, in order. */
    if (parse.nfaces == 0 && (nverts == 3 || nverts == 4)) {
        TdgCorner quad[4];
        for (i = 0; i < nverts; i++) {
            quad[i].vertex = (uint16_t)i;
            quad[i].u = (i == 1 || i == 2) ? 1.f : 0.f;
            quad[i].v = (i >= 2) ? 1.f : 0.f;
        }
        if (add_face(&parse, 0x300, ntex ? 0 : 0xffff, quad, (uint16_t)nverts)) {
            free(parse.faces);
            free(parse.corners);
            free(verts);
            free(names);
            set_err(err, err_size, "out of memory");
            return -1;
        }
    }

    mesh->verts = verts;
    mesh->nverts = nverts;
    mesh->textures = names;
    mesh->ntex = ntex;
    mesh->faces = parse.faces;
    mesh->nfaces = parse.nfaces;
    mesh->corners = parse.corners;
    mesh->ncorners = parse.ncorners;
    mesh->dropped = parse.dropped;
    return 0;
}

void tdg_free(TdgMesh *mesh) {
    free(mesh->verts);
    free(mesh->textures);
    free(mesh->faces);
    free(mesh->corners);
    memset(mesh, 0, sizeof *mesh);
}
