/*
 * platform_raylib.c  --  raylib backend. The ONLY file that includes raylib.
 * Build with -DPLATFORM_BACKEND_RAYLIB.
 */
#ifndef PLATFORM_BACKEND_RAYLIB
#define PLATFORM_BACKEND_RAYLIB
#endif

#include "platform.h"
#include "raylib.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
#include <stdio.h>

#ifndef RL_ALPHA_TEST
#define RL_ALPHA_TEST 1
#endif
#ifndef RL_ALPHA_THRESHOLD
#define RL_ALPHA_THRESHOLD 0.031f
#endif

static bool       quit_flag     = false;
static gfx_color  draw_col      = {255, 255, 255, 255};
static float      draw_alpha    = 1.0f;
static int        font_size     = 20;
static bool       d3d_on        = false;
static bool       proj_pushed   = false;
static float      cam_x, cam_y, cam_z;
static Shader     alpha_shader;
static bool       alpha_shader_ok = false;

static Color cur_color(void)
{
    Color c = { draw_col.r, draw_col.g, draw_col.b,
        (unsigned char)(draw_col.a * draw_alpha) };
        return c;
}
static Color to_rl(gfx_color c) { Color r = { c.r, c.g, c.b, c.a }; return r; }

#define GL3(x, y, z) (x), (z), (-(y))

/* ================= window / frame ================= */

#if RL_ALPHA_TEST
static void alpha_shader_load(void)
{
    const char *head, *body;
    char src[1024];
    int ver = rlGetVersion();

    if (ver == RL_OPENGL_33 || ver == RL_OPENGL_43) {
        head = "#version 330\n";
        body = "in vec2 fragTexCoord;\nin vec4 fragColor;\nout vec4 finalColor;\n"
        "uniform sampler2D texture0;\nuniform vec4 colDiffuse;\n"
        "void main(){\n"
        "  vec4 c = texture(texture0, fragTexCoord)*colDiffuse*fragColor;\n"
        "  if (c.a <= %f) discard;\n"
        "  finalColor = c;\n}\n";
    } else if (ver == RL_OPENGL_ES_30) {
        head = "#version 300 es\nprecision mediump float;\n";
        body = "in vec2 fragTexCoord;\nin vec4 fragColor;\nout vec4 finalColor;\n"
        "uniform sampler2D texture0;\nuniform vec4 colDiffuse;\n"
        "void main(){\n"
        "  vec4 c = texture(texture0, fragTexCoord)*colDiffuse*fragColor;\n"
        "  if (c.a <= %f) discard;\n"
        "  finalColor = c;\n}\n";
    } else if (ver == RL_OPENGL_ES_20) {
        head = "#version 100\nprecision mediump float;\n";
        body = "varying vec2 fragTexCoord;\nvarying vec4 fragColor;\n"
        "uniform sampler2D texture0;\nuniform vec4 colDiffuse;\n"
        "void main(){\n"
        "  vec4 c = texture2D(texture0, fragTexCoord)*colDiffuse*fragColor;\n"
        "  if (c.a <= %f) discard;\n"
        "  gl_FragColor = c;\n}\n";
    } else {
        head = "#version 120\n";
        body = "varying vec2 fragTexCoord;\nvarying vec4 fragColor;\n"
        "uniform sampler2D texture0;\nuniform vec4 colDiffuse;\n"
        "void main(){\n"
        "  vec4 c = texture2D(texture0, fragTexCoord)*colDiffuse*fragColor;\n"
        "  if (c.a <= %f) discard;\n"
        "  gl_FragColor = c;\n}\n";
    }
    {
        char b[900];
        snprintf(b, sizeof b, body, (double)RL_ALPHA_THRESHOLD);
        snprintf(src, sizeof src, "%s%s", head, b);
    }

    alpha_shader = LoadShaderFromMemory(NULL, src);
    alpha_shader_ok = (alpha_shader.id != 0 && alpha_shader.id != rlGetShaderIdDefault());
}
#endif

bool platform_init(const char *title, int width, int height)
{
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(width, height, title);
    SetExitKey(KEY_NULL);
    if (!IsWindowReady()) return false;
    #if RL_ALPHA_TEST
    alpha_shader_load();
    #endif
    return true;
}
void   platform_shutdown(void)
{
    #if RL_ALPHA_TEST
    if (alpha_shader_ok) { UnloadShader(alpha_shader); alpha_shader_ok = false; }
    #endif
    CloseWindow();
}
bool   platform_quit_requested(void)      { return quit_flag || WindowShouldClose(); }
void   platform_request_quit(void)        { quit_flag = true; }
void   platform_set_target_fps(int fps)   { SetTargetFPS(fps); }
double platform_get_time(void)            { return GetTime(); }
int    platform_get_fps(void)             { return GetFPS(); }
int    window_get_width(void)             { return GetScreenWidth(); }
int    window_get_height(void)            { return GetScreenHeight(); }

void platform_frame_begin(gfx_color clear)
{
    BeginDrawing();
    ClearBackground(to_rl(clear));
}
void platform_frame_end(void)
{
    if (d3d_on) d3d_end();
    EndDrawing();
}

