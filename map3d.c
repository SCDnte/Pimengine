#include "map.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <math.h>
#include <string.h>

/* ================= palette ================= */

static const unsigned char palette[MAP_MAX_WALL_TEX + 1][3] = {
    {0, 0, 0},
    {0, 121, 241}, {230, 41, 55}, {0, 180, 60},  {253, 200, 0},
    {255, 140, 0}, {160, 80, 220}, {0, 200, 210}, {255, 110, 180},
    {140, 90, 50}, {150, 150, 150}, {160, 230, 40}, {0, 128, 128},
    {128, 0, 32},  {20, 40, 120},  {128, 128, 0},  {230, 230, 230}
};

gfx_color map_id_color(int id)
{
    if (id < 1 || id > MAP_MAX_WALL_TEX) return c_white;
    return make_color_rgb(palette[id][0], palette[id][1], palette[id][2]);
}

void map_default_spec(int id, char *out, size_t cap)
{
    /* a real texture dropped in assets/wall_<id>.png wins over the placeholder */
    char path[64];
    snprintf(path, sizeof path, "assets/wall_%d.png", id);
    if (file_exists(path)) { snprintf(out, cap, "%s", path); return; }

    gfx_color c = map_id_color(id);
    snprintf(out, cap, "checker %d %d %d 255 255 255", c.r, c.g, c.b);
}

/* ================= building ================= */

void map_init(map_t *m, int width, int height, float cell_size, float wall_height)
{
    memset(m, 0, sizeof *m);
    m->width       = width  > MAP_MAX_W ? MAP_MAX_W : width;
    m->height      = height > MAP_MAX_H ? MAP_MAX_H : height;
    m->cell_size   = cell_size;
    m->wall_height = wall_height;
}

void map_set_wall_texture(map_t *m, int id, gfx_texture tex)
{
    if (id < 1 || id > MAP_MAX_WALL_TEX) return;
    texture_set_repeat(&tex, true);
    m->wall_tex[id] = tex;
    m->wall_spec[id][0] = '\0';
}

void map_set_hwall(map_t *m, int gx, int gy, int tex_id)
{
    if (gx < 0 || gx >= m->width || gy < 0 || gy > m->height) return;
    m->hwall[gy][gx] = (unsigned char)tex_id;
}

void map_set_vwall(map_t *m, int gx, int gy, int tex_id)
{
    if (gx < 0 || gx > m->width || gy < 0 || gy >= m->height) return;
    m->vwall[gy][gx] = (unsigned char)tex_id;
}

void map_add_border(map_t *m, int tex_id)
{
    for (int gx = 0; gx < m->width;  gx++) { map_set_hwall(m, gx, 0, tex_id); map_set_hwall(m, gx, m->height, tex_id); }
    for (int gy = 0; gy < m->height; gy++) { map_set_vwall(m, 0, gy, tex_id); map_set_vwall(m, m->width,  gy, tex_id); }
}

void map_draw(const map_t *m)
{
    const float c = m->cell_size, h = m->wall_height;
    const float w_total = m->width * c, h_total = m->height * c;

    /* floor and ceiling: one big quad each (only if a texture was set) */
    if (m->floor_tex.id)
        d3d_draw_floor(0, 0, 0, w_total, h_total, 0, &m->floor_tex, (float)m->width, (float)m->height);
    if (m->ceiling_tex.id)
        d3d_draw_floor(0, 0, h, w_total, h_total, h, &m->ceiling_tex, (float)m->width, (float)m->height);

    for (int gy = 0; gy <= m->height; gy++)
        for (int gx = 0; gx < m->width; gx++) {
            int id = m->hwall[gy][gx];
            if (id && id!=4) d3d_draw_wall(gx * c, gy * c, 0, (gx + 1) * c, gy * c, h, &m->wall_tex[id], 1, 1);
        }
    for (int gy = 0; gy < m->height; gy++)
        for (int gx = 0; gx <= m->width; gx++) {
            int id = m->vwall[gy][gx];
            if (id && id!=4) d3d_draw_wall(gx * c, gy * c, 0, gx * c, (gy + 1) * c, h, &m->wall_tex[id], 1, 1);
        }

    for (int gy = 0; gy < m->height; gy++)
        for (int gx = 0; gx <= m->width; gx++) {
            int id = m->vwall[gy][gx];
            if (id==4) d3d_draw_wall(gx * c, gy * c, 0, gx * c, (gy + 1) * c, h, &m->wall_tex[id], 1, 1);
		}

    for (int gy = 0; gy <= m->height; gy++)
        for (int gx = 0; gx < m->width; gx++) {
            int id = m->hwall[gy][gx];
            if (id == 4) d3d_draw_wall(gx * c, gy * c, 0, (gx + 1) * c, gy * c, h, &m->wall_tex[id], 1, 1);
        }
}

