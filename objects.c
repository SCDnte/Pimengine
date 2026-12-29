#include "objects.h"
#include "game.h"
#include "platform.h"
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include <stdio.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

gfx_texture tex_locker;
gfx_texture tex_tree;
gfx_texture tex_rope;
gfx_texture tex_playtime;
gfx_texture tex_baldi;
gfx_texture tex_tank[8];
gfx_texture tex_mojaddo;
gfx_texture tex_tablero[8];
gfx_texture tex_coin;
static gfx_texture tex_mojaddo_machine;
static gfx_texture tex_tablero_machine;
gfx_texture tex_sweep;   /* NUEVO */

/* ====================== DATOS DEL TANQUE ====================== */
typedef struct{
    int i;
    int dir;
    int new_dir;
    int turning;
    float rot_left;
    int moving;
    int push_active;
} tank_data;

/* ====================== TRAIL DEL JUGADOR ====================== */
#define WP_MAX 128
static int player_trail_cx[WP_MAX];
static int player_trail_cy[WP_MAX];
static int player_trail_len = 0;
static int player_trail_total = 0;

/* Maquinas expendedoras por tipo (para comprarlas con E) */
static const object_def *mojaddo_defs[4] = {
    &obj_mojaddo_up, &obj_mojaddo_down, &obj_mojaddo_left, &obj_mojaddo_right
};
static const object_def *tablero_defs[4] = {
    &obj_tablero_up, &obj_tablero_down, &obj_tablero_left, &obj_tablero_right
};

/* Objetos solidos (lockers + maquinas expendedoras) */
static const object_def *solid_defs[12] = {
    &obj_locker_up, &obj_locker_down, &obj_locker_left, &obj_locker_right,
    &obj_mojaddo_up, &obj_mojaddo_down, &obj_mojaddo_left, &obj_mojaddo_right,
    &obj_tablero_up, &obj_tablero_down, &obj_tablero_left, &obj_tablero_right
};
#define SOLID_COUNT 12

/* ====================== obj_player ====================== */

Global g = {0.0f,0.0f,0,0,0,0.0f,0,0.0f,0};

static void player_create(object *self)
{
    /*
     * Al reiniciar (game over) o volver del editor esto se ejecuta otra vez: se liberan las
     * texturas antes de recargarlas, si no cada reinicio gasta ~30 slots del pool de texturas
     * (en la Wii son 256 y se agotan a los pocos reinicios).
     */
    texture_free(&tex_tree);
    texture_free(&tex_rope);
    texture_free(&tex_baldi);
    texture_free(&tex_locker);
    texture_free(&tex_playtime);
    texture_free(&tex_mojaddo);
    texture_free(&tex_coin);
    texture_free(&tex_mojaddo_machine);
    texture_free(&tex_tablero_machine);
    texture_free(&tex_sweep);                        /* NUEVO */
    for (int i = 0; i < 8; i++) { texture_free(&tex_tank[i]); texture_free(&tex_tablero[i]); }

    tex_tree = texture_load("assets/tree.png");
    tex_rope = texture_load("assets/rope.png");
    tex_baldi = texture_load("assets/baldi.png");
    if (!tex_locker.id) tex_locker = texture_load("assets/locker.png");
    tex_tank[0] = texture_load("assets/tank1.png");
    tex_tank[1] = texture_load("assets/tank2.png");
    tex_tank[2] = texture_load("assets/tank3.png");
    tex_tank[3] = texture_load("assets/tank4.png");
    tex_tank[4] = texture_load("assets/tank5.png");
    tex_tank[5] = texture_load("assets/tank6.png");
    tex_tank[6] = texture_load("assets/tank7.png");
    tex_tank[7] = texture_load("assets/tank8.png");
    tex_playtime = texture_load("assets/playtime.png");

    tex_mojaddo = texture_load("assets/mojaddo.png");
    tex_coin    = texture_load("assets/coin.png");
    for (int i = 0; i < 8; i++) {
        char path[64];
        snprintf(path, sizeof path, "assets/000%d.png", i);
        tex_tablero[i] = texture_load(path);
    }
    /* textura propia de la maquina (opcional). Sin archivo, la maquina usa la del item (id 0 = no hay) */
    if (file_exists("assets/mojaddo_machine.png"))
        tex_mojaddo_machine = texture_load("assets/mojaddo_machine.png");
    if (file_exists("assets/tablero_machine.png"))
        tex_tablero_machine = texture_load("assets/tablero_machine.png");
    tex_sweep = texture_load("assets/sweep.png");    /* NUEVO */

    self->depth = 1000;
    g.pause = 0;
    g.jump_z = 0.0f;
    g.player_lock = 0;
    g.stamina = 1.0f;
    g.tired = 0;

    player_trail_len = 0;
    player_trail_total = 0;
    g.has_last_door = 0;
    g.door_fresh_timer = 0;

    g.inventory[0] = g.inventory[1] = g.inventory[2] = 0;
    g.inventory_sel = 0;

    self->mask_hx = 0.5f;
    self->mask_hy = 0.5f;
    self->angle = M_1_PI;
}

#define PLAYER_RUN_MULT         1.5f
#define PLAYER_STAMINA_DRAIN    (1.0f / (4.0f * 60.0f))
#define PLAYER_STAMINA_REGEN    (1.0f / (6.0f * 60.0f))
#define PLAYER_STAMINA_RECOVER  0.3f

static void player_step(object *self)
{
    if (g.pause || g.player_lock) return;

    float move_speed = 0.15f;
    float turn_speed = 0.05f;

    float move_x = 0.0f;
    float move_y = 0.0f;
    int running = 0;

    object *tank = instance_find(&obj_rotating, 0);
    tank_data *t = tank ? tank->data : NULL;

    /* Rotacion horizontal analoga (mouse o inclinacion del Wiimote) */
    {
        float turn = platform_turn_axis();
        self->angle += turn * turn_speed;
    }
    if (keyboard_check('J')) self->angle -= turn_speed;
    if (keyboard_check('L')) self->angle += turn_speed;

    if (self->angle > M_PI) self->angle -= 2.0f * M_PI;
    if (self->angle < -M_PI) self->angle += 2.0f * M_PI;

    float cos_a = cosf(self->angle);
    float sin_a = sinf(self->angle);

    g.pcos = cos_a;
    g.psin = sin_a;

    if (keyboard_check('W')) { move_x += sin_a; move_y += cos_a; }
    if (keyboard_check('S')) { move_x -= sin_a; move_y -= cos_a; }
    if (keyboard_check('D')) { move_x += cos_a; move_y -= sin_a; }
    if (keyboard_check('A')) { move_x -= cos_a; move_y += sin_a; }

    if ((!t || !t->moving || !t->push_active) &&
        (move_x != 0.0f || move_y != 0.0f)) {

        float len = sqrtf(move_x * move_x + move_y * move_y);

    if (keyboard_check(vk_shift) && !g.tired && g.stamina > 0.0f) {
        running = 1;
        move_speed *= PLAYER_RUN_MULT;
        g.stamina -= PLAYER_STAMINA_DRAIN;
        if (g.stamina <= 0.0f) { g.stamina = 0.0f; g.tired = 1; }
    }

    move_x = (move_x / len) * move_speed;
    move_y = (move_y / len) * move_speed;

    if (move_x != 0.0f) {
        float old_x = self->x;
        instance_move(self, move_x, 0.0f);

        if (tank && t && t->moving &&
            fabsf(self->x - tank->x) < self->mask_hx + tank->mask_hx &&
            fabsf(self->y - tank->y) < self->mask_hy + tank->mask_hy &&
            fabsf(self->x - tank->x) < fabsf(old_x - tank->x)) {
            self->x = old_x;
            }

            for (int si = 0; si < SOLID_COUNT; si++) {
                object *so;
                for (int n = 0; (so = instance_find(solid_defs[si], n)) != NULL; n++) {
                    if (fabsf(self->x - so->x) < self->mask_hx + so->mask_hx &&
                        fabsf(self->y - so->y) < self->mask_hy + so->mask_hy &&
                        fabsf(self->x - so->x) < fabsf(old_x - so->x)) {
                        self->x = old_x;
                    break;
                        }
                }
            }
    }

    if (move_y != 0.0f) {
        float old_y = self->y;
        instance_move(self, 0.0f, move_y);

        if (tank && t && t->moving &&
            fabsf(self->x - tank->x) < self->mask_hx + tank->mask_hx &&
            fabsf(self->y - tank->y) < self->mask_hy + tank->mask_hy &&
            fabsf(self->y - tank->y) < fabsf(old_y - tank->y)) {
            self->y = old_y;
            }

            for (int si = 0; si < SOLID_COUNT; si++) {
                object *so;
                for (int n = 0; (so = instance_find(solid_defs[si], n)) != NULL; n++) {
                    if (fabsf(self->x - so->x) < self->mask_hx + so->mask_hx &&
                        fabsf(self->y - so->y) < self->mask_hy + so->mask_hy &&
                        fabsf(self->y - so->y) < fabsf(old_y - so->y)) {
                        self->y = old_y;
                    break;
                        }
                }
            }
    }
        }

        if (!running && move_x == 0 && move_y == 0) {
            g.stamina += PLAYER_STAMINA_REGEN;
            if (g.stamina > 1.0f) g.stamina = 1.0f;
            if (g.tired && g.stamina >= PLAYER_STAMINA_RECOVER) g.tired = 0;
        }

        /* Trail: registrar celda actual si cambio */
        {
            int cgx = (int)floorf(self->x / g_map.cell_size);
            int cgy = (int)floorf(self->y / g_map.cell_size);
            if (cgx < 0) cgx = 0;
            if (cgy < 0) cgy = 0;
            if (cgx >= g_map.width)  cgx = g_map.width  - 1;
            if (cgy >= g_map.height) cgy = g_map.height - 1;

            int same = 0;
            if (player_trail_len > 0 &&
                player_trail_cx[player_trail_len - 1] == cgx &&
                player_trail_cy[player_trail_len - 1] == cgy) same = 1;

            if (!same) {
                if (player_trail_len < WP_MAX) {
                    player_trail_cx[player_trail_len] = cgx;
                    player_trail_cy[player_trail_len] = cgy;
                    player_trail_len++;
                } else {
                    memmove(player_trail_cx, player_trail_cx + 1, sizeof(int) * (WP_MAX - 1));
                    memmove(player_trail_cy, player_trail_cy + 1, sizeof(int) * (WP_MAX - 1));
                    player_trail_cx[WP_MAX - 1] = cgx;
                    player_trail_cy[WP_MAX - 1] = cgy;
                }
                player_trail_total++;
            }
        }

        /* E: interactuar (pickups > puertas) */
        if (keyboard_check_pressed('E')) {
            int picked = 0;

            /* Moneda */
            {
                object *o;
                for (int n = 0; (o = instance_find(&obj_moneda, n)) != NULL && !picked; n++) {
                    if (hypotf(o->x - self->x, o->y - self->y) < 2.0f) {
                        int slot = -1;
                        for (int i = 0; i < 3; i++) if (g.inventory[i] == 0) { slot = i; break; }
                        if (slot >= 0) {
                            g.inventory[slot] = 3;
                            instance_destroy(o);
                            picked = 1;
                        }
                    }
                }
            }

            /* Maquinas: mojaddo (item 1) y tablero (item 2). Requieren una moneda y se consumen. */
            for (int mk = 0; mk < 2 && !picked; mk++) {
                const object_def **defs = (mk == 0) ? mojaddo_defs : tablero_defs;
                for (int mo = 0; mo < 4 && !picked; mo++) {
                    object *o;
                    for (int n = 0; (o = instance_find(defs[mo], n)) != NULL && !picked; n++) {
                        if (hypotf(o->x - self->x, o->y - self->y) < 2.0f) {
                            int coin_slot = -1;
                            for (int i = 0; i < 3; i++)
                                if (g.inventory[i] == 3) { coin_slot = i; break; }
                            if (coin_slot >= 0) {
                                g.inventory[coin_slot] = mk + 1;
                                instance_destroy(o);
                                picked = 1;
                            }
                        }
                    }
                }
            }

            /* Puerta */
            if (!picked) {
                map_hit pre_hit;
                int found = map_raycast_wall(&g_map, self->x, self->y, sin_a, cos_a, 3.0f, &pre_hit);
                int old_id = found ? pre_hit.id : 0;
                int old_kind = found ? pre_hit.kind : 0;
                int old_gx = found ? pre_hit.gx : 0;
                int old_gy = found ? pre_hit.gy : 0;

                if (map_use_ahead(&g_map, self->x, self->y, sin_a, cos_a, 3.0f)) {
                    if (found) {
                        int new_id;
                        if (old_kind == 1) new_id = g_map.hwall[old_gy][old_gx];
                        else               new_id = g_map.vwall[old_gy][old_gx];
                        if (new_id != old_id && new_id >= 1 && new_id <= MAP_MAX_WALL_TEX &&
                            (g_map.wall_flags[new_id] & WALL_PASSABLE)) {
                            g.has_last_door = 1;
                        if (old_kind == 1) {
                            g.last_door_x = (old_gx + 0.5f) * g_map.cell_size;
                            g.last_door_y = old_gy * g_map.cell_size;
                        } else {
                            g.last_door_x = old_gx * g_map.cell_size;
                            g.last_door_y = (old_gy + 0.5f) * g_map.cell_size;
                        }
                        g.door_fresh_timer = 300;
                        g.door_trail = player_trail_total;
                            }
                    }
                }
            }
        }

        /* Rueda / +- : ciclar slot del inventario */
        {
            static int wheel_cd = 0;
            if (wheel_cd > 0) wheel_cd--;
            float w = mouse_wheel();
            if (w != 0.0f && wheel_cd == 0) {
                if (w > 0.0f) g.inventory_sel = (g.inventory_sel + 1) % 3;
                else          g.inventory_sel = (g.inventory_sel + 2) % 3;
                wheel_cd = 5;
            }
        }

        /* Click izquierdo / A del Wiimote: usar el item seleccionado */
        if (mouse_check_button_pressed(mb_left)) {
            int item = g.inventory[g.inventory_sel];
            if (item == 1) {
                g.stamina = 1.0f;
                g.tired = 0;
                g.inventory[g.inventory_sel] = 0;
            } else if (item == 2) {
                object *tb = instance_create(&obj_tablero_thrown, self->x, self->y, 0);
                if (tb) tb->angle = self->angle;
                g.inventory[g.inventory_sel] = 0;
            }
            /* moneda (3) no se usa directo */
        }
}