/* ================= input ================= */

static int vk_to_raylib(int vk)
{
    if (vk >= 'A' && vk <= 'Z') return vk;
    if (vk >= '0' && vk <= '9') return vk;
    switch (vk) {
        case vk_space:     return KEY_SPACE;
        case vk_escape:    return KEY_ESCAPE;
        case vk_enter:     return KEY_ENTER;
        case vk_tab:       return KEY_TAB;
        case vk_backspace: return KEY_BACKSPACE;
        case vk_left:      return KEY_LEFT;
        case vk_right:     return KEY_RIGHT;
        case vk_up:        return KEY_UP;
        case vk_down:      return KEY_DOWN;
        case vk_f1:        return KEY_F1;
        case vk_f2:        return KEY_F2;
        case vk_f3:        return KEY_F3;
        case vk_f4:        return KEY_F4;
        case vk_f5:        return KEY_F5;
        case vk_f6:        return KEY_F6;
        case vk_f7:        return KEY_F7;
        case vk_f8:        return KEY_F8;
        case vk_f9:        return KEY_F9;
        case vk_f10:       return KEY_F10;
        case vk_f11:       return KEY_F11;
        case vk_f12:       return KEY_F12;
        default:           return KEY_NULL;
    }
}

bool platform_key_down(int vk)
{
    switch (vk) {
        case vk_shift:   return IsKeyDown(KEY_LEFT_SHIFT)   || IsKeyDown(KEY_RIGHT_SHIFT);
        case vk_control: return IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
        case vk_alt:     return IsKeyDown(KEY_LEFT_ALT)     || IsKeyDown(KEY_RIGHT_ALT);
    }
    int k = vk_to_raylib(vk);
    return k != KEY_NULL && IsKeyDown(k);
}

/* ================= mouse ================= */

bool platform_mouse_down(int mb)
{
    int b = (mb == mb_right) ? MOUSE_BUTTON_RIGHT
    : (mb == mb_middle) ? MOUSE_BUTTON_MIDDLE : MOUSE_BUTTON_LEFT;
    return IsMouseButtonDown(b);
}
float platform_mouse_x(void)     { return (float)GetMouseX(); }
float platform_mouse_y(void)     { return (float)GetMouseY(); }
float platform_mouse_wheel(void) { return GetMouseWheelMove(); }

/* ------------------------------------------------------------------ */
/* Eje de giro analogo para PC                                         */
/* ------------------------------------------------------------------ */
/* Devuelve -1..+1 segun cuanto se aleja el cursor del centro de la
 * pantalla horizontalmente. Deadzone del 5% del ancho total, saturado
 * al llegar al borde. Si el cursor esta en el centro -> 0.0.
 * Esto permite girar la camara proporcionalmente, como un volante. */
float platform_turn_axis(void)
{

    float sw = (float)GetScreenWidth();
    float cx = sw * 0.5f;
    float dx = ((float)GetMouseX() - cx)/15;
    SetMousePosition(GetScreenWidth()/2,GetScreenHeight()/2);
    return dx;

}

/* ================= textures ================= */

gfx_texture texture_create_checker(int w, int h, int checks,
                                   gfx_color a, gfx_color b)
{
    Image img = GenImageChecked(w, h, checks, checks, to_rl(a), to_rl(b));
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(t, TEXTURE_FILTER_POINT);
    return t;
}

gfx_texture texture_load(const char *path)
{
    Texture2D t = LoadTexture(path);
    if (t.id == 0) {
        TraceLog(LOG_WARNING, "texture_load: '%s' not found, using placeholder", path);
        return texture_create_checker(64, 64, 8, make_color_rgb(255, 0, 255), c_black);
    }
    SetTextureFilter(t, TEXTURE_FILTER_POINT);
    return t;
}

void texture_set_repeat(gfx_texture *t, bool repeat)
{
    SetTextureWrap(*t, repeat ? TEXTURE_WRAP_REPEAT : TEXTURE_WRAP_CLAMP);
}

void texture_free(gfx_texture *t)
{
    if (t->id) UnloadTexture(*t);
    t->id = 0;
}

/* ================= 2D drawing ================= */

void draw_set_color(gfx_color c)    { draw_col = c; }
void draw_set_alpha(float a)        { draw_alpha = a < 0 ? 0 : (a > 1 ? 1 : a); }
void draw_set_font_size(int size)   { font_size = size; }

void draw_rectangle(float x1, float y1, float x2, float y2, bool outline)
{
    float l = fminf(x1, x2), t = fminf(y1, y2);
    int w = (int)fabsf(x2 - x1), h = (int)fabsf(y2 - y1);
    if (outline) DrawRectangleLines((int)l, (int)t, w, h, cur_color());
    else         DrawRectangle((int)l, (int)t, w, h, cur_color());
}

void draw_line(float x1, float y1, float x2, float y2)
{
    DrawLine((int)x1, (int)y1, (int)x2, (int)y2, cur_color());
}

void draw_text(float x, float y, const char *text)
{
    DrawText(text, (int)x, (int)y, font_size, cur_color());
}
int string_width(const char *text) { return MeasureText(text, font_size); }

