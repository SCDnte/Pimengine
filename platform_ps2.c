/*
 * platform_ps2.c -- PS2SDK backend para platform.h.
 * Hardware Z-buffer (24-bit Z-test) + Cutout Alpha Test + STQ
 * + clipping contra los 6 planos del frustum CON BOUNDS CHECK.
 *
 * FIX freeze:
 *   1) Drawbuffer de gsKit ampliado.
 *   2) Guards contra NaN/Inf y w≈0 en el clipper.
 *   3) Descartar triángulos que cruzan el near plane (w < 0.01).
 *   4) Batched flush por textura.
 *   5) platform_get_time() wrap-safe (cpu_ticks() es u32).
 *
 * MAPEO DE CONTROLES (DualShock 2):
 *   Left stick   -> WASD
 *   Right stick  -> turn_axis (X) + cursor editor (X/Y)
 *   D-pad        -> WASD (fallback)
 *   Cross        -> E + Enter + Space
 *   Square       -> mb_left
 *   Triangle     -> mb_right + Tab
 *   Circle       -> Escape
 *   L1           -> Shift (correr)
 *   R1           -> mb_left alt
 *   L2           -> rueda abajo
 *   R2           -> rueda arriba
 *   L3           -> Shift
 *   R3           -> mb_middle
 *   Start        -> F2 + Enter
 *   Select       -> F5
 */

#include "platform.h"

#include <tamtypes.h>
#include <kernel.h>
#include <timer.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <iopcontrol.h>
#include <iopheap.h>
#include <sbv_patches.h>
#include <libpad.h>
#include <gsKit.h>
#include <gsToolkit.h>
#include <gsInline.h>
#include <dmaKit.h>

#include <ctype.h>
#include <malloc.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_GIF
#define STBI_NO_PSD
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#include "stb_image.h"

#include "font8x8_basic.h"

/* ------------------------------------------------------------------ */
/* Configuración                                                       */
/* ------------------------------------------------------------------ */

/* Drawbuffers de gsKit (oneshot / persist) */
#ifndef PS2_OS_DRAW_BUFFER_SIZE
#define PS2_OS_DRAW_BUFFER_SIZE  (4 * 1024 * 1024)
#endif
#ifndef PS2_PER_DRAW_BUFFER_SIZE
#define PS2_PER_DRAW_BUFFER_SIZE (512 * 1024)
#endif

/* Buffer máximo de vértices tras clipping */
#define CLIP_MAX_VERTS 16

/* Umbral de w para descartar triángulos que cruzan el near plane */
#ifndef NEAR_W_MIN
#define NEAR_W_MIN 0.01f
#endif

/* Valor máximo del Z-buffer de 24 bits */
#define GS_Z24_MAX 0x00FFFFFFu

/* Zonas muertas y velocidad del cursor para los sticks */
#ifndef STICK_DEADZONE
#define STICK_DEADZONE  0.20f
#endif
#ifndef TURN_DEADZONE
#define TURN_DEADZONE   0.15f
#endif
#ifndef CURSOR_SPEED
#define CURSOR_SPEED    4.0f
#endif

/* ------------------------------------------------------------------ */
/* Forward declarations                                                */
/* ------------------------------------------------------------------ */

static gfx_texture upload_rgba_to_gs(const unsigned char *rgba, int w, int h);

/* ------------------------------------------------------------------ */
/* Estado global                                                       */
/* ------------------------------------------------------------------ */

static GSGLOBAL *gsGlobal   = NULL;
static gfx_color draw_col   = {255, 255, 255, 255};
static float     draw_alpha = 1.0f;
static int       font_size  = 16;

static int       screen_w   = 640;
static int       screen_h   = 448;

static double    fps_last_t = 0.0;
static int       fps_frames = 0;
static int       fps_value  = 0;

static char padBuf[256] __attribute__((aligned(64)));
static bool key_down[512];
static bool mouse_btn[3];
static float turn_axis_val = 0.0f;

static float mouse_px    = 320.0f;
static float mouse_py    = 224.0f;
static float wheel_delta = 0.0f;

static bool z_test_enabled = true;

/* ------------------------------------------------------------------ */
/* Filesystem                                                          */
/* ------------------------------------------------------------------ */

static void make_cdrom_path(char *dst, size_t dst_sz, const char *rel)
{
    while (*rel == '/' || *rel == '\\') rel++;
    size_t pos = 0;
    pos += snprintf(dst + pos, dst_sz - pos, "cdrom0:\\");
    for (const char *s = rel; *s && pos + 4 < dst_sz; s++) {
        char c = *s;
        if (c == '/') c = '\\';
        else c = (char)toupper((unsigned char)c);
        dst[pos++] = c;
    }
    if (pos + 3 < dst_sz) {
        dst[pos++] = ';';
        dst[pos++] = '1';
    }
    dst[pos] = '\0';
}