/* ================= textures by spec ================= */

static void copy_spec(char *dst, const char *src)
{
    strncpy(dst, src, MAP_SPEC_MAX - 1);
    dst[MAP_SPEC_MAX - 1] = '\0';
}

gfx_texture map_make_texture(const char *spec)
{
    int r1, g1, b1, r2, g2, b2;
    if (strncmp(spec, "checker", 7) == 0 &&
        sscanf(spec + 7, " %d %d %d %d %d %d", &r1, &g1, &b1, &r2, &g2, &b2) == 6)
        return texture_create_checker(64, 64, 4, make_color_rgb(r1, g1, b1), make_color_rgb(r2, g2, b2));
    return texture_load(spec);
}

void map_set_wall_spec(map_t *m, int id, const char *spec)
{
    if (id < 1 || id > MAP_MAX_WALL_TEX || !spec || !spec[0]) return;
    texture_free(&m->wall_tex[id]);
    map_set_wall_texture(m, id, map_make_texture(spec));
    copy_spec(m->wall_spec[id], spec);
}

void map_set_floor_spec(map_t *m, const char *spec)
{
    texture_free(&m->floor_tex);
    m->floor_spec[0] = '\0';
    if (!spec || !spec[0]) return;
    m->floor_tex = map_make_texture(spec);
    texture_set_repeat(&m->floor_tex, true);
    copy_spec(m->floor_spec, spec);
}

void map_set_ceiling_spec(map_t *m, const char *spec)
{
    texture_free(&m->ceiling_tex);
    m->ceiling_spec[0] = '\0';
    if (!spec || !spec[0]) return;
    m->ceiling_tex = map_make_texture(spec);
    texture_set_repeat(&m->ceiling_tex, true);
    copy_spec(m->ceiling_spec, spec);
}

void map_unload_textures(map_t *m)
{
    for (int id = 1; id <= MAP_MAX_WALL_TEX; id++) {
        texture_free(&m->wall_tex[id]);
        m->wall_spec[id][0] = '\0';
    }
    texture_free(&m->floor_tex);
    texture_free(&m->ceiling_tex);
    m->floor_spec[0] = m->ceiling_spec[0] = '\0';
}

void map_reload_textures(map_t *m)
{
    char spec[MAP_SPEC_MAX];
    for (int id = 1; id <= MAP_MAX_WALL_TEX; id++) {
        if (!m->wall_tex[id].id || !m->wall_spec[id][0]) continue;
        copy_spec(spec, m->wall_spec[id]);
        map_set_wall_spec(m, id, spec);
    }
    if (m->floor_spec[0])   { copy_spec(spec, m->floor_spec);   map_set_floor_spec(m, spec); }
    if (m->ceiling_spec[0]) { copy_spec(spec, m->ceiling_spec); map_set_ceiling_spec(m, spec); }
}

void map_ensure_texture(map_t *m, int id)
{
    if (id < 1 || id > MAP_MAX_WALL_TEX || m->wall_tex[id].id) return;
    char spec[MAP_SPEC_MAX];
    map_default_spec(id, spec, sizeof spec);
    map_set_wall_spec(m, id, spec);
}

