/*
 * platform.h  --  the ONLY header game code uses to talk to the "outside world".
 *
 * Everything here is GameMaker-flavoured (draw_*, d3d_*, keyboard_check...).
 * The implementation of the "platform_*", "draw_*", "d3d_*", "texture_*"
 * functions lives in exactly one backend file (platform_raylib.c).
 * To port the game: write another backend file that implements this header.
 *
 * World coordinate convention (used by d3d_* and by the whole game):
 *      x = east, y = north, z = up   (right-handed, Z-up, like GM's d3d)
 * The backend converts to whatever the graphics API wants.
 */
#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdbool.h>

/* ------------------------------------------------------------------ */
/* Basic types                                                         */
/* ------------------------------------------------------------------ */

#if defined(PLATFORM_BACKEND_RAYLIB)
#include "raylib.h"
typedef Texture2D gfx_texture;
#else
typedef struct gfx_texture {
    unsigned int id;
    int width, height, mipmaps, format;
} gfx_texture;
#endif

typedef struct gfx_color { unsigned char r, g, b, a; } gfx_color;

static inline gfx_color make_color_rgb(int r, int g, int b)
{
    gfx_color c = { (unsigned char)r, (unsigned char)g, (unsigned char)b, 255 };
    return c;
}

#define c_white   ((gfx_color){255, 255, 255, 255})
#define c_black   ((gfx_color){  0,   0,   0, 255})
#define c_red     ((gfx_color){230,  41,  55, 255})
#define c_green   ((gfx_color){  0, 228,  48, 255})
#define c_blue    ((gfx_color){  0, 121, 241, 255})
#define c_yellow  ((gfx_color){253, 249,   0, 255})
#define c_orange  ((gfx_color){255, 161,   0, 255})
#define c_gray    ((gfx_color){130, 130, 130, 255})
#define c_dkgray  ((gfx_color){ 60,  60,  60, 255})
#define c_ltgray  ((gfx_color){200, 200, 200, 255})

/* ------------------------------------------------------------------ */
/* Window / frame / time                                               */
/* ------------------------------------------------------------------ */

bool   platform_init(const char *title, int width, int height);
void   platform_shutdown(void);
bool   platform_quit_requested(void);
void   platform_request_quit(void);
void   platform_set_target_fps(int fps);
double platform_get_time(void);
int    platform_get_fps(void);
void   platform_frame_begin(gfx_color clear);
void   platform_frame_end(void);
int    window_get_width(void);
int    window_get_height(void);

/* ------------------------------------------------------------------ */
/* Input                                                               */
/* ------------------------------------------------------------------ */

#define ord(c) ((int)(c))
enum {
    vk_nokey     = 0,
    vk_backspace = 8,
    vk_tab       = 9,
    vk_enter     = 13,
    vk_escape    = 27,
    vk_space     = 32,
    vk_left      = 256, vk_right, vk_up, vk_down,
    vk_shift, vk_control, vk_alt,
    vk_f1, vk_f2, vk_f3, vk_f4, vk_f5, vk_f6, vk_f7, vk_f8, vk_f9, vk_f10, vk_f11, vk_f12
};

bool platform_key_down(int vk);
void input_update(void);
bool keyboard_check(int vk);
bool keyboard_check_pressed(int vk);
bool keyboard_check_released(int vk);

/* Analog turn input: -1 (full left) .. +1 (full right), 0 = centered.
 *   - raylib: mouse X position relative to screen center (deadzone 5%).
 *   - wii:    Wiimote tilt (pitch/roll, the bigger one) minus a neutral
 *             reference captured during the first 30 frames of input.
 * The game uses this for analog camera rotation.
 * On Wii, J/L keys and GameCube sub-stick still produce J/L as binary
 * fallback (handled by player_step directly). */
float platform_turn_axis(void);

/* ------------------------------------------------------------------ */
/* Mouse                                                               */
/* ------------------------------------------------------------------ */

enum { mb_left = 0, mb_right = 1, mb_middle = 2 };

bool  platform_mouse_down(int mb);
float platform_mouse_x(void);
float platform_mouse_y(void);
float platform_mouse_wheel(void);

float mouse_x(void);
float mouse_y(void);
bool  mouse_check_button(int mb);
bool  mouse_check_button_pressed(int mb);
bool  mouse_check_button_released(int mb);
float mouse_wheel(void);

/* ------------------------------------------------------------------ */
/* Files                                                               */
/* ------------------------------------------------------------------ */

char *file_load_text(const char *path);
bool  file_save_text(const char *path, const char *text);
bool  file_exists(const char *path);

/* ------------------------------------------------------------------ */
/* Textures and sprites                                                */
/* ------------------------------------------------------------------ */

gfx_texture texture_load(const char *path);
gfx_texture texture_create_checker(int w, int h, int checks,
                                   gfx_color a, gfx_color b);
void        texture_set_repeat(gfx_texture *t, bool repeat);
void        texture_free(gfx_texture *t);

typedef struct sprite_t {
    gfx_texture tex;
    int width, height;
    int xorigin, yorigin;
} sprite_t;

sprite_t *sprite_add(const char *path, int xorigin, int yorigin);
sprite_t *sprite_add_texture(gfx_texture tex, int xorigin, int yorigin);
void      sprite_free_all(void);

/* ------------------------------------------------------------------ */
/* 2D drawing                                                          */
/* ------------------------------------------------------------------ */

void draw_set_color(gfx_color c);
void draw_set_alpha(float alpha);
void draw_set_font_size(int size);
void draw_rectangle(float x1, float y1, float x2, float y2, bool outline);
void draw_line(float x1, float y1, float x2, float y2);
void draw_text(float x, float y, const char *text);
int  string_width(const char *text);
void draw_sprite(const sprite_t *s, float x, float y);
void draw_sprite_ext(const sprite_t *s, float x, float y,
                     float xscale, float yscale, float rot_deg, float alpha);

/* ------------------------------------------------------------------ */
/* 3D drawing                                                          */
/* ------------------------------------------------------------------ */

void d3d_start(void);
void d3d_end(void);
bool d3d_is_started(void);
void d3d_set_hidden(bool enable);
void d3d_set_culling(bool enable);
void d3d_set_projection_ext(float xfrom, float yfrom, float zfrom,
                            float xto,   float yto,   float zto,
                            float xup,   float yup,   float zup,
                            float angle_deg, float aspect,
                            float znear, float zfar);
float d3d_get_camera_x(void);
float d3d_get_camera_y(void);
float d3d_get_camera_z(void);

void d3d_draw_wall (float x1, float y1, float z1, float x2, float y2, float z2,
                    const gfx_texture *tex, float hrep, float vrep);
void d3d_draw_floor(float x1, float y1, float z1, float x2, float y2, float z2,
                    const gfx_texture *tex, float hrep, float vrep);
void d3d_draw_block(float x1, float y1, float z1, float x2, float y2, float z2,
                    const gfx_texture *tex, float hrep, float vrep);

#endif /* PLATFORM_H */