static void player_draw(object *self)
{
    float aspect = (float)window_get_width() / (float)window_get_height();

    float eye_z = 2.0f + g.jump_z;
    float cam_x = self->x;
    float cam_y = self->y;
    float cam_z = eye_z;

    float look_angle = self->angle;
    if (keyboard_check(vk_tab)) {
        look_angle += M_PI;
        if (look_angle > M_PI) look_angle -= 2.0f * M_PI;
    }

    g.psin = sinf(look_angle);
    g.pcos = cosf(look_angle);

    float look_dist = 10.0f;
    float look_x = cam_x + g.psin * look_dist;
    float look_y = cam_y + g.pcos * look_dist;
    float look_z = eye_z;

    d3d_start();

    d3d_set_projection_ext(
        cam_x, cam_y, cam_z,
        look_x, look_y, look_z,
        0, 0, 1,
        70.0f, aspect,
        0.1f, 3000.0f
    );
}

const object_def obj_player = {
    player_create, player_step, player_draw, 0
};

/* ====================== obj_waypoint ====================== */
static void waypoint_create(object *self) { self->visible = false; }
static void waypoint_step(object *self)   { (void)self; }
static void waypoint_draw(object *self)   { (void)self; }

const object_def obj_waypoint = {
    waypoint_create, waypoint_step, waypoint_draw, 0
};

/* ====================== obj_locker_* ====================== */
#define LOCKER_SIZE_DIV     6
#define LOCKER_HEIGHT_FRAC  0.75f

static void locker_up_create(object *self)
{
    if (!tex_locker.id) tex_locker = texture_load("assets/locker.png");
    float c = g_map.cell_size;
    float w = c / LOCKER_SIZE_DIV;
    int gx = (int)floorf(self->x / c);
    int gy = (int)floorf(self->y / c);
    if (gx < 0) gx = 0; if (gy < 0) gy = 0;
    if (gx >= g_map.width) gx = g_map.width - 1;
    if (gy >= g_map.height) gy = g_map.height - 1;
    self->x = (gx + 0.5f) * c;
    self->y = (gy + 1.0f) * c - w * 0.5f;
    self->mask_hx = c * 0.5f;
    self->mask_hy = w * 0.5f;
    self->depth = 500;
}

static void locker_down_create(object *self)
{
    if (!tex_locker.id) tex_locker = texture_load("assets/locker.png");
    float c = g_map.cell_size;
    float w = c / LOCKER_SIZE_DIV;
    int gx = (int)floorf(self->x / c);
    int gy = (int)floorf(self->y / c);
    if (gx < 0) gx = 0; if (gy < 0) gy = 0;
    if (gx >= g_map.width) gx = g_map.width - 1;
    if (gy >= g_map.height) gy = g_map.height - 1;
    self->x = (gx + 0.5f) * c;
    self->y = gy * c + w * 0.5f;
    self->mask_hx = c * 0.5f;
    self->mask_hy = w * 0.5f;
    self->depth = 500;
}

static void locker_left_create(object *self)
{
    if (!tex_locker.id) tex_locker = texture_load("assets/locker.png");
    float c = g_map.cell_size;
    float w = c / LOCKER_SIZE_DIV;
    int gx = (int)floorf(self->x / c);
    int gy = (int)floorf(self->y / c);
    if (gx < 0) gx = 0; if (gy < 0) gy = 0;
    if (gx >= g_map.width) gx = g_map.width - 1;
    if (gy >= g_map.height) gy = g_map.height - 1;
    self->x = gx * c + w * 0.5f;
    self->y = (gy + 0.5f) * c;
    self->mask_hx = w * 0.5f;
    self->mask_hy = c * 0.5f;
    self->depth = 500;
}

static void locker_right_create(object *self)
{
    if (!tex_locker.id) tex_locker = texture_load("assets/locker.png");
    float c = g_map.cell_size;
    float w = c / LOCKER_SIZE_DIV;
    int gx = (int)floorf(self->x / c);
    int gy = (int)floorf(self->y / c);
    if (gx < 0) gx = 0; if (gy < 0) gy = 0;
    if (gx >= g_map.width) gx = g_map.width - 1;
    if (gy >= g_map.height) gy = g_map.height - 1;
    self->x = (gx + 1.0f) * c - w * 0.5f;
    self->y = (gy + 0.5f) * c;
    self->mask_hx = w * 0.5f;
    self->mask_hy = c * 0.5f;
    self->depth = 500;
}

static void locker_step(object *self)
{
    if (g.pause) return;
    object *p = instance_find(&obj_player, 0);
    if (p) self->depth = hypot(p->x - self->x, p->y - self->y) * 2;
}

static void locker_draw(object *self)
{
    const float pad = 0.01f;
    float x1 = self->x - self->mask_hx;
    float y1 = self->y - self->mask_hy;
    float x2 = self->x + self->mask_hx;
    float y2 = self->y + self->mask_hy;
    float h = g_map.wall_height * LOCKER_HEIGHT_FRAC;

    if (self->def == &obj_locker_up) {
        y2 -= pad;
        x1 += pad;
        x2 -= pad;
    } else if (self->def == &obj_locker_down) {
        y1 += pad;
        x1 += pad;
        x2 -= pad;
    } else if (self->def == &obj_locker_left) {
        x1 += pad;
        y1 += pad;
        y2 -= pad;
    } else if (self->def == &obj_locker_right) {
        x2 -= pad;
        y1 += pad;
        y2 -= pad;
    }

    d3d_draw_block(
        x1, y1, 0.0f,
        x2, y2, h,
        &tex_locker, 1, 1
    );
}

const object_def obj_locker_up    = { locker_up_create,    locker_step, locker_draw, 0 };
const object_def obj_locker_down  = { locker_down_create,  locker_step, locker_draw, 0 };
const object_def obj_locker_left  = { locker_left_create,  locker_step, locker_draw, 0 };
const object_def obj_locker_right = { locker_right_create, locker_step, locker_draw, 0 };

/* ====================== obj_baldi ====================== */
#ifndef BALDI_CATCH_DIST
#define BALDI_CATCH_DIST       1.2f
#endif
#ifndef BALDI_STEP_CELLS
#define BALDI_STEP_CELLS      0.75f
#endif
#ifndef BALDI_STEP_FRAMES
#define BALDI_STEP_FRAMES      4
#endif
#ifndef BALDI_WAIT_BASE
#define BALDI_WAIT_BASE        90
#endif
#ifndef BALDI_WAIT_PER_MISTAKE
#define BALDI_WAIT_PER_MISTAKE 15
#endif
#ifndef BALDI_WAIT_MIN
#define BALDI_WAIT_MIN         20
#endif

typedef struct {
    int state;
    int timer;
    int has_seen;
    int trail_abs;
    int   gcx, gcy;
    float target_x, target_y;
    float dash;
    int   cx, cy;
    int   tx, ty;
    int   has_t;
} baldi_data;

static void baldi_create(object *self)
{
    baldi_data *d = self->data;

    self->mask_hx = 0.4f;
    self->mask_hy = 0.4f;
    self->depth = 500;

    d->cx = (int)floorf(self->x / g_map.cell_size);
    d->cy = (int)floorf(self->y / g_map.cell_size);

    if (d->cx < 0) d->cx = 0;
    if (d->cy < 0) d->cy = 0;
    if (d->cx >= g_map.width)  d->cx = g_map.width - 1;
    if (d->cy >= g_map.height) d->cy = g_map.height - 1;

    self->x = (d->cx + 0.5f) * g_map.cell_size;
    self->y = (d->cy + 0.5f) * g_map.cell_size;

    d->state = 0;
    d->timer = BALDI_WAIT_BASE;
    d->has_seen = 0;
    d->trail_abs = 0;
    d->has_t = 0;
    d->dash = 0.0f;
    d->gcx = d->cx;
    d->gcy = d->cy;
    d->target_x = self->x;
    d->target_y = self->y;

    if (!tex_baldi.id) tex_baldi = texture_load("assets/baldi.png");
}

