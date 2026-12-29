/*
 * platform_wii.c  --  backend para Nintendo Wii (devkitPPC + libogc + GX).
 *
 * Implementa platform.h igual que platform_raylib.c, que NO se toca.
 *
 * CONTROLES (Wiimote de costado, sin Nunchuk)
 *   D-pad                          -> movimiento (A/D/S/W)
 *   Inclinacion del Wiimote        -> girar camara (analogo)
 *   Boton 1                        -> Shift (correr)
 *   Boton 2                        -> E (interactuar)
 *   Boton A                        -> click izquierdo (usar item)
 *   Boton B                        -> click derecho (editor) + Tab (retrovisora)
 *   Plus / Minus                   -> rueda del mouse (ciclar inventario)
 *   HOME                           -> salir
 */

#include "platform.h"

#include <gccore.h>
#include <wiiuse/wpad.h>
#include <fat.h>
#include <ogc/conf.h>
#include <ogc/lwp_watchdog.h>

#include <malloc.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef WII_APP_DIR
#define WII_APP_DIR "sd:/apps/tsukimis_basics/"
#endif

#ifndef WII_ALPHA_TEST
#define WII_ALPHA_TEST 1
#endif

#ifndef WII_WIDESCREEN_FIX
#define WII_WIDESCREEN_FIX 1
#endif

#ifndef WII_DRAW_CURSOR
#define WII_DRAW_CURSOR 1
#endif

#define GX_FIFO_SIZE   (256 * 1024)
#define MAX_TEXTURES   256
#define MAX_TEX_SIDE   1024

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_GIF
#define STBI_NO_PSD
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS MAX_TEX_SIDE
#include "stb_image.h"

#include "font8x8_basic.h"

static GXRModeObj *rmode      = NULL;
static void       *xfb[2]     = { NULL, NULL };
static int         fb_index   = 0;
static void       *gp_fifo    = NULL;

static volatile bool quit_flag = false;
static gfx_color  draw_col    = {255, 255, 255, 255};
static float      draw_alpha  = 1.0f;
static int        font_size   = 20;

static bool       d3d_on      = false;
static bool       cull_on     = false;
static float      cam_x, cam_y, cam_z;

static int        screen_w    = 640;
static int        screen_h    = 480;
static bool       widescreen  = false;

static double     fps_last_t  = 0.0;
static int        fps_frames  = 0;
static int        fps_value   = 0;

static bool       sd_ok       = false;

#define GXV(x, y, z) (x), (z), (-(y))

static void wii_log(const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    SYS_Report("[platform_wii] %s\n", buf);
}

typedef struct wii_tex {
    void *data;
    int   pw, ph;
    bool  repeat;
    bool  used;
} wii_tex;

static wii_tex tex_pool[MAX_TEXTURES];
static int     bound_id = 0;
static int     tev_mode = -1;

static wii_tex *tex_from_handle(const gfx_texture *t)
{
    if (!t || t->id == 0 || t->id > MAX_TEXTURES) return NULL;
    wii_tex *w = &tex_pool[t->id - 1];
    return w->used ? w : NULL;
}

static bool is_pot(int v) { return v > 0 && (v & (v - 1)) == 0; }

static void rgba_to_gx_rgba8(unsigned char *dst, const unsigned char *src,
                             int w, int h, int pw, int ph)
{
    for (int ty = 0; ty < ph; ty += 4) {
        for (int tx = 0; tx < pw; tx += 4) {
            for (int pass = 0; pass < 2; pass++) {
                for (int y = 0; y < 4; y++) {
                    int sy = ty + y; if (sy >= h) sy = h - 1;
                    for (int x = 0; x < 4; x++) {
                        int sx = tx + x; if (sx >= w) sx = w - 1;
                        const unsigned char *p = src + ((size_t)sy * w + sx) * 4;
                        if (pass == 0) { *dst++ = p[3]; *dst++ = p[0]; }
                        else           { *dst++ = p[1]; *dst++ = p[2]; }
                    }
                }
            }
        }
    }
}

