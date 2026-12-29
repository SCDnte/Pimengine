#include "game.h"
#include "collision.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAX_INSTANCES 256

map_t g_map;

static object pool[MAX_INSTANCES];
static int    next_id = 1;
static const game_config *cfg_;

/* ================= instances ================= */

object *instance_create(const object_def *def, float x, float y, float z)
{
    for (int i = 0; i < MAX_INSTANCES; i++) {
        object *o = &pool[i];
        if (o->alive) continue;
        memset(o, 0, sizeof *o);
        o->alive = true;
        o->visible = true;
        o->id = next_id++;
        o->def = def;
        o->x = o->xprevious = x;
        o->y = o->yprevious = y;
        o->z = z;
        o->mask_hx = o->mask_hy = 1.0f;
        if (def->data_size) o->data = calloc(1, def->data_size);
        if (def->create) def->create(o);
        return o;
    }
    return NULL;
}

void instance_destroy(object *o)
{
    if (!o || !o->alive) return;
    free(o->data);
    o->data = NULL;
    o->alive = false;
}

void instance_destroy_all(void)
{
    for (int i = 0; i < MAX_INSTANCES; i++) instance_destroy(&pool[i]);
}

object *instance_find(const object_def *def, int n)
{
    for (int i = 0; i < MAX_INSTANCES; i++)
        if (pool[i].alive && pool[i].def == def && n-- == 0) return &pool[i];
    return NULL;
}

int instance_number(const object_def *def)
{
    int n = 0;
    for (int i = 0; i < MAX_INSTANCES; i++)
        if (pool[i].alive && pool[i].def == def) n++;
    return n;
}

bool instance_place_free(const object *o, float x, float y)
{
    return collision_place_free(&g_map, x, y, o->mask_hx, o->mask_hy);
}

void instance_move(object *o, float dx, float dy)
{
    o->xprevious = o->x;
    o->yprevious = o->y;
    collision_move(&g_map, &o->x, &o->y, o->mask_hx, o->mask_hy, dx, dy);
}

/* ================= registro por nombre ================= */

#define MAX_REGISTRY 64
static struct { char name[MAP_ENTITY_NAME]; const object_def *def; } registry[MAX_REGISTRY];
static int registry_count = 0;

void object_register(const char *name, const object_def *def)
{
    if (registry_count >= MAX_REGISTRY) return;
    strncpy(registry[registry_count].name, name, MAP_ENTITY_NAME - 1);
    registry[registry_count].def = def;
    registry_count++;
}

const object_def *object_find_def(const char *name)
{
    for (int i = 0; i < registry_count; i++)
        if (strcmp(registry[i].name, name) == 0) return registry[i].def;
    return NULL;
}

int object_registry_count(void) { return registry_count; }

const char *object_registry_name(int index)
{
    return (index >= 0 && index < registry_count) ? registry[index].name : "";
}

int room_spawn_entities(const map_t *m)
{
    int n = 0;
    for (int i = 0; i < m->entity_count; i++) {
        const object_def *def = object_find_def(m->entities[i].name);
        if (def && instance_create(def, m->entities[i].x, m->entities[i].y, 0)) n++;
    }
    return n;
}

/* ================= events ================= */

static void game_step(void)
{
    if (cfg_->step) cfg_->step();

    for (int i = 0; i < MAX_INSTANCES; i++) {
        object *o = &pool[i];
        if (o->alive && o->def->step) o->def->step(o);
    }
}

static void game_draw(void)
{
    object *order[MAX_INSTANCES];
    int n = 0;
    for (int i = 0; i < MAX_INSTANCES; i++)
        if (pool[i].alive && pool[i].visible && pool[i].def->draw) order[n++] = &pool[i];

    /* stable insertion sort, bigger depth first */
    for (int i = 1; i < n; i++) {
        object *key = order[i];
        int j = i - 1;
        while (j >= 0 && order[j]->depth < key->depth) { order[j + 1] = order[j]; j--; }
        order[j + 1] = key;
    }

    platform_frame_begin(c_black);
    for (int i = 0; i < n; i++)
        if (order[i]->alive) order[i]->def->draw(order[i]);

    d3d_end();                                  /* no-op if not in 3D */
    if (cfg_->draw_gui) cfg_->draw_gui();
    platform_frame_end();
}

/* ================= main loop ================= */

int game_run(const game_config *cfg)
{
    cfg_ = cfg;
    if (!platform_init(cfg->title, cfg->width, cfg->height)) return 1;
    platform_set_target_fps(cfg->room_speed);

    if (cfg->room_start) cfg->room_start();

    const double dt = 1.0 / (double)cfg->room_speed;
    double prev = platform_get_time(), acc = 0.0;

    while (!platform_quit_requested()) {
        double now = platform_get_time();
        double frame_time = now - prev;
        prev = now;

        /* Time snapping: the frame limiter paces frames at ~dt, but with a bit of
           jitter. Without this, some frames would run 0 steps and others 2,
           which looks like stutter. Frames within 10% of k*dt count as exactly k*dt. */
        for (int k = 1; k <= 4; k++)
            if (fabs(frame_time - k * dt) < dt * 0.1) { frame_time = k * dt; break; }

        acc += frame_time;
        if (acc > 0.25) acc = 0.25;             /* avoid spiral of death */

        while (acc >= dt - 1e-9) {
            input_update();
            game_step();
            acc -= dt;
        }
        game_draw();
    }

    instance_destroy_all();
    sprite_free_all();
    platform_shutdown();
    return 0;
}