static void baldi_step(object *self)
{
    baldi_data *d = self->data;
    object *p = instance_find(&obj_player, 0);
    const float cs = g_map.cell_size;

    if (g.pause || !p) { self->depth = 500; return; }

    self->depth = hypotf(p->x - self->x, p->y - self->y) * 2;

    {
        float dx = p->x - self->x, dy = p->y - self->y;
        if (dx*dx + dy*dy < BALDI_CATCH_DIST * BALDI_CATCH_DIST) {
            g.game_over = 1;
            g.game_over_timer = 180;
            g.pause = 1;
            return;
        }
    }

    if (g.door_fresh_timer > 0 && g.has_last_door) {
        float ddx = g.last_door_x - self->x;
        float ddy = g.last_door_y - self->y;
        if (ddx*ddx + ddy*ddy < 1.5f * 1.5f) {
            d->has_seen = 1;
            d->trail_abs = g.door_trail - 1;
            g.door_fresh_timer = 0;
        }
    }

    if (d->state == 0) {

        int sees = 1;
        float dest_x, dest_y;

        if (--d->timer > 0) return;

        {
            float dx = p->x - self->x, dy = p->y - self->y;
            float dist = sqrtf(dx*dx + dy*dy);

            if (dist > 0.05f) {
                float ux = dx / dist, uy = dy / dist;
                float sx = self->x, sy = self->y, left = dist - 0.05f;
                int it;

                for (it = 0; it < 8 && left > 0.0f; it++) {
                    map_hit hit;
                    if (!map_raycast_wall(&g_map, sx, sy, ux, uy, left, &hit)) break;
                    if (map_wall_solid(&g_map, hit.id)) { sees = 0; break; }
                    sx += ux * (hit.dist + 0.02f);
                    sy += uy * (hit.dist + 0.02f);
                    left -= hit.dist + 0.02f;
                }
            }
        }

        if (sees) {

            dest_x = p->x;
            dest_y = p->y;
            d->has_seen = 1;
            d->trail_abs = player_trail_total - 1;

        } else if (g.door_fresh_timer > 0 && g.has_last_door) {

            dest_x = g.last_door_x;
            dest_y = g.last_door_y;

            if (fabsf(dest_x - floorf(dest_x / cs) * cs) < 0.01f)
                dest_x += (self->x < dest_x) ? -1.0f : 1.0f;
            else
                dest_y += (self->y < dest_y) ? -1.0f : 1.0f;

        } else if (d->has_seen && player_trail_len > 0) {

            int base = player_trail_total - player_trail_len;
            int rel = d->trail_abs - base;
            int curx = d->has_t ? d->tx : d->cx;
            int cury = d->has_t ? d->ty : d->cy;

            if (rel < 0) rel = 0;
            if (rel > player_trail_len - 1) rel = player_trail_len - 1;

            while (rel < player_trail_len - 1 && player_trail_cx[rel] == curx && player_trail_cy[rel] == cury)
                rel++;

            d->trail_abs = base + rel;
            dest_x = (player_trail_cx[rel] + 0.5f) * cs;
            dest_y = (player_trail_cy[rel] + 0.5f) * cs;

        } else if (player_trail_len > 0) {

            dest_x = (player_trail_cx[player_trail_len - 1] + 0.5f) * cs;
            dest_y = (player_trail_cy[player_trail_len - 1] + 0.5f) * cs;

        } else {

            dest_x = p->x;
            dest_y = p->y;
        }

        d->target_x = dest_x;
        d->target_y = dest_y;

        d->gcx = (int)floorf(dest_x / cs);
        d->gcy = (int)floorf(dest_y / cs);

        if (d->gcx < 0) d->gcx = 0;
        if (d->gcy < 0) d->gcy = 0;
        if (d->gcx >= g_map.width)  d->gcx = g_map.width - 1;
        if (d->gcy >= g_map.height) d->gcy = g_map.height - 1;

        if (!d->has_t && d->cx == d->gcx && d->cy == d->gcy &&
            hypotf(dest_x - self->x, dest_y - self->y) < 0.3f) {

            int w = BALDI_WAIT_BASE - g.mistakes * BALDI_WAIT_PER_MISTAKE;
        if (w < BALDI_WAIT_MIN) w = BALDI_WAIT_MIN;
        d->timer = w;

            } else {

                d->dash = cs * BALDI_STEP_CELLS;
                d->state = 1;
                d->timer = 0;
            }

    } else {

        float move = cs * BALDI_STEP_CELLS / (float)BALDI_STEP_FRAMES;
        int iter;

        d->timer++;
        if (move > d->dash) move = d->dash;

        for (iter = 0; iter < 8 && move > 0.0001f; iter++) {

            if (!d->has_t) {

                if (d->cx == d->gcx && d->cy == d->gcy) {

                    float dx = d->target_x - self->x, dy = d->target_y - self->y;
                    float dist = hypotf(dx, dy);
                    float mv = (move < dist) ? move : dist;

                    if (dist > 0.0001f) {
                        self->x += dx / dist * mv;
                        self->y += dy / dist * mv;
                    }

                    d->dash -= move;
                    if (dist <= 0.0001f) d->dash = 0.0f;
                    move = 0.0f;
                    break;
                }

                {
                    static unsigned char first[MAP_MAX_H][MAP_MAX_W];
                    static unsigned short queue[MAP_MAX_H * MAP_MAX_W];
                    int head = 0, tail = 0, found = 0, dir;

                    memset(first, 0, sizeof first);
                    first[d->cy][d->cx] = 255;
                    queue[tail++] = (unsigned short)(d->cy * MAP_MAX_W + d->cx);

                    while (head < tail && !found) {

                        int cur = queue[head++];
                        int cy = cur / MAP_MAX_W, cx = cur % MAP_MAX_W;

                        for (dir = 0; dir < 4; dir++) {

                            int nx = cx + (dir == 1) - (dir == 3);
                            int ny = cy + (dir == 2) - (dir == 0);
                            int wid;

                            if (nx < 0 || ny < 0 || nx >= g_map.width || ny >= g_map.height) continue;
                            if (first[ny][nx]) continue;

                            wid = (dir == 0) ? g_map.hwall[cy][cx]
                            : (dir == 1) ? g_map.vwall[cy][cx + 1]
                            : (dir == 2) ? g_map.hwall[cy + 1][cx]
                            :              g_map.vwall[cy][cx];

                            if (map_wall_solid(&g_map, wid) &&
                                !((g_map.wall_flags[wid] & WALL_USABLE) && g_map.wall_onuse[wid] &&
                                !map_wall_solid(&g_map, g_map.wall_onuse[wid])))
                                continue;

                            first[ny][nx] = (cx == d->cx && cy == d->cy) ? (unsigned char)(dir + 1) : first[cy][cx];
                            queue[tail++] = (unsigned short)(ny * MAP_MAX_W + nx);

                            if (nx == d->gcx && ny == d->gcy) {
                                found = 1;
                                break;
                            }
                        }
                    }

                    if (!found) {
                        d->dash = 0.0f;
                        break;
                    }

                    dir = first[d->gcy][d->gcx] - 1;
                    d->tx = d->cx + (dir == 1) - (dir == 3);
                    d->ty = d->cy + (dir == 2) - (dir == 0);
                    d->has_t = 1;
                }
            }

            {
                int sdx = d->tx - d->cx, sdy = d->ty - d->cy;
                unsigned char *wall = (sdy < 0) ? &g_map.hwall[d->cy][d->cx]
                : (sdx > 0) ? &g_map.vwall[d->cy][d->cx + 1]
                : (sdy > 0) ? &g_map.hwall[d->cy + 1][d->cx]
                :             &g_map.vwall[d->cy][d->cx];
                float tcx = (d->tx + 0.5f) * cs;
                float tcy = (d->ty + 0.5f) * cs;
                float dx = tcx - self->x, dy = tcy - self->y;
                float dist = hypotf(dx, dy);

                if (map_wall_solid(&g_map, *wall)) {
                    map_ensure_texture(&g_map, g_map.wall_onuse[*wall]);
                    *wall = g_map.wall_onuse[*wall];
                }

                if (dist <= move) {
                    self->x = tcx;
                    self->y = tcy;
                    d->dash -= dist;
                    move -= dist;
                    d->cx = d->tx;
                    d->cy = d->ty;
                    d->has_t = 0;
                } else {
                    self->x += dx / dist * move;
                    self->y += dy / dist * move;
                    d->dash -= move;
                    move = 0.0f;
                }
            }
        }

        if (d->dash <= 0.0005f) {

            int w = BALDI_WAIT_BASE - g.mistakes * BALDI_WAIT_PER_MISTAKE;

            if (w < BALDI_WAIT_MIN) w = BALDI_WAIT_MIN;

            d->dash = 0.0f;
            d->state = 0;
            d->timer = w;
        }
    }
}

static void baldi_draw(object *self)
{
    d3d_draw_wall(
        self->x - g.pcos * 2.0f,
        self->y + g.psin * 2.0f,
        0.0f,
        self->x + g.pcos * 2.0f,
        self->y - g.psin * 2.0f,
        3.0f,
        &tex_baldi,
        1, 1
    );
}

const object_def obj_baldi = {
    baldi_create, baldi_step, baldi_draw, sizeof(baldi_data)
};

/* ====================== obj_aa ====================== */
#ifndef DOOR_CLOSE_STEPS
#define DOOR_CLOSE_STEPS 60
#endif

typedef struct{
    unsigned short t[2][MAP_MAX_H + 1][MAP_MAX_W + 1];
} aa_data;

static void aa_create(object *self)
{
    self->depth = 255;
}

static void aa_step(object *self)
{
    aa_data *d = self->data;
    const object_def *solid[4] = { &obj_player, &obj_rotating, &obj_playtime, &obj_baldi };
    int kind, gx, gy, k, n;

    if (g.pause) return;

    for (kind = 0; kind < 2; kind++) {
        int rows = (kind == 0) ? g_map.height + 1 : g_map.height;
        int cols = (kind == 0) ? g_map.width : g_map.width + 1;

        for (gy = 0; gy < rows; gy++) {
            for (gx = 0; gx < cols; gx++) {
                unsigned char *cell = (kind == 0) ? &g_map.hwall[gy][gx] : &g_map.vwall[gy][gx];
                int id = *cell;
                int blocked = 0;
                object *o;

                if (id <= 0 || id > MAP_MAX_WALL_TEX ||
                    (g_map.wall_flags[id] & (WALL_PASSABLE | WALL_USABLE)) != (WALL_PASSABLE | WALL_USABLE) ||
                    g_map.wall_onuse[id] == 0) {
                    d->t[kind][gy][gx] = 0;
                continue;
                    }

                    if (d->t[kind][gy][gx] < DOOR_CLOSE_STEPS) {
                        d->t[kind][gy][gx]++;
                        continue;
                    }

                    map_ensure_texture(&g_map, g_map.wall_onuse[id]);
                    *cell = g_map.wall_onuse[id];

                    for (k = 0; k < 4 && !blocked; k++) {
                        for (n = 0; (o = instance_find(solid[k], n)) != NULL; n++) {
                            if (!instance_place_free(o, o->x, o->y)) { blocked = 1; break; }
                        }
                    }

                    if (blocked) *cell = (unsigned char)id;
                    else         d->t[kind][gy][gx] = 0;
            }
        }
    }
}

static void aa_draw(object *self)
{
    (void)self;
    map_draw(&g_map);
}

const object_def obj_aa = {
    aa_create, aa_step, aa_draw, sizeof(aa_data)
};

/* ====================== obj_notebook ====================== */
#ifndef NOTEBOOK_PROBLEMS
#define NOTEBOOK_PROBLEMS 3
#endif
#ifndef NOTEBOOK_FEEDBACK_STEPS
#define NOTEBOOK_FEEDBACK_STEPS 60
#endif

typedef struct{
    float s;
    int i;
    char type;
    int open;
    int q;
    int need_new;
    int a, b, op;
    int answer;
    char text[4];
    int len;
    int sel;
    int msg;
    int msg_timer;
    int late;
    int broken;
    int fail_kind;
} notebook_data;

#define NOTEBOOK_FAIL_KINDS 4

static void notebook_create(object *self)
{
    notebook_data *d = self->data;
    if (!tex_locker.id) tex_locker = texture_load("assets/locker.png");
    d->sel = 4;
}

static void notebook_step(object *self)
{
    notebook_data *d = self->data;
    object *p = instance_find(&obj_player, 0);
    int k, act = -1;

    if (g.pause && !d->open) return;

    d->s = sin(d->i / 20.0f) / 2 + 1;
    d->i++;

    if (!p) return;

    if (!d->open) {
        self->depth = hypot(p->x - self->x, p->y - self->y) * 2;

        if (!g.player_lock && hypot(p->x - self->x, p->y - self->y) <= 3 && keyboard_check_pressed('E')) {
            d->open = 1;
            d->late = (g.notebooks > 0);
            d->q = 0;
            d->need_new = 1;
            d->msg = 0;
            d->sel = 4;
            self->depth = -100000;
            g.pause = 1;
        }
        return;
    }

    if (d->need_new) {
        d->need_new = 0;
        d->op = rand() % 3;
        d->a = rand() % 9 + 1;
        d->b = rand() % 9 + 1;
        if (d->op == 1 && d->a < d->b) { k = d->a; d->a = d->b; d->b = k; }
        d->answer = (d->op == 0) ? d->a + d->b : (d->op == 1) ? d->a - d->b : d->a * d->b;
        d->text[0] = '\0';
        d->len = 0;
        d->broken = (d->late && d->q == 2);
        if (d->broken) {
            d->fail_kind = rand() % NOTEBOOK_FAIL_KINDS;
            d->answer = -1;
        }
    }

    if (d->msg) {
        if (--d->msg_timer <= 0) {
            d->msg = 0;
            if (d->q >= NOTEBOOK_PROBLEMS) {
                g.notebooks++;
                g.pause = 0;
                g.stamina += 0.5f;
                if (g.stamina > 1.0f) g.stamina = 1.0f;
                instance_destroy(self);
            } else {
                d->need_new = 1;
            }
        }
        return;
    }

    for (k = 0; k <= 9; k++)
        if (keyboard_check_pressed(ord('0') + k)) act = k;

        if (keyboard_check_pressed(vk_backspace)) act = 10;
        if (keyboard_check_pressed(vk_enter))     act = 11;

        if (keyboard_check_pressed('W') || keyboard_check_pressed(vk_up))
            d->sel = (d->sel + 9) % 12;
    if (keyboard_check_pressed('S') || keyboard_check_pressed(vk_down))
        d->sel = (d->sel + 3) % 12;
    if (keyboard_check_pressed('A') || keyboard_check_pressed(vk_left))
        d->sel = (d->sel / 3) * 3 + (d->sel % 3 + 2) % 3;
    if (keyboard_check_pressed('D') || keyboard_check_pressed(vk_right))
        d->sel = (d->sel / 3) * 3 + (d->sel % 3 + 1) % 3;

    if (keyboard_check_pressed('E')) {
        if (d->sel < 9)        act = d->sel + 1;
        else if (d->sel == 9)  act = 10;
        else if (d->sel == 10) act = 0;
        else                   act = 11;
    }

    if (act >= 0 && act <= 9) {
        if (d->len < 3) {
            d->text[d->len++] = (char)('0' + act);
            d->text[d->len] = '\0';
        }
    } else if (act == 10) {
        if (d->len > 0) d->text[--d->len] = '\0';
    } else if (act == 11 && d->len > 0) {
        if (atoi(d->text) == d->answer) d->msg = 1;
        else { d->msg = 2; g.mistakes++; }
        d->msg_timer = NOTEBOOK_FEEDBACK_STEPS;
        d->q++;
    }
}

