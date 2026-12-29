#include "editor.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

#define HUD_W 470
#define HUD_H 108

enum { TOOL_WALLS = 0, TOOL_ENTITIES = 1 };

typedef struct editor_data {
    float zoom;                 /* screen pixels per world unit            */
    float ox, oy;               /* screen position of world point (0,0)    */
    int   tool;
    int   wall_id;              /* 1..MAP_MAX_WALL_TEX                      */
    int   ent_index;            /* index in the object registry             */
    float last_mx, last_my;
    float mouse_wx, mouse_wy;   /* mouse in world units                     */
    int   hover_kind;           /* 0 none, 1 horizontal wall, 2 vertical    */
    int   hover_gx, hover_gy;
    char  msg[320];
    int   msg_timer;
} editor_data;

static char editor_path[256] = "maps/level1.map";

void editor_set_path(const char *path)
{
    strncpy(editor_path, path, sizeof editor_path - 1);
    editor_path[sizeof editor_path - 1] = '\0';
}
const char *editor_get_path(void) { return editor_path; }

/* ---------------- helpers ---------------- */

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void set_msg(editor_data *d, const char *text)
{
    snprintf(d->msg, sizeof d->msg, "%s", text);
    d->msg_timer = 60 * 4;
}

static float to_sx(const editor_data *d, float wx) { return d->ox + wx * d->zoom; }
static float to_sy(const editor_data *d, float wy) { return d->oy - wy * d->zoom; }

static void zoom_at(editor_data *d, float mx, float my, float factor)
{
    float wx = (mx - d->ox) / d->zoom;
    float wy = (d->oy - my) / d->zoom;
    d->zoom = clampf(d->zoom * factor, 2.0f, 150.0f);
    d->ox = mx - wx * d->zoom;
    d->oy = my + wy * d->zoom;
}

static void fit_view(editor_data *d)
{
    float mw = g_map.width * g_map.cell_size, mh = g_map.height * g_map.cell_size;
    float aw = (float)window_get_width() - 40.0f, ah = (float)window_get_height() - HUD_H - 50.0f;
    float z = fminf(aw / mw, ah / mh);
    d->zoom = clampf(z, 2.0f, 150.0f);
    d->ox = 20.0f + (aw - mw * d->zoom) * 0.5f;
    d->oy = (float)HUD_H + 20.0f + mh * d->zoom + (ah - mh * d->zoom) * 0.5f;
}

static void ensure_tex(int id) { map_ensure_texture(&g_map, id); }

static void select_wall_id(editor_data *d, int id)
{
    if (id < 1) id = MAP_MAX_WALL_TEX;
    if (id > MAP_MAX_WALL_TEX) id = 1;
    d->wall_id = id;
    ensure_tex(id);
}

static void pick_edge(editor_data *d)
{
    const map_t *m = &g_map;
    const float c = m->cell_size;
    const float fx = d->mouse_wx / c, fy = d->mouse_wy / c;
    const float R = 0.3f;                       /* pick radius, in cells */

    int hgx = (int)floorf(fx), hgy = (int)lroundf(fy);
    float dh = fabsf(fy - (float)hgy);
    bool hv = hgx >= 0 && hgx < m->width && hgy >= 0 && hgy <= m->height;

    int vgx = (int)lroundf(fx), vgy = (int)floorf(fy);
    float dv = fabsf(fx - (float)vgx);
    bool vv = vgx >= 0 && vgx <= m->width && vgy >= 0 && vgy < m->height;

    d->hover_kind = 0;
    if (hv && dh < R && (!vv || dh <= dv)) {
        d->hover_kind = 1; d->hover_gx = hgx; d->hover_gy = hgy;
    } else if (vv && dv < R) {
        d->hover_kind = 2; d->hover_gx = vgx; d->hover_gy = vgy;
    }
}

static void set_edge(int kind, int gx, int gy, int id)
{
    if (kind == 1) g_map.hwall[gy][gx] = (unsigned char)id;
    else if (kind == 2) g_map.vwall[gy][gx] = (unsigned char)id;
}

