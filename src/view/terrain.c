/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */

/* Jane's F/A-18 NCAPE.SMP + NCAPE.TIL + LANDPAL.PCX terrain loader.
   See docs/formats.md for the verified on-disk layouts. */

#include "terrain.h"

#include <ctype.h>
#include <dirent.h>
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

static void dirname_of(const char *path, char *dir, size_t n) {
    const char *slash = strrchr(path, '/');
    size_t len;
    if (!slash) {
        snprintf(dir, n, ".");
        return;
    }
    len = (size_t)(slash - path);
    if (len >= n) {
        len = n - 1;
    }
    if (len == 0) {
        snprintf(dir, n, "/");
        return;
    }
    memcpy(dir, path, len);
    dir[len] = 0;
}

static int find_ci(const char *dir, const char *want, char *out, size_t n) {
    DIR *d = opendir(dir);
    struct dirent *ent;
    if (!d) {
        return -1;
    }
    while ((ent = readdir(d))) {
        const char *a = ent->d_name, *b = want;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
            a++;
            b++;
        }
        if (*a == 0 && *b == 0) {
            snprintf(out, n, "%s/%s", dir, ent->d_name);
            closedir(d);
            return 0;
        }
    }
    closedir(d);
    return -1;
}

static int load_pcx_palette(const char *path, uint8_t pal[768]) {
    FILE *f = fopen(path, "rb");
    long sz;
    uint8_t marker;
    if (!f) {
        return -1;
    }
    if (fseek(f, 0, SEEK_END) || (sz = ftell(f)) < 769) {
        fclose(f);
        return -1;
    }
    if (fseek(f, sz - 769, SEEK_SET) || fread(&marker, 1, 1, f) != 1 || marker != 12) {
        fclose(f);
        return -1;
    }
    if (fread(pal, 1, 768, f) != 768) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

static int load_til_atlas(const char *til_path, const uint8_t pal[768], Image *atlas) {
    /* NCAPE.TIL: 0x15e0 header, then 1056 (0x420) 32x32 tiles in an 8-col
       x 132-row 8-bit atlas (row stride 256). Repack into 32 cols x 33 rows
       (1024 x 1056 RGBA8) to stay within small GL_MAX_TEXTURE_SIZE limits. */
    enum { TIL_HDR = 0x15e0, NTILES = 0x420, SRC_STRIDE = 256, ACOLS = 32, AROWS = 33 };
    FILE *f = fopen(til_path, "rb");
    uint8_t *buf;
    size_t need = (size_t)TIL_HDR + (size_t)(NTILES / 8) * 32u * SRC_STRIDE;
    int tid, y, x;
    if (!f) {
        return -1;
    }
    buf = malloc(need);
    if (!buf) {
        fclose(f);
        return -1;
    }
    if (fread(buf, 1, need, f) != need) {
        free(buf);
        fclose(f);
        return -1;
    }
    fclose(f);
    atlas->w = ACOLS * 32;
    atlas->h = AROWS * 32;
    atlas->rgba = calloc((size_t)atlas->w * (size_t)atlas->h * 4u, 1);
    if (!atlas->rgba) {
        free(buf);
        atlas->w = atlas->h = 0;
        return -1;
    }
    for (tid = 0; tid < NTILES; tid++) {
        int sr = (tid >> 3) * 32;
        int sc = (tid & 7) * 32;
        int dr = (tid / ACOLS) * 32;
        int dc = (tid % ACOLS) * 32;
        for (y = 0; y < 32; y++) {
            const uint8_t *src = buf + TIL_HDR + (size_t)(sr + y) * SRC_STRIDE + (size_t)sc;
            uint8_t *dst = atlas->rgba + ((size_t)(dr + y) * (size_t)atlas->w + (size_t)dc) * 4u;
            for (x = 0; x < 32; x++) {
                uint8_t idx = src[x];
                dst[x * 4 + 0] = pal[idx * 3 + 0];
                dst[x * 4 + 1] = pal[idx * 3 + 1];
                dst[x * 4 + 2] = pal[idx * 3 + 2];
                dst[x * 4 + 3] = 255;
            }
        }
    }
    free(buf);
    return 0;
}

void terrain_free(TerrainPatch *t) {
    if (!t) {
        return;
    }
    free(t->height);
    free(t->tile);
    free(t->attr);
    free(t->shade);
    free(t->outer_h);
    free(t->outer_rgb);
    free(t->roads);
    image_free(&t->atlas);
    memset(t, 0, sizeof *t);
}

int terrain_load_patch(const char *smp_path, int cx, int cy, int size,
                       TerrainPatch *out, char *err, size_t err_size) {
    FILE *f;
    uint8_t hdr[0x28];
    uint32_t magic, gw, gh, bx_cnt, by_cnt, data_off;
    float cell_size;
    int ox, oy, r, c;
    char dir[1024], stem[256], til_want[264], til_path[1280], pal_path[1280];
    const char *base, *dot;
    uint8_t pal[768];
    uint8_t *block = NULL;

    memset(out, 0, sizeof *out);
    if (size < 4 || size > 512) {
        set_err(err, err_size, "terrain patch size must be 4..512");
        return -1;
    }
    f = fopen(smp_path, "rb");
    if (!f) {
        set_err(err, err_size, "cannot open .smp terrain file");
        return -1;
    }
    if (fread(hdr, 1, sizeof hdr, f) != sizeof hdr) {
        fclose(f);
        set_err(err, err_size, ".smp header is truncated");
        return -1;
    }
    magic = ru32(hdr + 0x00);
    cell_size = rf32(hdr + 0x08);
    gw = ru32(hdr + 0x10);
    gh = ru32(hdr + 0x14);
    bx_cnt = ru32(hdr + 0x18);
    by_cnt = ru32(hdr + 0x1c);
    data_off = ru32(hdr + 0x24);
    if (magic != 0xbeefcafeu || gw < 3 || gh < 3 || bx_cnt * 3u != gw || by_cnt * 3u != gh) {
        fclose(f);
        set_err(err, err_size, "not a recognized .smp terrain file");
        return -1;
    }
    if (cell_size < 1.f) {
        cell_size = 285.61328f;
    }

    if (size > (int)gw) size = (int)gw;
    if (size > (int)gh) size = (int)gh;
    ox = cx - size / 2;
    oy = cy - size / 2;
    if (ox < 0) ox = 0;
    if (oy < 0) oy = 0;
    if (ox + size > (int)gw) ox = (int)gw - size;
    if (oy + size > (int)gh) oy = (int)gh - size;

    out->size = size;
    out->origin_x = ox;
    out->origin_y = oy;
    out->grid_w = (int)gw;
    out->grid_h = (int)gh;
    out->cell_size = cell_size;
    out->height = calloc((size_t)size * (size_t)size, sizeof *out->height);
    out->tile = calloc((size_t)size * (size_t)size, sizeof *out->tile);
    out->attr = calloc((size_t)size * (size_t)size, sizeof *out->attr);
    out->shade = calloc((size_t)size * (size_t)size, sizeof *out->shade);
    if (!out->height || !out->tile || !out->attr || !out->shade) {
        fclose(f);
        terrain_free(out);
        set_err(err, err_size, "out of memory");
        return -1;
    }

    /* Read block rows intersecting [oy, oy + size). Each block is 3x3 cells
       of 8 bytes (72 bytes). */
    {
        int by0 = oy / 3;
        int by1 = (oy + size - 1) / 3;
        int bx0 = ox / 3;
        int bx1 = (ox + size - 1) / 3;
        size_t nbx = (size_t)(bx1 - bx0 + 1);
        size_t row_bytes = nbx * 72u;
        int by, bx;
        block = malloc(row_bytes);
        if (!block) {
            fclose(f);
            terrain_free(out);
            set_err(err, err_size, "out of memory");
            return -1;
        }
        for (by = by0; by <= by1; by++) {
            long seek_off = (long)data_off + ((long)by * (long)bx_cnt + (long)bx0) * 72L;
            if (fseek(f, seek_off, SEEK_SET) || fread(block, 1, row_bytes, f) != row_bytes) {
                free(block);
                fclose(f);
                terrain_free(out);
                set_err(err, err_size, ".smp cell data is truncated");
                return -1;
            }
            for (bx = bx0; bx <= bx1; bx++) {
                const uint8_t *blk = block + (size_t)(bx - bx0) * 72u;
                int ry, rx;
                for (ry = 0; ry < 3; ry++) {
                    int gr = by * 3 + ry;
                    if (gr < oy || gr >= oy + size) continue;
                    r = gr - oy;
                    for (rx = 0; rx < 3; rx++) {
                        int gc = bx * 3 + rx;
                        const uint8_t *cell;
                        size_t idx;
                        if (gc < ox || gc >= ox + size) continue;
                        c = gc - ox;
                        cell = blk + (size_t)(ry * 3 + rx) * 8u;
                        idx = (size_t)r * (size_t)size + (size_t)c;
                        out->attr[idx] = cell[0];
                        out->shade[idx] = cell[1];
                        out->height[idx] = (int16_t)ru16(cell + 2);
                        out->tile[idx] = ru16(cell + 4);
                    }
                }
            }
        }
        free(block);
    }
    fclose(f);

    /* Load matching .til and LANDPAL.PCX from the same directory. */
    dirname_of(smp_path, dir, sizeof dir);
    base = strrchr(smp_path, '/');
    base = base ? base + 1 : smp_path;
    dot = strrchr(base, '.');
    {
        size_t slen = dot ? (size_t)(dot - base) : strlen(base);
        if (slen >= sizeof stem) slen = sizeof stem - 1;
        memcpy(stem, base, slen);
        stem[slen] = 0;
    }
    snprintf(til_want, sizeof til_want, "%s.til", stem);
    if (find_ci(dir, "landpal.pcx", pal_path, sizeof pal_path) ||
        load_pcx_palette(pal_path, pal)) {
        terrain_free(out);
        set_err(err, err_size, "cannot load LANDPAL.PCX next to .smp");
        return -1;
    }
    if (find_ci(dir, til_want, til_path, sizeof til_path) ||
        load_til_atlas(til_path, pal, &out->atlas)) {
        terrain_free(out);
        set_err(err, err_size, "cannot load matching .til atlas next to .smp");
        return -1;
    }

    /* Sample a coarse 65x65 outer horizon ring (stride 8 cells -> ~146 km)
       directly from NCAPE.SMP, colored by each tile's average RGB in atlas. */
    {
        enum { OSZ = 65, OSTRIDE = 8, NTILES = 0x420 };
        uint8_t avg[NTILES * 3];
        int tid, r_o, c_o;
        int half_out = (OSZ / 2) * OSTRIDE;
        int margin = ((half_out - size / 2) / OSTRIDE) * OSTRIDE;
        int oox = out->origin_x - margin;
        int ooy = out->origin_y - margin;
        FILE *sf;
        memset(avg, 0, sizeof avg);
        for (tid = 0; tid < NTILES; tid++) {
            int dr = (tid / 32) * 32;
            int dc = (tid % 32) * 32;
            uint32_t sr = 0, sg = 0, sb = 0;
            int py, px;
            for (py = 0; py < 32; py += 2) {
                const uint8_t *row = out->atlas.rgba +
                    ((size_t)(dr + py) * (size_t)out->atlas.w + (size_t)dc) * 4u;
                for (px = 0; px < 32; px += 2) {
                    sr += row[px * 4 + 0];
                    sg += row[px * 4 + 1];
                    sb += row[px * 4 + 2];
                }
            }
            avg[tid * 3 + 0] = (uint8_t)(sr / 256u);
            avg[tid * 3 + 1] = (uint8_t)(sg / 256u);
            avg[tid * 3 + 2] = (uint8_t)(sb / 256u);
        }
        sf = fopen(smp_path, "rb");
        if (sf) {
            out->outer_h = calloc((size_t)OSZ * OSZ, sizeof *out->outer_h);
            out->outer_rgb = calloc((size_t)OSZ * OSZ * 3u, 1);
            if (out->outer_h && out->outer_rgb) {
                out->outer_size = OSZ;
                out->outer_stride = OSTRIDE;
                out->outer_ox = oox;
                out->outer_oy = ooy;
                for (r_o = 0; r_o < OSZ; r_o++) {
                    int gr = ooy + r_o * OSTRIDE;
                    if (gr < 0) gr = 0;
                    if (gr >= (int)gh) gr = (int)gh - 1;
                    for (c_o = 0; c_o < OSZ; c_o++) {
                        int gc = oox + c_o * OSTRIDE;
                        long off;
                        uint8_t cell[8];
                        size_t idx = (size_t)r_o * OSZ + (size_t)c_o;
                        if (gc < 0) gc = 0;
                        if (gc >= (int)gw) gc = (int)gw - 1;
                        off = (long)data_off +
                              ((long)(gr / 3) * (long)bx_cnt + (long)(gc / 3)) * 72L +
                              ((long)(gr % 3) * 3L + (long)(gc % 3)) * 8L;
                        if (fseek(sf, off, SEEK_SET) == 0 && fread(cell, 1, 8, sf) == 8) {
                            uint16_t t_id = ru16(cell + 4);
                            float sh = (float)cell[1] * (1.f / 224.f);
                            int sr, sg, sb;
                            if (t_id >= NTILES) t_id = 0;
                            if (sh < 0.72f) sh = 0.72f;
                            if (sh > 1.15f) sh = 1.15f;
                            sr = (int)((float)avg[t_id * 3 + 0] * sh);
                            sg = (int)((float)avg[t_id * 3 + 1] * sh);
                            sb = (int)((float)avg[t_id * 3 + 2] * sh);
                            if (sr > 255) sr = 255;
                            if (sg > 255) sg = 255;
                            if (sb > 255) sb = 255;
                            out->outer_h[idx] = (int16_t)ru16(cell + 2);
                            out->outer_rgb[idx * 3 + 0] = (uint8_t)sr;
                            out->outer_rgb[idx * 3 + 1] = (uint8_t)sg;
                            out->outer_rgb[idx * 3 + 2] = (uint8_t)sb;
                        }
                    }
                }
            } else {
                free(out->outer_h);
                free(out->outer_rgb);
                out->outer_h = NULL;
                out->outer_rgb = NULL;
            }
            fclose(sf);
        }
    }

    /* Load matching .rdu road network (34x34 blocks of 86x86 u16, 85x85 payload). */
    {
        char rdu_want[264], rdu_path[1280];
        snprintf(rdu_want, sizeof rdu_want, "%s.rdu", stem);
        if (find_ci(dir, rdu_want, rdu_path, sizeof rdu_path) == 0) {
            FILE *rf = fopen(rdu_path, "rb");
            if (rf) {
                uint16_t *rmap = calloc((size_t)size * (size_t)size, sizeof *rmap);
                int r_idx, c_idx, has_any = 0;
                if (rmap) {
                    for (r_idx = 0; r_idx < size; r_idx++) {
                        int gr = oy + r_idx;
                        int br = gr / 85, lr = gr % 85;
                        if (gr < 0 || gr >= (int)gh || br >= 34) continue;
                        for (c_idx = 0; c_idx < size; ) {
                            int gc = ox + c_idx;
                            int bc = gc / 85, lc = gc % 85;
                            int run = 85 - lc;
                            long roff;
                            if (gc < 0 || gc >= (int)gw || bc >= 34) { c_idx++; continue; }
                            if (c_idx + run > size) run = size - c_idx;
                            roff = (((long)br * 34L + (long)bc) * 86L * 86L +
                                    (long)lr * 86L + (long)lc) * 2L;
                            if (fseek(rf, roff, SEEK_SET) == 0) {
                                int k;
                                uint8_t buf[170];
                                if (fread(buf, 1, (size_t)run * 2u, rf) == (size_t)run * 2u) {
                                    for (k = 0; k < run; k++) {
                                        uint16_t m = ru16(buf + k * 2);
                                        rmap[(size_t)r_idx * (size_t)size + (size_t)(c_idx + k)] = m;
                                        if (m) has_any = 1;
                                    }
                                }
                            }
                            c_idx += run;
                        }
                    }
                    if (has_any) {
                        out->roads = rmap;
                    } else {
                        free(rmap);
                    }
                }
                fclose(rf);
            }
        }
    }
    return 0;
}
