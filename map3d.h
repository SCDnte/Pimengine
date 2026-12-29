#ifndef MAP3D_H
#define MAP3D_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define MAP3D_MAX_NAME 32

/* Flags de cara (bitmask, combinables) */
#define MAP3D_FLAG_USABLE       (1u << 0)
#define MAP3D_FLAG_PASSABLE     (1u << 1)
#define MAP3D_FLAG_NODRAW       (1u << 2)
#define MAP3D_FLAG_TRIGGER      (1u << 3)
#define MAP3D_FLAG_SKY          (1u << 4)
#define MAP3D_FLAG_TRANSLUCENT  (1u << 5)

/* Modos de render para translucent */
#define MAP3D_RM_TEXTURE        2
#define MAP3D_RM_SOLID          4
#define MAP3D_RM_ADDITIVE       5

typedef struct map3d_s map3d_t;

typedef struct {
    int      face_idx;
    float    point[3];
    float    normal[3];
    uint16_t tex_id;
    uint8_t  flags;
    float    dist;
} map3d_hit;

typedef struct {
    const char *class_name;
    float      pos[3];
    float      angles[3];
    uint16_t   num_props;
    uint32_t   first_prop;   /* índice interno, usar map3d_entity_prop() */
} map3d_entity;

typedef bool (*map3d_can_use_fn)(const map3d_t *m, const map3d_hit *hit);
typedef void (*map3d_use_fn)(map3d_t *m, const map3d_hit *hit, uint16_t new_tex_id);

/* --- Ciclo de vida --- */
bool  map3d_load(map3d_t *m, const char *bsp_path);
void  map3d_free(map3d_t *m);

/* --- Render --- */
void  map3d_draw(map3d_t *m, const float cam_pos[3], const float cam_dir[3],
                 float fov, float aspect);

/* --- Colisión / queries --- */
bool  map3d_raycast(const map3d_t *m, const float origin[3], const float dir[3],
                    float reach, map3d_hit *out);
bool  map3d_point_in_solid(const map3d_t *m, const float pos[3]);
bool  map3d_use_ahead(map3d_t *m, const float origin[3], const float dir[3],
                      float reach, map3d_hit *out);

/* --- Hooks (equivalen a map_set_can_use_hook / map_set_use_hook actuales) --- */
void  map3d_set_can_use_hook(map3d_t *m, map3d_can_use_fn fn);
void  map3d_set_use_hook(map3d_t *m, map3d_use_fn fn);

/* --- Entidades --- */
int   map3d_entity_count(const map3d_t *m);
bool  map3d_entity_get(const map3d_t *m, int idx, map3d_entity *out);
bool  map3d_entity_prop(const map3d_t *m, const map3d_entity *e, int idx,
                        const char **key, const char **val);

/* --- Texturas (el motor precarga solo estas) --- */
int         map3d_texture_count(const map3d_t *m);
const char *map3d_texture_name(const map3d_t *m, int idx);

/* --- Variables por cara (translucency, onuse, trigger, etc.) --- */
int   map3d_face_var_count(const map3d_t *m, int face_idx);
bool  map3d_face_var_str(const map3d_t *m, int face_idx, int var_idx,
                         const char **key, const char **val);
bool  map3d_face_var_float(const map3d_t *m, int face_idx, int var_idx,
                           const char **key, float *val);
bool  map3d_face_var_int(const map3d_t *m, int face_idx, int var_idx,
                         const char **key, int *val);
float map3d_face_var_float_by_key(const map3d_t *m, int face_idx,
                                  const char *key, float def);

/* --- Worldspawn --- */
bool  map3d_get_skybox(const map3d_t *m, char *out, size_t cap);

#endif