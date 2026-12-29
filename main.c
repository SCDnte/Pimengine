#include "game.h"
#include "objects.h"
#include "editor.h"
#include "platform.h"
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>

#define DEFAULT_MAP "maps/level1.map"

static bool editing = false;

static void generate_maze(map_t *m) {
    int W = m->width;
    int H = m->height;

    for (int y = 1; y < H; y++)
        for (int x = 0; x < W; x++)
            m->hwall[y][x] = 1;
    for (int y = 0; y < H; y++)
        for (int x = 1; x < W; x++)
            m->vwall[y][x] = 2;

    bool visited[MAP_MAX_H][MAP_MAX_W];
    memset(visited, 0, sizeof(visited));

    typedef struct { int x, y; } Point;
    Point stack[MAP_MAX_W * MAP_MAX_H];
    int top = 0;

    int cx = 0, cy = 0;
    visited[cy][cx] = true;
    stack[top++] = (Point){cx, cy};

    while (top > 0) {
        int dirs[4] = {0, 1, 2, 3};
        for (int i = 3; i > 0; i--) {
            int j = rand() % (i + 1);
            int tmp = dirs[i]; dirs[i] = dirs[j]; dirs[j] = tmp;
        }

        bool found = false;
        for (int i = 0; i < 4; i++) {
            int nx = cx, ny = cy;
            int dir = dirs[i];
            if (dir == 0) ny--;
            else if (dir == 1) nx++;
            else if (dir == 2) ny++;
            else if (dir == 3) nx--;

            if (nx >= 0 && nx < W && ny >= 0 && ny < H && !visited[ny][nx]) {
                if (dir == 0) m->hwall[cy][cx] = 0;
                else if (dir == 1) m->vwall[cy][cx + 1] = 0;
                else if (dir == 2) m->hwall[cy + 1][cx] = 0;
                else if (dir == 3) m->vwall[cy][cx] = 0;
                visited[ny][nx] = true;
                stack[top++] = (Point){nx, ny};
                cx = nx;
                cy = ny;
                found = true;
                break;
            }
        }
        if (!found) {
            top--;
            if (top > 0) {
                cx = stack[top - 1].x;
                cy = stack[top - 1].y;
            }
        }
    }
}

static void build_random_maze(void)
{
    int maze_w = 10;
    int maze_h = 10;
    float cell = 4.0f;

    map_init(&g_map, maze_w, maze_h, cell, cell);
    srand((unsigned int)time(NULL));
    generate_maze(&g_map);
    map_add_border(&g_map, 1);
    map_autotex(&g_map);

    map_add_entity(&g_map, "player", cell * 0.5f, cell * 0.5f);
    map_add_entity(&g_map, "baldi", cell * (maze_w - 0.5f), cell * (maze_h - 0.5f));
}

static void room_start(void)
{
    if (!map_load(&g_map, editor_get_path()))
        build_random_maze();

    if (editing) {
        instance_create(&obj_editor, 0, 0, 0);
    } else {
        room_spawn_entities(&g_map);
        g.title_screen = 1;
        g.pause = 1;
    }
}

static void global_step(void)
{
    if (g.door_fresh_timer > 0) g.door_fresh_timer--;
    if (keyboard_check_pressed(vk_f6)) map_reload_textures(&g_map);

    if (g.title_screen) {
        for (int k = 1; k < 256; k++) {
            if (keyboard_check_pressed(k)) {
                g.title_screen = 0;
                g.pause = 0;
                break;
            }
        }
        return;
    }

    if (g.game_over) {
        if (--g.game_over_timer <= 0) {
            /*
             * Full reset on loss:
             *   - instance_destroy_all() frees every live object (and its ->data)
             *   - memset(&g, 0, sizeof g) wipes every global game variable
             *     (notebooks, mistakes, inventory, stamina, doors, flags, timers...)
             *   - room_start() re-reads the map, spawns entities from it
             *     (player_create fills the player-owned fields), and drops us
             *     straight back on the title screen (title_screen = 1, pause = 1)
             * `editing` is intentionally NOT reset: it is a mode toggle, not
             * game state, and game over cannot fire from the editor anyway.
             */
            instance_destroy_all();
            memset(&g, 0, sizeof g);
            room_start();
        }
        return;
    }

    if (keyboard_check_pressed(vk_f2)) {
        instance_destroy_all();
        editing = !editing;
        if (editing) instance_create(&obj_editor, 0, 0, 0);
        else         room_spawn_entities(&g_map);
    }
}

