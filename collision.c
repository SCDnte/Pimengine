#include "collision.h"
#include <math.h>

#define EPS       0.001f     /* contact tolerance (float noise)        */
#define MAX_SEGS  256

typedef struct { float x0, y0, x1, y1; } seg_t;   /* x0<=x1, y0<=y1 */

static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* Collect every wall that could touch the query rectangle. */
static int gather(const map_t *m, float qx0, float qy0, float qx1, float qy1, seg_t *out)
{
    const float c = m->cell_size;
    int n = 0;
    qx0 -= 0.01f; qy0 -= 0.01f; qx1 += 0.01f; qy1 += 0.01f;

    int cx0 = clampi((int)floorf(qx0 / c), 0, m->width  - 1);
    int cx1 = clampi((int)floorf(qx1 / c), 0, m->width  - 1);
    int cy0 = clampi((int)floorf(qy0 / c), 0, m->height - 1);
    int cy1 = clampi((int)floorf(qy1 / c), 0, m->height - 1);

    int ly0 = clampi((int)floorf(qy0 / c), 0, m->height);
    int ly1 = clampi((int)ceilf (qy1 / c), 0, m->height);
    for (int gy = ly0; gy <= ly1; gy++)
        for (int gx = cx0; gx <= cx1; gx++)
            if (map_wall_solid(m, m->hwall[gy][gx]) && n < MAX_SEGS)
                out[n++] = (seg_t){ gx * c, gy * c, (gx + 1) * c, gy * c };

    int lx0 = clampi((int)floorf(qx0 / c), 0, m->width);
    int lx1 = clampi((int)ceilf (qx1 / c), 0, m->width);
    for (int gx = lx0; gx <= lx1; gx++)
        for (int gy = cy0; gy <= cy1; gy++)
            if (map_wall_solid(m, m->vwall[gy][gx]) && n < MAX_SEGS)
                out[n++] = (seg_t){ gx * c, gy * c, gx * c, (gy + 1) * c };

    return n;
}

/* strict (open-interval) overlap, with tolerance so flush contact is not overlap */
static bool overlap(float a0, float a1, float b0, float b1)
{
    return a1 > b0 + EPS && a0 < b1 - EPS;
}

bool collision_place_free(const map_t *m, float x, float y, float hx, float hy)
{
    seg_t s[MAX_SEGS];
    int n = gather(m, x - hx, y - hy, x + hx, y + hy, s);
    for (int i = 0; i < n; i++)
        if (overlap(x - hx, x + hx, s[i].x0, s[i].x1) &&
            overlap(y - hy, y + hy, s[i].y0, s[i].y1))
            return false;
    return true;
}

static float move_x(const map_t *m, float x, float y, float hx, float hy, float dx)
{
    if (dx == 0.0f) return x;
    float nx = x + dx;
    seg_t s[MAX_SEGS];
    int n = gather(m, fminf(x, nx) - hx, y - hy, fmaxf(x, nx) + hx, y + hy, s);

    for (int i = 0; i < n; i++) {
        if (!overlap(y - hy, y + hy, s[i].y0, s[i].y1)) continue;
        if (dx > 0.0f) {
            if (s[i].x0 >= x + hx - EPS && s[i].x0 - hx < nx) nx = s[i].x0 - hx;
        } else {
            if (s[i].x1 <= x - hx + EPS && s[i].x1 + hx > nx) nx = s[i].x1 + hx;
        }
    }
    if (dx > 0.0f && nx < x) nx = x;     /* never get pushed backwards */
    if (dx < 0.0f && nx > x) nx = x;
    return nx;
}

static float move_y(const map_t *m, float x, float y, float hx, float hy, float dy)
{
    if (dy == 0.0f) return y;
    float ny = y + dy;
    seg_t s[MAX_SEGS];
    int n = gather(m, x - hx, fminf(y, ny) - hy, x + hx, fmaxf(y, ny) + hy, s);

    for (int i = 0; i < n; i++) {
        if (!overlap(x - hx, x + hx, s[i].x0, s[i].x1)) continue;
        if (dy > 0.0f) {
            if (s[i].y0 >= y + hy - EPS && s[i].y0 - hy < ny) ny = s[i].y0 - hy;
        } else {
            if (s[i].y1 <= y - hy + EPS && s[i].y1 + hy > ny) ny = s[i].y1 + hy;
        }
    }
    if (dy > 0.0f && ny < y) ny = y;
    if (dy < 0.0f && ny > y) ny = y;
    return ny;
}

void collision_move(const map_t *m, float *x, float *y,
                    float hx, float hy, float dx, float dy)
{
    /* sub-step long moves so the wall query box stays small */
    float maxd = fmaxf(fabsf(dx), fabsf(dy));
    int steps = (int)ceilf(maxd / (m->cell_size * 0.25f));
    if (steps < 1) steps = 1;
    float sx = dx / steps, sy = dy / steps;

    for (int i = 0; i < steps; i++) {
        *x = move_x(m, *x, *y, hx, hy, sx);
        *y = move_y(m, *x, *y, hx, hy, sy);
    }
}