static gfx_texture tex_upload_rgba(const unsigned char *rgba, int w, int h)
{
    gfx_texture t = {0};
    if (w <= 0 || h <= 0 || w > MAX_TEX_SIDE || h > MAX_TEX_SIDE) return t;

    int slot = -1;
    for (int i = 0; i < MAX_TEXTURES; i++)
        if (!tex_pool[i].used) { slot = i; break; }
        if (slot < 0) { wii_log("pool de texturas lleno"); return t; }

        int pw = (w + 3) & ~3, ph = (h + 3) & ~3;
    size_t bytes = (size_t)pw * ph * 4;
    unsigned char *data = (unsigned char *)memalign(32, bytes);
    if (!data) { wii_log("sin memoria para textura %dx%d", w, h); return t; }

    rgba_to_gx_rgba8(data, rgba, w, h, pw, ph);
    DCFlushRange(data, bytes);
    GX_InvalidateTexAll();

    tex_pool[slot].data   = data;
    tex_pool[slot].pw     = pw;
    tex_pool[slot].ph     = ph;
    tex_pool[slot].repeat = false;
    tex_pool[slot].used   = true;

    t.id      = (unsigned int)(slot + 1);
    t.width   = w;
    t.height  = h;
    t.mipmaps = 1;
    t.format  = GX_TF_RGBA8;
    return t;
}

static void tev_set(int textured)
{
    if (tev_mode == textured) return;
    tev_mode = textured;
    if (textured) {
        GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    } else {
        GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    }
}

static void bind_texture(const gfx_texture *tex)
{
    wii_tex *w = tex_from_handle(tex);
    if (!w) { tev_set(0); return; }
    tev_set(1);
    if ((int)tex->id == bound_id) return;

    GXTexObj obj;
    u8 wrap = (w->repeat && is_pot(w->pw) && is_pot(w->ph)) ? GX_REPEAT : GX_CLAMP;
    GX_InitTexObj(&obj, w->data, (u16)w->pw, (u16)w->ph, GX_TF_RGBA8, wrap, wrap, GX_FALSE);
    GX_InitTexObjFilterMode(&obj, GX_NEAR, GX_NEAR);
    GX_LoadTexObj(&obj, GX_TEXMAP0);
    bound_id = (int)tex->id;
}

static void setup_2d(void)
{
    Mtx44 ortho;
    Mtx   ident;
    guOrtho(ortho, 0.0f, (f32)screen_h, 0.0f, (f32)screen_w, 0.0f, 300.0f);
    GX_LoadProjectionMtx(ortho, GX_ORTHOGRAPHIC);
    guMtxIdentity(ident);
    GX_LoadPosMtxImm(ident, GX_PNMTX0);
    GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    GX_SetCullMode(GX_CULL_NONE);
}

static void vertex_format_init(void)
{
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS,  GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS,  GX_POS_XYZ,  GX_F32,   0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST,   GX_F32,   0);
    GX_SetNumChans(1);
    GX_SetNumTexGens(1);
    GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_VTX, GX_SRC_VTX,
                   GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
    GX_InvVtxCache();
}

static inline void vtx(float x, float y, float z, gfx_color c, float u, float v)
{
    GX_Position3f32(x, y, z);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_TexCoord2f32(u, v);
}

static gfx_color cur_color(void)
{
    gfx_color c = draw_col;
    c.a = (unsigned char)(draw_col.a * draw_alpha);
    return c;
}

static void on_reset(u32 irq, void *ctx) { (void)irq; (void)ctx; quit_flag = true; }
static void on_power(void)               { quit_flag = true; }
static void on_wpad_power(s32 chan)      { (void)chan; quit_flag = true; }

static void wii_scan_input(void);