static void draw_gui(void)
{
    if (editing) return;

    float W = (float)window_get_width();
    float H = (float)window_get_height();

    if (g.title_screen) {
        draw_set_color(c_white);
        draw_rectangle(0, 0, W, H, false);

        draw_set_color(c_black);
        draw_set_font_size(48);
        {
            const char *t1 = "Schoolhouse Revival";
            draw_text((W - string_width(t1)) * 0.5f, H * 0.30f, t1);
        }

        draw_set_font_size(20);
        draw_set_color(c_yellow);
        {
            const char *t2 = "Presiona cualquier tecla para jugar";
            draw_text((W - string_width(t2)) * 0.5f, H * 0.55f, t2);
        }

        draw_set_font_size(14);
        draw_set_color(c_black);
        {
            const char *t3 = "WASD: mover   J/L: girar   Shift: correr   E: interactuar   Click: usar item";
            draw_text((W - string_width(t3)) * 0.5f, H * 0.65f, t3);
        }

        draw_set_color(c_white);

        return;
    }

    if (g.game_over) {
        draw_set_color(c_black);
        draw_rectangle(0, 0, W, H, false);

        if (tex_baldi.id) {
            sprite_t s;
            s.tex = tex_baldi;
            s.width = s.tex.width;
            s.height = s.tex.height;
            s.xorigin = s.yorigin = 0;
            if (s.width > 0 && s.height > 0) {
                float scale = fminf(W / (float)s.width, H / (float)s.height);
                float dx = (W - s.width * scale) * 0.5f;
                float dy = (H - s.height * scale) * 0.5f;
                draw_sprite_ext(&s, dx, dy, scale, scale, 0, 1);
            }
        }

        draw_set_font_size(40);
        draw_set_color(make_color_rgb(220, 40, 40));
        {
            const char *txt = "Perdiste...";
            draw_text((W - string_width(txt)) * 0.5f, H * 0.85f, txt);
        }

        draw_set_color(c_white);
        return;
    }

    char text[30];
    draw_set_color(c_black);
    sprintf(text, "Notebooks: %d/8", 8 - instance_number(&obj_notebook));
    draw_set_font_size(20);
    draw_text(15, 15, text);
    draw_set_color(c_white);
    if (instance_number(&obj_player) == 0)
        draw_text(10, 40, "No hay 'player' en el mapa. F2 para abrir el editor.");

    if (instance_number(&obj_player) > 0 && !g.pause && !g.player_lock) {
        const float bx = 15.0f, bw = 160.0f, bh = 14.0f;
        const float by = (float)window_get_height() - 28.0f;
        float fill = g.stamina < 0.0f ? 0.0f : (g.stamina > 1.0f ? 1.0f : g.stamina);

        draw_set_font_size(14);
        draw_set_color(c_black);
        draw_text(bx + 1.0f, by - 17.0f, g.tired ? "STAMINA (agotado)" : "STAMINA");
        draw_set_color(c_white);
        draw_text(bx, by - 18.0f, g.tired ? "STAMINA (agotado)" : "STAMINA");

        draw_set_color(c_black);
        draw_set_alpha(0.55f);
        draw_rectangle(bx, by, bx + bw, by + bh, false);
        draw_set_alpha(1.0f);

        if (g.tired)                draw_set_color(make_color_rgb(220, 60, 50));
        else if (fill < 0.3f)       draw_set_color(make_color_rgb(235, 200, 40));
        else                        draw_set_color(make_color_rgb(70, 205, 90));
        draw_rectangle(bx, by, bx + bw * fill, by + bh, false);

        draw_set_color(c_white);
        draw_rectangle(bx, by, bx + bw, by + bh, true);
    }

    /* Inventario: 3 slots abajo a la derecha, seleccionado con borde amarillo */
    if (instance_number(&obj_player) > 0) {
        const float bw = 56.0f, bh = 56.0f, gap = 6.0f;
        const float bx = W - 3.0f * (bw + gap) - 10.0f;
        const float by = H - bh - 12.0f;

        for (int i = 0; i < 3; i++) {
            float x = bx + i * (bw + gap);
            int selected = (g.inventory_sel == i);

            draw_set_color(c_black);
            draw_set_alpha(0.6f);
            draw_rectangle(x, by, x + bw, by + bh, false);
            draw_set_alpha(1.0f);

            if (selected) draw_set_color(c_yellow);
            else          draw_set_color(c_white);
            draw_rectangle(x, by, x + bw, by + bh, true);
            if (selected) draw_rectangle(x + 1, by + 1, x + bw - 1, by + bh - 1, true);

            int item = g.inventory[i];
            if (item == 1 && tex_mojaddo.id) {
                sprite_t s;
                s.tex = tex_mojaddo;
                s.width  = tex_mojaddo.width;
                s.height = tex_mojaddo.height;
                s.xorigin = s.yorigin = 0;
                float sc = (bw - 8.0f) / (float)s.width;
                float sc2 = (bh - 8.0f) / (float)s.height;
                if (sc2 < sc) sc = sc2;
                draw_sprite_ext(&s, x + (bw - s.width * sc) * 0.5f,
                                by + (bh - s.height * sc) * 0.5f,
                                sc, sc, 0, 1);
            } else if (item == 2 && tex_tablero[0].id) {
                sprite_t s;
                s.tex = tex_tablero[0];
                s.width  = tex_tablero[0].width;
                s.height = tex_tablero[0].height;
                s.xorigin = s.yorigin = 0;
                float sc = (bw - 8.0f) / (float)s.width;
                float sc2 = (bh - 8.0f) / (float)s.height;
                if (sc2 < sc) sc = sc2;
                draw_sprite_ext(&s, x + (bw - s.width * sc) * 0.5f,
                                by + (bh - s.height * sc) * 0.5f,
                                sc, sc, 0, 1);
            } else if (item == 3 && tex_coin.id) {
                sprite_t s;
                s.tex = tex_coin;
                s.width  = tex_coin.width;
                s.height = tex_coin.height;
                s.xorigin = s.yorigin = 0;
                float sc = (bw - 8.0f) / (float)s.width;
                float sc2 = (bh - 8.0f) / (float)s.height;
                if (sc2 < sc) sc = sc2;
                draw_sprite_ext(&s, x + (bw - s.width * sc) * 0.5f,
                                by + (bh - s.height * sc) * 0.5f,
                                sc, sc, 0, 1);
            }

            draw_set_color(c_white);
            draw_set_font_size(11);
            char num[2] = { (char)('1' + i), '\0' };
            draw_text(x + 3.0f, by + 2.0f, num);
        }

        draw_set_font_size(11);
        draw_set_color(c_white);
        const char *help = "Rueda/+-: cambiar slot    Click/A: usar";
        draw_text(bx, by - 16.0f, help);
    }
}