static bool cell_under_mouse(const editor_data *d, int *gx, int *gy)
{
    *gx = (int)floorf(d->mouse_wx / g_map.cell_size);
    *gy = (int)floorf(d->mouse_wy / g_map.cell_size);
    return *gx >= 0 && *gx < g_map.width && *gy >= 0 && *gy < g_map.height;
}

static int nearest_entity(const editor_data *d)
{
    int best = -1;
    float best_d2 = 0.6f * g_map.cell_size;
    best_d2 *= best_d2;
    for (int i = 0; i < g_map.entity_count; i++) {
        float dx = g_map.entities[i].x - d->mouse_wx, dy = g_map.entities[i].y - d->mouse_wy;
        float d2 = dx * dx + dy * dy;
        if (d2 < best_d2) { best_d2 = d2; best = i; }
    }
    return best;
}

/* ---------------- events ---------------- */

static void editor_create(object *self)
{
    editor_data *d = self->data;
    self->depth = 0;
    d->tool = TOOL_WALLS;
    select_wall_id(d, 1);
    d->ent_index = 0;
    d->last_mx = mouse_x();
    d->last_my = mouse_y();
    fit_view(d);
    set_msg(d, "Editor listo. F5 guarda, F2 vuelve al juego.");
}

static void editor_step(object *self)
{
    editor_data *d = self->data;
    const float c = g_map.cell_size;
    const float mx = mouse_x(), my = mouse_y();

    d->mouse_wx = (mx - d->ox) / d->zoom;
    d->mouse_wy = (d->oy - my) / d->zoom;
    pick_edge(d);
    if (d->msg_timer > 0) d->msg_timer--;

    /* --- view: pan (middle mouse / WASD) and zoom (wheel / R,F) --- */
    if (mouse_check_button(mb_middle)) { d->ox += mx - d->last_mx; d->oy += my - d->last_my; }
    if (keyboard_check(ord('A'))) d->ox += 8;
    if (keyboard_check(ord('D'))) d->ox -= 8;
    if (keyboard_check(ord('W'))) d->oy += 8;
    if (keyboard_check(ord('S'))) d->oy -= 8;
    if (mouse_wheel() != 0.0f) zoom_at(d, mx, my, powf(1.15f, mouse_wheel()));
    {
        float cx = window_get_width() * 0.5f, cy = window_get_height() * 0.5f;
        if (keyboard_check(ord('R'))) zoom_at(d, cx, cy, 1.04f);
        if (keyboard_check(ord('F'))) zoom_at(d, cx, cy, 1.0f / 1.04f);
    }

    /* --- tool / selection --- */
    if (keyboard_check_pressed(vk_tab)) {
        d->tool = (d->tool == TOOL_WALLS) ? TOOL_ENTITIES : TOOL_WALLS;
        set_msg(d, d->tool == TOOL_WALLS ? "Herramienta: PAREDES" : "Herramienta: ENTIDADES");
    }
    for (int k = 1; k <= 9; k++)
        if (keyboard_check_pressed(ord('0') + k)) { d->tool = TOOL_WALLS; select_wall_id(d, k); }

    int step_sel = 0;
    if (keyboard_check_pressed(ord('Q'))) step_sel = -1;
    if (keyboard_check_pressed(ord('E'))) step_sel = +1;
    if (step_sel) {
        if (d->tool == TOOL_WALLS) {
            select_wall_id(d, d->wall_id + step_sel);
        } else if (object_registry_count() > 0) {
            int n = object_registry_count();
            d->ent_index = (d->ent_index + step_sel + n) % n;
        }
    }

    /* --- properties of the selected texture: P passable, U usable, O 'on use' target, N 2+ notebooks --- */
    {
        int id = d->wall_id;
        if (keyboard_check_pressed(ord('P'))) {
            g_map.wall_flags[id] ^= WALL_PASSABLE;
            set_msg(d, (g_map.wall_flags[id] & WALL_PASSABLE) ? "Textura TRASPASABLE (se puede atravesar)" : "Textura SOLIDA");
        }
        if (keyboard_check_pressed(ord('U'))) {
            g_map.wall_flags[id] ^= WALL_USABLE;
            set_msg(d, (g_map.wall_flags[id] & WALL_USABLE) ? "Textura USABLE (tecla E en el juego)" : "Textura ya no es usable");
        }
        if (keyboard_check_pressed(ord('N'))) {
            g_map.wall_flags[id] ^= WALL_NEEDS_NOTEBOOKS;
            set_msg(d, (g_map.wall_flags[id] & WALL_NEEDS_NOTEBOOKS) ? "Necesita 2+ cuadernos para usarse" : "Sin requisito de cuadernos");
        }
        if (keyboard_check_pressed(ord('O'))) {
            int n = (g_map.wall_onuse[id] + 1) % (MAP_MAX_WALL_TEX + 1);
            g_map.wall_onuse[id] = (unsigned char)n;
            if (n) ensure_tex(n);
            set_msg(d, n ? "Al usarla cambia a otra textura (ver panel)" : "Al usarla no cambia de textura");
        }
    }

    /* --- resize (Ctrl + arrows) and border (B) --- */
    if (keyboard_check(vk_control)) {
        int w = g_map.width, h = g_map.height;
        if (keyboard_check_pressed(vk_right)) w++;
        if (keyboard_check_pressed(vk_left))  w--;
        if (keyboard_check_pressed(vk_up))    h++;
        if (keyboard_check_pressed(vk_down))  h--;
        if (w != g_map.width || h != g_map.height) map_resize(&g_map, w, h);
    }
    if (keyboard_check_pressed(ord('B'))) {
        map_add_border(&g_map, d->wall_id);
        set_msg(d, "Borde agregado con la textura elegida.");
    }

    /* --- save / reload --- */
    if (keyboard_check_pressed(vk_f5)) {
        char text[320];
        if (map_save(&g_map, editor_path)) snprintf(text, sizeof text, "Guardado: %s", editor_path);
        else snprintf(text, sizeof text, "ERROR al guardar %s (existe la carpeta?)", editor_path);
        set_msg(d, text);
    }
    if (keyboard_check_pressed(vk_f9)) {
        char text[320];
        if (map_load(&g_map, editor_path)) { snprintf(text, sizeof text, "Recargado: %s", editor_path); select_wall_id(d, d->wall_id); }
        else snprintf(text, sizeof text, "No se pudo leer %s", editor_path);
        set_msg(d, text);
    }

    if (keyboard_check_pressed(vk_f6)) { map_reload_textures(&g_map); set_msg(d, "Texturas recargadas desde los archivos."); }

    /* --- painting (ignored while the mouse is over the help panel) --- */
    bool over_hud = mx < HUD_W && my < HUD_H;
    if (!over_hud) {
        if (d->tool == TOOL_WALLS && d->hover_kind) {
            if (mouse_check_button(mb_left)) { ensure_tex(d->wall_id); set_edge(d->hover_kind, d->hover_gx, d->hover_gy, d->wall_id); }
            if (mouse_check_button(mb_right)) set_edge(d->hover_kind, d->hover_gx, d->hover_gy, 0);
        } else if (d->tool == TOOL_ENTITIES) {
            int gx, gy;
            if (mouse_check_button_pressed(mb_left) && object_registry_count() > 0 && cell_under_mouse(d, &gx, &gy)) {
                float ex = (gx + 0.5f) * c, ey = (gy + 0.5f) * c;
                if (keyboard_check(vk_shift)) { ex = d->mouse_wx; ey = d->mouse_wy; }
                if (map_add_entity(&g_map, object_registry_name(d->ent_index), ex, ey) < 0)
                    set_msg(d, "No se pudo agregar la entidad (limite alcanzado).");
            }
            if (mouse_check_button_pressed(mb_right)) {
                int e = nearest_entity(d);
                if (e >= 0) map_remove_entity(&g_map, e);
            }
        }
    }

    d->last_mx = mx;
    d->last_my = my;
}