FILE *ps2_fopen(const char *path, const char *mode)
{
    if (!path || !*path) return NULL;
    if (strchr(path, ':') != NULL) return fopen(path, mode);

    const char *clean = path;
    while (*clean == '/' || *clean == '\\') clean++;

    char candidate[512];
    FILE *f = NULL;

    if (strchr(mode, 'w') || strchr(mode, 'a')) {
        snprintf(candidate, sizeof candidate, "host:%s", clean);
        f = fopen(candidate, mode);
        if (f) return f;
        snprintf(candidate, sizeof candidate, "mass:%s", clean);
        f = fopen(candidate, mode);
        if (f) return f;
        return fopen(clean, mode);
    }

    snprintf(candidate, sizeof candidate, "host:%s", clean);
    f = fopen(candidate, mode);
    if (f) return f;

    make_cdrom_path(candidate, sizeof candidate, clean);
    f = fopen(candidate, mode);
    if (f) return f;

    snprintf(candidate, sizeof candidate, "cdrom0:\\%s;1", clean);
    for (char *p = candidate; *p; p++) if (*p == '/') *p = '\\';
    f = fopen(candidate, mode);
    if (f) return f;

    snprintf(candidate, sizeof candidate, "mass:%s", clean);
    f = fopen(candidate, mode);
    if (f) return f;

    return fopen(clean, mode);
}

char *file_load_text(const char *path)
{
    FILE *f = ps2_fopen(path, "rb");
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
    FILE *f = ps2_fopen(path, "wb");
    if (!f) return false;
    size_t len = strlen(text);
    bool ok = fwrite(text, 1, len, f) == len;
    if (fclose(f) != 0) ok = false;
    return ok;
}

bool file_exists(const char *path)
{
    FILE *f = ps2_fopen(path, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

static unsigned char *read_whole_file(const char *path, long *out_size)
{
    FILE *f = ps2_fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0) { fclose(f); return NULL; }
    unsigned char *buf = (unsigned char *)malloc((size_t)size);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) { free(buf); return NULL; }
    *out_size = size;
    return buf;
}

/* ------------------------------------------------------------------ */
/* Color y overbright                                                  */
/* ------------------------------------------------------------------ */

static inline u8 gs_alpha_u8(float alpha_mul)
{
    float a = draw_col.a * draw_alpha * alpha_mul;
    if (a < 0.0f) a = 0.0f;
    if (a > 255.0f) a = 255.0f;
    return (u8)((a / 255.0f) * 128.0f + 0.5f);
}

static inline u64 gs_cur_color(void)
{
    u8 gs_r = draw_col.r;
    u8 gs_g = draw_col.g;
    u8 gs_b = draw_col.b;
    u8 gs_a = gs_alpha_u8(1.0f);

    return GS_SETREG_RGBAQ(gs_r, gs_g, gs_b, gs_a, 0x00);
}

static inline u64 gs_color_with_alpha(float alpha_mul)
{
    u8 gs_r = draw_col.r;
    u8 gs_g = draw_col.g;
    u8 gs_b = draw_col.b;
    u8 gs_a = gs_alpha_u8(alpha_mul);

    return GS_SETREG_RGBAQ(gs_r, gs_g, gs_b, gs_a, 0x00);
}

static inline void apply_gs_tests(bool z_test, bool alpha_test)
{
    gsKit_set_test(gsGlobal, z_test ? GS_ZTEST_ON : GS_ZTEST_OFF);
    if (alpha_test && gsGlobal->Test) {
        /* 6 = GREATER (alpha > AREF), AREF = 0, 0 = KEEP (no color/Z write on fail) */
        gsGlobal->Test->ATST  = 6;
        gsGlobal->Test->AREF  = 0;
        gsGlobal->Test->AFAIL = 0;
    }
    gsKit_set_test(gsGlobal, alpha_test ? GS_ATEST_ON : GS_ATEST_OFF);
}

static inline void begin_2d_prim(bool alpha_test)
{
    apply_gs_tests(false, alpha_test);
}

/* ------------------------------------------------------------------ */
/* Lista de triángulos STQ para batching por textura                  */
/* ------------------------------------------------------------------ */

typedef struct {
    GSPRIMSTQPOINT v[3];
    GSTEXTURE *tex;
} STQTri;

#define MAX_TRIS 8192
static STQTri tri_list[MAX_TRIS];
static int    tri_count = 0;

static float cam_x, cam_y, cam_z;
static float view_mat[16];
static float proj_mat[16];
static bool  d3d_on = false;

static void load_iop_modules(void)
{
    SifInitRpc(0);
    sbv_patch_enable_lmb();
    sbv_patch_disable_prefix_check();

    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN",  0, NULL);
    SifLoadModule("rom0:CDVDMAN", 0, NULL);
}

