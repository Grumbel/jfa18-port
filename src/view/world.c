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
            moff = 0x66u + (rflag == 3u ? 8u : (rflag == 4u ? 0x68u : 0u));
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

static int find_or_add_model(WorldScene *s, const FamEntry *fe, const char *objdir) {
    const char *name = fe->model;
    int i, t;
    char want[48], full[1280], err[160];
    uint8_t *bytes;
    size_t sz = 0;
    for (i = 0; i < s->nmodels; i++) {
        if (!strcasecmp(s->models[i].name, name)) {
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
    snprintf(s->models[i].name, sizeof s->models[i].name, "%s", name);
    snprintf(want, sizeof want, "%s.3dg", name);
    if (find_ci(objdir, want, full, sizeof full)) {
        return i;
    }
    bytes = slurp(full, &sz);
    if (!bytes) {
        return i;
    }
    if (tdg_load(bytes, sz, &s->models[i].mesh, err, sizeof err) == 0 &&
        s->models[i].mesh.nfaces > 0) {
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
    memset(s, 0, sizeof *s);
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
        if (rlen == 82) {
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
                            out->instances[out->ninstances].model_idx = mi;
                            out->instances[out->ninstances].x = (float)(x - cx);
                            out->instances[out->ninstances].y = (float)y;
                            out->instances[out->ninstances].z = (float)(z - cz);
                            out->instances[out->ninstances].rot[0] = (float)(ru16(body + 0x2c) * turn);
                            out->instances[out->ninstances].rot[1] = (float)(ru16(body + 0x2e) * turn);
                            out->instances[out->ninstances].rot[2] = (float)(ru16(body + 0x30) * turn);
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

int world_add_mission(WorldScene *scene, const Mission *mission,
                      const TerrainPatch *patch, const char *smp_path) {
    char dir[1024], objdir[1280];
    double cs, cx, cz;
    float yaw = 0.f;
    int i;
    if (!scene || !mission || !patch || patch->size < 2 || mission->nflights <= 0) {
        return 0;
    }
    dirname_of(smp_path, dir, sizeof dir);
    if (find_ci(dir, "objects", objdir, sizeof objdir)) {
        return -1;
    }
    cs = (double)patch->cell_size;
    cx = ((double)patch->origin_x + (double)(patch->size - 1) * 0.5) * cs;
    cz = ((double)patch->origin_y + (double)(patch->size - 1) * 0.5) * cs;
    if (mission->nwaypoints >= 2) {
        float dx = mission->waypoints[1].x - mission->waypoints[0].x;
        float dz = mission->waypoints[1].z - mission->waypoints[0].z;
        if (dx * dx + dz * dz > 1.f) {
            yaw = atan2f(dx, dz);
        }
    }
    for (i = 0; i < mission->nflights; i++) {
        const MissionFlight *f = &mission->flights[i];
        char stem[32];
        char *dot;
        int mi;
        uint32_t k;
        float bx, by, bz;
        if (!f->model[0]) continue;
        snprintf(stem, sizeof stem, "%s", f->model);
        dot = strrchr(stem, '.');
        if (dot) *dot = 0;
        {
            FamEntry fe;
            memset(&fe, 0, sizeof fe);
            snprintf(fe.model, sizeof fe.model, "%s", stem);
            mi = find_or_add_model(scene, &fe, objdir);
        }
        if (mi < 0 || !scene->models[mi].valid) continue;
        if (i == 0 && mission->nwaypoints > 0) {
            bx = (float)((double)mission->waypoints[0].x - cx);
            by = mission->waypoints[0].y;
            bz = (float)((double)mission->waypoints[0].z - cz);
        } else {
            /* Spread additional flights near the patch center at their real altitude. */
            float angle = (float)i * 1.1f;
            float dist = 120.f + (float)(i % 6) * 140.f;
            bx = cosf(angle) * dist;
            by = (float)f->alt_ft * 0.17411f;
            bz = sinf(angle) * dist;
        }
        for (k = 0; k < f->count && k < 4; k++) {
            WorldInstance *g = realloc(scene->instances,
                                       (size_t)(scene->ninstances + 1) * sizeof *g);
            WorldInstance *wi;
            if (!g) return -1;
            scene->instances = g;
            wi = &scene->instances[scene->ninstances++];
            wi->model_idx = mi;
            /* Loose fingertip/echelon formation so wingmen are clearly visible. */
            wi->x = bx + (float)k * 32.f;
            wi->y = by + (float)k * 2.f;
            wi->z = bz - (float)k * 36.f;
            wi->rot[0] = 0.f;
            wi->rot[1] = 0.f;
            wi->rot[2] = yaw;
        }
        if (i == 0) {
            scene->has_focus = 1;
            scene->focus_x = bx + 28.f;
            scene->focus_y = by + 2.f;
            scene->focus_z = bz - 30.f;
            scene->focus_extent = 190.f;
        }
    }
    return 0;
}