void map_autotex(map_t *m)
{
    bool used[MAP_MAX_WALL_TEX + 1];
    memset(used, 0, sizeof used);
    for (int gy = 0; gy <= m->height; gy++)
        for (int gx = 0; gx < m->width; gx++) {
            int id = m->hwall[gy][gx];
            if (id >= 1 && id <= MAP_MAX_WALL_TEX) used[id] = true;
        }
    for (int gy = 0; gy < m->height; gy++)
        for (int gx = 0; gx <= m->width; gx++) {
            int id = m->vwall[gy][gx];
            if (id >= 1 && id <= MAP_MAX_WALL_TEX) used[id] = true;
        }
    /* textures a wall can turn into must exist before they are needed */
    for (int pass = 0; pass < MAP_MAX_WALL_TEX; pass++)
        for (int id = 1; id <= MAP_MAX_WALL_TEX; id++)
            if (used[id] && (m->wall_flags[id] & WALL_USABLE) && m->wall_onuse[id])
                used[m->wall_onuse[id]] = true;
    for (int id = 1; id <= MAP_MAX_WALL_TEX; id++)
        if (used[id]) map_ensure_texture(m, id);

    if (!m->floor_spec[0] && file_exists("assets/floor.png"))     map_set_floor_spec(m, "assets/floor.png");
    if (!m->ceiling_spec[0] && file_exists("assets/ceiling.png")) map_set_ceiling_spec(m, "assets/ceiling.png");
}

/* ================= properties / use ================= */

void map_set_wall_props(map_t *m, int id, int flags, int onuse)
{
    if (id < 1 || id > MAP_MAX_WALL_TEX) return;
    if (onuse < 0 || onuse > MAP_MAX_WALL_TEX) onuse = 0;
    m->wall_flags[id] = (unsigned char)(flags & (WALL_PASSABLE | WALL_USABLE | WALL_NEEDS_NOTEBOOKS));
    m->wall_onuse[id] = (unsigned char)onuse;
}

static map_use_hook_fn use_hook = NULL;
void map_set_use_hook(map_use_hook_fn fn) { use_hook = fn; }

static map_can_use_fn can_use_hook = NULL;
void map_set_can_use_hook(map_can_use_fn fn) { can_use_hook = fn; }

static bool ray_cares(const map_t *m, int id)
{
    return id > 0 && id <= MAP_MAX_WALL_TEX &&
           (map_wall_solid(m, id) || (m->wall_flags[id] & WALL_USABLE));
}

static int clampi_(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

bool map_raycast_wall(const map_t *m, float x, float y, float dx, float dy,
                      float reach, map_hit *hit)
{
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 1e-6f || reach <= 0.0f) return false;
    dx /= len; dy /= len;

    const float c = m->cell_size;
    const float ex = x + dx * reach, ey = y + dy * reach;
    float best = reach + 1.0f;
    bool found = false;

    if (fabsf(dy) > 1e-6f) {                     /* horizontal walls: lines y = gy*c */
        int g0 = clampi_((int)floorf(fminf(y, ey) / c), 0, m->height);
        int g1 = clampi_((int)ceilf (fmaxf(y, ey) / c), 0, m->height);
        for (int gy = g0; gy <= g1; gy++) {
            float t = (gy * c - y) / dy;
            if (t < 0.0f || t > reach || t >= best) continue;
            int gx = (int)floorf((x + dx * t) / c);
            if (gx < 0 || gx >= m->width) continue;
            int id = m->hwall[gy][gx];
            if (!ray_cares(m, id)) continue;
            best = t; found = true;
            if (hit) { hit->kind = 1; hit->gx = gx; hit->gy = gy; hit->id = id; hit->dist = t; }
        }
    }
    if (fabsf(dx) > 1e-6f) {                     /* vertical walls: lines x = gx*c */
        int g0 = clampi_((int)floorf(fminf(x, ex) / c), 0, m->width);
        int g1 = clampi_((int)ceilf (fmaxf(x, ex) / c), 0, m->width);
        for (int gx = g0; gx <= g1; gx++) {
            float t = (gx * c - x) / dx;
            if (t < 0.0f || t > reach || t >= best) continue;
            int gy = (int)floorf((y + dy * t) / c);
            if (gy < 0 || gy >= m->height) continue;
            int id = m->vwall[gy][gx];
            if (!ray_cares(m, id)) continue;
            best = t; found = true;
            if (hit) { hit->kind = 2; hit->gx = gx; hit->gy = gy; hit->id = id; hit->dist = t; }
        }
    }
    return found;
}

