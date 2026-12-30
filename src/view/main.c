/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */

/* fa18view — look at Jane's F/A-18 meshes and pictures.
   Drag to turn a mesh. The wheel zooms. Left and Right step through
   the directory. 1, 2 and 3 choose the face set. W toggles wireframe.
   T switches between both face sets and the textured set. */

#include "glview.h"
#include "image.h"
#include "mission.h"
#include "tdg.h"
#include "terrain.h"
#include "world.h"

#include <SDL3/SDL.h>
#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int ends_with(const char *name, const char *ext) {
    size_t n = strlen(name), e = strlen(ext);
    size_t i;
    if (n < e) {
        return 0;
    }
    for (i = 0; i < e; i++) {
        if (tolower((unsigned char)name[n - e + i]) != tolower((unsigned char)ext[i])) {
            return 0;
        }
    }
    return 1;
}

static int is_mesh(const char *name) { return ends_with(name, ".3dg"); }
static int is_terrain(const char *name) { return ends_with(name, ".smp"); }
static int is_mission(const char *name) { return ends_with(name, ".cmf"); }
static int is_picture(const char *name) {
    return ends_with(name, ".pcx") || ends_with(name, ".bmp") || ends_with(name, ".tga");
}

static int cmp_str(const void *a, const void *b) {
    return strcasecmp(*(char *const *)a, *(char *const *)b);
}

static int collect(const char *dir, char ***out, int pictures_too) {
    DIR *d = opendir(dir);
    struct dirent *ent;
    char **list = NULL;
    int n = 0, cap = 0;
    if (!d) {
        return -1;
    }
    while ((ent = readdir(d))) {
        char *copy;
        if (!is_mesh(ent->d_name) && !(pictures_too && is_picture(ent->d_name))) {
            continue;
        }
        if (n == cap) {
            char **grown;
            int k;
            cap = cap ? cap * 2 : 64;
            grown = realloc(list, (size_t)cap * sizeof *list);
            if (!grown) {
                for (k = 0; k < n; k++) {
                    free(list[k]);
                }
                free(list);
                closedir(d);
                return -1;
            }
            list = grown;
        }
        copy = malloc(strlen(dir) + strlen(ent->d_name) + 2);
        if (!copy) {
            int k;
            for (k = 0; k < n; k++) {
                free(list[k]);
            }
            free(list);
            closedir(d);
            return -1;
        }
        sprintf(copy, "%s/%s", dir, ent->d_name);
        list[n++] = copy;
    }
    closedir(d);
    qsort(list, (size_t)n, sizeof *list, cmp_str);
    *out = list;
    return n;
}

static char *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    long len;
    char *buf;
    if (!f) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) || (len = ftell(f)) < 0 || fseek(f, 0, SEEK_SET)) {
        fclose(f);
        return NULL;
    }
    buf = malloc((size_t)len + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    if (fread(buf, 1, (size_t)len, f) != (size_t)len) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    buf[len] = 0;
    *size = (size_t)len;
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

static int same_name(const char *a, const char *b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return 0;
        }
        a++;
        b++;
    }
    return *a == 0 && *b == 0;
}

static void load_objpal_for(const char *mesh_path, TdgMesh *mesh) {
    char dir[1024];
    char **files = NULL;
    int nfiles, i;
    dirname_of(mesh_path, dir, sizeof dir);
    nfiles = collect(dir, &files, 1);
    for (i = 0; i < nfiles; i++) {
        const char *base = strrchr(files[i], '/');
        base = base ? base + 1 : files[i];
        if (same_name(base, "objpal.pcx")) {
            FILE *f = fopen(files[i], "rb");
            long sz;
            uint8_t marker, pal[768];
            if (f) {
                if (!fseek(f, 0, SEEK_END) && (sz = ftell(f)) >= 769 &&
                    !fseek(f, sz - 769, SEEK_SET) && fread(&marker, 1, 1, f) == 1 &&
                    marker == 12 && fread(pal, 1, 768, f) == 768) {
                    tdg_apply_palette(mesh, pal);
                }
                fclose(f);
            }
            break;
        }
    }
    for (i = 0; i < nfiles; i++) free(files[i]);
    free(files);
}

static void load_textures(const char *mesh_path, const TdgMesh *mesh, Image *textures) {
    char dir[1024];
    char **files = NULL;
    int nfiles, i, t;
    dirname_of(mesh_path, dir, sizeof dir);
    nfiles = collect(dir, &files, 1);
    for (t = 0; t < (int)mesh->ntex; t++) {
        char err[128];
        memset(&textures[t], 0, sizeof textures[t]);
        if (!mesh->textures[t][0]) {
            continue;
        }
        for (i = 0; i < nfiles; i++) {
            const char *base = strrchr(files[i], '/');
            base = base ? base + 1 : files[i];
            if (!same_name(base, mesh->textures[t])) {
                continue;
            }
            if (image_load_file(files[i], &textures[t], err, sizeof err)) {
                fprintf(stderr, "%s: %s\n", files[i], err);
            }
            break;
        }
    }
    for (i = 0; i < nfiles; i++) {
        free(files[i]);
    }
    free(files);
}