static void notebook_draw(object *self)
{
    notebook_data *d = self->data;

    if (d->open) {
        float W = (float)window_get_width(), H = (float)window_get_height();
        float pw = fminf(W - 20.0f, 420.0f), ph = fminf(H - 20.0f, 450.0f);
        float px = (W - pw) * 0.5f, py = (H - ph) * 0.5f;
        float gap = 8.0f, bw, bh, gw, gx, gy, x, y, ty;
        int k, m, shown;
        char buf[64];
        char clean[40], bad[2][64];
        const char *src[2], *fail = "";
        static const char junk[] = "#%&@$?!*\\|~^<>";
        static const char *label[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "<", "0", "OK" };
        const char *opc = (d->op == 0) ? "+" : (d->op == 1) ? "-" : "x";

        d3d_end();

        draw_set_color(c_black);
        draw_set_alpha(0.65f);
        draw_rectangle(0, 0, W, H, false);
        draw_set_alpha(1.0f);

        draw_set_color(make_color_rgb(250, 245, 222));
        draw_rectangle(px, py, px + pw, py + ph, false);
        draw_set_color(make_color_rgb(190, 205, 230));
        for (ty = py + 28.0f; ty < py + ph; ty += 22.0f) draw_line(px, ty, px + pw, ty);
        draw_set_color(make_color_rgb(220, 90, 90));
        draw_line(px + 36, py, px + 36, py + ph);
        draw_set_color(c_black);
        draw_rectangle(px, py, px + pw, py + ph, true);

        shown = d->msg ? d->q : d->q + 1;
        if (shown > NOTEBOOK_PROBLEMS) shown = NOTEBOOK_PROBLEMS;
        snprintf(buf, sizeof buf, "Problema %d de %d", shown, NOTEBOOK_PROBLEMS);
        if (d->broken) {
            switch (d->fail_kind) {
                case 0:  snprintf(clean, sizeof clean, "%d / 0 = ?", d->a); fail = "FALLA: division por cero"; break;
                case 1:  snprintf(clean, sizeof clean, "%d x ? = ?", d->a); fail = "FALLA: 2 incognitas, 1 ecuacion"; break;
                case 2:  snprintf(clean, sizeof clean, "(null) + (null) = ?"); fail = "FALLA: puntero nulo (0x00000000)"; break;
                default: snprintf(clean, sizeof clean, "99999 x 99999 = ?"); fail = "FALLA: desborda 3 digitos (>999)"; break;
            }
            src[0] = buf;
            src[1] = clean;
            for (m = 0; m < 2; m++) {
                unsigned seed = (unsigned)(d->i / 3) + (m == 0 ? 7u : 0u);
                int changed = 0, len;
                for (len = 0; src[m][len] && len + 1 < (int)sizeof bad[m]; len++) {
                    unsigned h = seed * 2654435761u ^ ((unsigned)len + 0x9e3779b9u) * 40503u;
                    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
                    if (src[m][len] != ' ' && h % 3 == 0) {
                        bad[m][len] = junk[(h >> 8) % (sizeof junk - 1)];
                        changed++;
                    } else {
                        bad[m][len] = src[m][len];
                    }
                }
                bad[m][len] = '\0';
                if (!changed && len > 0) {
                    int pos = (int)((seed * 2654435761u >> 8) % (unsigned)len), tries;
                    for (tries = 0; tries < len && bad[m][pos] == ' '; tries++) pos = (pos + 1) % len;
                    if (bad[m][pos] != ' ') bad[m][pos] = junk[(seed * 40503u >> 3) % (sizeof junk - 1)];
                }
            }
            snprintf(buf, sizeof buf, "%s", bad[0]);
        }
        draw_set_font_size(18);
        draw_set_color(make_color_rgb(60, 60, 60));
        draw_text(px + 50, py + 12, buf);

        if (d->broken) {
            int fs = 44;
            float jx = (float)(((unsigned)(d->i / 3) * 2654435761u >> 16) % 7) - 3.0f;
            draw_set_font_size(fs);
            while (fs > 10 && (float)string_width(clean) > pw - 20.0f) { fs -= 2; draw_set_font_size(fs); }
            x = px + (pw - (float)string_width(bad[1])) * 0.5f + jx;
            draw_set_color(make_color_rgb(230, 40, 40));
            draw_text(x - 2, py + 46, bad[1]);
            draw_set_color(make_color_rgb(40, 200, 220));
            draw_text(x + 2, py + 46, bad[1]);
            draw_set_color(c_black);
            draw_text(x, py + 46, bad[1]);
            draw_set_font_size(12);
            draw_set_color(make_color_rgb(200, 30, 30));
            draw_text(px + 50, py + 30, fail);
        } else {
            snprintf(buf, sizeof buf, "%d %s %d = ?", d->a, opc, d->b);
            draw_set_font_size(44);
            draw_set_color(c_black);
            draw_text(px + (pw - (float)string_width(buf)) * 0.5f, py + 46, buf);
        }

        draw_set_color(c_white);
        draw_rectangle(px + pw * 0.5f - 70, py + 108, px + pw * 0.5f + 70, py + 148, false);
        draw_set_color(c_black);
        draw_rectangle(px + pw * 0.5f - 70, py + 108, px + pw * 0.5f + 70, py + 148, true);
        snprintf(buf, sizeof buf, "%s%s", d->text, (!d->msg && (d->i / 30) % 2) ? "_" : "");
        draw_set_font_size(32);
        draw_text(px + pw * 0.5f - 60, py + 112, buf);

        draw_set_font_size(18);
        if (d->msg == 1) {
            draw_set_color(make_color_rgb(0, 150, 40));
            draw_text(px + 50, py + 154, "Correcto!");
        } else if (d->msg == 2) {
            draw_set_color(make_color_rgb(200, 30, 30));
            if (d->broken) {
                draw_set_font_size(16);
                draw_text(px + 50, py + 154, "Incorrecto. Era imposible");
            } else {
                snprintf(buf, sizeof buf, "Incorrecto. Era %d", d->answer);
                draw_text(px + 50, py + 154, buf);
            }
        }

        gy = py + 182.0f;
        bh = fminf(52.0f, (ph - 182.0f - 40.0f - 3.0f * gap) / 4.0f);
        bw = fminf(90.0f, (pw - 80.0f - 2.0f * gap) / 3.0f);
        gw = 3.0f * bw + 2.0f * gap;
        gx = px + (pw - gw) * 0.5f;

        draw_set_font_size(26);
        for (k = 0; k < 12; k++) {
            x = gx + (float)(k % 3) * (bw + gap);
            y = gy + (float)(k / 3) * (bh + gap);
            draw_set_color(k == d->sel ? c_yellow : make_color_rgb(235, 235, 235));
            draw_rectangle(x, y, x + bw, y + bh, false);
            draw_set_color(c_black);
            draw_rectangle(x, y, x + bw, y + bh, true);
            if (k == d->sel) draw_rectangle(x + 1, y + 1, x + bw - 1, y + bh - 1, true);
            draw_text(x + (bw - (float)string_width(label[k])) * 0.5f, y + (bh - 26.0f) * 0.5f, label[k]);
        }

        draw_set_font_size(10);
        draw_set_color(make_color_rgb(60, 60, 60));
        draw_text(px + 44, py + ph - 32, "WASD/flechas: mover   E: tocar");
        draw_text(px + 44, py + ph - 18, "0-9: escribir  Enter: enviar  Esc: salir");
        draw_set_color(c_white);
        return;
    }

    if (d->type == 0) {
        d3d_draw_wall(
            self->x - g.pcos / 2,
            self->y + g.psin / 2,
            d->s,
            self->x + g.pcos / 2,
            self->y - g.psin / 2,
            d->s + 1.5f,
            &tex_locker,
            1, 1
        );
    }
}

const object_def obj_notebook = {
    notebook_create, notebook_step, notebook_draw, sizeof(notebook_data)
};

/* ====================== obj_tree ====================== */
static void tree_create(object *self) { (void)self; }

static void tree_step(object *self)
{
    if (g.pause) return;
    object *p = instance_find(&obj_player, 0);
    self->depth = hypot(p->x - self->x, p->y - self->y) * 2;
}

static void tree_draw(object *self)
{
    d3d_draw_wall(
        self->x - g.pcos, self->y + g.psin, 0,
        self->x + g.pcos, self->y - g.psin, 3.0f,
        &tex_tree, 1, 1
    );
}

const object_def obj_tree = {
    tree_create, tree_step, tree_draw, 0
};

static void baldifriendly_create(object *self) { (void)self; }

static void baldifriendly_step(object *self)
{
    if (g.pause) return;
    object *p = instance_find(&obj_player, 0);
    self->depth = hypot(p->x - self->x, p->y - self->y) * 2;
    if (g.notebooks>=2){
		instance_destroy(self);
	}
}

static void baldifriendly_draw(object *self)
{
    d3d_draw_wall(
        self->x - g.pcos * 2.0f,
        self->y + g.psin * 2.0f,
        0.0f,
        self->x + g.pcos * 2.0f,
        self->y - g.psin * 2.0f,
        3.0f,
        &tex_baldi,
        1, 1
    );
}

const object_def obj_baldifriendly = {
    baldifriendly_create, baldifriendly_step, baldifriendly_draw, 0
};

static void baldispawner_create(object *self) { (void)self; }

static void baldispawner_step(object *self)
{
    if (g.notebooks>=2){
    	instance_create(&obj_baldi,self->x, self->y,self->z);
		instance_destroy(self);
	}
}

static void baldispawner_draw(object *self)
{
    (void) self;
}

const object_def obj_baldispawner = {
    baldispawner_create, baldispawner_step, baldispawner_draw, 0
};

/* ====================== obj_rotating (tanque) ====================== */
#ifndef TANK_SPEED
#define TANK_SPEED 0.25f
#endif
#ifndef TANK_TURN_SPEED
#define TANK_TURN_SPEED 0.01f
#endif
#ifndef TANK_SIDE_TURN_CHANCE
#define TANK_SIDE_TURN_CHANCE 10
#endif
#ifndef TANK_ALLOW_REVERSE
#define TANK_ALLOW_REVERSE 0
#endif

static const int TANK_DX[4] = { 0, -1, 0, 1 };
static const int TANK_DY[4] = { -1, 0, 1, 0 };

static void rotating_create(object *self)
{
    tank_data *d = self->data;
    static int seeded = 0;
    int cx, cy, i, start, id;
    float a;

    self->mask_hx = 2;
    self->mask_hy = 2;
    d->moving = 0;
    d->push_active = 0;

    if (!seeded) { srand((unsigned int)time(NULL)); seeded = 1; }

    cx = (int)floorf(self->x / g_map.cell_size);
    cy = (int)floorf(self->y / g_map.cell_size);
    if (cx < 0) cx = 0; if (cy < 0) cy = 0;
    if (cx >= g_map.width) cx = g_map.width - 1;
    if (cy >= g_map.height) cy = g_map.height - 1;
    self->x = (cx + 0.5f) * g_map.cell_size;
    self->y = (cy + 0.5f) * g_map.cell_size;

    start = rand() & 3;
    d->dir = start;
    for (i = 0; i < 4; i++) {
        int dir = (start + i) & 3;
        if (dir == 0)      id = g_map.hwall[cy][cx];
        else if (dir == 1) id = g_map.vwall[cy][cx];
        else if (dir == 2) id = g_map.hwall[cy + 1][cx];
        else               id = g_map.vwall[cy][cx + 1];
        if (!map_wall_solid(&g_map, id)) { d->dir = dir; break; }
    }

    d->new_dir = d->dir;
    a = d->dir * ((float)M_PI / 2.0f);
    if (a > (float)M_PI) a -= 2.0f * (float)M_PI;
    self->angle = a;
}

