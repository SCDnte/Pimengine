/*
 * game.h -- GameMaker-8.1-style object system and main loop.
 *
 *   object_def : the "class"  -> create / step / draw function pointers
 *   object     : an instance  -> x, y, z, sprite (+ a few GM-like builtins)
 *
 * Loop (per room_speed tick, fixed timestep):
 *     input_update();  every instance: step event
 *   Per rendered frame:
 *     instances sorted by depth (higher depth = drawn first): draw event
 *     d3d_end() if an object left 3D mode open, then draw_gui()
 */
#ifndef GAME_H
#define GAME_H

#include <stdbool.h>
#include <stddef.h>
#include <math.h>
#include "platform.h"
#include "map.h"

typedef struct object object;

typedef struct object_def {
    void   (*create)(object *self);   /* may be NULL */
    void   (*step)(object *self);     /* may be NULL */
    void   (*draw)(object *self);     /* may be NULL */
    size_t data_size;                 /* bytes of per-instance user data (self->data), 0 = none */
} object_def;

struct object {
    int               id;
    bool              alive;
    bool              visible;
    int               depth;          /* GM: bigger = drawn earlier (further back) */
    const object_def *def;
    float             x, y, z;
    float			  angle;
    float             xprevious, yprevious;
    float             mask_hx, mask_hy;   /* collision AABB half-extents */
    const sprite_t   *sprite;
    void             *data;           /* calloc'd to def->data_size */
};

/* ---- instances ---- */
object *instance_create(const object_def *def, float x, float y, float z);
void    instance_destroy(object *o);
object *instance_find(const object_def *def, int n);      /* n-th alive instance, or NULL */
int     instance_number(const object_def *def);
void    instance_destroy_all(void);

/* ---- movement with wall collision ---- */
bool    instance_place_free(const object *o, float x, float y);
void    instance_move(object *o, float dx, float dy);     /* slides along walls */

/* ---- GM math helpers ---- */
static inline float lengthdir_x(float len, float dir_deg) { return len * cosf(dir_deg * 0.017453292519943295f); }
static inline float lengthdir_y(float len, float dir_deg) { return len * sinf(dir_deg * 0.017453292519943295f); }

/* ---- room / game ---- */
extern map_t g_map;

typedef struct game_config {
    const char *title;
    int   width, height;
    int   room_speed;                 /* steps per second (GM default 30; 60 here) */
    void (*room_start)(void);         /* build map + create instances */
    void (*step)(void);               /* optional: global step, runs before the instances' step */
    void (*draw_gui)(void);           /* 2D overlay, after the 3D pass */
} game_config;

int game_run(const game_config *cfg);

/* ---- object registry: maps a name (used in .map files / the editor) to an object_def ---- */
void              object_register(const char *name, const object_def *def);
const object_def *object_find_def(const char *name);
int               object_registry_count(void);
const char       *object_registry_name(int index);

/* creates one instance for every entity stored in the map; returns how many */
int room_spawn_entities(const map_t *m);

#endif
