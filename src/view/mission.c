/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */

/* Reader for Jane's F/A-18 .CMF missions (CChunkFile + PKWARE DCL + SMF).
   See docs/formats.md for the verified on-disk layout. */

#include "mission.h"
#include "dcl.h"

#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define UNITS_PER_FOOT 0.17411f

static uint32_t ru32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int32_t ri32(const uint8_t *p) {
    return (int32_t)ru32(p);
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
    if (!f) return NULL;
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

static int find_game_root(const char *cmf_path, char *root, size_t n) {
    char cur[1024];
    int depth;
    snprintf(cur, sizeof cur, "%s", cmf_path);
    for (depth = 0; depth < 5; depth++) {
        char *slash = strrchr(cur, '/');
        char ncape[1280], data[1280];
        struct stat st1, st2;
        if (!slash) break;
        if (slash == cur) {
            cur[1] = 0;
        } else {
            *slash = 0;
        }
        if (find_ci(cur, "ncape", ncape, sizeof ncape) == 0 &&
            find_ci(cur, "data", data, sizeof data) == 0 &&
            stat(ncape, &st1) == 0 && S_ISDIR(st1.st_mode) &&
            stat(data, &st2) == 0 && S_ISDIR(st2.st_mode)) {
            snprintf(root, n, "%s", cur);
            return 0;
        }
        if (slash == cur) break;
    }
    return -1;
}

typedef struct {
    uint32_t id;
    uint32_t fnload_id;
    char name[32];
    char model[32];
} DbEntry;

static int load_db(const char *game_root, const char *filename,
                   size_t rec_sz, size_t model_off, size_t fnload_off,
                   DbEntry **out, int *out_n) {
    char datadir[1280], path[1400];
    uint8_t *b;
    size_t sz = 0;
    uint32_t cnt, i;
    DbEntry *arr;
    *out = NULL;
    *out_n = 0;
    if (find_ci(game_root, "data", datadir, sizeof datadir) ||
        find_ci(datadir, filename, path, sizeof path)) {
        return -1;
    }
    b = slurp(path, &sz);
    if (!b || sz < 20 || memcmp(b, "DBF\0", 4) != 0) {
        free(b);
        return -1;
    }
    cnt = ru32(b + 16);
    if (20u + (size_t)cnt * rec_sz > sz) {
        free(b);
        return -1;
    }
    arr = calloc(cnt ? cnt : 1, sizeof *arr);
    if (!arr) {
        free(b);
        return -1;
    }
    for (i = 0; i < cnt; i++) {
        const uint8_t *r = b + 20u + (size_t)i * rec_sz;
        arr[i].id = ru32(r);
        arr[i].fnload_id = fnload_off ? ru32(r + fnload_off) : 0;
        memcpy(arr[i].name, r + 4, 31);
        arr[i].name[31] = 0;
        memcpy(arr[i].model, r + model_off, 31);
        arr[i].model[31] = 0;
    }
    free(b);
    *out = arr;
    *out_n = (int)cnt;
    return 0;
}

static void populate_flight_loadout(MissionFlight *f, uint32_t fnload_id,
                                    const uint8_t *nldb, size_t nldb_sz,
                                    const DbEntry *weapdb, int nweap) {
    uint32_t ncnt, i;
    if (!nldb || nldb_sz < 20 || memcmp(nldb, "DBF\0", 4) != 0) {
        return;
    }
    ncnt = ru32(nldb + 16);
    for (i = 0; i < ncnt && 20u + (size_t)(i + 1) * 18640u <= nldb_sz; i++) {
        const uint8_t *r = nldb + 20u + (size_t)i * 18640u;
        uint32_t npres, ns, s;
        const uint8_t *pr;
        if (ru32(r) != fnload_id) continue;
        npres = ru32(r + 0x24);
        if (f->loadout_idx >= npres || f->loadout_idx >= 30u) return;
        pr = r + 0x28u + (size_t)f->loadout_idx * 0x26cu;
        memcpy(f->loadout_name, pr, 31);
        f->loadout_name[31] = 0;
        ns = ru32(pr + 0x20);
        /* F/A-18E/F 13-station layout: [0..1] chaff/gun, [2]/[12] wingtips
           (built into F18ED.3DG), [3..11] external pylons 0..8. */
        if (ns == 13 && weapdb && nweap > 0) {
            for (s = 3; s <= 11; s++) {
                const uint8_t *st = pr + 0x2cu + (size_t)s * 28u;
                uint32_t wid = ru32(st + 20);
                uint32_t cnt = ru32(st + 24);
                const DbEntry *we;
                if (!cnt) continue;
                we = NULL;
                {
                    int k;
                    for (k = 0; k < nweap; k++) {
                        if (weapdb[k].id == wid) { we = &weapdb[k]; break; }
                    }
                }
                if (we && we->model[0] && f->nstores < 9) {
                    MissionStore *ms = &f->stores[f->nstores++];
                    ms->station = s - 3u;
                    ms->count = cnt;
                    snprintf(ms->model, sizeof ms->model, "%s", we->model);
                }
            }
        }
        return;
    }
}

static const DbEntry *db_find(const DbEntry *db, int n, uint32_t id) {
    int i;
    for (i = 0; i < n; i++) {
        if (db[i].id == id) return &db[i];
    }
    return NULL;
}

static int unpack_chunk(const uint8_t *file, size_t file_sz, uint32_t want_id,
                        uint8_t **out_buf, size_t *out_sz) {
    uint32_t cnt, toff, i;
    if (file_sz < 0x110) return -1;
    cnt = ru32(file + 0x108);
    toff = ru32(file + 0x10c);
    if (toff > file_sz || (size_t)cnt * 32u > file_sz - toff) return -1;
    for (i = 0; i < cnt; i++) {
        const uint8_t *e = file + toff + (size_t)i * 32u;
        uint32_t cid = ru32(e + 0);
        uint32_t off = ru32(e + 4);
        uint32_t comp = ru32(e + 8);
        uint32_t usz = ru32(e + 12);
        uint32_t csz = ru32(e + 16);
        uint8_t *buf;
        if (cid != want_id) continue;
        if (off > file_sz || csz > file_sz - off) return -1;
        buf = malloc(usz ? usz : 1);
        if (!buf) return -1;
        if (comp) {
            size_t got = 0;
            if (dcl_explode(file + off, csz, buf, usz, &got) || got != usz) {
                free(buf);
                return -1;
            }
        } else {
            if (csz != usz) {
                free(buf);
                return -1;
            }
            memcpy(buf, file + off, usz);
        }
        *out_buf = buf;
        *out_sz = usz;
        return 0;
    }
    return -1;
}

void mission_free(Mission *m) {
    int i;
    if (!m) return;
    if (m->units) {
        for (i = 0; i < m->nunits; i++) {
            free(m->units[i].wps);
        }
    }
    free(m->flights);
    free(m->units);
    free(m->waypoints);
    free(m->ins_blob);
    memset(m, 0, sizeof *m);
}

int mission_load(const char *cmf_path, Mission *out, char *err, size_t err_size) {
    uint8_t *file = NULL, *smf = NULL, *meta = NULL;
    size_t file_sz = 0, smf_sz = 0, meta_sz = 0;
    uint32_t ins_sz, magic;
    const uint8_t *tail;
    size_t tail_sz, pos, o;
    DbEntry *airdb = NULL, *shipdb = NULL, *vehdb = NULL, *weapdb = NULL;
    int nair = 0, nship = 0, nveh = 0, nweap = 0;
    uint8_t *nldb = NULL;
    size_t nldb_sz = 0;
    size_t ac_off = 0;
    uint32_t n_ac = 0;

    memset(out, 0, sizeof *out);
    file = slurp(cmf_path, &file_sz);
    if (!file || file_sz < 0x110) {
        free(file);
        set_err(err, err_size, "cannot read .cmf mission file");
        return -1;
    }
    magic = ru32(file);
    if (magic != 0x10u) {
        free(file);
        set_err(err, err_size, "not a .cmf mission container (magic != 0x10)");
        return -1;
    }
    if (unpack_chunk(file, file_sz, 0x0010, &smf, &smf_sz) || smf_sz < 0x38 ||
        memcmp(smf, "SMF\0", 4) != 0) {
        free(smf);
        free(file);
        set_err(err, err_size, "could not unpack SMF mission chunk 0x0010");
        return -1;
    }
    if (unpack_chunk(file, file_sz, 0x0070, &meta, &meta_sz) == 0 && meta_sz >= 564) {
        size_t maxl = meta_sz - 560;
        if (maxl > sizeof out->title - 1) maxl = sizeof out->title - 1;
        memcpy(out->title, meta + 560, maxl);
        out->title[maxl] = 0;
    }
    free(meta);
    free(file);

    if (find_game_root(cmf_path, out->game_root, sizeof out->game_root) == 0) {
        char datadir[1280], nldb_path[1400];
        load_db(out->game_root, "fairdb.dat", 596, 140, 0x84, &airdb, &nair);
        load_db(out->game_root, "fshipdb.dat", 972, 96, 0, &shipdb, &nship);
        load_db(out->game_root, "fvehidb.dat", 260, 88, 0, &vehdb, &nveh);
        load_db(out->game_root, "fweapdb.dat", 300, 120, 0, &weapdb, &nweap);
        if (find_ci(out->game_root, "data", datadir, sizeof datadir) == 0 &&
            find_ci(datadir, "fnloaddb.dat", nldb_path, sizeof nldb_path) == 0) {
            nldb = slurp(nldb_path, &nldb_sz);
        }
    }

    ins_sz = ru32(smf + 0x10);
    if (0x14u + ins_sz > smf_sz) {
        free(airdb); free(shipdb); free(vehdb); free(weapdb); free(nldb);
        free(smf);
        set_err(err, err_size, "SMF embedded INS block exceeds chunk size");
        return -1;
    }
    if (ins_sz > 4) {
        out->ins_size = ins_sz - 4u;
        out->ins_blob = malloc(out->ins_size);
        if (out->ins_blob) {
            memcpy(out->ins_blob, smf + 0x18u, out->ins_size);
            pos = 0;
            while (pos + 4 <= out->ins_size) {
                uint32_t rlen = ru32(out->ins_blob + pos);
                if (rlen == 0 || pos + 4 + rlen > out->ins_size) break;
                out->n_ins++;
                pos += 4 + rlen;
            }
        }
    }

    tail = smf + 0x14u + ins_sz;
    tail_sz = smf_sz - (0x14u + ins_sz);
    if (tail_sz < 0x20) {
        free(airdb); free(shipdb); free(vehdb); free(weapdb); free(nldb);
        free(smf);
        return 0;
    }
    out->min_x = (float)ru32(tail + 0x08) * UNITS_PER_FOOT;
    out->min_z = (float)ru32(tail + 0x0c) * UNITS_PER_FOOT;
    out->max_x = (float)ru32(tail + 0x10) * UNITS_PER_FOOT;
    out->max_z = (float)ru32(tail + 0x14) * UNITS_PER_FOOT;

    /* Locate environment block (time-of-day HH:MM at +0x90, weather 0..4 at +0x94).
       62 campaign missions insert an extra block before tail; find (0x47fd17, 0x47fd17)
       which marks tail+0x18 across all 148 .CMF files. */
    {
        const uint8_t *env_tail = NULL;
        size_t env_avail = 0;
        if (tail_sz >= 0x9c &&
            ru32(tail + 0x18) == 0x0047fd17u && ru32(tail + 0x1c) == 0x0047fd17u) {
            env_tail = tail;
            env_avail = tail_sz;
        } else {
            size_t s;
            for (s = 0x18; s + 8 <= smf_sz; s += 4) {
                if (ru32(smf + s) == 0x0047fd17u && ru32(smf + s + 4) == 0x0047fd17u) {
                    env_tail = smf + s - 0x18;
                    env_avail = smf_sz - (s - 0x18);
                    break;
                }
            }
        }
        if (env_tail && env_avail >= 0x9c) {
            uint32_t tod = ru32(env_tail + 0x90);
            uint32_t wx = ru32(env_tail + 0x94);
            int hh = (int)((tod >> 8) & 0xffu);
            int mm = (int)(tod & 0xffu);
            if (hh < 24 && mm < 60 && wx <= 4u) {
                out->has_env = 1;
                out->time_hour = hh;
                out->time_min = mm;
                out->weather = (int)wx;
                out->weather_param = ru32(env_tail + 0x98);
            }
        }
    }

    /* Locate the aircraft array (u32 n_ac + n_ac * 156B slots). */
    for (o = 0x80; o + 200 <= tail_sz && o < 0x1800; o++) {
        uint32_t cand = ru32(tail + o);
        if (cand >= 1 && cand <= 128 && o + 4u + (size_t)cand * 156u <= tail_sz) {
            const uint8_t *s0 = tail + o + 4u;
            uint32_t alt = ru32(s0 + 4), z1 = ru32(s0 + 8), z2 = ru32(s0 + 12);
            uint32_t spd = ru32(s0 + 16), aid = ru32(s0 + 20);
            uint32_t side = ru32(s0 + 32), fsz = ru32(s0 + 36), ridx = ru32(s0 + 40);
            if (alt <= 50000 && z1 == 0 && z2 == 0 && spd <= 1440 && aid < 100 &&
                side <= 2 && ((fsz >= 1 && fsz <= 8) || fsz == 0xffffffffu) && ridx <= 64) {
                if (cand == 1 || (ru32(s0 + 156 + 8) == 0 && ru32(s0 + 156 + 12) == 0 &&
                                  ru32(s0 + 156 + 20) < 100)) {
                    ac_off = o;
                    n_ac = cand;
                    break;
                }
            }
        }
    }

    if (n_ac > 0) {
        int cap = 0;
        uint32_t i;
        size_t p;
        for (i = 0; i < n_ac; i++) {
            const uint8_t *s = tail + ac_off + 4u + (size_t)i * 156u;
            uint32_t fsz = ru32(s + 36);
            if (fsz != 0xffffffffu && fsz >= 1 && fsz <= 8) {
                MissionFlight *f;
                const DbEntry *ae;
                if (out->nflights == cap) {
                    int next = cap ? cap * 2 : 16;
                    MissionFlight *g = realloc(out->flights, (size_t)next * sizeof *g);
                    if (!g) break;
                    out->flights = g;
                    cap = next;
                }
                f = &out->flights[out->nflights++];
                memset(f, 0, sizeof *f);
                f->alt_ft = ru32(s + 4);
                f->speed_kts = ru32(s + 16);
                f->fairdb_id = ru32(s + 20);
                f->side = ru32(s + 32);
                f->count = fsz;
                f->route_idx = ru32(s + 40);
                f->loadout_idx = ru32(s + 0x60);
                ae = db_find(airdb, nair, f->fairdb_id);
                if (ae) {
                    snprintf(f->name, sizeof f->name, "%s", ae->name);
                    snprintf(f->model, sizeof f->model, "%s", ae->model);
                    populate_flight_loadout(f, ae->fnload_id, nldb, nldb_sz, weapdb, nweap);
                } else {
                    snprintf(f->name, sizeof f->name, "Aircraft %u", f->fairdb_id);
                }
            }
        }
        p = ac_off + 4u + (size_t)n_ac * 156u;

        /* Plug-in array: u32 n_plg + n_plg * 68B */
        if (p + 4 <= tail_sz) {
            uint32_t n_plg = ru32(tail + p);
            if (n_plg <= 256 && p + 4u + (size_t)n_plg * 68u <= tail_sz) {
                out->nplugins = (int)n_plg;
                p += 4u + (size_t)n_plg * 68u;
            }
        }

        /* Mobile unit array (ships & vehicles): u32 n_mob + variable records */
        if (p + 4 <= tail_sz) {
            uint32_t n_mob = ru32(tail + p);
            int mob_ok = 1;
            p += 4u;
            if (n_mob <= 256) {
                out->units = calloc(n_mob ? n_mob : 1, sizeof *out->units);
                for (i = 0; i < n_mob && mob_ok; i++) {
                    uint32_t nw;
                    MissionUnit *u;
                    const DbEntry *de = NULL;
                    if (p + 0x9c > tail_sz) { mob_ok = 0; break; }
                    nw = ru32(tail + p + 0x94);
                    if (nw > 200 || p + 0x9c + (size_t)nw * 0x50u > tail_sz) {
                        mob_ok = 0;
                        break;
                    }
                    if (out->units) {
                        u = &out->units[out->nunits++];
                        memset(u, 0, sizeof *u);
                        u->side = ru32(tail + p + 0x04);
                        u->db_id = ru32(tail + p + 0x08);
                        u->count = ru32(tail + p + 0x0c);
                        u->kind = ru32(tail + p + 0x1c);
                        memcpy(u->label, tail + p + 0x20, 31);
                        u->label[31] = 0;
                        if (u->kind == 2) {
                            de = db_find(shipdb, nship, u->db_id);
                        } else if (u->kind == 1) {
                            de = db_find(vehdb, nveh, u->db_id);
                        }
                        if (de) {
                            snprintf(u->model, sizeof u->model, "%s", de->model);
                        }
                        if (nw > 0) {
                            const uint8_t *w0 = tail + p + 0x9c;
                            uint32_t wi;
                            u->x = (float)ri32(w0 + 0x1c) * UNITS_PER_FOOT;
                            u->y = (float)ri32(w0 + 0x20) * UNITS_PER_FOOT;
                            u->z = (float)ri32(w0 + 0x24) * UNITS_PER_FOOT;
                            u->has_pos = 1;
                            u->wps = calloc(nw, sizeof *u->wps);
                            if (u->wps) {
                                u->n_wps = (int)nw;
                                for (wi = 0; wi < nw; wi++) {
                                    const uint8_t *wn = w0 + (size_t)wi * 0x50u;
                                    u->wps[wi].x = (float)ri32(wn + 0x1c) * UNITS_PER_FOOT;
                                    u->wps[wi].y = (float)ri32(wn + 0x20) * UNITS_PER_FOOT;
                                    u->wps[wi].z = (float)ri32(wn + 0x24) * UNITS_PER_FOOT;
                                    u->wps[wi].speed_kts = (u->kind == 2) ? 20.f : 15.f;
                                }
                            }
                            if (nw >= 2) {
                                const uint8_t *w1 = w0 + 0x50;
                                float dx = (float)ri32(w1 + 0x1c) * UNITS_PER_FOOT - u->x;
                                float dz = (float)ri32(w1 + 0x24) * UNITS_PER_FOOT - u->z;
                                if (dx * dx + dz * dz > 1.f) {
                                    /* Local -Z is forward (bow/nose), and Ry(yaw)*(0,0,-1) = (-sin, 0, -cos). */
                                    u->yaw = atan2f(-dx, -dz);
                                }
                            }
                        }
                    }
                    p += 0x9c + (size_t)nw * 0x50u;
                }
            } else {
                mob_ok = 0;
            }

            /* Route table (u32 n_rt + n_rt * 12B) + Global aircraft waypoints */
            if (mob_ok && p + 4 <= tail_sz) {
                uint32_t n_rt = ru32(tail + p);
                if (n_rt <= 256 && p + 4u + (size_t)n_rt * 12u + 4u <= tail_sz) {
                    const uint8_t *rt_base = tail + p + 4u;
                    size_t wp_off = p + 4u + (size_t)n_rt * 12u;
                    uint32_t n_wp = ru32(tail + wp_off);
                    if (n_wp <= 1024 && wp_off + 4u + (size_t)n_wp * 76u <= tail_sz) {
                        uint32_t w;
                        out->waypoints = calloc(n_wp ? n_wp : 1, sizeof *out->waypoints);
                        if (out->waypoints) {
                            out->nwaypoints = (int)n_wp;
                            for (w = 0; w < n_wp; w++) {
                                const uint8_t *wp = tail + wp_off + 4u + (size_t)w * 76u;
                                out->waypoints[w].x = (float)ri32(wp) * UNITS_PER_FOOT;
                                out->waypoints[w].y = (float)ri32(wp + 4) * UNITS_PER_FOOT;
                                out->waypoints[w].z = (float)ri32(wp + 8) * UNITS_PER_FOOT;
                                out->waypoints[w].speed_kts = (float)ri32(wp + 12);
                            }
                        }
                        for (i = 0; i < (uint32_t)out->nflights; i++) {
                            uint32_t ri = out->flights[i].route_idx;
                            if (ri < n_rt) {
                                out->flights[i].first_wp = ru32(rt_base + (size_t)ri * 12u + 4u);
                                out->flights[i].wp_count = ru32(rt_base + (size_t)ri * 12u + 8u);
                            }
                        }
                    }
                }
            }
        }
    }

    free(airdb);
    free(shipdb);
    free(vehdb);
    free(weapdb);
    free(nldb);
    free(smf);
    return 0;
}