static void rotating_step(object *self)
{
    if (g.pause) return;

    tank_data *t = self->data;
    object *p = instance_find(&obj_player, 0);
    object *b = instance_find(&obj_baldi, 0);

    int decide = 0;
    int push_blocked = 0;

    t->moving = 0;
    t->push_active = 0;

    if (t->turning) {
        float sgn = (t->rot_left < 0.0f) ? -1.0f : 1.0f;
        float amount = fminf(fabsf(t->rot_left), TANK_TURN_SPEED);
        self->angle += sgn * amount;
        if (self->angle > (float)M_PI) self->angle -= 2.0f * (float)M_PI;
        if (self->angle <= -(float)M_PI) self->angle += 2.0f * (float)M_PI;
        t->rot_left -= sgn * amount;
        if (fabsf(t->rot_left) < 1e-5f) {
            t->turning = 0;
            t->rot_left = 0.0f;
            t->dir = t->new_dir;
            self->angle = t->dir * ((float)M_PI / 2.0f);
            if (self->angle > (float)M_PI) self->angle -= 2.0f * (float)M_PI;
        }
    } else {
        float c = g_map.cell_size;
        float len = TANK_SPEED;
        float pos, s, m, n, to_center;
        float ox, oy, mdx, mdy;
        bool arrive = false;
        bool blocked;
        float old_px = 0.0f, old_py = 0.0f;
        int   player_pushed = 0;

        if (TANK_DX[t->dir] != 0) { pos = self->x; s = (float)TANK_DX[t->dir]; }
        else                       { pos = self->y; s = (float)TANK_DY[t->dir]; }

        m = pos / c - 0.5f;
        n = (s > 0.0f) ? floorf(m + 1e-4f) + 1.0f : ceilf(m - 1e-4f) - 1.0f;
        to_center = fabsf((n + 0.5f) * c - pos);

        if (to_center <= len) { len = to_center; arrive = true; }

        ox = self->x; oy = self->y;
        instance_move(self, TANK_DX[t->dir] * len, TANK_DY[t->dir] * len);
        mdx = self->x - ox; mdy = self->y - oy;
        blocked = (len - hypotf(mdx, mdy)) > 1e-3f;
        t->moving = (fabsf(mdx) > 1e-6f || fabsf(mdy) > 1e-6f);

        if (p && t->moving) {
            float target_x = p->x, target_y = p->y;
            int hit = 0;
            old_px = p->x; old_py = p->y;

            if (mdx > 0.0f && p->x >= ox &&
                fabsf(p->y - self->y) < p->mask_hy + self->mask_hy &&
                p->x - p->mask_hx <= self->x + self->mask_hx) {
                target_x = self->x + self->mask_hx + p->mask_hx + 0.001f;
                hit = 1;
            } else if (mdx < 0.0f && p->x <= ox &&
                fabsf(p->y - self->y) < p->mask_hy + self->mask_hy &&
                p->x + p->mask_hx >= self->x - self->mask_hx) {
                target_x = self->x - self->mask_hx - p->mask_hx - 0.001f;
                hit = 1;
            } else if (mdy > 0.0f && p->y >= oy &&
                fabsf(p->x - self->x) < p->mask_hx + self->mask_hx &&
                p->y - p->mask_hy <= self->y + self->mask_hy) {
                target_y = self->y + self->mask_hy + p->mask_hy + 0.001f;
                hit = 1;
            } else if (mdy < 0.0f && p->y <= oy &&
                fabsf(p->x - self->x) < p->mask_hx + self->mask_hx &&
                p->y + p->mask_hy >= self->y - self->mask_hy) {
                target_y = self->y - self->mask_hy - p->mask_hy - 0.001f;
                hit = 1;
            }

            if (hit) {
                instance_move(p, target_x - p->x, target_y - p->y);
                if (fabsf(p->x - target_x) > 0.01f || fabsf(p->y - target_y) > 0.01f ||
                    (fabsf(p->x - self->x) < p->mask_hx + self->mask_hx &&
                     fabsf(p->y - self->y) < p->mask_hy + self->mask_hy)) {
                    p->x = old_px; p->y = old_py;
                    self->x = ox; self->y = oy;
                    mdx = 0.0f; mdy = 0.0f;
                    t->moving = 0;
                    t->push_active = 0;
                    blocked = true;
                    arrive = false;
                } else {
                    t->push_active = 1;
                    player_pushed = 1;
                }
            }
        }

        /*
         * Baldi push: misma forma que el empuje del jugador, reciclando la logica de
         * tablero_thrown. Tras empujar con exito se reajusta la celda de Baldi en la
         * grilla (bd->cx / bd->cy) para que su A* no cruce paredes desde una celda
         * vieja. Si Baldi no se puede empujar, se revierte TODO (tank + Baldi + player).
         *
         * OJO: NO se toca t->push_active aca. push_active significa "el tanque esta
         * empujando AL JUGADOR" (player_step lo usa para bloquear el input).
         */
        if (b && t->moving) {
            float old_bx = b->x, old_by = b->y;
            float btarget_x = b->x, btarget_y = b->y;
            int bhit = 0;

            if (mdx > 0.0f && b->x >= ox &&
                fabsf(b->y - self->y) < b->mask_hy + self->mask_hy &&
                b->x - b->mask_hx <= self->x + self->mask_hx) {
                btarget_x = self->x + self->mask_hx + b->mask_hx + 0.001f;
                bhit = 1;
            } else if (mdx < 0.0f && b->x <= ox &&
                fabsf(b->y - self->y) < b->mask_hy + self->mask_hy &&
                b->x + b->mask_hx >= self->x - self->mask_hx) {
                btarget_x = self->x - self->mask_hx - b->mask_hx - 0.001f;
                bhit = 1;
            } else if (mdy > 0.0f && b->y >= oy &&
                fabsf(b->x - self->x) < b->mask_hx + self->mask_hx &&
                b->y - b->mask_hy <= self->y + self->mask_hy) {
                btarget_y = self->y + self->mask_hy + b->mask_hy + 0.001f;
                bhit = 1;
            } else if (mdy < 0.0f && b->y <= oy &&
                fabsf(b->x - self->x) < b->mask_hx + self->mask_hx &&
                b->y + b->mask_hy >= self->y - self->mask_hy) {
                btarget_y = self->y - self->mask_hy - b->mask_hy - 0.001f;
                bhit = 1;
            }

            if (bhit) {
                instance_move(b, btarget_x - b->x, btarget_y - b->y);
                if (fabsf(b->x - btarget_x) > 0.01f || fabsf(b->y - btarget_y) > 0.01f ||
                    (fabsf(b->x - self->x) < b->mask_hx + self->mask_hx &&
                     fabsf(b->y - self->y) < b->mask_hy + self->mask_hy)) {
                    b->x = old_bx; b->y = old_by;
                    if (player_pushed && p) { p->x = old_px; p->y = old_py; }
                    self->x = ox; self->y = oy;
                    mdx = 0.0f; mdy = 0.0f;
                    t->moving = 0;
                    t->push_active = 0;
                    blocked = true;
                    arrive = false;
                } else {
                    /* Reciclado de tablero_thrown: reubicar a Baldi en la grilla
                       para que su pathfinding no corte paredes. */
                    baldi_data *bd = b->data;
                    if (bd) {
                        int bcx = (int)floorf(b->x / g_map.cell_size);
                        int bcy = (int)floorf(b->y / g_map.cell_size);
                        if (bcx < 0) bcx = 0;
                        if (bcy < 0) bcy = 0;
                        if (bcx >= g_map.width)  bcx = g_map.width  - 1;
                        if (bcy >= g_map.height) bcy = g_map.height - 1;

                        bd->cx = bcx;
                        bd->cy = bcy;
                        bd->state = 0;
                        bd->timer = 10;
                        bd->has_t = 0;
                        bd->dash = 0.0f;
                    }
                }
            }
        }

        if (blocked) decide = 1;
        else if (arrive) decide = 2;
    }

    if (decide) {
        int cx, cy, k, id;
        int open[4];
        int cand[3];
        int ncand = 0;
        int diff;

        int side_a = (t->dir + 1) & 3;
        int side_b = (t->dir + 3) & 3;
        int back = (t->dir + 2) & 3;

        cx = (int)floorf(self->x / g_map.cell_size);
        cy = (int)floorf(self->y / g_map.cell_size);
        if (cx < 0) cx = 0; if (cy < 0) cy = 0;
        if (cx >= g_map.width) cx = g_map.width - 1;
        if (cy >= g_map.height) cy = g_map.height - 1;

        if (!push_blocked) {
            self->x = (cx + 0.5f) * g_map.cell_size;
            self->y = (cy + 0.5f) * g_map.cell_size;
        }

        for (k = 0; k < 4; k++) {
            if (k == 0)      id = g_map.hwall[cy][cx];
            else if (k == 1) id = g_map.vwall[cy][cx];
            else if (k == 2) id = g_map.hwall[cy + 1][cx];
            else             id = g_map.vwall[cy][cx + 1];
            open[k] = !map_wall_solid(&g_map, id);
        }

        if (decide == 1 || (open[t->dir] && (rand() % 100) < TANK_SIDE_TURN_CHANCE)) {
            if (open[side_a]) cand[ncand++] = side_a;
            if (open[side_b]) cand[ncand++] = side_b;
            if (decide == 1) {
                if (TANK_ALLOW_REVERSE && open[back]) cand[ncand++] = back;
                if (ncand == 0 && open[back]) cand[ncand++] = back;
            }
            if (ncand > 0) {
                t->new_dir = cand[rand() % ncand];
                diff = (t->new_dir - t->dir + 4) & 3;
                if (diff == 1) t->rot_left = (float)M_PI / 2.0f;
                else if (diff == 3) t->rot_left = -(float)M_PI / 2.0f;
                else t->rot_left = (rand() & 1) ? (float)M_PI : -(float)M_PI;
                t->turning = 1;
            }
        }
    }

    if (p) {
        double diff = p->angle - self->angle;
        diff = fmod(diff + 2.0 * M_PI, 2.0 * M_PI);
        t->i = (int)floor((diff + M_PI / 8.0) / (M_PI / 4.0)) & 7;
        self->depth = hypot(p->x - self->x, p->y - self->y) * 2;
    }
}

static void rotating_draw(object *self)
{
    tank_data *t = self->data;
    d3d_draw_wall(
        self->x - g.pcos * 2, self->y + g.psin * 2, -0.5f,
        self->x + g.pcos * 2, self->y - g.psin * 2, 3.5f,
        &tex_tank[t->i], 1, 1
    );
}

const object_def obj_rotating = {rotating_create, rotating_step, rotating_draw, sizeof(tank_data)};

/* ====================== Playtime ====================== */
#ifndef PLAYTIME_TOUCH_DIST
#define PLAYTIME_TOUCH_DIST 2.0f
#endif
#ifndef PLAYTIME_JUMPS
#define PLAYTIME_JUMPS 3
#endif
#ifndef PLAYTIME_COOLDOWN_SECS
#define PLAYTIME_COOLDOWN_SECS 30
#endif
#ifndef PLAYTIME_STEPS_PER_SEC
#define PLAYTIME_STEPS_PER_SEC 60
#endif

#define PLAYTIME_ROPE_STEPS    250
#define PLAYTIME_ROPE_ACCEL    6
#define PLAYTIME_ROPE_MIN      60
#define PLAYTIME_ROPE_GONE     1.15f
#define PLAYTIME_INTRO_STEPS   10
#define PLAYTIME_JUMP_STEPS    34
#define PLAYTIME_JUMP_HEIGHT   1.0f
#define PLAYTIME_CLEAR_HEIGHT  0.25f
#define PLAYTIME_MSG_STEPS     40
#define PLAYTIME_END_STEPS     70

typedef struct{
    int dir;
    int new_dir;
    int turning;
    float rot_left;
    int moving;
    int push_active;

    int cooldown;
    int roping;
    int rope_t;
    float rope_phase;
    int hits;
    int jump_t;
    int msg;
    int msg_timer;
    int done;
} playtime_data;

static void playtime_create(object *self)
{
    playtime_data *d = self->data;
    static int seeded = 0;
    int cx, cy, i, start, id;
    float a;

    self->mask_hx = 2;
    self->mask_hy = 2;
    d->moving = 0;
    d->push_active = 0;
    d->cooldown = 0;
    d->roping = 0;

    if (!seeded) { srand((unsigned int)time(NULL)); seeded = 1; }

    cx = (int)floorf(self->x / g_map.cell_size);
    cy = (int)floorf(self->y / g_map.cell_size);
    if (cx < 0) cx = 0; if (cy < 0) cy = 0;
    if (cx >= g_map.width) cx = g_map.width - 1;
    if (cy >= g_map.height) cy = g_map.height - 1;
    self->x = (cx + 0.5f) * g_map.cell_size;
    self->y = (cy + 0.5f) * g_map.cell_size;

    start = rand() & 3;
    d->dir = start;
    for (i = 0; i < 4; i++) {
        int dir = (start + i) & 3;
        if (dir == 0)      id = g_map.hwall[cy][cx];
        else if (dir == 1) id = g_map.vwall[cy][cx];
        else if (dir == 2) id = g_map.hwall[cy + 1][cx];
        else               id = g_map.vwall[cy][cx + 1];
        if (!map_wall_solid(&g_map, id)) { d->dir = dir; break; }
    }

    d->new_dir = d->dir;
    a = d->dir * ((float)M_PI / 2.0f);
    if (a > (float)M_PI) a -= 2.0f * (float)M_PI;
    self->angle = a;
}

