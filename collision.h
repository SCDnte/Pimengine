/*
 * collision.h -- AABB vs. infinitely thin grid walls.
 *
 * Every wall is treated as a degenerate (zero-thickness) rectangle and the
 * entity's AABB (centre x,y + half extents hx,hy) is swept against them one
 * axis at a time, so entities slide along walls and can never tunnel.
 */
#ifndef COLLISION_H
#define COLLISION_H

#include <stdbool.h>
#include "map.h"

/* true if the AABB centred at (x,y) overlaps no wall */
bool collision_place_free(const map_t *m, float x, float y, float hx, float hy);

/* moves (*x,*y) by (dx,dy), stopping/sliding on walls */
void collision_move(const map_t *m, float *x, float *y,
                    float hx, float hy, float dx, float dy);

#endif