static int write_ppm(const char *path, const uint8_t *rgb, int w, int h) {
    FILE *f = fopen(path, "wb");
    if (!f) {
        return -1;
    }
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    if (fwrite(rgb, 1, (size_t)w * (size_t)h * 3, f) != (size_t)w * (size_t)h * 3) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

/* The header radius is the farthest file vertex. Copies baked for a
   0x40000 placement are not part of that check. */
static float max_radius(const TdgMesh *mesh) {
    float m = 0;
    uint32_t i;
    for (i = 0; i < mesh->src_nverts; i++) {
        float r = mesh->verts[i].x * mesh->verts[i].x +
                  mesh->verts[i].y * mesh->verts[i].y +
                  mesh->verts[i].z * mesh->verts[i].z;
        if (r > m) {
            m = r;
        }
    }
    return sqrtf(m);
}

static int check_dir(const char *dir) {
    char **files = NULL;
    int n, i, bad = 0, empty = 0, faces = 0, lines = 0, points = 0;
    n = collect(dir, &files, 0);
    if (n < 0) {
        fprintf(stderr, "cannot read %s\n", dir);
        return 1;
    }
    for (i = 0; i < n; i++) {
        size_t sz = 0;
        char *bytes = read_file(files[i], &sz);
        TdgMesh mesh;
        char err[160];
        float ratio;
        const char *base = strrchr(files[i], '/');
        base = base ? base + 1 : files[i];
        if (!bytes || tdg_load((uint8_t *)bytes, sz, &mesh, err, sizeof err)) {
            fprintf(stderr, "%s: %s\n", base, bytes ? err : "read failed");
            bad++;
            free(bytes);
            continue;
        }
        ratio = mesh.radius > 0 ? max_radius(&mesh) / mesh.radius : 0;
        if (mesh.nverts && (ratio < 0.95f || ratio > 1.08f)) {
            fprintf(stderr, "%s: radius %.5f vs farthest vertex %.5f\n",
                    base, mesh.radius, max_radius(&mesh));
            bad++;
        }
        if (mesh.dropped) {
            fprintf(stderr, "%s: %u faces had an index past the vertex list\n",
                    base, mesh.dropped);
            bad++;
        }
        if (!mesh.nfaces && !mesh.nlines && !mesh.npoints) {
            empty++;
            printf("  empty: %s (%u verts)\n", base, mesh.nverts);
        }
        faces += (int)mesh.nfaces;
        lines += (int)mesh.nlines;
        points += (int)mesh.npoints;
        tdg_free(&mesh);
        free(bytes);
    }
    printf("%d meshes, %d failed, %d empty, %d faces, %d lines, %d lights kept\n",
           n, bad, empty, faces, lines, points);
    for (i = 0; i < n; i++) {
        free(files[i]);
    }
    free(files);
    return bad ? 1 : 0;
}

static void usage(void) {
    fprintf(stderr,
            "Usage: fa18view [--shot FILE] [--size WxH] [--yaw DEG] [--pitch DEG]\n"
            "                [--zoom N] [--wire] [--region X,Y] [--patch N] [--check]\n"
            "                FILE-OR-DIRECTORY\n"
            "\n"
            "Shows a .3dg mesh, a .smp terrain patch, a .cmf mission, or a\n"
            ".pcx/.bmp/.tga picture from a Jane's F/A-18 install. A directory\n"
            "and Right move through the files there (or pan a .smp map). Drag to\n"
            "orbit, the wheel zooms. Keys 1, 2 and 3 pick the face set, W draws\n"
            "edges, and T switches between both face sets and the textured set.\n"
            "\n"
            "  --shot FILE     Write one PPM and do not open a window\n"
            "  --size WxH      Picture size, by default 800x600\n"
            "  --yaw DEG       Turn around Y, by default 34\n"
            "  --pitch DEG     Look down, by default 26\n"
            "  --zoom N        Frame scale, by default 1\n"
            "  --region X,Y    Center cell for .smp terrain (default 720,2480)\n"
            "  --patch N       Cells per side for .smp terrain (default 128)\n"
            "  --focus N       Mission entity index to focus (Tab/[ / ] cycles)\n"
            "  --time SEC      Advance mission playback to SEC seconds\n"
            "  --chase         Lock camera behind focused flight/ship heading\n"
            "  --cockpit       First-person pilot eye view with HUD (V toggles)\n"
            "  --hud           Draw F/A-18E HUD overlay (H toggles; auto in --chase)\n"
            "  --loadout FILE  Attach .LOT weapon stores to standalone aircraft .3dg\n"
            "  --state S=V     Set .3dg anim_state slot S (0..255) to V (0..255)\n"
            "  --wire          Draw edges\n"
            "  --faces 1|2|3   1 textured faces, 2 plain faces, 3 both (default)\n"
            "  --check         Parse every .3dg in a directory and report mismatches\n"
            "\n"
            "In terrain/mission view, press F to toggle free-fly camera (WASD + Q/E,\n"
            "Shift boosts speed, drag to look). In mission view, C toggles chase\n"
            "camera, Space plays/pauses routes, - / = change speed (1x..64x), and\n"
            "R resets time to 0.\n");
}

typedef struct {
    TdgMesh mesh;
    TerrainPatch terrain;
    WorldScene world;
    Mission mission;
    Image *textures;
    Image picture;
    int is_picture;
    int is_terrain;
    char title[256];
} View;

static int16_t g_anim_state[256];
static int g_has_anim_state = 0;

static void view_clear(View *v) {
    uint32_t i;
    if (v->textures) {
        for (i = 0; i < v->mesh.ntex; i++) {
            image_free(&v->textures[i]);
        }
        free(v->textures);
    }
    tdg_free(&v->mesh);
    world_free(&v->world);
    terrain_free(&v->terrain);
    mission_free(&v->mission);
    image_free(&v->picture);
    memset(v, 0, sizeof *v);
}

static int view_load(View *v, const char *path, int rx, int ry, int has_region, int patch) {
    size_t sz = 0;
    char *bytes;
    char err[160];
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    view_clear(v);
    if (is_mission(path)) {
        char smp[1280];
        int i, cx = rx, cy = ry;
        if (mission_load(path, &v->mission, err, sizeof err)) {
            fprintf(stderr, "%s: %s\n", base, err);
            return -1;
        }
        static const char *const WX_NAMES[5] = {"Clear", "Fair", "Overcast", "Foul", "Storm"};
        printf("%s  \"%s\"  %d flights  %d units  %d wps  %d plugins  %d ins",
               base, v->mission.title, v->mission.nflights, v->mission.nunits,
               v->mission.nwaypoints, v->mission.nplugins, v->mission.n_ins);
        if (v->mission.has_env) {
            printf("  %02d:%02d %s", v->mission.time_hour, v->mission.time_min,
                   WX_NAMES[v->mission.weather >= 0 && v->mission.weather <= 4 ? v->mission.weather : 0]);
        }
        printf("\n");
        for (i = 0; i < v->mission.nflights; i++) {
            const MissionFlight *f = &v->mission.flights[i];
            printf("  [%2d] %ux %-22s (%-12s) side=%u wp=%u..+%u alt=%uft spd=%ukts%s%s\n",
                   i, f->count, f->name, f->model, f->side, f->first_wp, f->wp_count,
                   f->alt_ft, f->speed_kts,
                   f->loadout_name[0] ? " load=" : "", f->loadout_name);
        }
        for (i = 0; i < v->mission.nunits; i++) {
            const MissionUnit *u = &v->mission.units[i];
            if (u->kind == 2) {
                printf("  [ship] %-20s (%-10s) side=%u pos=(%.0f,%.0f)\n",
                       u->label, u->model, u->side, u->x, u->z);
            }
        }
        if (!has_region) {
            if (v->mission.nwaypoints > 0) {
                cx = (int)(v->mission.waypoints[0].x / 285.61328f);
                cy = (int)(v->mission.waypoints[0].z / 285.61328f);
            } else if (v->mission.max_x > v->mission.min_x) {
                cx = (int)((v->mission.min_x + v->mission.max_x) * 0.5f / 285.61328f);
                cy = (int)((v->mission.min_z + v->mission.max_z) * 0.5f / 285.61328f);
            }
        }
        snprintf(smp, sizeof smp, "%s/Ncape/NCAPE.SMP", v->mission.game_root);
        if (terrain_load_patch(smp, cx, cy, patch, &v->terrain, err, sizeof err)) {
            fprintf(stderr, "%s: %s\n", smp, err);
            return -1;
        }
        world_load_for_patch(smp, &v->terrain, &v->world, err, sizeof err);
        world_add_mission(&v->world, &v->mission, &v->terrain, smp);
        v->is_terrain = 1;
        snprintf(v->title, sizeof v->title,
                 "%s  \"%s\"  %d flights  %d objs",
                 base, v->mission.title, v->mission.nflights, v->world.ninstances);
        return 0;
    }
    if (is_terrain(path)) {
        if (terrain_load_patch(path, rx, ry, patch, &v->terrain, err, sizeof err)) {
            fprintf(stderr, "%s: %s\n", base, err);
            return -1;
        }
        world_load_for_patch(path, &v->terrain, &v->world, err, sizeof err);
        v->is_terrain = 1;
        snprintf(v->title, sizeof v->title,
                 "%s  %dx%d cells @ (%d,%d)  %d objs (%d models)",
                 base, v->terrain.size, v->terrain.size,
                 v->terrain.origin_x, v->terrain.origin_y,
                 v->world.ninstances, v->world.nmodels);
        printf("%s\n", v->title);
        return 0;
    }
    bytes = read_file(path, &sz);
    if (!bytes) {
        fprintf(stderr, "%s: cannot read\n", path);
        return -1;
    }
    if (is_picture(path)) {
        if (image_load_mem((uint8_t *)bytes, sz, &v->picture, err, sizeof err)) {
            fprintf(stderr, "%s: %s\n", base, err);
            free(bytes);
            return -1;
        }
        v->is_picture = 1;
        snprintf(v->title, sizeof v->title, "%s  %dx%d", base, v->picture.w, v->picture.h);
    } else {
        uint32_t n8 = 0, n3 = 0, i;
        if (tdg_load_state((uint8_t *)bytes, sz, g_has_anim_state ? g_anim_state : NULL,
                           &v->mesh, err, sizeof err)) {
            fprintf(stderr, "%s: %s\n", base, err);
            free(bytes);
            return -1;
        }
        load_objpal_for(path, &v->mesh);
        v->textures = calloc(v->mesh.ntex ? v->mesh.ntex : 1, sizeof *v->textures);
        if (v->mesh.ntex) {
            load_textures(path, &v->mesh, v->textures);
        }
        for (i = 0; i < v->mesh.nfaces; i++) {
            if (v->mesh.faces[i].kind == 0x8001 || v->mesh.faces[i].kind == 0x8000) {
                n8++;
            } else {
                n3++;
            }
        }
        snprintf(v->title, sizeof v->title,
                 "%s  %u verts  %u tex  %u plain  %u lines  %u lights",
                 base, v->mesh.src_nverts, n8, n3, v->mesh.nlines, v->mesh.npoints);
        printf("%s\n", v->title);
        if (v->mesh.ntex) {
            printf("  textures:");
            for (i = 0; i < v->mesh.ntex; i++) {
                printf(" %s", v->mesh.textures[i]);
            }
            printf("\n");
        }
    }
    free(bytes);
    return 0;
}

static void fill_hud_data(const View *view, int focus_idx, float sim_time, HudData *hud) {
    const WorldFocus *wf;
    int i;
    memset(hud, 0, sizeof *hud);
    hud->sim_time = sim_time;
    if (!view || view->world.nfocuses <= 0) return;
    wf = &view->world.focuses[focus_idx % view->world.nfocuses];
    snprintf(hud->label, sizeof hud->label, "%s", wf->label);
    hud->alt_ft = wf->y / 0.17411f;
    hud->hdg_deg = -wf->yaw * (180.f / 3.14159265f);
    while (hud->hdg_deg < 0.f) hud->hdg_deg += 360.f;
    while (hud->hdg_deg >= 360.f) hud->hdg_deg -= 360.f;
    for (i = 0; i < view->world.ninstances; i++) {
        const WorldInstance *wi = &view->world.instances[i];
        if (wi->focus_idx != focus_idx) continue;
        hud->pitch_deg = wi->rot[0] * (180.f / 3.14159265f);
        hud->roll_deg = wi->rot[1] * (180.f / 3.14159265f);
        if (wi->anim_kind == 1 && wi->anim_idx >= 0 && wi->anim_idx < view->mission.nflights) {
            const MissionFlight *f = &view->mission.flights[wi->anim_idx];
            hud->alt_ft = wi->y / 0.17411f;
            hud->speed_kts = (float)f->speed_kts;
            hud->is_air = 1;
            snprintf(hud->loadout, sizeof hud->loadout, "%s", f->loadout_name);
            if (f->wp_count >= 2 && f->first_wp < (uint32_t)view->mission.nwaypoints) {
                const float wps_per_kt = 1.68781f * 0.17411f;
                const float nm_units = 6076.12f * 0.17411f;
                int avail = view->mission.nwaypoints - (int)f->first_wp;
                int nw = (int)f->wp_count < avail ? (int)f->wp_count : avail;
                const MissionWaypoint *wps = &view->mission.waypoints[f->first_wp];
                float spd = f->speed_kts > 1 ? (float)f->speed_kts : 350.f;
                float rem = (sim_time > 0.f ? sim_time : 0.f) * spd * wps_per_kt;
                int s;
                for (s = 0; s + 1 < nw; s++) {
                    float dx = wps[s + 1].x - wps[s].x;
                    float dy = wps[s + 1].y - wps[s].y;
                    float dz = wps[s + 1].z - wps[s].z;
                    float seg = sqrtf(dx * dx + dy * dy + dz * dz);
                    float seg_spd = wps[s].speed_kts > 1.f ? wps[s].speed_kts : spd;
                    if (s > 0 && seg_spd != spd && seg > 1.f) {
                        rem *= (seg_spd / spd);
                        spd = seg_spd;
                    }
                    if (seg < 1e-3f) continue;
                    if (rem <= seg || s + 2 >= nw) {
                        float left = seg - rem;
                        if (left < 0.f) left = 0.f;
                        hud->has_wp = 1;
                        hud->wp_idx = s + 2;
                        hud->wp_total = nw;
                        hud->wp_dist_nm = left / nm_units;
                        hud->wp_brg_deg = -atan2f(-dx, -dz) * (180.f / 3.14159265f);
                        while (hud->wp_brg_deg < 0.f) hud->wp_brg_deg += 360.f;
                        while (hud->wp_brg_deg >= 360.f) hud->wp_brg_deg -= 360.f;
                        break;
                    }
                    rem -= seg;
                }
            }
        } else if (wi->anim_kind == 2 && wi->anim_idx >= 0 && wi->anim_idx < view->mission.nunits) {
            hud->alt_ft = wi->y / 0.17411f;
            hud->speed_kts = (view->mission.units[wi->anim_idx].kind == 2) ? 20.f : 15.f;
        }
        break;
    }
    if (view->mission.has_env) {
        int tot = view->mission.time_hour * 3600 + view->mission.time_min * 60 +
                  (int)(sim_time > 0.f ? sim_time : 0.f);
        tot = ((tot % 86400) + 86400) % 86400;
        hud->has_clock = 1;
        hud->clock_h = tot / 3600;
        hud->clock_m = (tot / 60) % 60;
        hud->clock_s = tot % 60;
    }
    /* Nearest NCAPELAB.DAT theater landmark (airbase, city, or sea/fjord). */
    if (view->mission.game_root[0]) {
        typedef struct { char name[32]; float wx, wz; uint32_t kind; } NavLbl;
        static NavLbl lbls[64];
        static int nlbls = -1;
        if (nlbls < 0) {
            char lpath[1280];
            FILE *lf;
            nlbls = 0;
            snprintf(lpath, sizeof lpath, "%s/Data/NCAPELAB.DAT", view->mission.game_root);
            lf = fopen(lpath, "rb");
            if (lf) {
                uint8_t hdr[20];
                if (fread(hdr, 1, 20, lf) == 20 && memcmp(hdr, "WLF\0", 4) == 0) {
                    uint32_t cnt = (uint32_t)hdr[16] | ((uint32_t)hdr[17] << 8) |
                                   ((uint32_t)hdr[18] << 16) | ((uint32_t)hdr[19] << 24);
                    uint32_t li;
                    uint8_t rec[376];
                    for (li = 0; li < cnt && nlbls < 64; li++) {
                        int32_t rx, rz;
                        uint32_t kind;
                        if (fread(rec, 1, 376, lf) != 376) break;
                        kind = (uint32_t)rec[0x13c] | ((uint32_t)rec[0x13d] << 8) |
                               ((uint32_t)rec[0x13e] << 16) | ((uint32_t)rec[0x13f] << 24);
                        if (kind == 0) continue; /* skip broad country names */
                        rx = (int32_t)((uint32_t)rec[0x118] | ((uint32_t)rec[0x119] << 8) |
                                       ((uint32_t)rec[0x11a] << 16) | ((uint32_t)rec[0x11b] << 24));
                        rz = (int32_t)((uint32_t)rec[0x120] | ((uint32_t)rec[0x121] << 8) |
                                       ((uint32_t)rec[0x122] << 16) | ((uint32_t)rec[0x123] << 24));
                        memcpy(lbls[nlbls].name, rec, 31);
                        lbls[nlbls].name[31] = 0;
                        lbls[nlbls].wx = (float)rx * 0.17411f;
                        lbls[nlbls].wz = (float)rz * 0.17411f;
                        lbls[nlbls].kind = kind;
                        nlbls++;
                    }
                }
                fclose(lf);
            }
        }
        {
            const float nm_units = 6076.12f * 0.17411f;
            float best_d = 1e30f;
            int li, best_i = -1;
            for (li = 0; li < nlbls; li++) {
                float dx = wf->wx - lbls[li].wx;
                float dz = wf->wz - lbls[li].wz;
                float d = dx * dx + dz * dz;
                if (d < best_d) { best_d = d; best_i = li; }
            }
            if (best_i >= 0) {
                snprintf(hud->area_name, sizeof hud->area_name, "%s", lbls[best_i].name);
                hud->area_dist_nm = sqrtf(best_d) / nm_units;
            }
        }
    }
}

static void cockpit_eye(const View *view, int focus_idx,
                        float *ex, float *ey, float *ez,
                        float *yaw, float *pitch, float *roll) {
    int i;
    for (i = 0; i < view->world.ninstances; i++) {
        const WorldInstance *wi = &view->world.instances[i];
        if (wi->focus_idx != focus_idx) continue;
        {
            float p = wi->rot[0], r = wi->rot[1], y = wi->rot[2];
            float cx = cosf(p), sx = sinf(p), cz = cosf(r), sz = sinf(r);
            float cy = cosf(y), sy = sinf(y);
            /* Local pilot eye above nose behind HUD glass: (0, 0.85, -3.10) */
            float lx = 0.f, ly = 0.85f, lz = -3.10f;
            if (wi->anim_kind == 2) { ly = 18.f; lz = -30.f; }
            *ex = wi->x + (cy * cz + sy * sx * sz) * lx + (-cy * sz + sy * sx * cz) * ly + (sy * cx) * lz;
            *ey = wi->y + (cx * sz) * lx + (cx * cz) * ly + (-sx) * lz;
            *ez = wi->z + (-sy * cz + cy * sx * sz) * lx + (sy * sz + cy * sx * cz) * ly + (cy * cx) * lz;
            *yaw = -y;
            *pitch = -p;
            *roll = -r;
            return;
        }
    }
    *ex = view->world.focuses[focus_idx].x;
    *ey = view->world.focuses[focus_idx].y;
    *ez = view->world.focuses[focus_idx].z;
    *yaw = -view->world.focuses[focus_idx].yaw;
    *pitch = 0.f;
    *roll = 0.f;
}

static void upload_view(GlView *gl, const View *view);

static void apply_focus(View *view, GlView *gl, SDL_Window *window,
                        const char *file_path, int *focus_idx,
                        int *region_x, int *region_y, int *has_region, int patch) {
    int fi;
    const WorldFocus *wf;
    const char *base = strrchr(file_path, '/');
    base = base ? base + 1 : file_path;
    if (view->world.nfocuses <= 0) {
        return;
    }
    fi = *focus_idx % view->world.nfocuses;
    if (fi < 0) fi += view->world.nfocuses;
    *focus_idx = fi;
    wf = &view->world.focuses[fi];
    /* Recenter terrain patch when a mission focus target lies far outside it. */
    if (is_mission(file_path) && view->terrain.cell_size > 1.f) {
        float cs = view->terrain.cell_size;
        float pcx = ((float)view->terrain.origin_x + (float)(view->terrain.size - 1) * 0.5f) * cs;
        float pcz = ((float)view->terrain.origin_y + (float)(view->terrain.size - 1) * 0.5f) * cs;
        float limit = (float)view->terrain.size * cs * 0.35f;
        if (fabsf(wf->wx - pcx) > limit || fabsf(wf->wz - pcz) > limit) {
            int nrx = (int)(wf->wx / cs);
            int nry = (int)(wf->wz / cs);
            if (nrx < 0) nrx = 0;
            if (nry < 0) nry = 0;
            if (nrx >= view->terrain.grid_w) nrx = view->terrain.grid_w - 1;
            if (nry >= view->terrain.grid_h) nry = view->terrain.grid_h - 1;
            if (view_load(view, file_path, nrx, nry, 1, patch) == 0 &&
                fi < view->world.nfocuses) {
                *region_x = nrx;
                *region_y = nry;
                *has_region = 1;
                upload_view(gl, view);
                wf = &view->world.focuses[fi];
            }
        }
    }
    gl_set_focus(gl, wf->x, wf->y, wf->z, wf->extent);
    snprintf(view->title, sizeof view->title, "%s  [%d/%d %s]",
             base, fi + 1, view->world.nfocuses, wf->label);
    SDL_SetWindowTitle(window, view->title);
    printf("  focus [%d/%d]: %s\n", fi + 1, view->world.nfocuses, wf->label);
}

static uint32_t ru32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void attach_loadout(GlView *gl, const char *mesh_path,
                           const TdgMesh *mesh, const char *lot_path) {
    /* Map F/A-18E/F .LOT stations s1..s9 onto F18ED.3DG 0x70000 sockets. */
    static const int ST_TO_SLOT[13] = {
        -1, 11, 14, 17, 21, 23, 27, 29, 32, 35, -1, -1, -1
    };
    size_t lot_sz = 0, wdb_sz = 0;
    char *lot = read_file(lot_path, &lot_sz);
    char ldir[1024], wdb_path[1280], objdir[1024];
    char *wdb = NULL;
    uint32_t wcnt = 0;
    int s, attached = 0;
    if (!lot || lot_sz < 12 + 13 * 8) {
        fprintf(stderr, "loadout: cannot read %s\n", lot_path);
        free(lot);
        return;
    }
    dirname_of(lot_path, ldir, sizeof ldir);
    dirname_of(mesh_path, objdir, sizeof objdir);
    snprintf(wdb_path, sizeof wdb_path, "%s/FWEAPDB.DAT", ldir);
    wdb = read_file(wdb_path, &wdb_sz);
    if (!wdb) {
        snprintf(wdb_path, sizeof wdb_path, "%s/fweapdb.dat", ldir);
        wdb = read_file(wdb_path, &wdb_sz);
    }
    if (!wdb || wdb_sz < 20 || memcmp(wdb, "DBF\0", 4) != 0) {
        fprintf(stderr, "loadout: cannot find FWEAPDB.DAT next to %s\n", lot_path);
        free(wdb);
        free(lot);
        return;
    }
    wcnt = ru32_le((const uint8_t *)wdb + 16);
    for (s = 0; s < 13; s++) {
        uint32_t wid = ru32_le((const uint8_t *)lot + 12 + s * 8);
        uint32_t cnt = ru32_le((const uint8_t *)lot + 16 + s * 8);
        int want_slot = ST_TO_SLOT[s];
        const TdgSocket *sk = NULL;
        uint32_t k;
        char wmod[36];
        char wpath[1280], werr[160];
        char *wbytes;
        size_t wsz = 0;
        TdgMesh wm;
        Image *wtex = NULL;
        if (!cnt || want_slot < 0) continue;
        for (k = 0; k < mesh->nsockets; k++) {
            if (mesh->sockets[k].slot == (uint16_t)want_slot) {
                sk = &mesh->sockets[k];
                break;
            }
        }
        if (!sk) continue;
        wmod[0] = 0;
        for (k = 0; k < wcnt && 20u + (size_t)(k + 1) * 300u <= wdb_sz; k++) {
            const uint8_t *r = (const uint8_t *)wdb + 20u + (size_t)k * 300u;
            if (ru32_le(r) == wid) {
                memcpy(wmod, r + 120, 31);
                wmod[31] = 0;
                break;
            }
        }
        if (!wmod[0]) continue;
        {
            char **files = NULL;
            int nfiles = collect(objdir, &files, 1), fi;
            char want_file[48];
            snprintf(want_file, sizeof want_file, "%s.3dg", wmod);
            wpath[0] = 0;
            for (fi = 0; fi < nfiles; fi++) {
                const char *bn = strrchr(files[fi], '/');
                bn = bn ? bn + 1 : files[fi];
                if (same_name(bn, want_file) || same_name(bn, wmod)) {
                    snprintf(wpath, sizeof wpath, "%s", files[fi]);
                    break;
                }
            }
            for (fi = 0; fi < nfiles; fi++) free(files[fi]);
            free(files);
        }
        if (!wpath[0]) continue;
        wbytes = read_file(wpath, &wsz);
        if (!wbytes) continue;
        if (tdg_load((const uint8_t *)wbytes, wsz, &wm, werr, sizeof werr) == 0) {
            load_objpal_for(wpath, &wm);
            if (wm.ntex > 0) {
                wtex = calloc(wm.ntex, sizeof *wtex);
                if (wtex) load_textures(wpath, &wm, wtex);
            }
            gl_add_attachment(gl, &wm, wtex, sk->x, sk->y - 0.18f, sk->z, sk->m);
            if (wtex) {
                for (k = 0; k < wm.ntex; k++) image_free(&wtex[k]);
                free(wtex);
            }
            tdg_free(&wm);
            attached++;
            printf("  loadout stn %d -> slot %2d: %s (x%u)\n", s, want_slot, wmod, cnt);
        }
        free(wbytes);
    }
    printf("  attached %d stores from %s\n", attached,
           strrchr(lot_path, '/') ? strrchr(lot_path, '/') + 1 : lot_path);
    free(wdb);
    free(lot);
}

static void apply_sky_pcx(GlView *gl, const View *view) {
    static const int COLS[6] = {190, 260, 326, 396, 464, 536};
    char path[1280], err[128];
    const char *fn = "SKYPAL.PCX";
    Image img;
    float hr[3], zn[3];
    float col_f = 5.f;
    int c0, c1, k, x, y;
    float f;
    if (!view->mission.game_root[0]) return;
    if (view->mission.has_env) {
        const float pi = 3.14159265358979323846f;
        float tod = (float)view->mission.time_hour + (float)view->mission.time_min / 60.f;
        float elev = sinf((tod - 6.f) / 12.f * pi); /* -1..+1 */
        if (view->mission.weather == 2) fn = "OVERCAST.PCX";
        else if (view->mission.weather >= 3) fn = "STORMY.PCX";
        /* Map solar elevation to the 6 artist-authored gradient columns. */
        if (elev <= -0.5f) col_f = 0.6f;
        else if (elev <= 0.0f) col_f = 1.0f + (elev + 0.5f) * 2.0f;
        else col_f = 2.0f + elev * 3.0f;
        if (col_f < 0.f) col_f = 0.f;
        if (col_f > 5.f) col_f = 5.f;
    }
    snprintf(path, sizeof path, "%s/Ncape/%s", view->mission.game_root, fn);
    if (image_load_file(path, &img, err, sizeof err) != 0 ||
        !img.rgba || img.w < 600 || img.h < 540) {
        image_free(&img);
        return;
    }
    c0 = (int)col_f;
    c1 = c0 < 5 ? c0 + 1 : 5;
    f = col_f - (float)c0;
    for (k = 0; k < 3; k++) {
        float s0_t = 0.f, s1_t = 0.f, s0_b = 0.f, s1_b = 0.f;
        int n = 0;
        for (y = 115; y < 135; y++) {
            for (x = -15; x < 15; x++) {
                s0_t += img.rgba[((size_t)y * (size_t)img.w + (size_t)(COLS[c0] + x)) * 4u + (size_t)k];
                s1_t += img.rgba[((size_t)y * (size_t)img.w + (size_t)(COLS[c1] + x)) * 4u + (size_t)k];
                s0_b += img.rgba[((size_t)(y + 390) * (size_t)img.w + (size_t)(COLS[c0] + x)) * 4u + (size_t)k];
                s1_b += img.rgba[((size_t)(y + 390) * (size_t)img.w + (size_t)(COLS[c1] + x)) * 4u + (size_t)k];
                n++;
            }
        }
        hr[k] = ((s0_t * (1.f - f) + s1_t * f) / (float)n) * (1.f / 255.f);
        zn[k] = ((s0_b * (1.f - f) + s1_b * f) / (float)n) * (1.f / 255.f);
    }
    image_free(&img);
    /* Blend toward the real PCX ramp while keeping SKYPAL col 0 (pure black) gently lit. */
    if (view->mission.has_env && hr[0] + hr[1] + hr[2] < 0.12f) {
        hr[0] = 0.09f; hr[1] = 0.11f; hr[2] = 0.20f;
        zn[0] = 0.04f; zn[1] = 0.05f; zn[2] = 0.11f;
    }
    gl_set_sky_colors(gl, hr, zn);
}

static void upload_view(GlView *gl, const View *view) {
    if (view->is_picture) {
        gl_set_image(gl, &view->picture);
    } else if (view->is_terrain) {
        gl_set_atmosphere(gl, view->mission.has_env, view->mission.time_hour,
                          view->mission.time_min, view->mission.weather);
        apply_sky_pcx(gl, view);
        gl_set_terrain(gl, &view->terrain, &view->world);
    } else {
        gl_set_mesh(gl, &view->mesh, view->textures);
    }
}

int main(int argc, char **argv) {
    const char *path = NULL;
    const char *shot = NULL;
    const char *loadout = NULL;
    int width = 800, height = 600;
    float yaw = 34.f * 3.14159265f / 180.f;
    float pitch = 26.f * 3.14159265f / 180.f;
    float zoom = 1.f;
    int wire = 0, which = 3, check = 0;
    int region_x = 720, region_y = 2480, has_region = 0, patch = 128, focus_idx = 0;
    float sim_time = 0.f, sim_scale = 8.f;
    int playing = 0, chase = 0, cockpit = 0, show_hud = 0;
    int i;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            usage();
            return 0;
        } else if (!strcmp(argv[i], "--shot") && i + 1 < argc) {
            shot = argv[++i];
        } else if (!strcmp(argv[i], "--size") && i + 1 < argc) {
            if (sscanf(argv[++i], "%dx%d", &width, &height) != 2 ||
                width < 16 || height < 16 || width > 4096 || height > 4096) {
                fprintf(stderr, "size must be WxH, from 16 to 4096\n");
                return 1;
            }
        } else if (!strcmp(argv[i], "--yaw") && i + 1 < argc) {
            yaw = (float)atof(argv[++i]) * 3.14159265f / 180.f;
        } else if (!strcmp(argv[i], "--pitch") && i + 1 < argc) {
            pitch = (float)atof(argv[++i]) * 3.14159265f / 180.f;
        } else if (!strcmp(argv[i], "--zoom") && i + 1 < argc) {
            zoom = (float)atof(argv[++i]);
        } else if (!strcmp(argv[i], "--region") && i + 1 < argc) {
            if (sscanf(argv[++i], "%d,%d", &region_x, &region_y) != 2) {
                fprintf(stderr, "--region must be X,Y\n");
                return 1;
            }
            has_region = 1;
        } else if (!strcmp(argv[i], "--patch") && i + 1 < argc) {
            patch = atoi(argv[++i]);
            if (patch < 4 || patch > 512) {
                fprintf(stderr, "--patch must be 4..512\n");
                return 1;
            }
        } else if (!strcmp(argv[i], "--focus") && i + 1 < argc) {
            focus_idx = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--time") && i + 1 < argc) {
            sim_time = (float)atof(argv[++i]);
        } else if (!strcmp(argv[i], "--chase")) {
            chase = 1;
            cockpit = 0;
            show_hud = 1;
        } else if (!strcmp(argv[i], "--cockpit")) {
            cockpit = 1;
            chase = 0;
            show_hud = 1;
        } else if (!strcmp(argv[i], "--hud")) {
            show_hud = 1;
        } else if (!strcmp(argv[i], "--loadout") && i + 1 < argc) {
            loadout = argv[++i];
        } else if (!strcmp(argv[i], "--state") && i + 1 < argc) {
            int s = 0, val = 0;
            if (sscanf(argv[++i], "%d=%d", &s, &val) != 2 || s < 0 || s > 255 || val < 0 || val > 255) {
                fprintf(stderr, "--state must be SLOT=VAL with SLOT,VAL in 0..255\n");
                return 1;
            }
            if (!g_has_anim_state) {
                int k;
                for (k = 0; k < 256; k++) g_anim_state[k] = -1;
                g_has_anim_state = 1;
            }
            g_anim_state[s] = (int16_t)val;
        } else if (!strcmp(argv[i], "--wire")) {
            wire = 1;
        } else if (!strcmp(argv[i], "--faces") && i + 1 < argc) {
            which = atoi(argv[++i]);
            if (which < 1 || which > 3) {
                fprintf(stderr, "--faces is 1, 2 or 3\n");
                return 1;
            }
        } else if (!strcmp(argv[i], "--check")) {
            check = 1;
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "unknown option %s\n", argv[i]);
            usage();
            return 1;
        } else {
            path = argv[i];
        }
    }
    if (!path) {
        usage();
        return 1;
    }
    if (check) {
        struct stat st;
        if (stat(path, &st) || !S_ISDIR(st.st_mode)) {
            fprintf(stderr, "--check expects a directory of .3dg files\n");
            return 1;
        }
        return check_dir(path);
    }

    {
        struct stat st;
        char **files = NULL;
        int nfiles = 0, index = 0, status = 0, sdl = 0;
        int px = width, py = height;
        View view;
        SDL_Window *window = NULL;
        SDL_GLContext ctx = NULL;
        GlView *gl = NULL;
        char err[256];
        memset(&view, 0, sizeof view);
        if (stat(path, &st)) {
            fprintf(stderr, "cannot stat %s\n", path);
            return 1;
        }
        if (S_ISDIR(st.st_mode)) {
            nfiles = collect(path, &files, 1);
            if (nfiles <= 0) {
                fprintf(stderr, "no .3dg, .pcx, .bmp or .tga in %s\n", path);
                return 1;
            }
        } else {
            char dir[1024];
            int k, found = 0;
            dirname_of(path, dir, sizeof dir);
            nfiles = collect(dir, &files, 1);
            for (k = 0; k < nfiles; k++) {
                if (!strcmp(files[k], path)) {
                    index = k;
                    found = 1;
                    break;
                }
            }
            if (nfiles < 0) {
                nfiles = 0;
            }
            if (!found) {
                char *copy = strdup(path);
                char **grown;
                if (!copy) {
                    status = 1;
                    goto done;
                }
                grown = realloc(files, (size_t)(nfiles + 1) * sizeof *files);
                if (!grown) {
                    free(copy);
                    status = 1;
                    goto done;
                }
                files = grown;
                files[nfiles++] = copy;
                index = nfiles - 1;
            }
        }
        if (view_load(&view, files[index], region_x, region_y, has_region, patch)) {
            status = 1;
            goto done;
        }
        if (!SDL_Init(SDL_INIT_VIDEO)) {
            fprintf(stderr, "SDL: %s\n", SDL_GetError());
            status = 1;
            goto done;
        }
        sdl = 1;
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        window = SDL_CreateWindow(view.title, width, height,
                                  SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE |
                                      (shot ? SDL_WINDOW_HIDDEN : 0));
        if (!window) {
            fprintf(stderr, "SDL window: %s\n", SDL_GetError());
            status = 1;
            goto done;
        }
        ctx = SDL_GL_CreateContext(window);
        if (!ctx || !SDL_GL_MakeCurrent(window, ctx)) {
            fprintf(stderr, "OpenGL 3.3 context: %s\n", SDL_GetError());
            status = 1;
            goto done;
        }
        SDL_GL_SetSwapInterval(shot ? 0 : 1);
        gl = gl_create(err, sizeof err);
        if (!gl) {
            fprintf(stderr, "%s\n", err);
            status = 1;
            goto done;
        }
        if (!shot) {
            SDL_GetWindowSizeInPixels(window, &px, &py);
        }
        if (gl_resize(gl, px, py, err, sizeof err)) {
            fprintf(stderr, "%s\n", err);
            status = 1;
            goto done;
        }
        if (sim_time > 0.f && view.mission.nflights > 0) {
            world_update_mission(&view.world, &view.mission, &view.terrain, sim_time);
        }
        if (view.mission.game_root[0]) {
            char fnt_path[1280];
            snprintf(fnt_path, sizeof fnt_path, "%s/Cockpits/NHUDLG.FNT", view.mission.game_root);
            gl_load_hud_font(gl, fnt_path);
        }
        upload_view(gl, &view);
        if (loadout && !view.is_picture && !view.is_terrain && view.mesh.nsockets > 0) {
            attach_loadout(gl, files[index], &view.mesh, loadout);
        }
        if (view.world.nfocuses > 0) {
            apply_focus(&view, gl, window, files[index], &focus_idx,
                        &region_x, &region_y, &has_region, patch);
            if (sim_time > 0.f && view.mission.nflights > 0) {
                const WorldFocus *wf = &view.world.focuses[focus_idx];
                world_update_mission(&view.world, &view.mission, &view.terrain, sim_time);
                gl_update_instances(gl, &view.world);
                gl_set_focus(gl, wf->x, wf->y, wf->z, wf->extent);
            }
            if (chase) {
                yaw = -view.world.focuses[focus_idx].yaw;
                pitch = 0.22f;
            }
        }
        gl_set_sim_time(gl, sim_time);
        if (cockpit && view.world.nfocuses > 0) {
            float ex, ey, ez, cyaw, cpitch, croll;
            cockpit_eye(&view, focus_idx, &ex, &ey, &ez, &cyaw, &cpitch, &croll);
            gl_draw_free(gl, ex, ey, ez, cyaw, cpitch, croll, which, wire);
        } else {
            gl_draw(gl, yaw, pitch, zoom, which, wire);
        }
        if (show_hud && view.world.nfocuses > 0) {
            HudData hud;
            fill_hud_data(&view, focus_idx, sim_time, &hud);
            gl_draw_hud(gl, &hud);
        }
        if (shot) {
            uint8_t *rgb = malloc((size_t)px * (size_t)py * 3);
            if (!rgb || gl_read_rgb(gl, rgb) || write_ppm(shot, rgb, px, py)) {
                fprintf(stderr, "cannot write %s\n", shot);
                status = 1;
            }
            free(rgb);
            goto done;
        }
        {
            int running = 1, drag = 0, free_fly = 0;
            float cam_x = 0.f, cam_y = 200.f, cam_z = 0.f;
            Uint64 last_ns = SDL_GetTicksNS();
            while (running) {
                Uint64 now_ns = SDL_GetTicksNS();
                float dt = (float)(now_ns - last_ns) * 1e-9f;
                SDL_Event ev;
                int redraw = 0;
                int upload = 0;
                if (dt > 0.1f) dt = 0.1f;
                last_ns = now_ns;
                while (SDL_PollEvent(&ev)) {
                    if (ev.type == SDL_EVENT_QUIT) {
                        running = 0;
                    } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                        SDL_Keycode key = ev.key.key;
                        if (key == SDLK_ESCAPE || (!free_fly && key == SDLK_Q)) {
                            running = 0;
                        } else if (key == SDLK_C && view.world.nfocuses > 0) {
                            chase = !chase;
                            if (chase) {
                                cockpit = 0;
                                free_fly = 0;
                                show_hud = 1;
                                yaw = -view.world.focuses[focus_idx].yaw;
                                pitch = 0.22f;
                            }
                            printf("  camera: %s\n", chase ? "chase" : "orbit");
                            redraw = 1;
                        } else if (key == SDLK_V && view.world.nfocuses > 0) {
                            cockpit = !cockpit;
                            if (cockpit) {
                                chase = 0;
                                free_fly = 0;
                                show_hud = 1;
                            }
                            printf("  camera: %s\n", cockpit ? "cockpit" : "orbit");
                            redraw = 1;
                        } else if (key == SDLK_F && view.is_terrain) {
                            free_fly = !free_fly;
                            if (free_fly) chase = 0;
                            if (free_fly) {
                                float fx = sinf(yaw) * cosf(pitch);
                                float fy = -sinf(pitch);
                                float fz = -cosf(yaw) * cosf(pitch);
                                float tgt_x = view.world.has_focus ? view.world.focus_x : 0.f;
                                float tgt_y = view.world.has_focus ? view.world.focus_y : 0.f;
                                float tgt_z = view.world.has_focus ? view.world.focus_z : 0.f;
                                float ext = view.world.has_focus ? view.world.focus_extent : view.terrain.size * view.terrain.cell_size;
                                float d = ext * 0.85f / (zoom > 0.05f ? zoom : 0.05f);
                                if (view.world.nfocuses > 0) {
                                    const WorldFocus *wf = &view.world.focuses[focus_idx];
                                    tgt_x = wf->x; tgt_y = wf->y; tgt_z = wf->z;
                                    d = wf->extent * 0.85f / (zoom > 0.05f ? zoom : 0.05f);
                                }
                                cam_x = tgt_x - fx * d;
                                cam_y = tgt_y - fy * d;
                                cam_z = tgt_z - fz * d;
                                printf("  camera: free-fly (WASD + Q/E, Shift boost, F orbit)\n");
                            } else {
                                printf("  camera: orbit\n");
                            }
                            redraw = 1;
                        } else if (key == SDLK_RIGHT || key == SDLK_N) {
                            if (view.is_terrain) {
                                region_x += patch / 2;
                                if (region_x > view.terrain.grid_w - 1) region_x = view.terrain.grid_w - 1;
                                has_region = 1;
                            } else {
                                index = (index + 1) % nfiles;
                            }
                            view_load(&view, files[index], region_x, region_y, has_region, patch);
                            SDL_SetWindowTitle(window, view.title);
                            upload = 1;
                        } else if (key == SDLK_LEFT || key == SDLK_P) {
                            if (view.is_terrain) {
                                region_x -= patch / 2;
                                if (region_x < 0) region_x = 0;
                                has_region = 1;
                            } else {
                                index = (index + nfiles - 1) % nfiles;
                            }
                            view_load(&view, files[index], region_x, region_y, has_region, patch);
                            SDL_SetWindowTitle(window, view.title);
                            upload = 1;
                        } else if (key == SDLK_UP && view.is_terrain) {
                            region_y -= patch / 2;
                            if (region_y < 0) region_y = 0;
                            has_region = 1;
                            view_load(&view, files[index], region_x, region_y, has_region, patch);
                            SDL_SetWindowTitle(window, view.title);
                            upload = 1;
                        } else if (key == SDLK_DOWN && view.is_terrain) {
                            region_y += patch / 2;
                            if (region_y > view.terrain.grid_h - 1) region_y = view.terrain.grid_h - 1;
                            has_region = 1;
                            view_load(&view, files[index], region_x, region_y, has_region, patch);
                            SDL_SetWindowTitle(window, view.title);
                            upload = 1;
                        } else if ((key == SDLK_TAB || key == SDLK_RIGHTBRACKET || key == SDLK_LEFTBRACKET) &&
                                   view.world.nfocuses > 0) {
                            int dir = (key == SDLK_LEFTBRACKET) ? -1 : 1;
                            focus_idx = (focus_idx + dir + view.world.nfocuses) % view.world.nfocuses;
                            apply_focus(&view, gl, window, files[index], &focus_idx,
                                        &region_x, &region_y, &has_region, patch);
                            if (chase) {
                                yaw = -view.world.focuses[focus_idx].yaw;
                                pitch = 0.22f;
                            }
                            free_fly = 0;
                            redraw = 1;
                        } else if (key == SDLK_SPACE && view.mission.nflights > 0) {
                            playing = !playing;
                            printf("  playback: %s (t=%.1fs, %.0fx)\n",
                                   playing ? "play" : "pause", sim_time, sim_scale);
                            redraw = 1;
                        } else if ((key == SDLK_EQUALS || key == SDLK_PLUS) && view.mission.nflights > 0) {
                            if (sim_scale < 64.f) sim_scale *= 2.f;
                            printf("  speed: %.0fx\n", sim_scale);
                        } else if (key == SDLK_MINUS && view.mission.nflights > 0) {
                            if (sim_scale > 1.f) sim_scale *= 0.5f;
                            printf("  speed: %.0fx\n", sim_scale);
                        } else if (key == SDLK_R && view.mission.nflights > 0) {
                            sim_time = 0.f;
                            world_update_mission(&view.world, &view.mission, &view.terrain, sim_time);
                            gl_update_instances(gl, &view.world);
                            if (view.world.nfocuses > 0) {
                                apply_focus(&view, gl, window, files[index], &focus_idx,
                                            &region_x, &region_y, &has_region, patch);
                            }
                            redraw = 1;
                        } else if (key == SDLK_H && view.world.nfocuses > 0) {
                            show_hud = !show_hud;
                            redraw = 1;
                        } else if (key == SDLK_W && !free_fly) {
                            wire = !wire;
                            redraw = 1;
                        } else if (key == SDLK_T) {
                            which = which == 3 ? 1 : 3;
                            redraw = 1;
                        } else if (key == SDLK_1 || key == SDLK_2 || key == SDLK_3) {
                            which = (int)(key - SDLK_1) + 1;
                            redraw = 1;
                        }
                    } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) {
                        drag = 1;
                    } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT) {
                        drag = 0;
                    } else if (ev.type == SDL_EVENT_MOUSE_MOTION && drag) {
                        yaw += ev.motion.xrel * 0.01f;
                        pitch += ev.motion.yrel * 0.01f;
                        if (pitch > 1.4f) pitch = 1.4f;
                        if (pitch < -1.4f) pitch = -1.4f;
                        redraw = 1;
                    } else if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
                        if (ev.wheel.y > 0) zoom *= 1.1f;
                        else if (ev.wheel.y < 0) zoom *= 0.9f;
                        if (zoom < 0.05f) zoom = 0.05f;
                        if (zoom > 40.f) zoom = 40.f;
                        redraw = 1;
                    } else if (ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
                               ev.type == SDL_EVENT_WINDOW_RESIZED) {
                        SDL_GetWindowSizeInPixels(window, &px, &py);
                        if (px < 16) px = 16;
                        if (py < 16) py = 16;
                        if (gl_resize(gl, px, py, err, sizeof err)) {
                            fprintf(stderr, "%s\n", err);
                            status = 1;
                            running = 0;
                        }
                        redraw = 1;
                    }
                }
                if (free_fly && view.is_terrain) {
                    const bool *ks = SDL_GetKeyboardState(NULL);
                    float spd = (ks[SDL_SCANCODE_LSHIFT] || ks[SDL_SCANCODE_RSHIFT]) ? 3000.f : 600.f;
                    float fx = sinf(yaw) * cosf(pitch);
                    float fy = -sinf(pitch);
                    float fz = -cosf(yaw) * cosf(pitch);
                    float rx = cosf(yaw), rz = sinf(yaw);
                    if (ks[SDL_SCANCODE_W]) { cam_x += fx * spd * dt; cam_y += fy * spd * dt; cam_z += fz * spd * dt; redraw = 1; }
                    if (ks[SDL_SCANCODE_S]) { cam_x -= fx * spd * dt; cam_y -= fy * spd * dt; cam_z -= fz * spd * dt; redraw = 1; }
                    if (ks[SDL_SCANCODE_D]) { cam_x += rx * spd * dt; cam_z += rz * spd * dt; redraw = 1; }
                    if (ks[SDL_SCANCODE_A]) { cam_x -= rx * spd * dt; cam_z -= rz * spd * dt; redraw = 1; }
                    if (ks[SDL_SCANCODE_E]) { cam_y += spd * dt; redraw = 1; }
                    if (ks[SDL_SCANCODE_Q]) { cam_y -= spd * dt; redraw = 1; }
                }
                if (playing && view.mission.nflights > 0) {
                    sim_time += dt * sim_scale;
                    gl_set_sim_time(gl, sim_time);
                    world_update_mission(&view.world, &view.mission, &view.terrain, sim_time);
                    gl_update_instances(gl, &view.world);
                    if (!free_fly && view.world.nfocuses > 0) {
                        const WorldFocus *wf = &view.world.focuses[focus_idx];
                        float cs = view.terrain.cell_size;
                        float pcx = ((float)view.terrain.origin_x + (float)(view.terrain.size - 1) * 0.5f) * cs;
                        float pcz = ((float)view.terrain.origin_y + (float)(view.terrain.size - 1) * 0.5f) * cs;
                        float limit = (float)view.terrain.size * cs * 0.35f;
                        if (cs > 1.f && (fabsf(wf->wx - pcx) > limit || fabsf(wf->wz - pcz) > limit)) {
                            apply_focus(&view, gl, window, files[index], &focus_idx,
                                        &region_x, &region_y, &has_region, patch);
                            world_update_mission(&view.world, &view.mission, &view.terrain, sim_time);
                            gl_update_instances(gl, &view.world);
                            wf = &view.world.focuses[focus_idx];
                        }
                        gl_set_focus(gl, wf->x, wf->y, wf->z, wf->extent);
                        if (chase) {
                            yaw = -wf->yaw;
                        }
                    }
                    redraw = 1;
                }
                if (upload) {
                    upload_view(gl, &view);
                    if (loadout && !view.is_picture && !view.is_terrain && view.mesh.nsockets > 0) {
                        attach_loadout(gl, files[index], &view.mesh, loadout);
                    }
                    redraw = 1;
                }
                if (redraw) {
                    if (free_fly && view.is_terrain) {
                        gl_draw_free(gl, cam_x, cam_y, cam_z, yaw, pitch, 0.f, which, wire);
                    } else if (cockpit && view.world.nfocuses > 0) {
                        float ex, ey, ez, cyaw, cpitch, croll;
                        cockpit_eye(&view, focus_idx, &ex, &ey, &ez, &cyaw, &cpitch, &croll);
                        gl_draw_free(gl, ex, ey, ez, cyaw, cpitch, croll, which, wire);
                    } else {
                        gl_draw(gl, yaw, pitch, zoom, which, wire);
                    }
                    if (show_hud && view.world.nfocuses > 0) {
                        HudData hud;
                        fill_hud_data(&view, focus_idx, sim_time, &hud);
                        gl_draw_hud(gl, &hud);
                    }
                }
                gl_present(gl, px, py);
                SDL_GL_SwapWindow(window);
            }
        }
    done:
        gl_destroy(gl);
        if (ctx) {
            SDL_GL_DestroyContext(ctx);
        }
        if (window) {
            SDL_DestroyWindow(window);
        }
        if (sdl) {
            SDL_Quit();
        }
        view_clear(&view);
        for (i = 0; i < nfiles; i++) {
            free(files[i]);
        }
        free(files);
        return status;
    }
}