/* ------------------------------------------------------------------ */
/* Inicialización y Frame                                              */
/* ------------------------------------------------------------------ */

bool platform_init(const char *title, int width, int height)
{
    (void)title; (void)width; (void)height;
    load_iop_modules();

    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC,
                D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);

    gsGlobal = gsKit_init_global_custom(PS2_OS_DRAW_BUFFER_SIZE,
                                        PS2_PER_DRAW_BUFFER_SIZE);
    if (!gsGlobal) return false;

    gsGlobal->Mode            = gsKit_check_rom();
    gsGlobal->Interlace       = GS_INTERLACED;
    gsGlobal->Field           = GS_FIELD;
    gsGlobal->Width           = 640;
    gsGlobal->Height          = (gsGlobal->Mode == GS_MODE_PAL) ? 512 : 448;
    gsGlobal->PSM             = GS_PSM_CT24;
    gsGlobal->PSMZ            = GS_PSMZ_24;
    gsGlobal->DoubleBuffering = GS_SETTING_ON;
    gsGlobal->ZBuffering      = GS_SETTING_ON;
    gsGlobal->PrimAlphaEnable = GS_SETTING_ON;

    screen_w = gsGlobal->Width;
    screen_h = gsGlobal->Height;
    mouse_px = screen_w * 0.5f;
    mouse_py = screen_h * 0.5f;

    gsKit_init_screen(gsGlobal);
    gsKit_TexManager_init(gsGlobal);
    gsKit_set_primalpha(gsGlobal, GS_SETREG_ALPHA(0, 1, 0, 1, 0), 0);
    gsKit_set_clamp(gsGlobal, GS_CMODE_REPEAT);
    z_test_enabled = true;
    apply_gs_tests(false, true);

    gsKit_mode_switch(gsGlobal, GS_ONESHOT);

    padInit(0);
    if (padPortOpen(0, 0, padBuf) != 0) {
        int timeout = 0;
        while (padGetState(0, 0) != PAD_STATE_STABLE && timeout < 2000) { timeout++; }
        padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
        timeout = 0;
        while (padGetState(0, 0) != PAD_STATE_STABLE && timeout < 2000) { timeout++; }
    }

    fps_last_t = platform_get_time();
    return true;
}

void platform_shutdown(void)
{
    padPortClose(0, 0);
    padEnd();
    if (gsGlobal) gsKit_deinit_global(gsGlobal);
}

bool platform_quit_requested(void)  { return false; }
void platform_request_quit(void)    { }
void platform_set_target_fps(int f) { (void)f; }

/* FIX freeze: cpu_ticks() es u32 y se desborda cada ~14.5 s.
 * Acumulamos en u64 para que la resta (now - fps_last_t) no se vuelva
 * negativa y no rompa la lógica de FPS / timers del juego. */
double platform_get_time(void)
{
    static u64 total_ticks = 0;
    static u32 last_ticks  = 0;

    u32 cur_ticks = (u32)cpu_ticks();
    if (cur_ticks < last_ticks) {
        total_ticks += 0x100000000ULL;
    }
    last_ticks = cur_ticks;

    return (double)(total_ticks + cur_ticks) / 294912000.0;
}

int platform_get_fps(void)  { return fps_value; }
int window_get_width(void)  { return screen_w; }
int window_get_height(void) { return screen_h; }

void platform_frame_begin(gfx_color clear)
{
    gsKit_TexManager_nextFrame(gsGlobal);
    apply_gs_tests(false, false);
    gsKit_clear(gsGlobal, GS_SETREG_RGBAQ(clear.r, clear.g, clear.b, 0x80, 0x00));
    tri_count = 0;
    d3d_on = false;
}

static void flush_3d_tris(void)
{
    if (tri_count <= 0) return;

    apply_gs_tests(z_test_enabled, true);

    int i = 0;
    while (i < tri_count) {
        GSTEXTURE *cur_tex = tri_list[i].tex;
        if (!cur_tex) { i++; continue; }

        gsKit_set_clamp(gsGlobal, GS_CMODE_REPEAT);
        gsKit_TexManager_bind(gsGlobal, cur_tex);

        for (int k = i; k < tri_count; k++) {
            if (tri_list[k].tex == cur_tex) {
                gsKit_prim_list_triangle_goraud_texture_stq_3d(gsGlobal, cur_tex, 3, tri_list[k].v);
            }
        }

        for (int k = i; k < tri_count; k++) {
            if (tri_list[k].tex == cur_tex) {
                tri_list[k].tex = NULL;
            }
        }

        while (i < tri_count && tri_list[i].tex == NULL) i++;
    }

    tri_count = 0;
}

void platform_frame_end(void)
{
    flush_3d_tris();
    apply_gs_tests(false, false);
    gsKit_queue_exec(gsGlobal);
    gsKit_sync_flip(gsGlobal);
    gsKit_queue_reset(gsGlobal->Os_Queue);

    fps_frames++;
    double now = platform_get_time();
    if (now - fps_last_t >= 1.0) {
        fps_value  = (int)(fps_frames / (now - fps_last_t) + 0.5);
        fps_frames = 0;
        fps_last_t = now;
    }
}