void draw_sprite_ext(const sprite_t *s, float x, float y,
                     float xscale, float yscale, float rot_deg, float alpha)
{
    if (!s) return;
    Rectangle src = { 0, 0, (float)s->width, (float)s->height };
    Rectangle dst = { x, y, s->width * xscale, s->height * yscale };
    Vector2 origin = { s->xorigin * xscale, s->yorigin * yscale };
    Color tint = cur_color();
    tint.a = (unsigned char)(tint.a * (alpha < 0 ? 0 : (alpha > 1 ? 1 : alpha)));
    DrawTexturePro(s->tex, src, dst, origin, -rot_deg, tint);
}
void draw_sprite(const sprite_t *s, float x, float y)
{
    draw_sprite_ext(s, x, y, 1, 1, 0, 1);
}

/* ================= 3D drawing ================= */

bool d3d_is_started(void) { return d3d_on; }

void d3d_start(void)
{
    rlDrawRenderBatchActive();
    d3d_on = true;
    rlEnableDepthTest();
    rlDisableBackfaceCulling();
    if (alpha_shader_ok)
        rlSetShader(alpha_shader.id, alpha_shader.locs);
}

void d3d_end(void)
{
    if (!d3d_on) return;
    rlDrawRenderBatchActive();
    rlSetTexture(0);
    if (alpha_shader_ok)
        rlSetShader(rlGetShaderIdDefault(), rlGetShaderLocsDefault());
    if (proj_pushed) {
        rlMatrixMode(RL_PROJECTION);
        rlPopMatrix();
        proj_pushed = false;
    }
    rlMatrixMode(RL_MODELVIEW);
    rlLoadIdentity();
    rlDisableDepthTest();
    rlEnableBackfaceCulling();
    d3d_on = false;
}

void d3d_set_hidden(bool enable)
{
    rlDrawRenderBatchActive();
    if (enable) rlEnableDepthTest(); else rlDisableDepthTest();
}

void d3d_set_culling(bool enable)
{
    rlDrawRenderBatchActive();
    if (enable) rlEnableBackfaceCulling(); else rlDisableBackfaceCulling();
}

void d3d_set_projection_ext(float xfrom, float yfrom, float zfrom,
                            float xto,   float yto,   float zto,
                            float xup,   float yup,   float zup,
                            float angle_deg, float aspect,
                            float znear, float zfar)
{
    if (!d3d_on) d3d_start();
    rlDrawRenderBatchActive();

    if (proj_pushed) {
        rlMatrixMode(RL_PROJECTION);
        rlPopMatrix();
    }
    rlMatrixMode(RL_PROJECTION);
    rlPushMatrix();
    rlLoadIdentity();
    proj_pushed = true;

    if (aspect <= 0.0f)
        aspect = (float)window_get_width() / (float)window_get_height();
    double top   = znear * tan(angle_deg * 0.5 * DEG2RAD);
    double right = top * aspect;
    rlFrustum(-right, right, -top, top, znear, zfar);

    rlMatrixMode(RL_MODELVIEW);
    rlLoadIdentity();
    Matrix view = MatrixLookAt((Vector3){ GL3(xfrom, yfrom, zfrom) },
                               (Vector3){ GL3(xto,   yto,   zto)   },
                               (Vector3){ GL3(xup,   yup,   zup)   });
    float16 m = MatrixToFloatV(view);
    rlMultMatrixf(m.v);

    cam_x = xfrom; cam_y = yfrom; cam_z = zfrom;
}

float d3d_get_camera_x(void) { return cam_x; }
float d3d_get_camera_y(void) { return cam_y; }
float d3d_get_camera_z(void) { return cam_z; }

static void emit_quad(const gfx_texture *tex, const float p[4][3], const float uv[4][2])
{
    Color c = cur_color();
    if (rlCheckRenderBatchLimit(4)) { }
    rlSetTexture(tex ? tex->id : 0);
    rlBegin(RL_QUADS);
    rlColor4ub(c.r, c.g, c.b, c.a);
    for (int i = 0; i < 4; i++) {
        rlTexCoord2f(uv[i][0], uv[i][1]);
        rlVertex3f(GL3(p[i][0], p[i][1], p[i][2]));
    }
    rlEnd();
}

void d3d_draw_wall(float x1, float y1, float z1, float x2, float y2, float z2,
                   const gfx_texture *tex, float hrep, float vrep)
{
    const float p[4][3]  = { {x1,y1,z2}, {x1,y1,z1}, {x2,y2,z1}, {x2,y2,z2} };
    const float uv[4][2] = { {0,0}, {0,vrep}, {hrep,vrep}, {hrep,0} };
    emit_quad(tex, p, uv);
}

void d3d_draw_floor(float x1, float y1, float z1, float x2, float y2, float z2,
                    const gfx_texture *tex, float hrep, float vrep)
{
    const float p[4][3]  = { {x1,y1,z1}, {x2,y1,z1}, {x2,y2,z2}, {x1,y2,z2} };
    const float uv[4][2] = { {0,0}, {hrep,0}, {hrep,vrep}, {0,vrep} };
    emit_quad(tex, p, uv);
}