bool map_use_ahead(map_t *m, float x, float y, float dx, float dy, float reach)
{
    map_hit hit;
    if (!map_raycast_wall(m, x, y, dx, dy, reach, &hit)) return false;
    if (!(m->wall_flags[hit.id] & WALL_USABLE)) return false;     /* a normal wall is in the way */

    /* wall requires 2+ notebooks: only allow use when the hook says so */
    if ((m->wall_flags[hit.id] & WALL_NEEDS_NOTEBOOKS) &&
        (!can_use_hook || !can_use_hook(m, hit.id)))
        return false;

    int new_id = m->wall_onuse[hit.id];
    if (new_id) {
        map_ensure_texture(m, new_id);
        if (hit.kind == 1) m->hwall[hit.gy][hit.gx] = (unsigned char)new_id;
        else               m->vwall[hit.gy][hit.gx] = (unsigned char)new_id;
    }
    if (use_hook) use_hook(m, &hit, new_id ? new_id : hit.id);
    return true;
}

/* ================= entities ================= */

int map_add_entity(map_t *m, const char *name, float x, float y)
{
    if (m->entity_count >= MAP_MAX_ENTITIES || !name || !name[0]) return -1;
    map_entity *e = &m->entities[m->entity_count];
    strncpy(e->name, name, MAP_ENTITY_NAME - 1);
    e->name[MAP_ENTITY_NAME - 1] = '\0';
    e->x = x;
    e->y = y;
    return m->entity_count++;
}

void map_remove_entity(map_t *m, int index)
{
    if (index < 0 || index >= m->entity_count) return;
    for (int i = index; i < m->entity_count - 1; i++) m->entities[i] = m->entities[i + 1];
    m->entity_count--;
}

/* ================= resize ================= */

void map_resize(map_t *m, int width, int height)
{
    if (width  < 1) width  = 1;
    if (height < 1) height = 1;
    if (width  > MAP_MAX_W) width  = MAP_MAX_W;
    if (height > MAP_MAX_H) height = MAP_MAX_H;
    m->width = width;
    m->height = height;

    for (int gy = 0; gy <= MAP_MAX_H; gy++)
        for (int gx = 0; gx < MAP_MAX_W; gx++)
            if (gy > height || gx >= width) m->hwall[gy][gx] = 0;
    for (int gy = 0; gy < MAP_MAX_H; gy++)
        for (int gx = 0; gx <= MAP_MAX_W; gx++)
            if (gy >= height || gx > width) m->vwall[gy][gx] = 0;

    for (int i = m->entity_count - 1; i >= 0; i--)
        if (m->entities[i].x >= width * m->cell_size || m->entities[i].y >= height * m->cell_size)
            map_remove_entity(m, i);
}

/* ================= text format =================
 *
 * TSUKIMI_MAP 1
 * size 6 4                 width and height in cells
 * cell 4                   cell size in world units
 * height 4                 wall height
 * tex 1 checker 0 121 241 255 255 255
 * tex 2 assets/wall.png
 * prop 3 usable onuse=4   properties of texture id 3: passable | usable | notebooks | onuse=<id>
 * floor assets/floor.png   (optional)   ceiling ...  (optional)
 * entity player 1.5 0.5    name, x, y in CELL units (put after 'cell')
 * grid
 * +1+1+1+      2*height+1 rows, 2*width+1 columns. TOP row = north (+y).
 * 1.....1      even rows: horizontal walls (odd columns); '+' = corner
 * +.+.+.+      odd rows : vertical walls (even columns); '.' = cell
 * ...
 * endgrid
 *
 * Wall characters: '.' none, '1'..'9' texture id 1..9, 'a'..'g' ids 10..16.
 * Lines starting with '#' or '//' (outside the grid) are comments.
 */

static int decode_wall(char ch)
{
    if (ch >= '1' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'g') return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'G') return 10 + (ch - 'A');
    return 0;
}

static char encode_wall(int id)
{
    if (id <= 0) return '.';
    if (id <= 9) return (char)('0' + id);
    return (char)('a' + (id - 10));
}