/* ------------------------------------------------------------------ */
/* Input                                                               */
/* ------------------------------------------------------------------ */

static void poll_pad(void)
{
    struct padButtonStatus buttons;
    memset(&buttons, 0, sizeof buttons);
    memset(key_down, 0, sizeof key_down);
    mouse_btn[0] = mouse_btn[1] = mouse_btn[2] = false;
    turn_axis_val = 0.0f;

    int state = padGetState(0, 0);
    if (state != PAD_STATE_STABLE && state != PAD_STATE_FINDCTP1) return;
    if (padRead(0, 0, &buttons) == 0) return;
    if (buttons.mode == 0) return;

    u32 pad = 0xFFFF ^ buttons.btns;

    if (pad & PAD_UP)       key_down['W'] = true;
    if (pad & PAD_DOWN)     key_down['S'] = true;
    if (pad & PAD_LEFT)     key_down['A'] = true;
    if (pad & PAD_RIGHT)    key_down['D'] = true;

    if (pad & PAD_CROSS) {
        key_down['E']      = true;
        key_down[vk_enter] = true;
        key_down[vk_space] = true;
    }
    if (pad & PAD_SQUARE)   mouse_btn[mb_left]  = true;
    if (pad & PAD_TRIANGLE) {
        mouse_btn[mb_right] = true;
        key_down[vk_tab]    = true;
    }
    if (pad & PAD_CIRCLE)   key_down[vk_escape] = true;

    if (pad & PAD_L1) key_down[vk_shift] = true;
    if (pad & PAD_R1) mouse_btn[mb_left] = true;
    if (pad & PAD_L2) wheel_delta -= 1.0f;
    if (pad & PAD_R2) wheel_delta += 1.0f;

    if (pad & PAD_L3) key_down[vk_shift] = true;
    if (pad & PAD_R3) mouse_btn[mb_middle] = true;

    if (pad & PAD_START) {
        key_down[vk_f2]    = true;
        key_down[vk_enter] = true;
    }
    if (pad & PAD_SELECT) key_down[vk_f5] = true;

    if ((buttons.mode & 0xF0) == 0x70) {
        float lx = ((int)buttons.ljoy_h - 128) / 128.0f;
        float ly = ((int)buttons.ljoy_v - 128) / 128.0f;

        if (ly < -STICK_DEADZONE) key_down['W'] = true;
        if (ly >  STICK_DEADZONE) key_down['S'] = true;
        if (lx < -STICK_DEADZONE) key_down['A'] = true;
        if (lx >  STICK_DEADZONE) key_down['D'] = true;

        float rx = ((int)buttons.rjoy_h - 128) / 128.0f;
        float ry = ((int)buttons.rjoy_v - 128) / 128.0f;

        if (fabsf(rx) > TURN_DEADZONE) {
            turn_axis_val = rx;
            mouse_px += rx * CURSOR_SPEED;
            if (mouse_px < 0.0f)          mouse_px = 0.0f;
            if (mouse_px > screen_w - 1)  mouse_px = (float)(screen_w - 1);
        }
        if (fabsf(ry) > TURN_DEADZONE) {
            mouse_py += ry * CURSOR_SPEED;
            if (mouse_py < 0.0f)          mouse_py = 0.0f;
            if (mouse_py > screen_h - 1)  mouse_py = (float)(screen_h - 1);
        }
    }
}

bool platform_key_down(int vk)
{
    if (vk == 1) poll_pad();
    return (vk > 0 && vk < 512) ? key_down[vk] : false;
}

float platform_turn_axis(void) { return turn_axis_val; }
bool platform_mouse_down(int mb) { return (mb >= 0 && mb < 3) ? mouse_btn[mb] : false; }
float platform_mouse_x(void)     { return mouse_px; }
float platform_mouse_y(void)     { return mouse_py; }
float platform_mouse_wheel(void) { float w = wheel_delta; wheel_delta = 0.0f; return w; }

/* ------------------------------------------------------------------ */
/* Texturas                                                            */
/* ------------------------------------------------------------------ */

static int next_pow2(int v)
{
    int p = 1;
    while (p < v) p <<= 1;
    return p;
}