bool platform_init(const char *title, int width, int height)
{
    (void)title; (void)width; (void)height;

    VIDEO_Init();
    WPAD_Init();
    PAD_Init();
    CONF_Init();

    SYS_SetResetCallback(on_reset);
    SYS_SetPowerCallback(on_power);
    WPAD_SetPowerButtonCallback(on_wpad_power);

    rmode = VIDEO_GetPreferredMode(NULL);
    widescreen = (CONF_GetAspectRatio() == CONF_ASPECT_16_9);

    xfb[0] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    xfb[1] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    VIDEO_Configure(rmode);
    VIDEO_SetNextFramebuffer(xfb[fb_index]);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (rmode->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();

    screen_w = rmode->fbWidth;
    screen_h = rmode->efbHeight;

    gp_fifo = memalign(32, GX_FIFO_SIZE);
    memset(gp_fifo, 0, GX_FIFO_SIZE);
    GX_Init(gp_fifo, GX_FIFO_SIZE);

    GXColor black = { 0, 0, 0, 255 };
    GX_SetCopyClear(black, GX_MAX_Z24);
    GX_SetViewport(0, 0, rmode->fbWidth, rmode->efbHeight, 0, 1);
    f32 yscale = GX_GetYScaleFactor(rmode->efbHeight, rmode->xfbHeight);
    u32 xfb_h  = GX_SetDispCopyYScale(yscale);
    GX_SetScissor(0, 0, rmode->fbWidth, rmode->efbHeight);
    GX_SetDispCopySrc(0, 0, rmode->fbWidth, rmode->efbHeight);
    GX_SetDispCopyDst(rmode->fbWidth, xfb_h);
    GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, GX_TRUE, rmode->vfilter);
    GX_SetFieldMode(rmode->field_rendering,
                    ((rmode->viHeight == 2 * rmode->xfbHeight) ? GX_ENABLE : GX_DISABLE));
    if (rmode->aa) GX_SetPixelFmt(GX_PF_RGB565_Z16, GX_ZC_LINEAR);
    else           GX_SetPixelFmt(GX_PF_RGB8_Z24,   GX_ZC_LINEAR);
    GX_SetDispCopyGamma(GX_GM_1_0);
    GX_SetCullMode(GX_CULL_NONE);
    GX_SetColorUpdate(GX_TRUE);
    GX_SetAlphaUpdate(GX_FALSE);

    GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    #if WII_ALPHA_TEST
    GX_SetZCompLoc(GX_FALSE);
    GX_SetAlphaCompare(GX_GREATER, 8, GX_AOP_AND, GX_ALWAYS, 0);
    #endif

    vertex_format_init();
    tev_mode = -1;
    tev_set(0);
    bound_id = 0;
    setup_2d();

    GX_CopyDisp(xfb[fb_index], GX_TRUE);
    GX_DrawDone();

    sd_ok = fatInitDefault();
    if (!sd_ok) {
        wii_log("fatInitDefault() fallo: no se pudo montar la SD");
    } else if (!file_exists("assets/floor.png") && !file_exists("maps/level1.map")) {
        if (chdir(WII_APP_DIR) != 0)
            wii_log("chdir('%s') fallo; los paths relativos pueden no encontrarse", WII_APP_DIR);
    }

    WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC_IR);
    WPAD_SetVRes(WPAD_CHAN_0, (u32)screen_w, (u32)screen_h);
    wii_scan_input();

    fps_last_t = platform_get_time();
    return true;
}

void platform_shutdown(void)
{
    GX_AbortFrame();
    GX_Flush();
    VIDEO_SetBlack(TRUE);
    VIDEO_Flush();
    if (sd_ok) fatUnmount("sd");
}

bool   platform_quit_requested(void)    { return quit_flag; }
void   platform_request_quit(void)      { quit_flag = true; }
void   platform_set_target_fps(int fps) { (void)fps; }
int    platform_get_fps(void)           { return fps_value; }
int    window_get_width(void)           { return screen_w; }
int    window_get_height(void)          { return screen_h; }

double platform_get_time(void)
{
    return (double)ticks_to_microsecs(gettime()) / 1000000.0;
}

void platform_frame_begin(gfx_color clear)
{
    GXColor c = { clear.r, clear.g, clear.b, clear.a };
    GX_SetCopyClear(c, GX_MAX_Z24);
    GX_SetViewport(0, 0, rmode->fbWidth, rmode->efbHeight, 0, 1);
    d3d_on = false;
    cull_on = false;
    tev_mode = -1;
    tev_set(0);
    bound_id = 0;
    setup_2d();
}

#if WII_DRAW_CURSOR
static float ptr_x = 0.0f, ptr_y = 0.0f;
static bool  ptr_valid = false;