/* Hook: walls with WALL_NEEDS_NOTEBOOKS can only be used if the player has
   collected at least 2 notebooks. */
static bool wall_can_use(const map_t *m, int wall_id)
{
    (void)m; (void)wall_id;
    return g.notebooks >= 2;
}

int main(int argc, char **argv)
{
    editor_set_path(DEFAULT_MAP);
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--edit") == 0) editing = true;
        else editor_set_path(argv[i]);
    }

    object_register("player",    &obj_player);
    object_register("baldi",     &obj_baldi);
    object_register("baldifriendly",     &obj_baldifriendly);
	object_register("baldispawner",     &obj_baldispawner);
    object_register("notebook",  &obj_notebook);
    object_register("tree",      &obj_tree);
    object_register("rotating",  &obj_rotating);
    object_register("map",       &obj_aa);
    object_register("playtime",  &obj_playtime);
    object_register("waypoint",     &obj_waypoint);
    object_register("locker_up",    &obj_locker_up);
    object_register("locker_down",  &obj_locker_down);
    object_register("locker_left",  &obj_locker_left);
    object_register("locker_right", &obj_locker_right);
    object_register("mojaddo_up",     &obj_mojaddo_up);
    object_register("mojaddo_down",   &obj_mojaddo_down);
    object_register("mojaddo_left",   &obj_mojaddo_left);
    object_register("mojaddo_right",  &obj_mojaddo_right);
    object_register("tablero_up",     &obj_tablero_up);
    object_register("tablero_down",   &obj_tablero_down);
    object_register("tablero_left",   &obj_tablero_left);
    object_register("tablero_right",  &obj_tablero_right);
    object_register("moneda",       &obj_moneda);
    object_register("sweep",        &obj_sweep);       /* NUEVO */
    /* tablero_thrown NO se registra: se crea por codigo al usar el item */

    /* Walls with WALL_NEEDS_NOTEBOOKS (e.g. wall 6) need 2+ notebooks to open. */
    map_set_can_use_hook(wall_can_use);

    game_config cfg = {
        .title      = "Baldi-like prototype",
        .width      = 640,
        .height     = 480,
        .room_speed = 60,
        .room_start = room_start,
        .step       = global_step,
        .draw_gui   = draw_gui,
    };
    return game_run(&cfg);
}