static int read_line(const char **pp, char *line, size_t cap)
{
    const char *p = *pp;
    if (!*p) return 0;
    size_t n = 0;
    while (*p && *p != '\n') {
        if (*p != '\r' && n + 1 < cap) line[n++] = *p;
        p++;
    }
    if (*p == '\n') p++;
    line[n] = '\0';
    *pp = p;
    return 1;
}

static char *skip_ws(char *s) { while (*s == ' ' || *s == '\t') s++; return s; }
static void rtrim(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = '\0';
}
static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

bool map_load(map_t *m, const char *path)
{
    char *text = file_load_text(path);
    if (!text) return false;

    map_unload_textures(m);
    map_init(m, 10, 10, 4.0f, 4.0f);

    const char *p = text;
    char line[1024];
    bool header = false;

    while (read_line(&p, line, sizeof line)) {
        char *s = skip_ws(line);
        rtrim(s);
        if (!*s || *s == '#' || (s[0] == '/' && s[1] == '/')) continue;

        if (!header) {
            if (strncmp(s, "TSUKIMI_MAP", 11) != 0) { free(text); return false; }
            header = true;
            continue;
        }

        if (strncmp(s, "size ", 5) == 0) {
            int w, h;
            if (sscanf(s + 5, "%d %d", &w, &h) == 2) {
                m->width  = clampi(w, 1, MAP_MAX_W);
                m->height = clampi(h, 1, MAP_MAX_H);
            }
        } else if (strncmp(s, "cell ", 5) == 0) {
            float f;
            if (sscanf(s + 5, "%f", &f) == 1 && f > 0.0f) m->cell_size = f;
        } else if (strncmp(s, "height ", 7) == 0) {
            float f;
            if (sscanf(s + 7, "%f", &f) == 1 && f > 0.0f) m->wall_height = f;
        } else if (strncmp(s, "tex ", 4) == 0) {
            int id, used = 0;
            if (sscanf(s + 4, "%d%n", &id, &used) >= 1) {
                char *spec = skip_ws(s + 4 + used);
                if (*spec) map_set_wall_spec(m, id, spec);
            }
        } else if (strncmp(s, "prop ", 5) == 0) {
            int id, used = 0;
            if (sscanf(s + 5, "%d%n", &id, &used) >= 1) {
                char *t = s + 5 + used;
                char tok[32];
                int flags = 0, onuse = 0;
                while (sscanf(t, " %31s%n", tok, &used) == 1) {
                    t += used;
                    if (strcmp(tok, "passable") == 0) flags |= WALL_PASSABLE;
                    else if (strcmp(tok, "usable") == 0) flags |= WALL_USABLE;
                    else if (strcmp(tok, "notebooks") == 0) flags |= WALL_NEEDS_NOTEBOOKS;
                    else if (strncmp(tok, "onuse=", 6) == 0) onuse = atoi(tok + 6);
                }
                map_set_wall_props(m, id, flags, onuse);
            }
        } else if (strncmp(s, "floor ", 6) == 0) {
            map_set_floor_spec(m, skip_ws(s + 6));
        } else if (strncmp(s, "ceiling ", 8) == 0) {
            map_set_ceiling_spec(m, skip_ws(s + 8));
        } else if (strncmp(s, "entity ", 7) == 0) {
            char name[MAP_ENTITY_NAME];
            float x, y;
            if (sscanf(s + 7, "%31s %f %f", name, &x, &y) == 3)
                map_add_entity(m, name, x * m->cell_size, y * m->cell_size);
        } else if (strcmp(s, "grid") == 0) {
            const int rows = 2 * m->height + 1;
            for (int r = 0; r < rows; r++) {
                if (!read_line(&p, line, sizeof line)) break;
                size_t len = strlen(line);
                if (r % 2 == 0) {                       /* horizontal walls */
                    int gy = m->height - r / 2;
                    for (int gx = 0; gx < m->width; gx++) {
                        size_t idx = (size_t)(2 * gx + 1);
                        m->hwall[gy][gx] = (unsigned char)decode_wall(idx < len ? line[idx] : '.');
                    }
                } else {                                /* vertical walls */
                    int gy = m->height - 1 - (r - 1) / 2;
                    for (int gx = 0; gx <= m->width; gx++) {
                        size_t idx = (size_t)(2 * gx);
                        m->vwall[gy][gx] = (unsigned char)decode_wall(idx < len ? line[idx] : '.');
                    }
                }
            }
        }
        /* anything else (including 'endgrid') is ignored */
    }
    free(text);
    if (!header) return false;

    /* ids used without a 'tex' line get assets/wall_<id>.png or a coloured checker */
    map_autotex(m);
    return true;
}