static void playtime_step(object *self)
{
    playtime_data *t = self->data;
    object *p = instance_find(&obj_player, 0);
    int decide = 0;

    if (g.pause && !t->roping) return;

    if (t->roping) {
        const float two_pi = 2.0f * (float)M_PI;
        int pressed = keyboard_check_pressed(vk_space) || keyboard_check_pressed('E');

        self->depth = -100000;
        t->rope_t++;

        if (t->msg_timer > 0 && --t->msg_timer == 0) {
            if (t->done) {
                t->roping = 0;
                t->done = 0;
                t->msg = 0;
                t->hits = 0;
                t->jump_t = 0;
                g.player_lock = 0;
                g.jump_z = 0.0f;

                if (p && !t->turning) {
                    float toward = TANK_DX[t->dir] * (p->x - self->x) +
                    TANK_DY[t->dir] * (p->y - self->y);
                    if (toward > 0.0f) {
                        t->new_dir = (t->dir + 2) & 3;
                        t->rot_left = (rand() & 1) ? (float)M_PI : -(float)M_PI;
                        t->turning = 1;
                    }
                }

                t->cooldown = PLAYTIME_COOLDOWN_SECS * PLAYTIME_STEPS_PER_SEC;
                return;
            }
            t->msg = 0;
        }

        if (pressed && t->jump_t == 0 && !t->done)
            t->jump_t = PLAYTIME_JUMP_STEPS;

        if (t->jump_t > 0) {
            float prog;
            t->jump_t--;
            prog = (float)(PLAYTIME_JUMP_STEPS - t->jump_t) / (float)PLAYTIME_JUMP_STEPS;
            g.jump_z = PLAYTIME_JUMP_HEIGHT * sinf((float)M_PI * prog);
        } else {
            g.jump_z = 0.0f;
        }

        if (t->rope_t > PLAYTIME_INTRO_STEPS && !t->done) {
            int period = PLAYTIME_ROPE_STEPS - PLAYTIME_ROPE_ACCEL * t->hits;
            float prev = t->rope_phase;
            if (period < PLAYTIME_ROPE_MIN) period = PLAYTIME_ROPE_MIN;
            t->rope_phase += two_pi / (float)period;

            if (prev < (float)M_PI && t->rope_phase >= (float)M_PI) {
                if (g.jump_z >= PLAYTIME_CLEAR_HEIGHT) {
                    t->hits++;
                    t->msg = 1;
                    t->msg_timer = PLAYTIME_MSG_STEPS;
                    if (t->hits >= PLAYTIME_JUMPS) {
                        t->done = 1;
                        t->msg_timer = PLAYTIME_END_STEPS;
                    }
                } else {
                    t->hits = 0;
                    t->msg = 2;
                    t->msg_timer = PLAYTIME_MSG_STEPS;
                }
            }

            if (t->rope_phase >= two_pi) t->rope_phase -= two_pi;
        }

        return;
    }

    if (t->cooldown > 0) t->cooldown--;

    t->moving = 0;
    t->push_active = 0;

    if (t->turning) {
        float sgn = (t->rot_left < 0.0f) ? -1.0f : 1.0f;
        float amount = fminf(fabsf(t->rot_left), M_PI/2);
        self->angle += sgn * amount;
        if (self->angle > (float)M_PI) self->angle -= 2.0f * (float)M_PI;
        if (self->angle <= -(float)M_PI) self->angle += 2.0f * (float)M_PI;
        t->rot_left -= sgn * amount;
        if (fabsf(t->rot_left) < 1e-5f) {
            t->turning = 0;
            t->rot_left = 0.0f;
            t->dir = t->new_dir;
            self->angle = t->dir * ((float)M_PI / 2.0f);
            if (self->angle > (float)M_PI) self->angle -= 2.0f * (float)M_PI;
        }
    } else {
        float c = g_map.cell_size;
        float len = 0.15f;
        float pos, s, m, n, to_center;
        float ox, oy, mdx, mdy;
        bool arrive = false;
        bool blocked;

        if (TANK_DX[t->dir] != 0) { pos = self->x; s = (float)TANK_DX[t->dir]; }
        else                       { pos = self->y; s = (float)TANK_DY[t->dir]; }

        m = pos / c - 0.5f;
        n = (s > 0.0f) ? floorf(m + 1e-4f) + 1.0f : ceilf(m - 1e-4f) - 1.0f;
        to_center = fabsf((n + 0.5f) * c - pos);

        if (to_center <= len) { len = to_center; arrive = true; }

        ox = self->x; oy = self->y;
        instance_move(self, TANK_DX[t->dir] * len, TANK_DY[t->dir] * len);
        mdx = self->x - ox; mdy = self->y - oy;
        blocked = (len - hypotf(mdx, mdy)) > 1e-3f;
        t->moving = (fabsf(mdx) > 1e-6f || fabsf(mdy) > 1e-6f);

        if (blocked) decide = 1;
        else if (arrive) decide = 2;
    }

    if (decide) {
        int cx, cy, k, id;
        int open[4];
        int cand[3];
        int ncand = 0;
        int diff;

        int side_a = (t->dir + 1) & 3;
        int side_b = (t->dir + 3) & 3;
        int back = (t->dir + 2) & 3;

        cx = (int)floorf(self->x / g_map.cell_size);
        cy = (int)floorf(self->y / g_map.cell_size);
        if (cx < 0) cx = 0; if (cy < 0) cy = 0;
        if (cx >= g_map.width) cx = g_map.width - 1;
        if (cy >= g_map.height) cy = g_map.height - 1;

        for (k = 0; k < 4; k++) {
            if (k == 0)      id = g_map.hwall[cy][cx];
            else if (k == 1) id = g_map.vwall[cy][cx];
            else if (k == 2) id = g_map.hwall[cy + 1][cx];
            else             id = g_map.vwall[cy][cx + 1];
            open[k] = !map_wall_solid(&g_map, id);
        }

        if (decide == 1 || (open[t->dir] && (rand() % 100) < TANK_SIDE_TURN_CHANCE)) {
            if (open[side_a]) cand[ncand++] = side_a;
            if (open[side_b]) cand[ncand++] = side_b;
            if (decide == 1) {
                if (TANK_ALLOW_REVERSE && open[back]) cand[ncand++] = back;
                if (ncand == 0 && open[back]) cand[ncand++] = back;
            }
            if (ncand > 0) {
                t->new_dir = cand[rand() % ncand];
                diff = (t->new_dir - t->dir + 4) & 3;
                if (diff == 1) t->rot_left = (float)M_PI / 2.0f;
                else if (diff == 3) t->rot_left = -(float)M_PI / 2.0f;
                else t->rot_left = (rand() & 1) ? (float)M_PI : -(float)M_PI;
                t->turning = 1;
            }
        }
    }

    if (p) {
        self->depth = hypot(p->x - self->x, p->y - self->y) * 2;

        if (t->cooldown <= 0 &&
            hypotf(p->x - self->x, p->y - self->y) <= PLAYTIME_TOUCH_DIST) {
            t->roping = 1;
        t->rope_t = 0;
        t->rope_phase = 0.0f;
        t->hits = 0;
        t->jump_t = 0;
        t->msg = 0;
        t->msg_timer = 0;
        t->done = 0;
        t->moving = 0;
        t->push_active = 0;
        g.player_lock = 1;
        g.jump_z = 0.0f;
        self->depth = -100000;
            }
    }
}

static void playtime_draw(object *self)
{
    playtime_data *d = self->data;
    int faded = (d->cooldown > 0);

    if (faded) draw_set_alpha(0.45f);

    d3d_draw_wall(
        self->x - g.pcos, self->y + g.psin, 0.0f,
        self->x + g.pcos, self->y - g.psin, 2.0f,
        &tex_playtime, 1, 1
    );

    if (faded) draw_set_alpha(1.0f);

    if (d->roping) {
        object *pp = instance_find(&obj_player, 0);
        if (pp) {
            const float u = d->rope_phase / (float)M_PI;
            if (d->rope_t > PLAYTIME_INTRO_STEPS && !d->done &&
                u > 0.02f && u <= PLAYTIME_ROPE_GONE) {
                const float cam_x = pp->x;
            const float cam_y = pp->y;
            const float eye_z = 2.0f + g.jump_z;
            const float fwd_x = g.psin;
            const float fwd_y = g.pcos;
            const float right_x = g.pcos;
            const float right_y = -g.psin;

            const float HAND_SIDE = 0.25f;
            const float HAND_FWD  = 0.1f;
            const float HAND_UP   = 0.0f;

            const float hl_x = cam_x - right_x * HAND_SIDE + fwd_x * HAND_FWD;
            const float hl_y = cam_y - right_y * HAND_SIDE + fwd_y * HAND_FWD;
            const float hl_z = eye_z + HAND_UP;
            const float hr_x = cam_x + right_x * HAND_SIDE + fwd_x * HAND_FWD;
            const float hr_y = cam_y + right_y * HAND_SIDE + fwd_y * HAND_FWD;
            const float hr_z = eye_z + HAND_UP;

            const float dip_r = 0.2f;
            const float cos_p = cosf(d->rope_phase);
            const float sin_p = sinf(d->rope_phase);
            const float dip_x = sin_p * fwd_x;
            const float dip_y = sin_p * fwd_y;
            const float dip_z = cos_p;

            const int   N    = 128;
            const float HALF = 0.01f;

            draw_set_alpha(1.0f);
            draw_set_color(make_color_rgb(255, 255, 255));

            for (int i = 0; i <= N; i++) {
                const float t = (float)i / (float)N;
                const float s = sinf((float)M_PI * t);
                const float px = hl_x + t * (hr_x - hl_x) + dip_r * s * dip_x;
                const float py = hl_y + t * (hr_y - hl_y) + dip_r * s * dip_y;
                const float pz = hl_z + t * (hr_z - hl_z) + dip_r * s * dip_z;

                const float ddx = px - cam_x;
                const float ddy = py - cam_y;
                const float len = sqrtf(ddx * ddx + ddy * ddy);
                if (len < 0.001f) continue;

                const float perp_x = -ddy / len;
                const float perp_y =  ddx / len;

                d3d_draw_wall(
                    px - perp_x * HALF, py - perp_y * HALF, pz - HALF,
                    px + perp_x * HALF, py + perp_y * HALF, pz + HALF,
                    &tex_rope, 1, 1
                );
            }
            draw_set_color(c_white);
                }
        }

        const float W = (float)window_get_width(), H = (float)window_get_height();
        const char *txt[4];
        int sz[4], n = 0, k;
        float ty[4], x;
        gfx_color col[4];
        char buf[64];

        d3d_end();

        draw_set_color(c_black);
        draw_set_alpha(1.0f);

        txt[n] = "SALTA LA CUERDA"; sz[n] = 24; ty[n] = H * 0.06f; col[n] = c_white; n++;
        snprintf(buf, sizeof buf, "Saltos: %d/%d", d->hits, PLAYTIME_JUMPS);
        txt[n] = buf; sz[n] = 20; ty[n] = H * 0.15f; col[n] = c_yellow; n++;
        txt[n] = "ESPACIO o E: saltar"; sz[n] = 14; ty[n] = H * 0.215f; col[n] = c_white; n++;

        if (d->rope_t <= PLAYTIME_INTRO_STEPS) {
            txt[n] = "Preparate..."; sz[n] = 28; ty[n] = H * 0.30f; col[n] = c_white; n++;
        } else if (d->msg == 1 && d->done) {
            txt[n] = "Muy bien!"; sz[n] = 24; ty[n] = H * 0.30f; col[n] = make_color_rgb(80, 230, 100); n++;
        } else if (d->msg == 1) {
            txt[n] = "Bien!"; sz[n] = 28; ty[n] = H * 0.30f; col[n] = make_color_rgb(80, 230, 100); n++;
        } else if (d->msg == 2) {
            txt[n] = "..."; sz[n] = 28; ty[n] = H * 0.30f; col[n] = make_color_rgb(255, 90, 90); n++;
        }

        for (k = 0; k < n; k++) {
            draw_set_font_size(sz[k]);
            x = W * 0.5f - (float)string_width(txt[k]) * 0.5f;
            draw_set_color(c_black);
            draw_text(x + 2.0f, ty[k] + 2.0f, txt[k]);
            draw_set_color(col[k]);
            draw_text(x, ty[k], txt[k]);
        }
        draw_set_color(c_white);
    }
}

const object_def obj_playtime = {playtime_create, playtime_step, playtime_draw, sizeof(playtime_data)};

/* ====================== maquinas expendedoras: mojaddo / tablero ====================== */
/*
 * 8 defs, con la MISMA orientacion que los lockers: la maquina se apoya contra el borde de la
 * celda indicado y mira hacia adentro de la celda.
 *
 *   _up    : borde de mayor y        _down  : borde de menor y
 *   _right : borde de mayor x        _left  : borde de menor x
 *
 * En el editor / mapa: "mojaddo_up", "mojaddo_down", "mojaddo_left", "mojaddo_right",
 * "tablero_up", "tablero_down", "tablero_left", "tablero_right".
 *
 * Largo sobre la pared = MACHINE_LEN_FRAC de la celda, profundidad = MACHINE_DEPTH_FRAC.
 * Son solidas (player_step las chequea con solid_defs). Se compran con E (hace falta una
 * moneda) y se consumen. Textura: assets/<nombre>_machine.png si existe, si no la del item.
 */