static void draw_swatch(int id, float x, float y, float size)
{
    if (id < 1 || id > MAP_MAX_WALL_TEX || !g_map.wall_tex[id].id) return;
    sprite_t s;
    s.tex = g_map.wall_tex[id];
    s.width = s.tex.width;
    s.height = s.tex.height;
    s.xorigin = s.yorigin = 0;
    if (s.width > 0 && s.height > 0)
        draw_sprite_ext(&s, x, y, size / (float)s.width, size / (float)s.height, 0, 1);
}

static void editor_draw(object *self)
{
    editor_data *d = self->data;
    const map_t *m = &g_map;
    const float c = m->cell_size;
    const float ww = (float)window_get_width(), wh = (float)window_get_height();
    char buf[400];

    /* background + map area */
    draw_set_alpha(1.0f);
    draw_set_color(make_color_rgb(18, 18, 22));
    draw_rectangle(0, 0, ww, wh, false);
    draw_set_color(make_color_rgb(32, 32, 40));
    draw_rectangle(to_sx(d, 0), to_sy(d, m->height * c), to_sx(d, m->width * c), to_sy(d, 0), false);

    /* grid */
    draw_set_color(make_color_rgb(58, 58, 70));
    for (int gx = 0; gx <= m->width; gx++)
        draw_line(to_sx(d, gx * c), to_sy(d, 0), to_sx(d, gx * c), to_sy(d, m->height * c));
    for (int gy = 0; gy <= m->height; gy++)
        draw_line(to_sx(d, 0), to_sy(d, gy * c), to_sx(d, m->width * c), to_sy(d, gy * c));

    /* walls, coloured by texture id. thin+translucent = passable, white dot = usable */
    for (int gy = 0; gy <= m->height; gy++)
        for (int gx = 0; gx < m->width; gx++) {
            int id = m->hwall[gy][gx];
            if (!id) continue;
            float y = to_sy(d, gy * c), x1 = to_sx(d, gx * c), x2 = to_sx(d, (gx + 1) * c);
            bool pass = (m->wall_flags[id] & WALL_PASSABLE) != 0;
            draw_set_color(map_id_color(id));
            draw_set_alpha(pass ? 0.55f : 1.0f);
            draw_rectangle(x1, y - (pass ? 1 : 2), x2, y + (pass ? 1 : 2), false);
            draw_set_alpha(1.0f);
            if (m->wall_flags[id] & WALL_USABLE) {
                draw_set_color(c_white);
                draw_rectangle((x1 + x2) * 0.5f - 3, y - 3, (x1 + x2) * 0.5f + 3, y + 3, false);
            }
        }
    for (int gy = 0; gy < m->height; gy++)
        for (int gx = 0; gx <= m->width; gx++) {
            int id = m->vwall[gy][gx];
            if (!id) continue;
            float x = to_sx(d, gx * c), y1 = to_sy(d, (gy + 1) * c), y2 = to_sy(d, gy * c);
            bool pass = (m->wall_flags[id] & WALL_PASSABLE) != 0;
            draw_set_color(map_id_color(id));
            draw_set_alpha(pass ? 0.55f : 1.0f);
            draw_rectangle(x - (pass ? 1 : 2), y1, x + (pass ? 1 : 2), y2, false);
            draw_set_alpha(1.0f);
            if (m->wall_flags[id] & WALL_USABLE) {
                draw_set_color(c_white);
                draw_rectangle(x - 3, (y1 + y2) * 0.5f - 3, x + 3, (y1 + y2) * 0.5f + 3, false);
            }
        }

    /* hover highlight */
    if (d->tool == TOOL_WALLS && d->hover_kind) {
        draw_set_color(c_white);
        draw_set_alpha(0.55f);
        if (d->hover_kind == 1) {
            float y = to_sy(d, d->hover_gy * c);
            draw_rectangle(to_sx(d, d->hover_gx * c), y - 4, to_sx(d, (d->hover_gx + 1) * c), y + 4, false);
        } else {
            float x = to_sx(d, d->hover_gx * c);
            draw_rectangle(x - 4, to_sy(d, (d->hover_gy + 1) * c), x + 4, to_sy(d, d->hover_gy * c), false);
        }
        draw_set_alpha(1.0f);
    }

    /* entities */
    draw_set_font_size(12);
    for (int i = 0; i < m->entity_count; i++) {
        float x = to_sx(d, m->entities[i].x), y = to_sy(d, m->entities[i].y);
        draw_set_color(c_orange);
        draw_rectangle(x - 5, y - 5, x + 5, y + 5, false);
        draw_set_color(c_white);
        draw_text(x + 8, y - 6, m->entities[i].name);
    }
    if (d->tool == TOOL_ENTITIES) {
        int gx, gy;
        if (cell_under_mouse(d, &gx, &gy)) {
            draw_set_color(c_yellow);
            draw_rectangle(to_sx(d, gx * c), to_sy(d, (gy + 1) * c), to_sx(d, (gx + 1) * c), to_sy(d, gy * c), true);
        }
    }

    /* help panel */
    draw_set_color(c_black);
    draw_set_alpha(0.75f);
    draw_rectangle(0, 0, HUD_W, HUD_H, false);
    draw_set_alpha(1.0f);
    draw_set_color(c_white);
    draw_set_font_size(12);

    if (d->tool == TOOL_WALLS)
        snprintf(buf, sizeof buf, "[Tab] herramienta: PAREDES   textura %d  (teclas 1-9, Q/E)", d->wall_id);
    else
        snprintf(buf, sizeof buf, "[Tab] herramienta: ENTIDADES  objeto: %s  (Q/E)",
                 object_registry_count() > 0 ? object_registry_name(d->ent_index) : "(ninguno registrado)");
    draw_text(8, 6, buf);
    draw_text(8, 22, d->tool == TOOL_WALLS ? "Click izq: pintar pared   Click der: borrar   B: borde"
                                           : "Click izq: colocar (Shift=libre)   Click der: borrar");
    draw_text(8, 38, "Rueda/R,F: zoom   Boton central/WASD: mover   Ctrl+flechas: tamano");
    draw_text(8, 54, "F5: guardar   F9: recargar   F6: recargar texturas   F2: jugar");
    {
        int id = d->wall_id, tgt = m->wall_onuse[id];
        char tg[32];
        if (tgt) snprintf(tg, sizeof tg, "-> %d", tgt); else snprintf(tg, sizeof tg, "(sin cambio)");
        snprintf(buf, sizeof buf, "Tex %d: [P]pasable:%s [U]usable:%s [N]2+cuad:%s [O]al usar:%s",
                 id, (m->wall_flags[id] & WALL_PASSABLE) ? "SI" : "no",
                 (m->wall_flags[id] & WALL_USABLE) ? "SI" : "no",
                 (m->wall_flags[id] & WALL_NEEDS_NOTEBOOKS) ? "SI" : "no", tg);
        draw_text(8, 72, buf);
    }
    snprintf(buf, sizeof buf, "Mapa %dx%d  celda %.1f  entidades %d   %s", m->width, m->height, c, m->entity_count, editor_path);
    draw_text(8, 90, buf);
    if (d->tool == TOOL_WALLS) {
        draw_set_color(map_id_color(d->wall_id));
        draw_rectangle(HUD_W - 40, 6, HUD_W - 6, 40, true);
        draw_swatch(d->wall_id, HUD_W - 38, 8, 30);
    }

    if (d->msg_timer > 0) {
        draw_set_color(c_yellow);
        draw_set_font_size(14);
        draw_text(10, wh - 22, d->msg);
    }
    draw_set_color(c_white);
}

const object_def obj_editor = { editor_create, editor_step, editor_draw, sizeof(editor_data) };
