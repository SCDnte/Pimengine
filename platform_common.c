/* Portable parts of the platform layer: input snapshot + sprite pool. */
#include "platform.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* ---------------- input ---------------- */
#define KEY_COUNT 512
static bool key_now[KEY_COUNT];
static bool key_prev[KEY_COUNT];

/* ---------------- mouse ---------------- */
#define MB_COUNT 3
static bool  mb_now[MB_COUNT];
static bool  mb_prev[MB_COUNT];
static float wheel_now = 0.0f;
/* Al inicio de platform_common.c, debajo de los #include */
#if defined(PLATFORM_BACKEND_PS2)
extern FILE *ps2_fopen(const char *path, const char *mode);
#define FOPEN_PLATFORM(p, m) ps2_fopen((p), (m))
#else
#define FOPEN_PLATFORM(p, m) fopen((p), (m))
#endif
void input_update(void)
{
    memcpy(key_prev, key_now, sizeof key_now);
    for (int i = 1; i < KEY_COUNT; i++)
        key_now[i] = platform_key_down(i);

    memcpy(mb_prev, mb_now, sizeof mb_now);
    for (int i = 0; i < MB_COUNT; i++)
        mb_now[i] = platform_mouse_down(i);
    wheel_now = platform_mouse_wheel();
}

float mouse_x(void) { return platform_mouse_x(); }
float mouse_y(void) { return platform_mouse_y(); }
float mouse_wheel(void) { return wheel_now; }
static bool mb_valid(int b) { return b >= 0 && b < MB_COUNT; }
bool mouse_check_button(int b)          { return mb_valid(b) &&  mb_now[b]; }
bool mouse_check_button_pressed(int b)  { return mb_valid(b) &&  mb_now[b] && !mb_prev[b]; }
bool mouse_check_button_released(int b) { return mb_valid(b) && !mb_now[b] &&  mb_prev[b]; }

/* ---------------- files ---------------- */
/* PS2 backend provides its own file functions with device-prefix detection,
 *  so the portable versions are skipped when building for PS2. */
#ifndef PLATFORM_BACKEND_PS2
char *file_load_text(const char *path)
{
    FILE *f = FOPEN_PLATFORM(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0) { fclose(f); return NULL; }
    char *buf = (char *)malloc((size_t)size + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)size, f);
    buf[got] = '\0';
    fclose(f);
    return buf;
}

bool file_save_text(const char *path, const char *text)
{
    FILE *f = FOPEN_PLATFORM(path, "wb");
    if (!f) return false;
    size_t len = strlen(text);
    bool ok = fwrite(text, 1, len, f) == len;
    if (fclose(f) != 0) ok = false;
    return ok;
}

bool file_exists(const char *path)
{
    FILE *f = FOPEN_PLATFORM(path, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}
#endif /* !PLATFORM_BACKEND_PS2 */

static bool valid(int vk) { return vk > 0 && vk < KEY_COUNT; }
bool keyboard_check(int vk)          { return valid(vk) &&  key_now[vk]; }
bool keyboard_check_pressed(int vk)  { return valid(vk) &&  key_now[vk] && !key_prev[vk]; }
bool keyboard_check_released(int vk) { return valid(vk) && !key_now[vk] &&  key_prev[vk]; }

/* ---------------- sprites ---------------- */
#define MAX_SPRITES 128
static sprite_t sprites[MAX_SPRITES];
static int sprite_count = 0;

sprite_t *sprite_add_texture(gfx_texture tex, int xorigin, int yorigin)
{
    if (sprite_count >= MAX_SPRITES) return NULL;
    sprite_t *s = &sprites[sprite_count++];
    s->tex = tex;
    s->width = tex.width;
    s->height = tex.height;
    s->xorigin = xorigin;
    s->yorigin = yorigin;
    return s;
}

sprite_t *sprite_add(const char *path, int xorigin, int yorigin)
{
    return sprite_add_texture(texture_load(path), xorigin, yorigin);
}

void sprite_free_all(void)
{
    for (int i = 0; i < sprite_count; i++) texture_free(&sprites[i].tex);
    sprite_count = 0;
}

/* ---------------- 3D helpers built on the backend primitives ---------------- */
void d3d_draw_block(float x1, float y1, float z1, float x2, float y2, float z2,
                    const gfx_texture *tex, float hrep, float vrep)
{
    d3d_draw_wall (x1, y1, z1, x2, y1, z2, tex, hrep, vrep);   /* south */
    d3d_draw_wall (x2, y1, z1, x2, y2, z2, tex, hrep, vrep);   /* east  */
    d3d_draw_wall (x2, y2, z1, x1, y2, z2, tex, hrep, vrep);   /* north */
    d3d_draw_wall (x1, y2, z1, x1, y1, z2, tex, hrep, vrep);   /* west  */
    d3d_draw_floor(x1, y1, z1, x2, y2, z1, tex, hrep, vrep);   /* bottom */
    d3d_draw_floor(x1, y1, z2, x2, y2, z2, tex, hrep, vrep);   /* top    */
}