static gfx_texture upload_rgba_to_gs(const unsigned char *rgba, int w, int h)
{
    gfx_texture t = {0};
    if (!rgba || w <= 0 || h <= 0) return t;

    GSTEXTURE *tex = (GSTEXTURE *)calloc(1, sizeof(GSTEXTURE));
    if (!tex) return t;

    int pw = next_pow2(w);
    int ph = next_pow2(h);
    if (pw > 256) pw = 256;
    if (ph > 256) ph = 256;

    tex->Width   = pw;
    tex->Height  = ph;
    tex->PSM     = GS_PSM_CT32;
    tex->Filter  = GS_FILTER_NEAREST;
    tex->Delayed = 1;

    size_t bytes = gsKit_texture_size(pw, ph, GS_PSM_CT32);
    tex->Mem = (u32 *)memalign(128, bytes);
    if (!tex->Mem) { free(tex); return t; }

    u32 *dst = (u32 *)tex->Mem;
    for (int y = 0; y < ph; y++) {
        int sy = (y * h) / ph;
        if (sy >= h) sy = h - 1;
        for (int x = 0; x < pw; x++) {
            int sx = (x * w) / pw;
            if (sx >= w) sx = w - 1;
            const unsigned char *p = rgba + ((size_t)sy * w + sx) * 4;
            u8 gs_a = (u8)(((u32)p[3] * 128u + 127u) / 255u);
            dst[y * pw + x] = ((u32)gs_a << 24) | ((u32)p[2] << 16) | ((u32)p[1] << 8) | (u32)p[0];
        }
    }

    t.id      = (unsigned int)(uintptr_t)tex;
    t.width   = w;
    t.height  = h;
    t.mipmaps = 0;
    t.format  = GS_PSM_CT32;
    return t;
}

gfx_texture texture_create_checker(int w, int h, int checks, gfx_color a, gfx_color b)
{
    if (checks < 1) checks = 1;
    unsigned char *buf = (unsigned char *)malloc((size_t)w * h * 4);
    gfx_texture t = {0};
    if (!buf) return t;

    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            gfx_color c = (((x / checks) + (y / checks)) % 2 == 0) ? a : b;
            unsigned char *p = buf + ((size_t)y * w + x) * 4;
            p[0] = c.r; p[1] = c.g; p[2] = c.b; p[3] = c.a;
        }
    }
    t = upload_rgba_to_gs(buf, w, h);
    free(buf);
    return t;
}

gfx_texture texture_load(const char *path)
{
    long size = 0;
    unsigned char *raw = read_whole_file(path, &size);
    if (raw) {
        int w = 0, h = 0, comp = 0;
        unsigned char *rgba = stbi_load_from_memory(raw, (int)size, &w, &h, &comp, 4);
        free(raw);
        if (rgba) {
            gfx_texture t = upload_rgba_to_gs(rgba, w, h);
            stbi_image_free(rgba);
            if (t.id != 0) return t;
        }
    }
    return texture_create_checker(64, 64, 8, make_color_rgb(255, 0, 255), c_black);
}

void texture_set_repeat(gfx_texture *t, bool repeat) { (void)t; (void)repeat; }

void texture_free(gfx_texture *t)
{
    if (!t || !t->id) return;
    GSTEXTURE *tex = (GSTEXTURE *)(uintptr_t)t->id;
    if (tex->Vram) gsKit_TexManager_free(gsGlobal, tex);
    if (tex->Mem)  free(tex->Mem);
    free(tex);
    t->id = 0;
}

/* ------------------------------------------------------------------ */
/* Dibujo 2D                                                           */
/* ------------------------------------------------------------------ */

void draw_set_color(gfx_color c)  { draw_col = c; }
void draw_set_alpha(float a)      { draw_alpha = a < 0.0f ? 0.0f : (a > 1.0f ? 1.0f : a); }
void draw_set_font_size(int size) { font_size = size; }

void draw_rectangle(float x1, float y1, float x2, float y2, bool outline)
{
    begin_2d_prim(false);
    u64 c = gs_cur_color();
    if (outline) {
        gsKit_prim_line(gsGlobal, x1, y1, x2, y1, 1, c);
        gsKit_prim_line(gsGlobal, x2, y1, x2, y2, 1, c);
        gsKit_prim_line(gsGlobal, x2, y2, x1, y2, 1, c);
        gsKit_prim_line(gsGlobal, x1, y2, x1, y1, 1, c);
    } else {
        gsKit_prim_sprite(gsGlobal, x1, y1, x2, y2, 1, c);
    }
}

void draw_line(float x1, float y1, float x2, float y2)
{
    begin_2d_prim(false);
    gsKit_prim_line(gsGlobal, x1, y1, x2, y2, 1, gs_cur_color());
}

void draw_text(float x, float y, const char *text)
{
    if (!text) return;
    begin_2d_prim(true);
    const float p = font_size / 10.0f;
    const u64 c = gs_cur_color();
    float pen = x;

    for (const unsigned char *s = (const unsigned char *)text; *s; s++) {
        if (*s == '\n') { pen = x; y += 8.0f * p + p; continue; }
        if (*s < 128) {
            const char *rows = font8x8_basic[*s];
            for (int row = 0; row < 8; row++) {
                unsigned bits = (unsigned char)rows[row];
                for (int col = 0; col < 8; col++) {
                    if (bits & (1u << col)) {
                        gsKit_prim_sprite(gsGlobal,
                                          pen + col * p, y + row * p,
                                          pen + (col + 1) * p, y + (row + 1) * p,
                                          1, c);
                    }
                }
            }
        }
        pen += 8.0f * p;
    }
}