static void fill_rect(float x1, float y1, float x2, float y2, gfx_color c)
{
    tev_set(0);
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    vtx(x1, y1, 0, c, 0, 0);
    vtx(x2, y1, 0, c, 0, 0);
    vtx(x2, y2, 0, c, 0, 0);
    vtx(x1, y2, 0, c, 0, 0);
    GX_End();
}

static void draw_pointer(void)
{
    if (!ptr_valid) return;
    gfx_color w = c_white, k = c_black;
    fill_rect(ptr_x - 9, ptr_y - 2, ptr_x + 9, ptr_y + 2, k);
    fill_rect(ptr_x - 2, ptr_y - 9, ptr_x + 2, ptr_y + 9, k);
    fill_rect(ptr_x - 8, ptr_y - 1, ptr_x + 8, ptr_y + 1, w);
    fill_rect(ptr_x - 1, ptr_y - 8, ptr_x + 1, ptr_y + 8, w);
}
#endif

void platform_frame_end(void)
{
    if (d3d_on) d3d_end();
    #if WII_DRAW_CURSOR
    setup_2d();
    draw_pointer();
    #endif

    GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GX_SetColorUpdate(GX_TRUE);
    GX_CopyDisp(xfb[fb_index], GX_TRUE);
    GX_DrawDone();

    VIDEO_SetNextFramebuffer(xfb[fb_index]);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    fb_index ^= 1;

    fps_frames++;
    double now = platform_get_time();
    if (now - fps_last_t >= 1.0) {
        fps_value  = (int)(fps_frames / (now - fps_last_t) + 0.5);
        fps_frames = 0;
        fps_last_t = now;
    }

    wii_scan_input();
}

#define KEY_COUNT 512
static bool  keys[KEY_COUNT];
static bool  mouse_btn[3];
static float mouse_px = 0.0f, mouse_py = 0.0f, wheel_delta = 0.0f;

static void press(int vk) { if (vk > 0 && vk < KEY_COUNT) keys[vk] = true; }

static void wii_scan_input(void)
{
    WPAD_ScanPads();
    PAD_ScanPads();

    memset(keys, 0, sizeof keys);
    mouse_btn[0] = mouse_btn[1] = mouse_btn[2] = false;
    wheel_delta = 0.0f;

    /* ---------------- Wiimote de costado (sin Nunchuk) ---------------- */
    u32 held = WPAD_ButtonsHeld(WPAD_CHAN_0);
    u32 down = WPAD_ButtonsDown(WPAD_CHAN_0);
    const WPADData *wd = WPAD_Data(WPAD_CHAN_0);

    if (held & WPAD_BUTTON_HOME) quit_flag = true;

    /* A = click izquierdo (usar item del inventario) */
    mouse_btn[mb_left]  = (held & WPAD_BUTTON_A) != 0;
    /* B = click derecho (editor) + Tab (mirar para atras) */
    mouse_btn[mb_right] = (held & WPAD_BUTTON_B) != 0;
    if (held & WPAD_BUTTON_B) press(vk_tab);

    /* D-pad: movimiento */
    if (held & WPAD_BUTTON_UP)    press('A');
    if (held & WPAD_BUTTON_DOWN)  press('D');
    if (held & WPAD_BUTTON_LEFT)  press('S');
    if (held & WPAD_BUTTON_RIGHT) press('W');

    /* 1 = correr, 2 = interactuar (E) */
    if (held & WPAD_BUTTON_1) press(vk_shift);
    if (held & WPAD_BUTTON_2) press('E');

    /* +/- = ciclar inventario (equivalen a la rueda del mouse) */
    if (down & WPAD_BUTTON_PLUS)  wheel_delta += 1.0f;
    if (down & WPAD_BUTTON_MINUS) wheel_delta -= 1.0f;

    /* Puntero IR -> mouse (para el editor) */
    if (wd && wd->ir.valid) {
        mouse_px = wd->ir.x;
        mouse_py = wd->ir.y;
    }
    #if WII_DRAW_CURSOR
    ptr_valid = (wd && wd->ir.valid);
    ptr_x = mouse_px;
    ptr_y = mouse_py;
    #endif

    /* ---------------- GameCube pad 1 (sigue funcionando igual) ---------------- */
    u16 pheld = PAD_ButtonsHeld(0);
    float ax = PAD_StickX(0) / 127.0f;
    float ay = PAD_StickY(0) / 127.0f;
    {
        const float th = 0.45f;
        if (ay >  th) press('W');
        if (ay < -th) press('S');
        if (ax >  th) press('D');
        if (ax < -th) press('A');
    }
    if (PAD_SubStickX(0) < -55) press('J');
    if (PAD_SubStickX(0) >  55) press('L');
    if (pheld & PAD_BUTTON_LEFT)   press('J');
    if (pheld & PAD_BUTTON_RIGHT)  press('L');
    if (pheld & PAD_BUTTON_A)      press('E');
    if (pheld & PAD_BUTTON_B)      mouse_btn[mb_right] = true;
    if (pheld & PAD_BUTTON_X)      press(vk_f5);
    if (pheld & PAD_BUTTON_Y)      press(vk_f9);
    if (pheld & PAD_BUTTON_START)  press(vk_f2);
    if (pheld & PAD_TRIGGER_Z)     press(vk_f6);
    if (pheld & PAD_TRIGGER_R)     press(vk_shift);
}

