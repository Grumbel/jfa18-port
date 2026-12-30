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
                     float x, float y, float z, float wx, float wz, float ext) {
    WorldFocus *g = realloc(s->focuses, (size_t)(s->nfocuses + 1) * sizeof *g);
    WorldFocus *f;
    if (!g) return -1;
    s->focuses = g;
    f = &s->focuses[s->nfocuses++];
    snprintf(f->label, sizeof f->label, "%s", label);
    f->x = x; f->y = y; f->z = z; f->wx = wx; f->wz = wz; f->extent = ext;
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
                                wi->model_idx = mi;
                                wi->x = (float)(x - cx);
                                wi->y = (float)y;
                                wi->z = (float)(z - cz);
                                wi->rot[0] = (float)(ru16(body + 0x2c) * turn);
                                wi->rot[1] = (float)(ru16(body + 0x2e) * turn);
                                wi->rot[2] = (float)(ru16(body + 0x30) * turn);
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
        mi = find_or_add_model(scene, &fe, objdir);
        if (mi < 0 || !scene->models[mi].valid) continue;

        if (f->wp_count > 0 && f->first_wp < (uint32_t)mission->nwaypoints) {
            const MissionWaypoint *w0 = &mission->waypoints[f->first_wp];
            bx = (float)((double)w0->x - cx);
            by = w0->y;
            bz = (float)((double)w0->z - cz);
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
            WorldInstance *g = realloc(scene->instances,
                                       (size_t)(scene->ninstances + 1) * sizeof *g);
            WorldInstance *wi;
            if (!g) return -1;
            scene->instances = g;
            wi = &scene->instances[scene->ninstances++];
            wi->model_idx = mi;
            wi->x = bx + (float)k * 32.f;
            wi->y = by + (float)k * 2.f;
            wi->z = bz - (float)k * 36.f;
            wi->rot[0] = 0.f;
            wi->rot[1] = 0.f;
            wi->rot[2] = yaw;
        }
        add_focus(scene, f->name, bx + 20.f, by + 2.f, bz - 20.f,
                  (float)cx + bx + 20.f, (float)cz + bz - 20.f, 190.f);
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
            WorldInstance *g = realloc(scene->instances,
                                       (size_t)(scene->ninstances + 1) * sizeof *g);
            WorldInstance *wi;
            if (!g) return -1;
            scene->instances = g;
            wi = &scene->instances[scene->ninstances++];
            wi->model_idx = mi;
            wi->x = ux;
            wi->y = uy;
            wi->z = uz;
            wi->rot[0] = 0.f;
            wi->rot[1] = 0.f;
            wi->rot[2] = u->yaw;
        }
        if (u->kind == 2) {
            add_focus(scene, u->label[0] ? u->label : u->model, ux, uy + 15.f, uz,
                      u->x, u->z, 380.f);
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
                          (float)x, (float)z, 220.f);
            }
            pos += 4 + rlen;
        }
    }

    if (scene->nfocuses > 0) {
        scene->has_focus = 1;
        scene->focus_x = scene->focuses[0].x;
        scene->focus_y = scene->focuses[0].y;
        scene->focus_z = scene->focuses[0].z;
        scene->focus_extent = scene->focuses[0].extent;
    }
    return 0;
}