#define MACHINE_LEN_FRAC    0.4f
#define MACHINE_DEPTH_FRAC  0.2f
#define MACHINE_HEIGHT      2.5f

typedef struct { int kind; } machine_data;      /* 0 = mojaddo, 1 = tablero */

static void machine_create(object *self)
{
    machine_data *d = self->data;
    const object_def *defs[8] = {
        &obj_mojaddo_up, &obj_mojaddo_down, &obj_mojaddo_left, &obj_mojaddo_right,
        &obj_tablero_up, &obj_tablero_down, &obj_tablero_left, &obj_tablero_right
    };
    float c = g_map.cell_size;
    float len = c * MACHINE_LEN_FRAC;
    float depth = c * MACHINE_DEPTH_FRAC;
    int k, orient, gx, gy;

    /* que def es (tipo + orientacion) */

    for (k = 0; k < 7 && self->def != defs[k]; k++) { }
    d->kind = k / 4;
    orient = k % 4;                     /* 0 up, 1 down, 2 left, 3 right */

    /* texturas del item, por si se esta en el editor (sin jugador que las cargue) */

    if (d->kind == 0 && !tex_mojaddo.id) tex_mojaddo = texture_load("assets/mojaddo.png");
    if (d->kind == 1 && !tex_tablero[0].id) {
        for (int i = 0; i < 8; i++) {
            char path[64];
            snprintf(path, sizeof path, "assets/000%d.png", i);
            tex_tablero[i] = texture_load(path);
        }
    }

    /* celda y apoyo contra el borde (igual que los lockers) */

    gx = (int)floorf(self->x / c);
    gy = (int)floorf(self->y / c);
    if (gx < 0) gx = 0;
    if (gy < 0) gy = 0;
    if (gx >= g_map.width)  gx = g_map.width  - 1;
    if (gy >= g_map.height) gy = g_map.height - 1;

    if (orient == 0) {                  /* up: borde de mayor y */
        self->x = (gx + 0.5f) * c;
        self->y = (gy + 1.0f) * c - depth * 0.5f;
        self->mask_hx = len * 0.5f;
        self->mask_hy = depth * 0.5f;
    } else if (orient == 1) {           /* down: borde de menor y */
        self->x = (gx + 0.5f) * c;
        self->y = gy * c + depth * 0.5f;
        self->mask_hx = len * 0.5f;
        self->mask_hy = depth * 0.5f;
    } else if (orient == 2) {           /* left: borde de menor x */
        self->x = gx * c + depth * 0.5f;
        self->y = (gy + 0.5f) * c;
        self->mask_hx = depth * 0.5f;
        self->mask_hy = len * 0.5f;
    } else {                            /* right: borde de mayor x */
        self->x = (gx + 1.0f) * c - depth * 0.5f;
        self->y = (gy + 0.5f) * c;
        self->mask_hx = depth * 0.5f;
        self->mask_hy = len * 0.5f;
    }

    self->depth = 500;
}

static void machine_step(object *self)
{
    if (g.pause) return;
    object *p = instance_find(&obj_player, 0);
    if (p) self->depth = hypotf(p->x - self->x, p->y - self->y) * 2;
}

static void machine_draw(object *self)
{
    machine_data *d = self->data;
    const gfx_texture *tex;
    const float pad = 0.01f;
    float x1 = self->x - self->mask_hx;
    float y1 = self->y - self->mask_hy;
    float x2 = self->x + self->mask_hx;
    float y2 = self->y + self->mask_hy;

    if (d->kind == 0)
        tex = tex_mojaddo_machine.id ? &tex_mojaddo_machine : &tex_mojaddo;
    else
        tex = tex_tablero_machine.id ? &tex_tablero_machine : &tex_tablero[0];

    if (self->def == &obj_mojaddo_up || self->def == &obj_tablero_up) {
        y2 -= pad;
    } else if (self->def == &obj_mojaddo_down || self->def == &obj_tablero_down) {
        y1 += pad;
    } else if (self->def == &obj_mojaddo_left || self->def == &obj_tablero_left) {
        x1 += pad;
    } else if (self->def == &obj_mojaddo_right || self->def == &obj_tablero_right) {
        x2 -= pad;
    }

    d3d_draw_block(
        x1, y1, 0.0f,
        x2, y2, MACHINE_HEIGHT,
        tex, 1, 1
    );
}

const object_def obj_mojaddo_up    = { machine_create, machine_step, machine_draw, sizeof(machine_data) };
const object_def obj_mojaddo_down  = { machine_create, machine_step, machine_draw, sizeof(machine_data) };
const object_def obj_mojaddo_left  = { machine_create, machine_step, machine_draw, sizeof(machine_data) };
const object_def obj_mojaddo_right = { machine_create, machine_step, machine_draw, sizeof(machine_data) };
const object_def obj_tablero_up    = { machine_create, machine_step, machine_draw, sizeof(machine_data) };
const object_def obj_tablero_down  = { machine_create, machine_step, machine_draw, sizeof(machine_data) };
const object_def obj_tablero_left  = { machine_create, machine_step, machine_draw, sizeof(machine_data) };
const object_def obj_tablero_right = { machine_create, machine_step, machine_draw, sizeof(machine_data) };

/* ====================== obj_tablero_thrown ====================== */
/*
 * El tablero (maletin) que se tira con el item 2: sale en la direccion en la que mira el jugador,
 * girando, hasta chocar con una pared o un locker / maquina (y desaparece), o hasta pegarse a Baldi:
 * entonces lo empuja y lo deja aturdido mientras avance.
 */
#define TABLERO_SPEED 0.25f

typedef struct {
    float vx, vy;
    int   started;          /* 1 = ya tomo su direccion (se hace en el primer step, ver abajo) */
    int   frame;
    int   timer;
    int   life;
    int   stuck_to_baldi;
} tablero_thrown_data;

static void tablero_thrown_create(object *self)
{
    tablero_thrown_data *d = self->data;

    /* misma mascara que el jugador: si el jugador puede estar ahi, el tablero tambien puede nacer ahi */
    self->mask_hx = 0.5f;
    self->mask_hy = 0.5f;
    self->depth = 900;

    /*
     * OJO: la direccion NO se calcula aca. instance_create() ejecuta este create antes de que el
     * jugador le asigne tb->angle, asi que aca el angulo siempre vale 0 y el tablero salia siempre
     * hacia +y. Se toma en el primer step, cuando el angulo ya esta puesto.
     */

    d->started = 0;
    d->vx = d->vy = 0.0f;
    d->frame = 0;
    d->timer = 0;
    d->life = 0;
    d->stuck_to_baldi = 0;
}

static void tablero_thrown_step(object *self)
{
    if (g.pause) return;

    tablero_thrown_data *d = self->data;
    object *p = instance_find(&obj_player, 0);
    object *b = instance_find(&obj_baldi, 0);

    if (!d->started) {
        d->started = 1;
        d->vx = sinf(self->angle) * TABLERO_SPEED;
        d->vy = cosf(self->angle) * TABLERO_SPEED;
    }

    d->timer++;
    if (d->timer >= 3) {
        d->timer = 0;
        d->frame = (d->frame + 1) & 7;
    }

    if (d->stuck_to_baldi && b) {
        float bx = b->x, by = b->y;
        instance_move(b, d->vx, d->vy);

        if (fabsf(b->x - bx) < 0.01f && fabsf(b->y - by) < 0.01f) {
            instance_destroy(self);
            return;
        }

        float vlen = sqrtf(d->vx*d->vx + d->vy*d->vy);
        if (vlen > 0.001f) {
            self->x = b->x + d->vx / vlen * (b->mask_hx + self->mask_hx);
            self->y = b->y + d->vy / vlen * (b->mask_hy + self->mask_hy);
        } else {
            self->x = b->x;
            self->y = b->y;
        }

        /*
         * Baldi queda aturdido, y se lo vuelve a ubicar en la grilla: su pathfinding parte de
         * (cx,cy), y el empujon lo movio de celda. Sin esto despues caminaba en linea recta desde
         * donde quedo hasta el centro de una celda vieja, cruzando paredes.
         */

        baldi_data *bd = b->data;
        if (bd) {
            int bcx = (int)floorf(b->x / g_map.cell_size);
            int bcy = (int)floorf(b->y / g_map.cell_size);
            if (bcx < 0) bcx = 0;
            if (bcy < 0) bcy = 0;
            if (bcx >= g_map.width)  bcx = g_map.width  - 1;
            if (bcy >= g_map.height) bcy = g_map.height - 1;

            bd->cx = bcx;
            bd->cy = bcy;
            bd->state = 0;
            bd->timer = 10;
            bd->has_t = 0;
            bd->dash = 0.0f;
        }
    } else {
        float ox = self->x, oy = self->y;
        instance_move(self, d->vx, d->vy);

        if (fabsf(self->x - ox) < 0.01f && fabsf(self->y - oy) < 0.01f) {
            instance_destroy(self);
            return;
        }

        if (b) {
            if (fabsf(self->x - b->x) < self->mask_hx + b->mask_hx + fabsf(d->vx) &&
                fabsf(self->y - b->y) < self->mask_hy + b->mask_hy + fabsf(d->vy)) {
                d->stuck_to_baldi = 1;
            }
        }

        d->life++;
        if (d->life > 300) { instance_destroy(self); return; }
    }

    /* choca con lockers y maquinas (instance_move solo conoce las paredes del mapa) */

    for (int si = 0; si < SOLID_COUNT; si++) {
        object *so;
        for (int n = 0; (so = instance_find(solid_defs[si], n)) != NULL; n++) {
            if (fabsf(self->x - so->x) < self->mask_hx + so->mask_hx - 0.02f &&
                fabsf(self->y - so->y) < self->mask_hy + so->mask_hy - 0.02f) {
                instance_destroy(self);
                return;
            }
        }
    }

    if (p) self->depth = hypotf(p->x - self->x, p->y - self->y) * 2;
}

static void tablero_thrown_draw(object *self)
{
    tablero_thrown_data *d = self->data;
    int f = d->frame;
    if (f < 0 || f > 7) f = 0;

    d3d_draw_wall(
        self->x - g.pcos * 1.0f, self->y + g.psin * 1.5f, 0.0f,
        self->x + g.pcos * 1.0f, self->y - g.psin * 1.5f, 3.0f,
        &tex_tablero[f], 1, 1
    );
}

const object_def obj_tablero_thrown = {
    tablero_thrown_create, tablero_thrown_step, tablero_thrown_draw,
    sizeof(tablero_thrown_data)
};

/* ====================== obj_moneda ====================== */
typedef struct { float s; int i; } moneda_data;

static void moneda_create(object *self)
{
    if (!tex_coin.id) tex_coin = texture_load("assets/coin.png");
    self->mask_hx = 0.3f;
    self->mask_hy = 0.3f;
    self->depth = 500;
    float c = g_map.cell_size;
    int gx = (int)floorf(self->x / c);
    int gy = (int)floorf(self->y / c);
    if (gx < 0) gx = 0;
    if (gy < 0) gy = 0;
    if (gx >= g_map.width)  gx = g_map.width  - 1;
    if (gy >= g_map.height) gy = g_map.height - 1;
    self->x = (gx + 0.5f) * c;
    self->y = (gy + 0.5f) * c;
}

static void moneda_step(object *self)
{
    if (g.pause) return;
    moneda_data *d = self->data;
    d->i++;
    d->s = sinf(d->i / 20.0f) / 2 + 1;
    object *p = instance_find(&obj_player, 0);
    if (p) self->depth = hypotf(p->x - self->x, p->y - self->y) * 2;
}

static void moneda_draw(object *self)
{
    moneda_data *d = self->data;
    d3d_draw_wall(
        self->x - g.pcos * 0.4f, self->y + g.psin * 0.4f, d->s,
        self->x + g.pcos * 0.4f, self->y - g.psin * 0.4f, d->s + 0.8f,
        &tex_coin, 1, 1
    );
}

const object_def obj_moneda = {
    moneda_create, moneda_step, moneda_draw, sizeof(moneda_data)
};

/* ====================== obj_sweep ====================== */
/*
 * Sweep: enemigo rapido.
 *   - Dormido en spawn hasta g.notebooks >= 2 (puertas desbloqueadas).
 *   - Espera 45-50 s, activa.
 *   - ACTIVE: SWEEP_SPEED, cambia direccion al azar en centros de celda / al
 *     chocar, abre puertas usables, empuja jugador y Baldi.
 *   - Tras SWEEP_RUN_SECS pasa a RETURNING: BFS de vuelta a la celda de spawn
 *     (mismo patron que baldi_step), despues vuelve a DORMANT.
 */
