/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef FA18_MISSION_H
#define FA18_MISSION_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t station; /* 0..8 external pylon index */
    uint32_t count;
    char model[32];   /* .3dg stem from FWEAPDB.DAT+0x78 */
} MissionStore;

typedef struct {
    uint32_t fairdb_id;
    char name[32];
    char model[32];   /* .3dg filename from FAIRDB.DAT */
    uint32_t alt_ft;
    uint32_t speed_kts;
    uint32_t side;    /* 0 red, 1 blue, 2 neutral */
    uint32_t count;   /* aircraft in flight (1..8) */
    uint32_t route_idx;
    uint32_t loadout_idx;
    char loadout_name[32];
    MissionStore stores[9];
    int nstores;
    uint32_t first_wp;
    uint32_t wp_count;
} MissionFlight;

typedef struct {
    float x, y, z;    /* world units (feet * 0.17411) */
    float speed_kts;
} MissionWaypoint;

typedef struct {
    uint32_t kind;    /* 1 = vehicle (FVEHIDB.DAT), 2 = ship (FSHIPDB.DAT) */
    uint32_t db_id;
    uint32_t side;    /* 0 red, 1 blue, 2 neutral */
    uint32_t count;
    char label[32];   /* mission name (e.g. "CVN-76 USS Reagan", "DD1") */
    char model[32];   /* .3dg filename or stem */
    float x, y, z;    /* initial world units (from unit wp[0]) */
    float yaw;        /* radians toward unit wp[1], or 0 */
    int has_pos;
    MissionWaypoint *wps;
    int n_wps;
} MissionUnit;

typedef struct {
    char title[128];
    char game_root[1024]; /* inferred root containing Ncape/ and Data/ */
    float min_x, min_z, max_x, max_z; /* world units */
    MissionFlight *flights;
    int nflights;
    MissionUnit *units;
    int nunits;
    MissionWaypoint *waypoints;
    int nwaypoints;
    uint8_t *ins_blob; /* embedded SMF ground instance stream */
    size_t ins_size;
    int has_env;
    int time_hour;
    int time_min;
    int weather;      /* 0 clear, 1 fair, 2 overcast, 3 foul, 4 heavy */
    uint32_t weather_param;
    int nplugins;
    int n_ins;
} Mission;

/* Parses a .CMF mission file using CChunkFile + dcl_explode and resolves
   aircraft, ship, and vehicle IDs against Data/F*DB.DAT. Returns 0 on success. */
int mission_load(const char *cmf_path, Mission *out, char *err, size_t err_size);
void mission_free(Mission *m);

#endif