int string_width(const char *text)
{
    if (!text) return 0;
    const float p = font_size / 10.0f;
    int best = 0, cur = 0;
    for (const char *s = text; ; s++) {
        if (*s == '\n' || *s == '\0') {
            if (cur > best) best = cur;
            cur = 0;
            if (!*s) break;
        } else cur++;
    }
    return (int)(best * 8.0f * p);
}

void draw_sprite_ext(const sprite_t *s, float x, float y,
                     float xscale, float yscale, float rot_deg, float alpha)
{
    if (!s || !s->tex.id) return;
    begin_2d_prim(true);
    GSTEXTURE *tex = (GSTEXTURE *)(uintptr_t)s->tex.id;
    gsKit_set_clamp(gsGlobal, GS_CMODE_CLAMP);
    gsKit_TexManager_bind(gsGlobal, tex);

    u64 color = gs_color_with_alpha(alpha);
    const float rot = -rot_deg * 0.017453292519943295f;
    const float cs  = cosf(rot);
    const float sn  = sinf(rot);
    const float ox  = s->xorigin * xscale;
    const float oy  = s->yorigin * yscale;
    const float dw  = s->width  * xscale;
    const float dh  = s->height * yscale;

    const float cx[4] = { -ox, dw - ox, dw - ox, -ox };
    const float cy[4] = { -oy, -oy,     dh - oy, dh - oy };

    float px[4], py[4];
    for (int i = 0; i < 4; i++) {
        px[i] = x + cx[i] * cs - cy[i] * sn;
        py[i] = y + cx[i] * sn + cy[i] * cs;
    }

    float u2 = (float)tex->Width;
    float v2 = (float)tex->Height;

    gsKit_prim_quad_texture(gsGlobal, tex,
                            px[0], py[0], 0.0f, 0.0f,
                            px[1], py[1], u2,   0.0f,
                            px[3], py[3], 0.0f, v2,
                            px[2], py[2], u2,   v2,
                            1, color);
}

void draw_sprite(const sprite_t *s, float x, float y)
{
    draw_sprite_ext(s, x, y, 1.0f, 1.0f, 0.0f, 1.0f);
}

/* ------------------------------------------------------------------ */
/* Matrices                                                            */
/* ------------------------------------------------------------------ */