#define SWEEP_WAIT_MIN_SECS  30
#define SWEEP_WAIT_MAX_SECS  60
#define SWEEP_RUN_SECS       30
#define SWEEP_SPEED          0.50f

#define SWEEP_STATE_DORMANT   0
#define SWEEP_STATE_ACTIVE    1
#define SWEEP_STATE_RETURNING 2

static const int SWEEP_DX[4] = { 0, -1, 0, 1 };   /* 0=south, 1=west, 2=north, 3=east */
static const int SWEEP_DY[4] = { -1, 0, 1, 0 };

typedef struct {
    int   state;
    int   wait_timer;
    int   run_timer;
    int   dir;
    float spawn_x, spawn_y;
} sweep_data;

static void sweep_create(object *self)
{
    sweep_data *d = self->data;
    static int seeded = 0;
    const float c = g_map.cell_size;

    self->mask_hx = 1.0f;
    self->mask_hy = 1.0f;
    self->depth = 400;

    if (!seeded) { srand((unsigned int)time(NULL)); seeded = 1; }

    /* snap to cell center */
    int cx = (int)floorf(self->x / c);
    int cy = (int)floorf(self->y / c);
    if (cx < 0) cx = 0; if (cy < 0) cy = 0;
    if (cx >= g_map.width)  cx = g_map.width  - 1;
    if (cy >= g_map.height) cy = g_map.height - 1;
    self->x = (cx + 0.5f) * c;
    self->y = (cy + 0.5f) * c;

    d->spawn_x = self->x;
    d->spawn_y = self->y;
    d->state      = SWEEP_STATE_DORMANT;
    d->wait_timer = 0;                 /* set when notebooks >= 2 */
    d->run_timer  = 0;
    d->dir        = rand() & 3;

    if (!tex_sweep.id) tex_sweep = texture_load("assets/sweep.png");
}

static void sweep_step(object *self)
{
    if (g.pause) return;

    sweep_data *d = self->data;
    object *p = instance_find(&obj_player, 0);
    object *b = instance_find(&obj_baldi, 0);
    const float c = g_map.cell_size;

    if (p) self->depth = hypotf(p->x - self->x, p->y - self->y) * 2;

    /* ---- state transitions ---- */
    if (d->state == SWEEP_STATE_DORMANT) {
        /* "start the timer when the doors are unlocked" */
        if (g.notebooks < 2) { d->wait_timer = 0; return; }

        if (d->wait_timer == 0) {
            int span = SWEEP_WAIT_MAX_SECS - SWEEP_WAIT_MIN_SECS + 1;
            d->wait_timer = (SWEEP_WAIT_MIN_SECS + rand() % span) * 60;
        }
        if (--d->wait_timer > 0) return;

        /* Activate: pick a random open direction */
        d->state = SWEEP_STATE_ACTIVE;
        d->run_timer = SWEEP_RUN_SECS * 60;
        {
            int cx = (int)floorf(self->x / c);
            int cy = (int)floorf(self->y / c);
            if (cx < 0) cx = 0; if (cy < 0) cy = 0;
            if (cx >= g_map.width)  cx = g_map.width  - 1;
            if (cy >= g_map.height) cy = g_map.height - 1;

            int cand[4], nc = 0;
            for (int k = 0; k < 4; k++) {
                int wid = (k == 0) ? g_map.hwall[cy][cx]
                        : (k == 1) ? g_map.vwall[cy][cx]
                        : (k == 2) ? g_map.hwall[cy + 1][cx]
                        :            g_map.vwall[cy][cx + 1];
                if (!map_wall_solid(&g_map, wid)) cand[nc++] = k;
            }
            d->dir = (nc > 0) ? cand[rand() % nc] : (rand() & 3);
        }
        return;
    }

    if (d->state == SWEEP_STATE_ACTIVE && --d->run_timer <= 0) {
        d->state = SWEEP_STATE_RETURNING;
        return;
    }

    /* ---- current cell ---- */
    int cx = (int)floorf(self->x / c);
    int cy = (int)floorf(self->y / c);
    if (cx < 0) cx = 0; if (cy < 0) cy = 0;
    if (cx >= g_map.width)  cx = g_map.width  - 1;
    if (cy >= g_map.height) cy = g_map.height - 1;

    /* ---- direction selection ---- */
    if (d->state == SWEEP_STATE_ACTIVE) {
        float ccx = (cx + 0.5f) * c;
        float ccy = (cy + 0.5f) * c;
        if (fabsf(self->x - ccx) < 0.3f && fabsf(self->y - ccy) < 0.3f &&
            (rand() % 100) < 20) {
            int cand[4], nc = 0;
            for (int k = 0; k < 4; k++) {
                int wid = (k == 0) ? g_map.hwall[cy][cx]
                        : (k == 1) ? g_map.vwall[cy][cx]
                        : (k == 2) ? g_map.hwall[cy + 1][cx]
                        :            g_map.vwall[cy][cx + 1];
                if (!map_wall_solid(&g_map, wid)) cand[nc++] = k;
            }
            if (nc > 0) d->dir = cand[rand() % nc];
        }
    } else {
        /* RETURNING: BFS from current cell to spawn cell, take first step.
           Usable doors count as passable (we will open them as we walk through). */
        int gx = (int)floorf(d->spawn_x / c);
        int gy = (int)floorf(d->spawn_y / c);
        if (gx < 0) gx = 0; if (gy < 0) gy = 0;
        if (gx >= g_map.width)  gx = g_map.width  - 1;
        if (gy >= g_map.height) gy = g_map.height - 1;

        if (cx == gx && cy == gy) {
            /* arrived -- snap and go dormant */
            self->x = d->spawn_x;
            self->y = d->spawn_y;
            d->state      = SWEEP_STATE_DORMANT;
            d->wait_timer = 0;
            return;
        }

        {
            static unsigned char s_first[MAP_MAX_H][MAP_MAX_W];
            static unsigned short s_queue[MAP_MAX_H * MAP_MAX_W];
            int head = 0, tail = 0, found = 0, dir;

            memset(s_first, 0, sizeof s_first);
            s_first[cy][cx] = 255;
            s_queue[tail++] = (unsigned short)(cy * MAP_MAX_W + cx);

            while (head < tail && !found) {
                int cur = s_queue[head++];
                int qcy = cur / MAP_MAX_W, qcx = cur % MAP_MAX_W;

                for (dir = 0; dir < 4; dir++) {
                    int nx = qcx + (dir == 1) - (dir == 3);
                    int ny = qcy + (dir == 2) - (dir == 0);
                    int wid;

                    if (nx < 0 || ny < 0 || nx >= g_map.width || ny >= g_map.height) continue;
                    if (s_first[ny][nx]) continue;

                    wid = (dir == 0) ? g_map.hwall[qcy][qcx]
                        : (dir == 1) ? g_map.vwall[qcy][qcx + 1]
                        : (dir == 2) ? g_map.hwall[qcy + 1][qcx]
                        :              g_map.vwall[qcy][qcx];

                    /* solid walls block, EXCEPT usable doors (sweep opens them) */
                    if (map_wall_solid(&g_map, wid) &&
                        !((g_map.wall_flags[wid] & WALL_USABLE) && g_map.wall_onuse[wid]))
                        continue;

                    s_first[ny][nx] = (qcx == cx && qcy == cy)
                        ? (unsigned char)(dir + 1) : s_first[qcy][qcx];
                    s_queue[tail++] = (unsigned short)(ny * MAP_MAX_W + nx);

                    if (nx == gx && ny == gy) { found = 1; break; }
                }
            }

            if (found) {
                d->dir = s_first[gy][gx] - 1;
            } else {
                /* no path (map changed) -- snap back to spawn */
                self->x = d->spawn_x;
                self->y = d->spawn_y;
                d->state      = SWEEP_STATE_DORMANT;
                d->wait_timer = 0;
                return;
            }
        }
    }

    /* ---- open usable door ahead (if any) ---- */
    {
        int wid = (d->dir == 0) ? g_map.hwall[cy][cx]
                : (d->dir == 1) ? g_map.vwall[cy][cx]
                : (d->dir == 2) ? g_map.hwall[cy + 1][cx]
                :                 g_map.vwall[cy][cx + 1];
        if (map_wall_solid(&g_map, wid) &&
            (g_map.wall_flags[wid] & WALL_USABLE) &&
            g_map.wall_onuse[wid]) {
            map_ensure_texture(&g_map, g_map.wall_onuse[wid]);
            if (d->dir == 0)      g_map.hwall[cy][cx]     = g_map.wall_onuse[wid];
            else if (d->dir == 1) g_map.vwall[cy][cx]     = g_map.wall_onuse[wid];
            else if (d->dir == 2) g_map.hwall[cy + 1][cx] = g_map.wall_onuse[wid];
            else                  g_map.vwall[cy][cx + 1] = g_map.wall_onuse[wid];
        }
    }

    /* ---- move ---- */
    float ox = self->x, oy = self->y;
    instance_move(self, SWEEP_DX[d->dir] * SWEEP_SPEED, SWEEP_DY[d->dir] * SWEEP_SPEED);
    float mdx = self->x - ox;
    float mdy = self->y - oy;
    int moved = (fabsf(mdx) > 0.01f || fabsf(mdy) > 0.01f);

    if (!moved) {
        /* blocked -- pick a new direction and skip this step */
        int cand[4], nc = 0;
        for (int k = 0; k < 4; k++) {
            if (k == d->dir) continue;
            int wid = (k == 0) ? g_map.hwall[cy][cx]
                    : (k == 1) ? g_map.vwall[cy][cx]
                    : (k == 2) ? g_map.hwall[cy + 1][cx]
                    :            g_map.vwall[cy][cx + 1];
            if (!map_wall_solid(&g_map, wid)) cand[nc++] = k;
        }
        if (nc > 0) d->dir = cand[rand() % nc];
        else        d->dir = (d->dir + 2) & 3;
        return;
    }

    /* ---- push player ---- */
    if (p) {
        if (fabsf(self->x - p->x) < self->mask_hx + p->mask_hx &&
            fabsf(self->y - p->y) < self->mask_hy + p->mask_hy) {
            float tx = p->x, ty = p->y;
            if      (SWEEP_DX[d->dir] > 0) tx = self->x + self->mask_hx + p->mask_hx + 0.001f;
            else if (SWEEP_DX[d->dir] < 0) tx = self->x - self->mask_hx - p->mask_hx - 0.001f;
            else if (SWEEP_DY[d->dir] > 0) ty = self->y + self->mask_hy + p->mask_hy + 0.001f;
            else if (SWEEP_DY[d->dir] < 0) ty = self->y - self->mask_hy - p->mask_hy - 0.001f;
            instance_move(p, tx - p->x, ty - p->y);
        }
    }

    /* ---- push Baldi (and resync his grid cell) ---- */
    if (b) {
        if (fabsf(self->x - b->x) < self->mask_hx + b->mask_hx &&
            fabsf(self->y - b->y) < self->mask_hy + b->mask_hy) {
            float tx = b->x, ty = b->y;
            if      (SWEEP_DX[d->dir] > 0) tx = self->x + self->mask_hx + b->mask_hx + 0.001f;
            else if (SWEEP_DX[d->dir] < 0) tx = self->x - self->mask_hx - b->mask_hx - 0.001f;
            else if (SWEEP_DY[d->dir] > 0) ty = self->y + self->mask_hy + b->mask_hy + 0.001f;
            else if (SWEEP_DY[d->dir] < 0) ty = self->y - self->mask_hy - b->mask_hy - 0.001f;
            instance_move(b, tx - b->x, ty - b->y);

            baldi_data *bd = b->data;
            if (bd) {
                int bcx = (int)floorf(b->x / c);
                int bcy = (int)floorf(b->y / c);
                if (bcx < 0) bcx = 0; if (bcy < 0) bcy = 0;
                if (bcx >= g_map.width)  bcx = g_map.width  - 1;
                if (bcy >= g_map.height) bcy = g_map.height - 1;
                bd->cx = bcx;
                bd->cy = bcy;
                bd->state = 0;
                bd->timer = 10;
                bd->has_t = 0;
                bd->dash = 0.0f;
            }
        }
    }
}

static void sweep_draw(object *self)
{
    d3d_draw_wall(
        self->x - g.pcos * 2.0f,
        self->y + g.psin * 2.0f,
        0.0f,
        self->x + g.pcos * 2.0f,
        self->y - g.psin * 2.0f,
        3.0f,
        &tex_sweep,
        1, 1
    );
}

const object_def obj_sweep = {
    sweep_create, sweep_step, sweep_draw, sizeof(sweep_data)
};