bool  platform_key_down(int vk)       { return vk > 0 && vk < KEY_COUNT && keys[vk]; }
bool  platform_mouse_down(int mb)     { return mb >= 0 && mb < 3 && mouse_btn[mb]; }
float platform_mouse_x(void)          { return mouse_px; }
float platform_mouse_y(void)          { return mouse_py; }
float platform_mouse_wheel(void)      { return wheel_delta; }

/* Eje de giro analogo desde la inclinacion del Wiimote. */
float platform_turn_axis(void)
{
    const WPADData *wd = WPAD_Data(WPAD_CHAN_0);
    if (!wd) return 0.0f;

    static float ref = 0.0f;
    static float accum = 0.0f;
    static int   cal_frames = 0;

    float tilt = wd->orient.pitch;

    if (cal_frames < 30) {
        accum += tilt;
        cal_frames++;
        if (cal_frames == 30) ref = accum / 30.0f;
        return 0.0f;
    }

    float rel = ref - tilt;

    const float deadzone = 8.0f;
    const float full     = 30.0f;

    if (rel > deadzone)  { float v = (rel - deadzone) / (full - deadzone);  return v > 1.0f ? 1.0f : v; }
    if (rel < -deadzone) { float v = (rel + deadzone) / (full - deadzone);  return v < -1.0f ? -1.0f : v; }
    return 0.0f;
}

gfx_texture texture_create_checker(int w, int h, int checks,
                                   gfx_color a, gfx_color b)
{
    if (checks < 1) checks = 1;
    unsigned char *buf = (unsigned char *)malloc((size_t)w * h * 4);
    gfx_texture t = {0};
    if (!buf) return t;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            gfx_color c = (((x / checks) + (y / checks)) % 2 == 0) ? a : b;
            unsigned char *p = buf + ((size_t)y * w + x) * 4;
            p[0] = c.r; p[1] = c.g; p[2] = c.b; p[3] = c.a;
        }
        t = tex_upload_rgba(buf, w, h);
    free(buf);
    return t;
}