static void mat_identity(float *m)
{
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static void mat_look_at(float *m,
                        float ex, float ey, float ez,
                        float cx, float cy, float cz,
                        float ux, float uy, float uz)
{
    float fx = cx - ex, fy = cy - ey, fz = cz - ez;
    float flen = sqrtf(fx*fx + fy*fy + fz*fz);
    if (flen < 1e-6f) return;
    fx /= flen; fy /= flen; fz /= flen;

    float sx = fy * uz - fz * uy;
    float sy = fz * ux - fx * uz;
    float sz = fx * uy - fy * ux;
    float slen = sqrtf(sx*sx + sy*sy + sz*sz);
    if (slen < 1e-6f) return;
    sx /= slen; sy /= slen; sz /= slen;

    float ux2 = sy * fz - sz * fy;
    float uy2 = sz * fx - sx * fz;
    float uz2 = sx * fy - sy * fx;

    mat_identity(m);
    m[0] = sx;  m[4] = sy;  m[8]  = sz;  m[12] = -(sx*ex + sy*ey + sz*ez);
    m[1] = ux2; m[5] = uy2; m[9]  = uz2; m[13] = -(ux2*ex + uy2*ey + uz2*ez);
    m[2] = -fx; m[6] = -fy; m[10] = -fz; m[14] =  (fx*ex + fy*ey + fz*ez);
    m[3] = 0;   m[7] = 0;   m[11] = 0;   m[15] = 1;
}

static void mat_perspective(float *m, float fovy_deg, float aspect, float zn, float zf)
{
    float f = 1.0f / tanf(fovy_deg * 0.5f * 0.017453292519943295f);
    memset(m, 0, 16 * sizeof(float));
    m[0]  = f / aspect;
    m[5]  = f;
    m[10] = (zf + zn) / (zn - zf);
    m[11] = -1.0f;
    m[14] = (2.0f * zf * zn) / (zn - zf);
}

static void transform_vertex(float *out, const float *mat, float x, float y, float z)
{
    out[0] = mat[0]*x + mat[4]*y + mat[8]*z  + mat[12];
    out[1] = mat[1]*x + mat[5]*y + mat[9]*z  + mat[13];
    out[2] = mat[2]*x + mat[6]*y + mat[10]*z + mat[14];
    out[3] = mat[3]*x + mat[7]*y + mat[11]*z + mat[15];
}

void d3d_start(void)
{
    d3d_on = true;
    apply_gs_tests(z_test_enabled, true);
}

void d3d_end(void)
{
    flush_3d_tris();
    apply_gs_tests(false, false);
    d3d_on = false;
}

bool d3d_is_started(void) { return d3d_on; }

void d3d_set_hidden(bool enable)
{
    if (d3d_on) flush_3d_tris();
    z_test_enabled = enable;
    apply_gs_tests(z_test_enabled, true);
}

void d3d_set_culling(bool enable) { (void)enable; }

void d3d_set_projection_ext(float xfrom, float yfrom, float zfrom,
                            float xto,   float yto,   float zto,
                            float xup,   float yup,   float zup,
                            float angle_deg, float aspect_,
                            float znear, float zfar)
{
    if (!d3d_on) d3d_start();
    if (aspect_ <= 0.0f) aspect_ = (float)screen_w / (float)screen_h;
    cam_x = xfrom; cam_y = yfrom; cam_z = zfrom;
    mat_look_at(view_mat, xfrom, yfrom, zfrom, xto, yto, zto, xup, yup, zup);
    mat_perspective(proj_mat, angle_deg, aspect_, znear, zfar);
}

float d3d_get_camera_x(void) { return cam_x; }
float d3d_get_camera_y(void) { return cam_y; }
float d3d_get_camera_z(void) { return cam_z; }

/* ------------------------------------------------------------------ */
/* Clipping contra planos del frustum                                  */
/* ------------------------------------------------------------------ */

typedef struct {
    float x, y, z, w;
    float u, v;
} ClipVert;

static int clip_poly_against_plane(const ClipVert *in, int in_count,
                                   ClipVert *out, int out_max,
                                   float a, float b, float c, float d)
{
    int out_count = 0;
    for (int i = 0; i < in_count; i++) {
        const ClipVert *cur  = &in[i];
        const ClipVert *prev = &in[(i + in_count - 1) % in_count];

        float cur_dot  = a*cur->x  + b*cur->y  + c*cur->z  + d*cur->w;
        float prev_dot = a*prev->x + b*prev->y + c*prev->z + d*prev->w;

        if (!isfinite(cur_dot) || !isfinite(prev_dot)) return 0;

        bool cur_in  = (cur_dot  >= 0.0f);
        bool prev_in = (prev_dot >= 0.0f);

        if (cur_in != prev_in) {
            if (out_count + 1 >= out_max) return 0;

            float denom = prev_dot - cur_dot;
            if (!isfinite(denom) || fabsf(denom) < 1e-9f) {
                if (cur_in) out[out_count++] = *cur;
                continue;
            }

            float t = prev_dot / denom;
            out[out_count].x = prev->x + t * (cur->x - prev->x);
            out[out_count].y = prev->y + t * (cur->y - prev->y);
            out[out_count].z = prev->z + t * (cur->z - prev->z);
            out[out_count].w = prev->w + t * (cur->w - prev->w);
            out[out_count].u = prev->u + t * (cur->u - prev->u);
            out[out_count].v = prev->v + t * (cur->v - prev->v);
            out_count++;
        }
        if (cur_in) {
            if (out_count + 1 >= out_max) return 0;
            out[out_count++] = *cur;
        }
    }
    return out_count;
}

static inline int ndc_z_to_gs_z24(float ndc_z)
{
    /* ndc_z: -1 = near (cerca), +1 = far (lejos).
     * En GS con Z-test activo, mayor Z = más cerca. */
    float d = 0.5f - ndc_z * 0.5f;
    if (d < 0.0f) d = 0.0f;
    if (d > 1.0f) d = 1.0f;
    return (int)(d * (float)GS_Z24_MAX + 0.5f);
}

static void draw_3d_quad_stq_uv(float x0, float y0, float z0, float u0, float v0,
                                float x1, float y1, float z1, float u1, float v1,
                                float x2, float y2, float z2, float u2, float v2,
                                float x3, float y3, float z3, float u3, float v3,
                                const gfx_texture *tex)
{
    if (!tex || !tex->id) return;
    if (tri_count >= MAX_TRIS) return;

    GSTEXTURE *gsTex = (GSTEXTURE *)(uintptr_t)tex->id;

    const float wx[4] = { x0, x1, x2, x3 };
    const float wy[4] = { y0, y1, y2, y3 };
    const float wz[4] = { z0, z1, z2, z3 };
    const float wu[4] = { u0, u1, u2, u3 };
    const float wv[4] = { v0, v1, v2, v3 };

    /* 1) Transformar a view space y clip space */
    ClipVert clip[4];
    for (int i = 0; i < 4; i++) {
        float view_v[4];
        float proj_v[4];
        transform_vertex(view_v, view_mat, wx[i], wy[i], wz[i]);
        transform_vertex(proj_v, proj_mat, view_v[0], view_v[1], view_v[2]);

        if (!isfinite(proj_v[0]) || !isfinite(proj_v[1]) ||
            !isfinite(proj_v[2]) || !isfinite(proj_v[3])) {
            return;
            }

            clip[i].x = proj_v[0];
        clip[i].y = proj_v[1];
        clip[i].z = proj_v[2];
        clip[i].w = proj_v[3];
        clip[i].u = wu[i];
        clip[i].v = wv[i];
    }

    /* 2) Clipping contra los 6 planos del frustum */
    ClipVert tmp1[CLIP_MAX_VERTS], tmp2[CLIP_MAX_VERTS], clipped[CLIP_MAX_VERTS];
    int n = 4;

    n = clip_poly_against_plane(clip,  n, tmp1,    CLIP_MAX_VERTS,  1,  0,  0,  1);
    if (n < 3) return;
    n = clip_poly_against_plane(tmp1,  n, tmp2,    CLIP_MAX_VERTS, -1,  0,  0,  1);
    if (n < 3) return;
    n = clip_poly_against_plane(tmp2,  n, tmp1,    CLIP_MAX_VERTS,  0,  1,  0,  1);
    if (n < 3) return;
    n = clip_poly_against_plane(tmp1,  n, tmp2,    CLIP_MAX_VERTS,  0, -1,  0,  1);
    if (n < 3) return;
    n = clip_poly_against_plane(tmp2,  n, tmp1,    CLIP_MAX_VERTS,  0,  0,  1,  1);
    if (n < 3) return;
    n = clip_poly_against_plane(tmp1,  n, clipped, CLIP_MAX_VERTS,  0,  0, -1,  1);
    if (n < 3) return;

    for (int i = 0; i < n; i++) {
        if (!isfinite(clipped[i].w) || clipped[i].w < NEAR_W_MIN) return;
    }

    /* 3) Proyectar a pantalla, calcular Z y STQ */
    GSPRIMSTQPOINT verts[CLIP_MAX_VERTS];

    u8 cr = (u8)((draw_col.r >> 1) & 0xFF);
    u8 cg = (u8)((draw_col.g >> 1) & 0xFF);
    u8 cb = (u8)((draw_col.b >> 1) & 0xFF);
    u8 ca = gs_alpha_u8(1.0f);

    for (int i = 0; i < n; i++) {
        float inv_w = 1.0f / clipped[i].w;
        float ndc_x = clipped[i].x * inv_w;
        float ndc_y = clipped[i].y * inv_w;
        float ndc_z = clipped[i].z * inv_w;

        float sx = (ndc_x * 0.5f + 0.5f) * screen_w;
        float sy = (1.0f - (ndc_y * 0.5f + 0.5f)) * screen_h;
        int   sz = ndc_z_to_gs_z24(ndc_z);

        if (!isfinite(sx) || !isfinite(sy) || !isfinite(ndc_z) ||
            !isfinite(clipped[i].u * inv_w) ||
            !isfinite(clipped[i].v * inv_w)) {
            return;
            }

            verts[i].xyz2  = vertex_to_XYZ2(gsGlobal, sx, sy, sz);
        verts[i].stq   = vertex_to_STQ(clipped[i].u * inv_w,
                                       clipped[i].v * inv_w);
        verts[i].rgbaq = color_to_RGBAQ(cr, cg, cb, ca, inv_w);
    }

    /* 4) Acumular triángulos (fan) */
    for (int i = 1; i + 1 < n; i++) {
        if (tri_count >= MAX_TRIS) break;
        STQTri *t = &tri_list[tri_count++];
        t->v[0] = verts[0];
        t->v[1] = verts[i];
        t->v[2] = verts[i + 1];
        t->tex = gsTex;
    }
}

/* ------------------------------------------------------------------ */
/* API de dibujo 3D                                                    */
/* ------------------------------------------------------------------ */

void d3d_draw_floor(float x1, float y1, float z1, float x2, float y2, float z2,
                    const gfx_texture *tex, float hrep, float vrep)
{
    draw_3d_quad_stq_uv(
        x1, y1, z1, 0.0f, vrep,
        x2, y1, z1, hrep, vrep,
        x2, y2, z2, hrep, 0.0f,
        x1, y2, z2, 0.0f, 0.0f,
        tex
    );
}

void d3d_draw_wall(float x1, float y1, float z1, float x2, float y2, float z2,
                   const gfx_texture *tex, float hrep, float vrep)
{
    draw_3d_quad_stq_uv(
        x1, y1, z2, 0.0f, 0.0f,
        x1, y1, z1, 0.0f, vrep,
        x2, y2, z1, hrep, vrep,
        x2, y2, z2, hrep, 0.0f,
        tex
    );
}
