/*
 * map.h -- 2D grid with infinitely thin walls.
 *
 * Grid of width x height cells, each cell_size units wide.
 * Walls live on the cell EDGES, not inside cells:
 *
 *   hwall[gy][gx] : horizontal wall on the line  y = gy*cell, spanning
 *                   x = gx*cell .. (gx+1)*cell        (gy in 0..height)
 *   vwall[gy][gx] : vertical wall on the line    x = gx*cell, spanning
 *                   y = gy*cell .. (gy+1)*cell        (gx in 0..width)
 *
 * The stored value is a wall texture id (1..MAP_MAX_WALL_TEX), 0 = no wall.
 *
 * Maps can be loaded from / saved to a plain text file (see map_load) and
 * edited with the built-in editor (editor.h). Texture "specs" are strings:
 *     "checker R G B R G B"   generated 64x64 checker (no files needed)
 *     "assets/wall.png"       any image file (texture_load)
 */
#ifndef MAP_H
#define MAP_H

#include <stddef.h>
#include "platform.h"

#define MAP_MAX_W        64
#define MAP_MAX_H        64
#define MAP_MAX_WALL_TEX 16
#define MAP_MAX_ENTITIES 128
#define MAP_ENTITY_NAME  32
#define MAP_SPEC_MAX     128

/* Properties of a wall TEXTURE ID (every wall using that id shares them) */
#define WALL_PASSABLE 1     /* can be walked through (no collision)            */
#define WALL_USABLE   2     /* can be used (interact key); see map_use_ahead   */
#define WALL_NEEDS_NOTEBOOKS 4  /* can be opened only with 2+ notebooks       */

typedef struct map_entity {
    char  name[MAP_ENTITY_NAME];   /* name registered with object_register() */
    float x, y;                    /* world units */
} map_entity;

typedef struct map_t {
    int   width, height;           /* in cells */
    float cell_size;
    float wall_height;
    unsigned char hwall[MAP_MAX_H + 1][MAP_MAX_W];
    unsigned char vwall[MAP_MAX_H][MAP_MAX_W + 1];
    gfx_texture   wall_tex[MAP_MAX_WALL_TEX + 1];   /* [0] unused */
    gfx_texture   floor_tex;
    gfx_texture   ceiling_tex;
    unsigned char wall_flags[MAP_MAX_WALL_TEX + 1];   /* WALL_PASSABLE | WALL_USABLE | WALL_NEEDS_NOTEBOOKS */
    unsigned char wall_onuse[MAP_MAX_WALL_TEX + 1];   /* id the wall turns into when used (0 = no change) */
    char          wall_spec[MAP_MAX_WALL_TEX + 1][MAP_SPEC_MAX];  /* how to recreate each texture */
    char          floor_spec[MAP_SPEC_MAX];
    char          ceiling_spec[MAP_SPEC_MAX];
    map_entity    entities[MAP_MAX_ENTITIES];
    int           entity_count;
} map_t;

/* true if a wall with this texture id blocks movement */
static inline bool map_wall_solid(const map_t *m, int id)
{
    return id > 0 && id <= MAP_MAX_WALL_TEX && !(m->wall_flags[id] & WALL_PASSABLE);
}

/* ---- building a map from code ---- */
void map_init(map_t *m, int width, int height, float cell_size, float wall_height);  /* wipes everything (does not free textures) */
void map_set_wall_texture(map_t *m, int id, gfx_texture tex);  /* enables repeat; not saved with its source */
void map_set_hwall(map_t *m, int gx, int gy, int tex_id);
void map_set_vwall(map_t *m, int gx, int gy, int tex_id);
void map_add_border(map_t *m, int tex_id);
void map_draw(const map_t *m);     /* call between d3d_set_projection_ext and d3d_end */

/* ---- textures by spec (these ARE saved with the map) ---- */
gfx_texture map_make_texture(const char *spec);
void        map_set_wall_spec(map_t *m, int id, const char *spec);
void        map_set_floor_spec(map_t *m, const char *spec);     /* "" = none */
void        map_set_ceiling_spec(map_t *m, const char *spec);
void        map_unload_textures(map_t *m);
void        map_reload_textures(map_t *m);                      /* re-reads every file (edit a PNG, press F6) */
void        map_ensure_texture(map_t *m, int id);               /* creates the texture if the id has none */
void        map_autotex(map_t *m);                              /* textures for every used id + floor/ceiling from assets/ */
gfx_color   map_id_color(int id);                               /* palette colour of a wall id */
void        map_default_spec(int id, char *out, size_t cap);    /* checker in that colour */

/* ---- properties and interaction ----
 * flags = WALL_PASSABLE | WALL_USABLE | WALL_NEEDS_NOTEBOOKS.
 * onuse = texture id the wall changes into when used (0 = it stays the same;
 * the use hook still fires).
 * Example: door closed = id 3 {USABLE, onuse 4}, door open = id 4 {PASSABLE|USABLE, onuse 3}.
 * Example: door needing 2+ notebooks = id 6 {USABLE|NEEDS_NOTEBOOKS, onuse 7}.
 */
void map_set_wall_props(map_t *m, int id, int flags, int onuse);

typedef struct map_hit {
    int   kind;          /* 1 = horizontal wall (hwall), 2 = vertical wall (vwall) */
    int   gx, gy;        /* index into hwall[gy][gx] / vwall[gy][gx] */
    int   id;            /* texture id of the wall that was hit */
    float dist;
} map_hit;

/* Nearest wall along a ray that matters for "use": solid walls and usable walls.
   Passable, non-usable walls are ignored (the ray goes through them). */
bool map_raycast_wall(const map_t *m, float x, float y, float dx, float dy,
                      float reach, map_hit *hit);

/* Uses the wall in front of (x,y) looking along (dx,dy). Returns true if a usable
   wall was used (its texture changes to wall_onuse[id] and the hook runs).
   If the wall has WALL_NEEDS_NOTEBOOKS, the can-use hook is consulted first. */
bool map_use_ahead(map_t *m, float x, float y, float dx, float dy, float reach);

/* Optional: called after every successful use (play a sound, open a level, ...).
   new_id is the id the wall has now. */
typedef void (*map_use_hook_fn)(map_t *m, const map_hit *hit, int new_id);
void map_set_use_hook(map_use_hook_fn fn);

/* Optional: consulted BEFORE a wall with WALL_NEEDS_NOTEBOOKS is used.
   Return true if the player currently satisfies the requirement. */
typedef bool (*map_can_use_fn)(const map_t *m, int wall_id);
void map_set_can_use_hook(map_can_use_fn fn);

/* ---- entities (player spawn, enemies...) ---- */
int  map_add_entity(map_t *m, const char *name, float x, float y);   /* index, or -1 */
void map_remove_entity(map_t *m, int index);

/* ---- editing helpers ---- */
void map_resize(map_t *m, int width, int height);   /* clears walls/entities that fall outside */

/* ---- files ----
 * map_load: returns false if the file is missing or not a map. On success
 *           the old textures are freed and everything is replaced.
 * map_save: returns false if the file could not be written
 *           (e.g. the folder does not exist).
 */
bool map_load(map_t *m, const char *path);
bool map_save(const map_t *m, const char *path);

#endif