static unsigned char *read_whole_file(const char *path, long *out_size)
{
    FILE *f = fopen(path, "rb");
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

gfx_texture texture_load(const char *path)
{
    long size = 0;
    unsigned char *file = read_whole_file(path, &size);
    if (file) {
        int w = 0, h = 0, comp = 0;
        unsigned char *rgba = stbi_load_from_memory(file, (int)size, &w, &h, &comp, 4);
        free(file);
        if (rgba) {
            gfx_texture t = tex_upload_rgba(rgba, w, h);
            stbi_image_free(rgba);
            if (t.id) return t;
            wii_log("texture_load: '%s' (%dx%d) no se pudo subir a GX", path, w, h);
        } else {
            wii_log("texture_load: '%s' formato de imagen no soportado (%s)", path, stbi_failure_reason());
        }
    } else {
        wii_log("texture_load: '%s' no se encontro, usando placeholder", path);
    }
    return texture_create_checker(64, 64, 8, make_color_rgb(255, 0, 255), c_black);
}

void texture_set_repeat(gfx_texture *t, bool repeat)
{
    wii_tex *w = tex_from_handle(t);
    if (!w) return;
    w->repeat = repeat;
    bound_id = 0;
}

void texture_free(gfx_texture *t)
{
    wii_tex *w = tex_from_handle(t);
    if (w) {
        free(w->data);
        memset(w, 0, sizeof *w);
        bound_id = 0;
    }
    t->id = 0;
}

void draw_set_color(gfx_color c)    { draw_col = c; }
void draw_set_alpha(float a)        { draw_alpha = a < 0 ? 0 : (a > 1 ? 1 : a); }
void draw_set_font_size(int size)   { font_size = size; }

static void quad_flat(float x1, float y1, float x2, float y2, gfx_color c)
{
    tev_set(0);
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    vtx(x1, y1, 0, c, 0, 0);
    vtx(x2, y1, 0, c, 0, 0);
    vtx(x2, y2, 0, c, 0, 0);
    vtx(x1, y2, 0, c, 0, 0);
    GX_End();
}

static void line_flat(float x1, float y1, float x2, float y2, gfx_color c)
{
    tev_set(0);
    GX_SetLineWidth(6, GX_TO_ZERO);
    GX_Begin(GX_LINES, GX_VTXFMT0, 2);
    vtx(x1, y1, 0, c, 0, 0);
    vtx(x2, y2, 0, c, 0, 0);
    GX_End();
}

void draw_rectangle(float x1, float y1, float x2, float y2, bool outline)
{
    float l = fminf(x1, x2), t = fminf(y1, y2);
    float r = fmaxf(x1, x2), b = fmaxf(y1, y2);
    gfx_color c = cur_color();
    if (!outline) { quad_flat(l, t, r, b, c); return; }
    line_flat(l, t + 0.5f, r, t + 0.5f, c);
    line_flat(r - 0.5f, t, r - 0.5f, b, c);
    line_flat(r, b - 0.5f, l, b - 0.5f, c);
    line_flat(l + 0.5f, b, l + 0.5f, t, c);
}

void draw_line(float x1, float y1, float x2, float y2)
{
    line_flat(x1, y1, x2, y2, cur_color());
}

void draw_text(float x, float y, const char *text)
{
    if (!text) return;
    const float p = font_size / 10.0f;
    const gfx_color c = cur_color();
    float pen = x;

    for (const unsigned char *s = (const unsigned char *)text; *s; s++) {
        if (*s == '\n') { pen = x; y += 8 * p + p; continue; }
        if (*s < 128) {
            const char *rows = font8x8_basic[*s];
            for (int row = 0; row < 8; row++) {
                unsigned bits = (unsigned char)rows[row];
                int col = 0;
                while (col < 8) {
                    if (!(bits & (1u << col))) { col++; continue; }
                    int run = col;
                    while (run < 8 && (bits & (1u << run))) run++;
                    quad_flat(pen + col * p, y + row * p, pen + run * p, y + (row + 1) * p, c);
                    col = run;
                }
            }
        }
        pen += 8 * p;
    }
}

int string_width(const char *text)
{
    if (!text) return 0;
    const float p = font_size / 10.0f;
    int best = 0, cur = 0;
    for (const char *s = text; ; s++) {
        if (*s == '\n' || *s == '\0') { if (cur > best) best = cur; cur = 0; if (!*s) break; }
        else cur++;
    }
    return (int)(best * 8 * p);
}

void draw_sprite_ext(const sprite_t *s, float x, float y,
                     float xscale, float yscale, float rot_deg, float alpha)
{
    if (!s) return;
    wii_tex *w = tex_from_handle(&s->tex);
    if (!w) return;

    const float rot = -rot_deg * 0.017453292519943295f;
    const float cs = cosf(rot), sn = sinf(rot);
    const float ox = s->xorigin * xscale, oy = s->yorigin * yscale;
    const float dw = s->width * xscale,   dh = s->height * yscale;
    const float cx[4] = { -ox, dw - ox, dw - ox, -ox };
    const float cy[4] = { -oy, -oy,     dh - oy, dh - oy };

    gfx_color c = cur_color();
    c.a = (unsigned char)(c.a * (alpha < 0 ? 0 : (alpha > 1 ? 1 : alpha)));

    const float u1 = (float)s->width  / (float)w->pw;
    const float v1 = (float)s->height / (float)w->ph;
    const float uu[4] = { 0, u1, u1, 0 };
    const float vv[4] = { 0, 0,  v1, v1 };

    bind_texture(&s->tex);
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++)
        vtx(x + cx[i] * cs - cy[i] * sn, y + cx[i] * sn + cy[i] * cs, 0, c, uu[i], vv[i]);
    GX_End();
}