/* ---- saving ---- */

typedef struct { char *buf; size_t len, cap; } sbuf;

static void sb_printf(sbuf *b, const char *fmt, ...)
{
    if (b->len + 1 >= b->cap) return;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b->buf + b->len, b->cap - b->len, fmt, ap);
    va_end(ap);
    if (n > 0) {
        size_t add = (size_t)n;
        b->len += (add < b->cap - b->len) ? add : (b->cap - b->len - 1);
    }
}

bool map_save(const map_t *m, const char *path)
{
    sbuf b;
    b.cap = 65536; b.len = 0;
    b.buf = (char *)malloc(b.cap);
    if (!b.buf) return false;
    b.buf[0] = '\0';

    sb_printf(&b, "TSUKIMI_MAP 1\n");
    sb_printf(&b, "# Grid legend: '+' corner, '.' no wall, 1-9 / a-g = wall texture id.\n");
    sb_printf(&b, "# Even rows = horizontal walls, odd rows = vertical walls. Top = north (+y).\n");
    sb_printf(&b, "# Entity coordinates are in CELL units. Texture: 'checker R G B R G B' or a file path.\n");
    sb_printf(&b, "size %d %d\n", m->width, m->height);
    sb_printf(&b, "cell %g\n", m->cell_size);
    sb_printf(&b, "height %g\n", m->wall_height);

    for (int id = 1; id <= MAP_MAX_WALL_TEX; id++) {
        if (!m->wall_tex[id].id) continue;
        if (m->wall_spec[id][0]) sb_printf(&b, "tex %d %s\n", id, m->wall_spec[id]);
        else                     sb_printf(&b, "tex %d checker 128 128 128 255 255 255\n", id);
    }
    for (int id = 1; id <= MAP_MAX_WALL_TEX; id++) {
        if (!m->wall_flags[id] && !m->wall_onuse[id]) continue;
        sb_printf(&b, "prop %d", id);
        if (m->wall_flags[id] & WALL_PASSABLE) sb_printf(&b, " passable");
        if (m->wall_flags[id] & WALL_USABLE)   sb_printf(&b, " usable");
        if (m->wall_flags[id] & WALL_NEEDS_NOTEBOOKS) sb_printf(&b, " notebooks");
        if (m->wall_onuse[id])                 sb_printf(&b, " onuse=%d", m->wall_onuse[id]);
        sb_printf(&b, "\n");
    }
    if (m->floor_spec[0])   sb_printf(&b, "floor %s\n", m->floor_spec);
    if (m->ceiling_spec[0]) sb_printf(&b, "ceiling %s\n", m->ceiling_spec);

    for (int i = 0; i < m->entity_count; i++)
        sb_printf(&b, "entity %s %.3f %.3f\n", m->entities[i].name,
                  m->entities[i].x / m->cell_size, m->entities[i].y / m->cell_size);

    sb_printf(&b, "grid\n");
    const int rows = 2 * m->height + 1, cols = 2 * m->width + 1;
    char row[2 * MAP_MAX_W + 4];
    for (int r = 0; r < rows; r++) {
        if (r % 2 == 0) {
            int gy = m->height - r / 2;
            for (int i = 0; i < cols; i++)
                row[i] = (i % 2 == 0) ? '+' : encode_wall(m->hwall[gy][(i - 1) / 2]);
        } else {
            int gy = m->height - 1 - (r - 1) / 2;
            for (int i = 0; i < cols; i++)
                row[i] = (i % 2 == 0) ? encode_wall(m->vwall[gy][i / 2]) : '.';
        }
        row[cols] = '\0';
        sb_printf(&b, "%s\n", row);
    }
    sb_printf(&b, "endgrid\n");

    bool ok = file_save_text(path, b.buf);
    free(b.buf);
    return ok;
}
