/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */

/* Loader for Jane's F/A-18 NCAPE.FAM + NCAPE.INS static world instances.
   See docs/formats.md for the verified on-disk layouts. */

#include "world.h"

#include <ctype.h>
#include <dirent.h>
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

static double rf64(const uint8_t *p) {
    double v;
    memcpy(&v, p, 8);
    return v;
}

static void set_err(char *err, size_t n, const char *msg) {
    if (err && n) {
        snprintf(err, n, "%s", msg);
    }
}

static uint8_t *slurp(const char *path, size_t *out_sz) {
    FILE *f = fopen(path, "rb");
    long len;
    uint8_t *buf;
    if (!f) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) || (len = ftell(f)) < 0 || fseek(f, 0, SEEK_SET)) {
        fclose(f);
        return NULL;
    }
    buf = malloc((size_t)len);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    if (len > 0 && fread(buf, 1, (size_t)len, f) != (size_t)len) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *out_sz = (size_t)len;
    return buf;
}

static void dirname_of(const char *path, char *dir, size_t n) {
    const char *slash = strrchr(path, '/');
    size_t len;
    if (!slash) {
        snprintf(dir, n, ".");
        return;
    }
    len = (size_t)(slash - path);
    if (len >= n) len = n - 1;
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
    if (!d) return -1;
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

typedef struct {
    uint32_t id;
    uint32_t kind;
    char model[32];
} FamEntry;

static int load_fam(const char *path, FamEntry **out, int *out_n) {
    size_t sz = 0, pos = 0xfa0;
    uint8_t *b = slurp(path, &sz);
    FamEntry *arr = NULL;
    int n = 0, cap = 0;
    if (!b || sz <= 0xfa4) {
        free(b);
        return -1;
    }
    while (pos + 4 <= sz) {
        uint32_t rlen = ru32(b + pos);
        const uint8_t *body;
        uint32_t kind, rid, rflag, moff;
        if (rlen == 0 || pos + 4 + rlen > sz) {
            break;
        }
        body = b + pos + 4;
        if (rlen >= 0x86) {
            kind = ru32(body + 0x00);
            rid = ru32(body + 0x34);
            rflag = ru32(body + 0x38);
            moff = 0x66u + ((rflag == 2u || rflag == 3u) ? 8u : (rflag == 4u ? 0x68u : 0u));
            if (moff + 21u <= rlen) {
                if (n == cap) {
                    int next = cap ? cap * 2 : 128;
                    FamEntry *g = realloc(arr, (size_t)next * sizeof *g);
                    if (!g) {
                        free(arr);
                        free(b);
                        return -1;
                    }
                    arr = g;
                    cap = next;
                }
                arr[n].id = rid;
                arr[n].kind = kind;
                memcpy(arr[n].model, body + moff, 21);
                arr[n].model[21] = 0;
                n++;
            }
        }
        pos += 4 + rlen;
    }
    free(b);
    *out = arr;
    *out_n = n;
    return 0;
}

static const FamEntry *fam_lookup(const FamEntry *fam, int nfam, uint32_t id) {
    int i;
    for (i = 0; i < nfam; i++) {
        if (fam[i].id == id) {
            return &fam[i];
        }
    }
    return NULL;
}

static int load_objpal(const char *objdir, uint8_t pal[768]) {
    char ppath[1280];
    FILE *f;
    long sz;
    uint8_t marker;
    if (find_ci(objdir, "objpal.pcx", ppath, sizeof ppath)) {
        return -1;
    }
    f = fopen(ppath, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) || (sz = ftell(f)) < 769 ||
        fseek(f, sz - 769, SEEK_SET) || fread(&marker, 1, 1, f) != 1 ||
        marker != 12 || fread(pal, 1, 768, f) != 768) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

static int find_or_add_model_state(WorldScene *s, const FamEntry *fe, const char *objdir,
                                   const char *cache_tag, const int16_t *anim_state) {
    const char *name = fe->model;
    char key[48];
    int i, t;
    char want[48], full[1280], err[160];
    uint8_t *bytes;
    size_t sz = 0;
    if (cache_tag && cache_tag[0]) {
        snprintf(key, sizeof key, "%.20s#%s", name, cache_tag);
    } else {
        snprintf(key, sizeof key, "%.31s", name);
    }
    for (i = 0; i < s->nmodels; i++) {
        if (!strcasecmp(s->models[i].name, key)) {
            return i;
        }
    }
    {
        WorldModel *g = realloc(s->models, (size_t)(s->nmodels + 1) * sizeof *g);
        if (!g) return -1;
        s->models = g;
    }
    i = s->nmodels++;
    memset(&s->models[i], 0, sizeof s->models[i]);
    s->models[i].is_runway = (fe->kind == 1);
    snprintf(s->models[i].name, sizeof s->models[i].name, "%.31s", key);
    snprintf(want, sizeof want, "%s.3dg", name);
    if (find_ci(objdir, want, full, sizeof full)) {
        return i;
    }
    bytes = slurp(full, &sz);
    if (!bytes) {
        return i;
    }
    if (tdg_load_state(bytes, sz, anim_state, &s->models[i].mesh, err, sizeof err) == 0 &&
        (s->models[i].mesh.nfaces > 0 || s->models[i].mesh.nlines > 0 ||
         s->models[i].mesh.npoints > 0)) {
        uint8_t objpal[768];
        if (load_objpal(objdir, objpal) == 0) {
            tdg_apply_palette(&s->models[i].mesh, objpal);
        }
        if (s->models[i].mesh.ntex > 0) {
            s->models[i].textures = calloc(s->models[i].mesh.ntex, sizeof(Image));
            if (s->models[i].textures) {
                for (t = 0; t < (int)s->models[i].mesh.ntex; t++) {
                    char tpath[1280], terr[128];
                    if (s->models[i].mesh.textures[t][0] &&
                        find_ci(objdir, s->models[i].mesh.textures[t], tpath, sizeof tpath) == 0) {
                        image_load_file(tpath, &s->models[i].textures[t], terr, sizeof terr);
                    }
                }
            }
        }
        s->models[i].valid = 1;
    }
    free(bytes);
    return i;
}

static int find_or_add_model(WorldScene *s, const FamEntry *fe, const char *objdir) {
    return find_or_add_model_state(s, fe, objdir, NULL, NULL);
}

void world_free(WorldScene *s) {
    int i;
    uint32_t t;
    if (!s) return;
    for (i = 0; i < s->nmodels; i++) {
        if (s->models[i].textures) {
            for (t = 0; t < s->models[i].mesh.ntex; t++) {
                image_free(&s->models[i].textures[t]);
            }
            free(s->models[i].textures);
        }
        tdg_free(&s->models[i].mesh);
    }
    free(s->models);
    free(s->instances);
    free(s->lines);
    free(s->focuses);
    memset(s, 0, sizeof *s);
}

static int add_focus(WorldScene *s, const char *label,
                     float x, float y, float z, float wx, float wz, float yaw, float ext) {
    WorldFocus *g = realloc(s->focuses, (size_t)(s->nfocuses + 1) * sizeof *g);
    WorldFocus *f;
    if (!g) return -1;
    s->focuses = g;
    f = &s->focuses[s->nfocuses++];
    snprintf(f->label, sizeof f->label, "%s", label);
    f->x = x; f->y = y; f->z = z; f->wx = wx; f->wz = wz; f->yaw = yaw; f->extent = ext;
    return 0;
}

static int add_line(WorldScene *s, float x0, float y0, float z0,
                    float x1, float y1, float z1, float r, float g, float b) {
    WorldLine *arr = realloc(s->lines, (size_t)(s->nlines + 1) * sizeof *arr);
    WorldLine *l;
    if (!arr) return -1;
    s->lines = arr;
    l = &s->lines[s->nlines++];
    l->x0 = x0; l->y0 = y0; l->z0 = z0;
    l->x1 = x1; l->y1 = y1; l->z1 = z1;
    l->r = r; l->g = g; l->b = b;
    return 0;
}

static float sample_patch_y(const TerrainPatch *patch, double wx, double wz) {
    double cs = (double)patch->cell_size;
    int c = (int)floor(wx / cs) - patch->origin_x;
    int r = (int)floor(wz / cs) - patch->origin_y;
    if (c < 0) c = 0;
    if (r < 0) r = 0;
    if (c >= patch->size) c = patch->size - 1;
    if (r >= patch->size) r = patch->size - 1;
    return (float)patch->height[r * patch->size + c];
}

int world_load_for_patch(const char *smp_path, TerrainPatch *patch,
                         WorldScene *out, char *err, size_t err_size) {
    char dir[1024], stem[256], want[264], fam_path[1280], ins_path[1280], objdir[1280];
    const char *base, *dot;
    FamEntry *fam = NULL;
    int nfam = 0;
    uint8_t *ins = NULL;
    size_t ins_sz = 0, pos = 0;
    double cs, wx0, wz0, wx1, wz1, cx, cz;
    const double turn = 6.28318530717958647692 / 65536.0;
    int cap_inst = 0;

    memset(out, 0, sizeof *out);
    if (!patch || patch->size < 2) {
        return 0;
    }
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
    snprintf(want, sizeof want, "%s.fam", stem);
    if (find_ci(dir, want, fam_path, sizeof fam_path)) {
        return 0;
    }
    snprintf(want, sizeof want, "%s.ins", stem);
    if (find_ci(dir, want, ins_path, sizeof ins_path)) {
        return 0;
    }
    if (find_ci(dir, "objects", objdir, sizeof objdir)) {
        return 0;
    }
    if (load_fam(fam_path, &fam, &nfam)) {
        set_err(err, err_size, "could not read .fam object table");
        return -1;
    }
    ins = slurp(ins_path, &ins_sz);
    if (!ins) {
        free(fam);
        set_err(err, err_size, "could not read .ins instances");
        return -1;
    }

    cs = (double)patch->cell_size;
    wx0 = (double)patch->origin_x * cs;
    wz0 = (double)patch->origin_y * cs;
    wx1 = (double)(patch->origin_x + patch->size - 1) * cs;
    wz1 = (double)(patch->origin_y + patch->size - 1) * cs;
    cx = (wx0 + wx1) * 0.5;
    cz = (wz0 + wz1) * 0.5;

    while (pos + 4 <= ins_sz) {
        uint32_t rlen = ru32(ins + pos);
        const uint8_t *body;
        uint32_t flags, mid;
        double x, y, z;
        const FamEntry *fe;
        int mi;
        if (rlen == 0 || pos + 4 + rlen > ins_sz) {
            break;
        }
        body = ins + pos + 4;
        if (rlen == 82 || rlen == 90 || rlen == 170) {
            flags = ru32(body + 0x10);
            if ((flags & 0x1000u) == 0) {
                x = rf64(body + 0x14);
                y = rf64(body + 0x1c);
                z = rf64(body + 0x24);
                if (x >= wx0 && x <= wx1 && z >= wz0 && z <= wz1) {
                    mid = ru16(body + 0x36);
                    fe = fam_lookup(fam, nfam, mid);
                    if (fe && fe->model[0]) {
                        mi = find_or_add_model(out, fe, objdir);
                        if (mi >= 0 && out->models[mi].valid) {
                            if (out->models[mi].is_runway) {
                                int lc = (int)floor((x - wx0) / cs);
                                int lr = (int)floor((z - wz0) / cs);
                                int dr, dc;
                                int16_t h = (int16_t)floor(y);
                                for (dr = 0; dr <= 1; dr++) {
                                    for (dc = 0; dc <= 1; dc++) {
                                        int rr = lr + dr, cc = lc + dc;
                                        if (rr >= 0 && rr < patch->size && cc >= 0 && cc < patch->size) {
                                            patch->height[rr * patch->size + cc] = h;
                                        }
                                    }
                                }
                            }
                            if (out->ninstances == cap_inst) {
                                int next = cap_inst ? cap_inst * 2 : 64;
                                WorldInstance *g = realloc(out->instances, (size_t)next * sizeof *g);
                                if (!g) break;
                                out->instances = g;
                                cap_inst = next;
                            }
                            memset(&out->instances[out->ninstances], 0, sizeof out->instances[out->ninstances]);
                            out->instances[out->ninstances].model_idx = mi;
                            out->instances[out->ninstances].x = (float)(x - cx);
                            out->instances[out->ninstances].y = (float)y;
                            out->instances[out->ninstances].z = (float)(z - cz);
                            out->instances[out->ninstances].rot[0] = (float)(ru16(body + 0x2c) * turn);
                            out->instances[out->ninstances].rot[1] = (float)(ru16(body + 0x2e) * turn);
                            out->instances[out->ninstances].rot[2] = (float)(ru16(body + 0x30) * turn);
                            out->instances[out->ninstances].focus_idx = -1;
                            out->instances[out->ninstances].parent_idx = -1;
                            out->ninstances++;
                        }
                    }
                }
            }
        }
        pos += 4 + rlen;
    }

    free(ins);
    free(fam);
    return 0;
}

static void wake_push_quad(TdgMesh *m, uint32_t *vc, uint32_t *fc, uint32_t *cc,
                           float x0, float z0, float x1, float z1,
                           float x2, float z2, float x3, float z3,
                           float y, float r0, float g0, float b0,
                           float r1, float g1, float b1) {
    uint32_t base_v = *vc;
    uint32_t base_c = *cc;
    TdgFace *f = &m->faces[(*fc)++];
    m->verts[base_v + 0].x = x0; m->verts[base_v + 0].y = y; m->verts[base_v + 0].z = z0;
    m->verts[base_v + 1].x = x1; m->verts[base_v + 1].y = y; m->verts[base_v + 1].z = z1;
    m->verts[base_v + 2].x = x2; m->verts[base_v + 2].y = y; m->verts[base_v + 2].z = z2;
    m->verts[base_v + 3].x = x3; m->verts[base_v + 3].y = y; m->verts[base_v + 3].z = z3;
    *vc += 4;
    f->kind = 0x504; /* alpha-blended translucent pass in glview.c */
    f->tex = 0xffff;
    f->first = base_c;
    f->count = 4;
    for (int k = 0; k < 4; k++) {
        TdgCorner *c = &m->corners[base_c + (uint32_t)k];
        int far_end = (k >= 2);
        c->vertex = (uint16_t)(base_v + (uint32_t)k);
        c->has_n = 1; c->nx = 0.f; c->ny = 1.f; c->nz = 0.f;
        c->has_rgb = 1;
        c->r = far_end ? r1 : r0;
        c->g = far_end ? g1 : g0;
        c->b = far_end ? b1 : b0;
    }
    *cc += 4;
}

/* Builds a translucent foam wake model from a ship's .WAK waterline profile
   (u32 n_segs, f32 z_bow, f32 max_half_beam, n_segs x (seg_len, x_port, slope)). */
static int find_or_add_wake_model(WorldScene *scene, const char *ship_stem, const char *objdir) {
    char wname[40], want[40], path[1280];
    uint8_t *buf;
    size_t sz = 0;
    uint32_t n_segs, i, max_quads, vc = 0, fc = 0, cc = 0;
    float z_bow, max_hw, z, prev_x, prev_z, wake_len;
    WorldModel *grown, *wm;
    TdgMesh *m;
    snprintf(wname, sizeof wname, "%s_wak", ship_stem);
    for (i = 0; i < (uint32_t)scene->nmodels; i++) {
        if (strcasecmp(scene->models[i].name, wname) == 0) {
            return (int)i;
        }
    }
    snprintf(want, sizeof want, "%s.wak", ship_stem);
    if (find_ci(objdir, want, path, sizeof path)) {
        return -1;
    }
    buf = slurp(path, &sz);
    if (!buf || sz < 16) {
        free(buf);
        return -1;
    }
    n_segs = ru32(buf);
    if (n_segs == 0 || n_segs > 16 || 4u + (size_t)(n_segs * 3u + 2u) * 4u > sz) {
        free(buf);
        return -1;
    }
    z_bow = rf32(buf + 4);
    max_hw = fabsf(rf32(buf + 8));
    if (max_hw < 0.5f) max_hw = 4.f;
    max_quads = n_segs * 2u + 12u;

    grown = realloc(scene->models, (size_t)(scene->nmodels + 1) * sizeof *grown);
    if (!grown) {
        free(buf);
        return -1;
    }
    scene->models = grown;
    wm = &scene->models[scene->nmodels];
    memset(wm, 0, sizeof *wm);
    snprintf(wm->name, sizeof wm->name, "%.31s", wname);
    m = &wm->mesh;
    m->verts = calloc((size_t)max_quads * 4u, sizeof *m->verts);
    m->faces = calloc((size_t)max_quads, sizeof *m->faces);
    m->corners = calloc((size_t)max_quads * 4u, sizeof *m->corners);
    if (!m->verts || !m->faces || !m->corners) {
        tdg_free(m);
        free(buf);
        return -1;
    }

    z = z_bow;
    prev_x = 0.f;
    prev_z = z_bow;
    for (i = 0; i < n_segs; i++) {
        float seg_len = rf32(buf + 12u + (size_t)i * 12u);
        float x_port = rf32(buf + 16u + (size_t)i * 12u);
        float xp0 = fabsf(prev_x);
        float xp1 = fabsf(x_port);
        float z1 = z + seg_len;
        float pad0 = 0.7f + (float)i * 0.25f;
        float pad1 = 0.7f + (float)(i + 1) * 0.25f;
        /* Port and starboard hull-edge foam ribbons */
        wake_push_quad(m, &vc, &fc, &cc,
                       -xp0, prev_z, -(xp0 + pad0), prev_z,
                       -(xp1 + pad1), z1, -xp1, z1, 0.25f,
                       0.72f, 0.80f, 0.88f, 0.72f, 0.80f, 0.88f);
        wake_push_quad(m, &vc, &fc, &cc,
                       xp0, prev_z, xp0 + pad0, prev_z,
                       xp1 + pad1, z1, xp1, z1, 0.25f,
                       0.72f, 0.80f, 0.88f, 0.72f, 0.80f, 0.88f);
        prev_x = x_port;
        prev_z = z1;
        z = z1;
    }
    /* Trailing Kelvin V-wake and central propwash dissolving into sea color */
    wake_len = fmaxf((z - z_bow) * 1.15f, 45.f);
    {
        static const float sr = 0.071f, sg = 0.094f, sb = 0.141f;
        float x_stern = fabsf(prev_x);
        float w_mid = max_hw * 0.58f;
        float spread = wake_len * 0.14f;
        int seg;
        for (seg = 0; seg < 4; seg++) {
            float t0 = (float)seg * 0.25f, t1 = (float)(seg + 1) * 0.25f;
            float f0 = (1.f - t0) * (1.f - t0);
            float f1 = (1.f - t1) * (1.f - t1);
            float r0 = sr + (0.68f - sr) * f0, g0 = sg + (0.76f - sg) * f0, b0 = sb + (0.86f - sb) * f0;
            float r1 = sr + (0.68f - sr) * f1, g1 = sg + (0.76f - sg) * f1, b1 = sb + (0.86f - sb) * f1;
            float za = z + wake_len * t0, zb = z + wake_len * t1;
            float pw0 = w_mid * (1.f - 0.5f * t0);
            float pw1 = w_mid * (1.f - 0.5f * t1);
            float xa = x_stern + spread * t0, xb = x_stern + spread * t1;
            float aw0 = 1.6f + 2.2f * t0, aw1 = 1.6f + 2.2f * t1;
            /* Central propwash */
            wake_push_quad(m, &vc, &fc, &cc,
                           -pw0, za, pw0, za, pw1, zb, -pw1, zb,
                           0.22f, r0, g0, b0, r1, g1, b1);
            /* Port and starboard Kelvin arms */
            wake_push_quad(m, &vc, &fc, &cc,
                           -xa, za, -(xa + aw0), za, -(xb + aw1), zb, -xb, zb,
                           0.20f, r0, g0, b0, r1, g1, b1);
            wake_push_quad(m, &vc, &fc, &cc,
                           xa, za, xa + aw0, za, xb + aw1, zb, xb, zb,
                           0.20f, r0, g0, b0, r1, g1, b1);
        }
    }
    m->nverts = m->src_nverts = vc;
    m->nfaces = fc;
    m->ncorners = cc;
    wm->valid = 1;
    free(buf);
    return scene->nmodels++;
}

static void add_fences(WorldScene *scene, const char *game_root, double cx, double cz) {
    char datadir[1280], fpath[1400];
    uint8_t *buf;
    size_t sz = 0;
    uint32_t cnt, i, j;
    if (!game_root || !game_root[0]) return;
    if (find_ci(game_root, "data", datadir, sizeof datadir) ||
        find_ci(datadir, "fence.dat", fpath, sizeof fpath)) {
        return;
    }
    buf = slurp(fpath, &sz);
    if (!buf || sz < 20 || memcmp(buf, "FNC\0", 4) != 0) {
        free(buf);
        return;
    }
    cnt = ru32(buf + 16);
    for (i = 0; i < cnt && 20u + (size_t)(i + 1) * 804u <= sz; i++) {
        const uint8_t *r = buf + 20u + (size_t)i * 804u;
        uint32_t np = ru32(r);
        if (np < 2 || np > 100) continue;
        for (j = 0; j + 1 < np; j++) {
            float x0 = (float)((double)(int32_t)ru32(r + 4u + j * 8u) * 0.17411 - cx);
            float z0 = (float)((double)(int32_t)ru32(r + 8u + j * 8u) * 0.17411 - cz);
            float x1 = (float)((double)(int32_t)ru32(r + 12u + j * 8u) * 0.17411 - cx);
            float z1 = (float)((double)(int32_t)ru32(r + 16u + j * 8u) * 0.17411 - cz);
            add_line(scene, x0, 87.f, z0, x1, 87.f, z1, 0.95f, 0.65f, 0.15f);
        }
    }
    free(buf);
}

static void update_attachments(WorldScene *scene);

int world_add_mission(WorldScene *scene, const Mission *mission,
                      const TerrainPatch *patch, const char *smp_path) {
    char dir[1024], objdir[1280], fam_path[1280], want[264], stem[256];
    const char *base, *dot;
    double cs, cx, cz;
    const double turn = 6.28318530717958647692 / 65536.0;
    int i;
    if (!scene || !mission || !patch || patch->size < 2) {
        return 0;
    }
    dirname_of(smp_path, dir, sizeof dir);
    if (find_ci(dir, "objects", objdir, sizeof objdir)) {
        return -1;
    }
    cs = (double)patch->cell_size;
    cx = ((double)patch->origin_x + (double)(patch->size - 1) * 0.5) * cs;
    cz = ((double)patch->origin_y + (double)(patch->size - 1) * 0.5) * cs;

    /* 1. Spawn embedded SMF ground INS instances using NCAPE.FAM. */
    if (mission->ins_blob && mission->ins_size >= 4) {
        FamEntry *fam = NULL;
        int nfam = 0;
        base = strrchr(smp_path, '/');
        base = base ? base + 1 : smp_path;
        dot = strrchr(base, '.');
        {
            size_t slen = dot ? (size_t)(dot - base) : strlen(base);
            if (slen >= sizeof stem) slen = sizeof stem - 1;
            memcpy(stem, base, slen);
            stem[slen] = 0;
        }
        snprintf(want, sizeof want, "%s.fam", stem);
        if (find_ci(dir, want, fam_path, sizeof fam_path) == 0 &&
            load_fam(fam_path, &fam, &nfam) == 0) {
            size_t pos = 0;
            while (pos + 4 <= mission->ins_size) {
                uint32_t rlen = ru32(mission->ins_blob + pos);
                const uint8_t *body = mission->ins_blob + pos + 4;
                if (rlen == 0 || pos + 4 + rlen > mission->ins_size) break;
                if ((rlen == 82 || rlen == 90 || rlen == 170) &&
                    (ru32(body + 0x10) & 0x1000u) == 0) {
                    double x = rf64(body + 0x14), y = rf64(body + 0x1c), z = rf64(body + 0x24);
                    const FamEntry *fe = fam_lookup(fam, nfam, ru16(body + 0x36));
                    if (fe && fe->model[0]) {
                        int mi = find_or_add_model(scene, fe, objdir);
                        if (mi >= 0 && scene->models[mi].valid) {
                            WorldInstance *g = realloc(scene->instances,
                                                       (size_t)(scene->ninstances + 1) * sizeof *g);
                            if (g) {
                                WorldInstance *wi;
                                scene->instances = g;
                                wi = &scene->instances[scene->ninstances++];
                                memset(wi, 0, sizeof *wi);
                                wi->model_idx = mi;
                                wi->x = (float)(x - cx);
                                wi->y = (float)y;
                                wi->z = (float)(z - cz);
                                wi->rot[0] = (float)(ru16(body + 0x2c) * turn);
                                wi->rot[1] = (float)(ru16(body + 0x2e) * turn);
                                wi->rot[2] = (float)(ru16(body + 0x30) * turn);
                                wi->focus_idx = -1;
                                wi->parent_idx = -1;
                            }
                        }
                    }
                }
                pos += 4 + rlen;
            }
            free(fam);
        }
    }

    /* 2. Spawn aircraft flights at their true route wp[0] + emit route lines. */
    for (i = 0; i < mission->nflights; i++) {
        const MissionFlight *f = &mission->flights[i];
        FamEntry fe;
        char fstem[32];
        char *fdot;
        int mi;
        uint32_t k, w;
        float bx, by, bz, yaw = 0.f;
        float lr = 0.95f, lg = 0.85f, lb = 0.25f;
        if (f->side == 1) { lr = 0.35f; lg = 0.72f; lb = 1.0f; }
        else if (f->side == 0) { lr = 1.0f; lg = 0.32f; lb = 0.28f; }
        if (!f->model[0]) continue;
        snprintf(fstem, sizeof fstem, "%s", f->model);
        fdot = strrchr(fstem, '.');
        if (fdot) *fdot = 0;
        memset(&fe, 0, sizeof fe);
        snprintf(fe.model, sizeof fe.model, "%s", fstem);
        {
            int16_t astate[256];
            const char *tag = NULL;
            const int16_t *sp = NULL;
            int s;
            for (s = 0; s < 256; s++) astate[s] = -1;
            if (!strcasecmp(fstem, "f18ed")) {
                if (f->speed_kts == 0) {
                    /* Parked on deck: gear doors open, wings folded, canopy ~35 deg open. */
                    astate[1] = 255; astate[4] = 255; astate[10] = 255; astate[14] = 100;
                    tag = "park"; sp = astate;
                } else if (f->alt_ft <= 1500 && f->speed_kts <= 220) {
                    /* Carrier/runway approach: gear doors, tailhook, flaps, slats. */
                    astate[1] = 255; astate[9] = 255; astate[10] = 255;
                    astate[11] = 220; astate[17] = 190;
                    tag = "app"; sp = astate;
                }
            } else if (!strcasecmp(fstem, "f14")) {
                if (f->speed_kts >= 350) {
                    astate[1] = 255; /* swept delta at high speed */
                    tag = "swp"; sp = astate;
                } else if (f->speed_kts >= 200) {
                    astate[1] = 100; /* mid-sweep at cruise */
                    tag = "mid"; sp = astate;
                } else if (f->alt_ft <= 1500 && f->speed_kts <= 220) {
                    astate[9] = 255; /* tailhook down on approach */
                    tag = "app"; sp = astate;
                }
            }
            mi = find_or_add_model_state(scene, &fe, objdir, tag, sp);
        }
        if (mi < 0 || !scene->models[mi].valid) continue;

        if (f->wp_count > 0 && f->first_wp < (uint32_t)mission->nwaypoints) {
            const MissionWaypoint *w0 = &mission->waypoints[f->first_wp];
            bx = (float)((double)w0->x - cx);
            by = w0->y;
            bz = (float)((double)w0->z - cz);
            /* Lift parked aircraft (alt=0) onto a nearby carrier deck (NITB5 y=11.19)
               or the local runway/terrain surface so they never sit underground. */
            if (f->alt_ft == 0 && f->speed_kts == 0) {
                int ui, on_ship = 0;
                for (ui = 0; ui < mission->nunits; ui++) {
                    const MissionUnit *u = &mission->units[ui];
                    if (u->kind == 2 && u->has_pos) {
                        float dx = u->x - w0->x, dz = u->z - w0->z;
                        if (dx * dx + dz * dz < 160.f * 160.f) {
                            by = 12.6f;
                            on_ship = 1;
                            break;
                        }
                    }
                }
                if (!on_ship) {
                    float gy = sample_patch_y(patch, (double)w0->x, (double)w0->z);
                    if (gy > by) by = gy + 1.5f;
                }
            }
            if (f->wp_count >= 2 && f->first_wp + 1 < (uint32_t)mission->nwaypoints) {
                const MissionWaypoint *w1 = &mission->waypoints[f->first_wp + 1];
                float dx = w1->x - w0->x, dz = w1->z - w0->z;
                /* Local -Z is nose-forward, and Ry(yaw)*(0,0,-1) = (-sin, 0, -cos). */
                if (dx * dx + dz * dz > 1.f) yaw = atan2f(-dx, -dz);
            }
            for (w = 0; w + 1 < f->wp_count &&
                        f->first_wp + w + 1 < (uint32_t)mission->nwaypoints; w++) {
                const MissionWaypoint *a = &mission->waypoints[f->first_wp + w];
                const MissionWaypoint *b = &mission->waypoints[f->first_wp + w + 1];
                add_line(scene,
                         (float)((double)a->x - cx), a->y, (float)((double)a->z - cz),
                         (float)((double)b->x - cx), b->y, (float)((double)b->z - cz),
                         lr, lg, lb);
            }
        } else {
            bx = 0.f;
            by = (float)f->alt_ft * 0.17411f;
            bz = 0.f;
        }
        for (k = 0; k < f->count && k < 4; k++) {
            static const float FR[4] = {0.f, 36.f, -40.f, -76.f};
            static const float FU[4] = {0.f, 2.f, 4.f, 6.f};
            static const float FB[4] = {0.f, 28.f, 32.f, 60.f};
            static const uint16_t PYLON_SLOT[9] = {
                11, 14, 17, 21, 23, 27, 29, 32, 35
            };
            float fx = -sinf(yaw), fz = -cosf(yaw);
            float rx = cosf(yaw), rz = -sinf(yaw);
            int parent_idx, st;
            WorldInstance *g = realloc(scene->instances,
                                       (size_t)(scene->ninstances + 1) * sizeof *g);
            WorldInstance *wi;
            if (!g) return -1;
            scene->instances = g;
            parent_idx = scene->ninstances++;
            wi = &scene->instances[parent_idx];
            memset(wi, 0, sizeof *wi);
            wi->model_idx = mi;
            wi->x = bx + rx * FR[k] - fx * FB[k];
            wi->y = by + FU[k];
            wi->z = bz + rz * FR[k] - fz * FB[k];
            wi->rot[0] = 0.f;
            wi->rot[1] = 0.f;
            wi->rot[2] = yaw;
            wi->anim_kind = 1;
            wi->anim_idx = i;
            wi->focus_idx = (k == 0) ? scene->nfocuses : -1;
            wi->parent_idx = -1;
            wi->form_right = FR[k];
            wi->form_up = FU[k];
            wi->form_back = FB[k];

            /* Attach resolved FNLOADDB weapon stores onto 0x70000 pylon sockets. */
            for (st = 0; st < f->nstores; st++) {
                const MissionStore *ms = &f->stores[st];
                const TdgSocket *sk = NULL;
                const TdgMesh *pm = &scene->models[mi].mesh;
                FamEntry wfe;
                uint16_t want_slot;
                uint32_t si;
                int wmi;
                WorldInstance *cg, *cw;
                if (ms->station >= 9 || !ms->model[0]) continue;
                want_slot = PYLON_SLOT[ms->station];
                for (si = 0; si < pm->nsockets; si++) {
                    if (pm->sockets[si].slot == want_slot) {
                        sk = &pm->sockets[si];
                        break;
                    }
                }
                if (!sk) continue;
                memset(&wfe, 0, sizeof wfe);
                snprintf(wfe.model, sizeof wfe.model, "%s", ms->model);
                wmi = find_or_add_model(scene, &wfe, objdir);
                if (wmi < 0 || !scene->models[wmi].valid) continue;
                cg = realloc(scene->instances,
                             (size_t)(scene->ninstances + 1) * sizeof *cg);
                if (!cg) return -1;
                scene->instances = cg;
                cw = &scene->instances[scene->ninstances++];
                memset(cw, 0, sizeof *cw);
                cw->model_idx = wmi;
                cw->focus_idx = -1;
                cw->parent_idx = parent_idx;
                cw->attach_x = sk->x;
                cw->attach_y = sk->y - 0.18f;
                cw->attach_z = sk->z;
                memcpy(cw->attach_rot, sk->m, sizeof cw->attach_rot);
                cw->has_attach_rot = 1;
            }
        }
        add_focus(scene, f->name, bx, by + 2.f, bz,
                  (float)cx + bx, (float)cz + bz, yaw, 190.f);
    }

    /* 3. Spawn mobile ships (y=0) and vehicles (y=ground) from mission->units. */
    for (i = 0; i < mission->nunits; i++) {
        const MissionUnit *u = &mission->units[i];
        FamEntry fe;
        char ustem[32];
        char *udot;
        int mi;
        float ux, uy, uz;
        if (!u->has_pos || !u->model[0]) continue;
        snprintf(ustem, sizeof ustem, "%s", u->model);
        udot = strrchr(ustem, '.');
        if (udot) *udot = 0;
        memset(&fe, 0, sizeof fe);
        snprintf(fe.model, sizeof fe.model, "%s", ustem);
        mi = find_or_add_model(scene, &fe, objdir);
        if (mi < 0 || !scene->models[mi].valid) continue;
        ux = (float)((double)u->x - cx);
        uz = (float)((double)u->z - cz);
        uy = (u->kind == 2) ? 0.f : sample_patch_y(patch, (double)u->x, (double)u->z);
        {
            int ship_idx, wake_mi;
            WorldInstance *g = realloc(scene->instances,
                                       (size_t)(scene->ninstances + 1) * sizeof *g);
            WorldInstance *wi;
            if (!g) return -1;
            scene->instances = g;
            ship_idx = scene->ninstances++;
            wi = &scene->instances[ship_idx];
            memset(wi, 0, sizeof *wi);
            wi->model_idx = mi;
            wi->x = ux;
            wi->y = uy;
            wi->z = uz;
            wi->rot[0] = 0.f;
            wi->rot[1] = 0.f;
            wi->rot[2] = u->yaw;
            wi->anim_kind = 2;
            wi->anim_idx = i;
            wi->focus_idx = (u->kind == 2) ? scene->nfocuses : -1;
            wi->parent_idx = -1;
            if (u->kind == 2) {
                wake_mi = find_or_add_wake_model(scene, ustem, objdir);
                if (wake_mi >= 0) {
                    WorldInstance *wg = realloc(scene->instances,
                                                (size_t)(scene->ninstances + 1) * sizeof *wg);
                    if (wg) {
                        WorldInstance *ww;
                        scene->instances = wg;
                        ww = &scene->instances[scene->ninstances++];
                        memset(ww, 0, sizeof *ww);
                        ww->model_idx = wake_mi;
                        ww->focus_idx = -1;
                        ww->parent_idx = ship_idx;
                    }
                }
            }
        }
        if (u->kind == 2) {
            add_focus(scene, u->label[0] ? u->label : u->model, ux, uy + 15.f, uz,
                      u->x, u->z, u->yaw, 380.f);
        }
    }

    /* 4. Register focus targets for embedded plug-in sites (rlen == 110). */
    if (mission->ins_blob && mission->ins_size >= 4) {
        size_t pos = 0;
        int site_idx = 0;
        while (pos + 4 <= mission->ins_size) {
            uint32_t rlen = ru32(mission->ins_blob + pos);
            const uint8_t *body = mission->ins_blob + pos + 4;
            if (rlen == 0 || pos + 4 + rlen > mission->ins_size) break;
            if (rlen == 110) {
                double x = rf64(body + 0x14), z = rf64(body + 0x24);
                float gy = sample_patch_y(patch, x, z);
                char slabel[48];
                site_idx++;
                snprintf(slabel, sizeof slabel, "Site %d", site_idx);
                add_focus(scene, slabel, (float)(x - cx), gy + 8.f, (float)(z - cz),
                          (float)x, (float)z, 0.f, 220.f);
            }
            pos += 4 + rlen;
        }
    }

    /* 5. Load national/airspace border polygons from Data/FENCE.DAT. */
    add_fences(scene, mission->game_root, cx, cz);

    update_attachments(scene);
    if (scene->nfocuses > 0) {
        scene->has_focus = 1;
        scene->focus_x = scene->focuses[0].x;
        scene->focus_y = scene->focuses[0].y;
        scene->focus_z = scene->focuses[0].z;
        scene->focus_extent = scene->focuses[0].extent;
    }
    return 0;
}

static float wrap_pi(float a) {
    const float pi = 3.14159265358979323846f;
    while (a > pi) a -= 2.f * pi;
    while (a < -pi) a += 2.f * pi;
    return a;
}

static void eval_route(const MissionWaypoint *wps, int n_wps, float default_kts,
                       float sim_time_sec, int is_air,
                       float *ox, float *oy, float *oz,
                       float *opitch, float *oroll, float *oyaw) {
    /* 1 knot = 1.68781 ft/s; 1 ft = 0.17411 world units. */
    const float wps_per_kt = 1.68781f * 0.17411f;
    float spd_kts = default_kts > 1.f ? default_kts : (is_air ? 350.f : 20.f);
    float rem;
    int s;
    *opitch = 0.f; *oroll = 0.f; *oyaw = 0.f;
    if (!wps || n_wps <= 0) {
        *ox = *oy = *oz = 0.f;
        return;
    }
    *ox = wps[0].x; *oy = wps[0].y; *oz = wps[0].z;
    if (n_wps < 2) {
        return;
    }
    if (sim_time_sec < 0.f) sim_time_sec = 0.f;
    rem = sim_time_sec * spd_kts * wps_per_kt;
    for (s = 0; s + 1 < n_wps; s++) {
        const MissionWaypoint *a = &wps[s];
        const MissionWaypoint *b = &wps[s + 1];
        float dx = b->x - a->x, dy = b->y - a->y, dz = b->z - a->z;
        float horiz = hypotf(dx, dz);
        float seg_len = sqrtf(dx * dx + dy * dy + dz * dz);
        float yaw = (horiz > 1.f) ? atan2f(-dx, -dz) : 0.f;
        float pitch = (horiz > 1.f) ? atan2f(dy, horiz) : 0.f;
        float seg_spd = a->speed_kts > 1.f ? a->speed_kts : spd_kts;
        if (s > 0 && seg_spd != spd_kts && seg_len > 1.f) {
            rem *= (seg_spd / spd_kts);
            spd_kts = seg_spd;
        }
        if (seg_len < 1e-3f) {
            continue;
        }
        if (rem <= seg_len || s + 2 >= n_wps) {
            float t = rem / seg_len;
            if (t > 1.f) t = 1.f;
            *ox = a->x + dx * t;
            *oy = a->y + dy * t;
            *oz = a->z + dz * t;
            *oyaw = yaw;
            *opitch = is_air ? pitch : 0.f;
            if (is_air && s + 2 < n_wps) {
                float dist_left = seg_len - rem;
                const float bank_zone = 600.f;
                if (dist_left < bank_zone) {
                    const MissionWaypoint *c = &wps[s + 2];
                    float ndx = c->x - b->x, ndz = c->z - b->z;
                    if (ndx * ndx + ndz * ndz > 1.f) {
                        float nyaw = atan2f(-ndx, -ndz);
                        float dyaw = wrap_pi(nyaw - yaw);
                        float w = 1.f - dist_left / bank_zone;
                        float roll = dyaw * 0.75f * w;
                        if (roll > 0.78f) roll = 0.78f;
                        if (roll < -0.78f) roll = -0.78f;
                        *oroll = roll;
                    }
                }
            }
            return;
        }
        rem -= seg_len;
    }
}

static void euler_mat3_col(const float rot[3], float m[9]) {
    float cx = cosf(rot[0]), sx = sinf(rot[0]);
    float cz = cosf(rot[1]), sz = sinf(rot[1]);
    float cy = cosf(rot[2]), sy = sinf(rot[2]);
    m[0] = cy * cz + sy * sx * sz;
    m[1] = cx * sz;
    m[2] = -sy * cz + cy * sx * sz;
    m[3] = -cy * sz + sy * sx * cz;
    m[4] = cx * cz;
    m[5] = sy * sz + cy * sx * cz;
    m[6] = sy * cx;
    m[7] = -sx;
    m[8] = cy * cx;
}

static void update_attachments(WorldScene *scene) {
    int i;
    for (i = 0; i < scene->ninstances; i++) {
        WorldInstance *cw = &scene->instances[i];
        const WorldInstance *pw;
        float pm[9];
        if (cw->parent_idx < 0 || cw->parent_idx >= scene->ninstances) continue;
        pw = &scene->instances[cw->parent_idx];
        euler_mat3_col(pw->rot, pm);
        cw->x = pw->x + pm[0] * cw->attach_x + pm[3] * cw->attach_y + pm[6] * cw->attach_z;
        cw->y = pw->y + pm[1] * cw->attach_x + pm[4] * cw->attach_y + pm[7] * cw->attach_z;
        cw->z = pw->z + pm[2] * cw->attach_x + pm[5] * cw->attach_y + pm[8] * cw->attach_z;
        if (cw->has_attach_rot) {
            /* Column-major pm * row-major attach_rot -> column-major cw->mat. */
            int r, c;
            for (c = 0; c < 3; c++) {
                for (r = 0; r < 3; r++) {
                    cw->mat[c * 3 + r] =
                        pm[0 * 3 + r] * cw->attach_rot[0 * 3 + c] +
                        pm[1 * 3 + r] * cw->attach_rot[1 * 3 + c] +
                        pm[2 * 3 + r] * cw->attach_rot[2 * 3 + c];
                }
            }
        } else {
            memcpy(cw->mat, pm, sizeof cw->mat);
        }
        cw->has_mat = 1;
    }
}

void world_update_mission(WorldScene *scene, const Mission *mission,
                          const TerrainPatch *patch, float sim_time_sec) {
    double cs, cx, cz;
    int i;
    if (!scene || !mission || !patch || patch->size < 2) {
        return;
    }
    cs = (double)patch->cell_size;
    cx = ((double)patch->origin_x + (double)(patch->size - 1) * 0.5) * cs;
    cz = ((double)patch->origin_y + (double)(patch->size - 1) * 0.5) * cs;
    for (i = 0; i < scene->ninstances; i++) {
        WorldInstance *wi = &scene->instances[i];
        float wx, wy, wz, pitch = 0.f, roll = 0.f, yaw = 0.f;
        if (wi->anim_kind == 1 && wi->anim_idx >= 0 && wi->anim_idx < mission->nflights) {
            const MissionFlight *f = &mission->flights[wi->anim_idx];
            if (f->wp_count == 0 || f->first_wp >= (uint32_t)mission->nwaypoints) continue;
            {
                int avail = mission->nwaypoints - (int)f->first_wp;
                int nw = (int)f->wp_count < avail ? (int)f->wp_count : avail;
                float fx, fz, rx, rz;
                eval_route(&mission->waypoints[f->first_wp], nw, (float)f->speed_kts,
                           sim_time_sec, 1, &wx, &wy, &wz, &pitch, &roll, &yaw);
                fx = -sinf(yaw); fz = -cosf(yaw);
                rx = cosf(yaw);  rz = -sinf(yaw);
                wi->x = (float)((double)wx - cx) + rx * wi->form_right - fx * wi->form_back;
                wi->y = wy + wi->form_up;
                wi->z = (float)((double)wz - cz) + rz * wi->form_right - fz * wi->form_back;
                wi->rot[0] = pitch;
                wi->rot[1] = roll;
                wi->rot[2] = yaw;
                if (wi->focus_idx >= 0 && wi->focus_idx < scene->nfocuses) {
                    scene->focuses[wi->focus_idx].x = (float)((double)wx - cx);
                    scene->focuses[wi->focus_idx].y = wy + 2.f;
                    scene->focuses[wi->focus_idx].z = (float)((double)wz - cz);
                    scene->focuses[wi->focus_idx].wx = wx;
                    scene->focuses[wi->focus_idx].wz = wz;
                    scene->focuses[wi->focus_idx].yaw = yaw;
                }
            }
        } else if (wi->anim_kind == 2 && wi->anim_idx >= 0 && wi->anim_idx < mission->nunits) {
            const MissionUnit *u = &mission->units[wi->anim_idx];
            if (!u->has_pos || u->n_wps < 2 || !u->wps) continue;
            eval_route(u->wps, u->n_wps, (u->kind == 2) ? 20.f : 15.f,
                       sim_time_sec, 0, &wx, &wy, &wz, &pitch, &roll, &yaw);
            wi->x = (float)((double)wx - cx);
            wi->y = (u->kind == 2) ? 0.f : sample_patch_y(patch, (double)wx, (double)wz);
            wi->z = (float)((double)wz - cz);
            wi->rot[0] = 0.f;
            wi->rot[1] = 0.f;
            wi->rot[2] = yaw;
            if (wi->focus_idx >= 0 && wi->focus_idx < scene->nfocuses) {
                scene->focuses[wi->focus_idx].x = wi->x;
                scene->focuses[wi->focus_idx].y = wi->y + 15.f;
                scene->focuses[wi->focus_idx].z = wi->z;
                scene->focuses[wi->focus_idx].wx = wx;
                scene->focuses[wi->focus_idx].wz = wz;
                scene->focuses[wi->focus_idx].yaw = yaw;
            }
        }
    }
    update_attachments(scene);
}