void draw_sprite(const sprite_t *s, float x, float y)
{
    draw_sprite_ext(s, x, y, 1, 1, 0, 1);
}

bool d3d_is_started(void) { return d3d_on; }

void d3d_start(void)
{
    d3d_on = true;
    GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GX_SetCullMode(GX_CULL_NONE);
    cull_on = false;
}

void d3d_end(void)
{
    if (!d3d_on) return;
    d3d_on = false;
    cull_on = false;
    setup_2d();
}

void d3d_set_hidden(bool enable)
{
    GX_SetZMode(enable ? GX_TRUE : GX_FALSE, GX_LEQUAL, enable ? GX_TRUE : GX_FALSE);
}

void d3d_set_culling(bool enable)
{
    cull_on = enable;
    GX_SetCullMode(enable ? GX_CULL_BACK : GX_CULL_NONE);
}

void d3d_set_projection_ext(float xfrom, float yfrom, float zfrom,
                            float xto,   float yto,   float zto,
                            float xup,   float yup,   float zup,
                            float angle_deg, float aspect,
                            float znear, float zfar)
{
    if (!d3d_on) d3d_start();

    if (aspect <= 0.0f) aspect = (float)screen_w / (float)screen_h;
    #if WII_WIDESCREEN_FIX
    if (widescreen) aspect *= (16.0f / 9.0f) / (4.0f / 3.0f);
    #endif

    Mtx44 proj;
    guPerspective(proj, angle_deg, aspect, znear, zfar);
    GX_LoadProjectionMtx(proj, GX_PERSPECTIVE);

    guVector cam = { GXV(xfrom, yfrom, zfrom) };
    guVector tgt = { GXV(xto,   yto,   zto)   };
    guVector up  = { GXV(xup,   yup,   zup)   };
    Mtx view;
    guLookAt(view, &cam, &up, &tgt);
    GX_LoadPosMtxImm(view, GX_PNMTX0);

    cam_x = xfrom; cam_y = yfrom; cam_z = zfrom;
}

float d3d_get_camera_x(void) { return cam_x; }
float d3d_get_camera_y(void) { return cam_y; }
float d3d_get_camera_z(void) { return cam_z; }

static void emit_quad(const gfx_texture *tex, const float p[4][3], const float uv[4][2])
{
    const gfx_color c = cur_color();
    bind_texture(tex);
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++)
        vtx(GXV(p[i][0], p[i][1], p[i][2]), c, uv[i][0], uv[i][1]);
    GX_End();
}

void d3d_draw_wall(float x1, float y1, float z1, float x2, float y2, float z2,
                   const gfx_texture *tex, float hrep, float vrep)
{
    const float p[4][3]  = { {x1,y1,z2}, {x1,y1,z1}, {x2,y2,z1}, {x2,y2,z2} };
    const float uv[4][2] = { {0,vrep}, {0,0}, {hrep,0}, {hrep,vrep} };
    emit_quad(tex, p, uv);
}

void d3d_draw_floor(float x1, float y1, float z1, float x2, float y2, float z2,
                    const gfx_texture *tex, float hrep, float vrep)
{
    const float p[4][3]  = { {x1,y1,z1}, {x2,y1,z1}, {x2,y2,z2}, {x1,y2,z2} };
    const float uv[4][2] = { {0,vrep}, {hrep,vrep}, {hrep,0}, {0,0} };
    emit_quad(tex, p, uv);
}
