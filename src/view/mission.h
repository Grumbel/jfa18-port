/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef FA18_MISSION_H
#define FA18_MISSION_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t fairdb_id;
    char name[32];
    char model[32];   /* .3dg filename from FAIRDB.DAT */
    uint32_t alt_ft;
    uint32_t speed_kts;
    uint32_t side;    /* 0 red, 1 blue, 2 neutral */
    uint32_t count;   /* aircraft in flight (1..8) */
    uint32_t route_idx;
} MissionFlight;

typedef struct {
    float x, y, z;    /* world units (feet * 0.17411) */
    float speed_kts;
} MissionWaypoint;

typedef struct {
    char title[128];
    char game_root[1024]; /* inferred root containing Ncape/ and Data/ */
    float min_x, min_z, max_x, max_z; /* world units */
    MissionFlight *flights;
    int nflights;
    MissionWaypoint *waypoints;
    int nwaypoints;
    int nplugins;
    int n_ins;
} Mission;

/* Parses a .CMF mission file using CChunkFile + dcl_explode and resolves
   aircraft IDs against Data/FAIRDB.DAT relative to the mission's game root.
   Returns 0 on success. */
int mission_load(const char *cmf_path, Mission *out, char *err, size_t err_size);
void mission_free(Mission *m);

#endif
