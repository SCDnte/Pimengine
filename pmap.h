#ifndef PMAP_H
#define PMAP_H

#include <stdint.h>
#include <stdbool.h>

typedef struct { float x, y, z; } pmap_vec3;

typedef struct {
    uint32_t *idx;       /* índices locales al brush (0..num_verts-1) */
    uint32_t  n;
    char      tex[64];
    uint8_t   flags;
    /* vars parseadas a campos tipados */
    float     translucency;      /* alpha 0..1, default 0.5 */
    uint8_t   rendermode;        /* default MAP3D_RM_TEXTURE */
    char      onuse_tex[64];
    float     onuse_alpha;
    uint8_t   onuse_flags;
    char      trigger_class[64];
    int       trigger_damage;
    char      trigger_target[64];
} pmap_face_t;

typedef struct {
    pmap_vec3    *verts;
    uint32_t      num_verts;
    uint32_t     *face_ids;      /* índices globales en pmap.faces[] */
    uint32_t      num_faces;
} pmap_brush_t;

typedef struct {
    char    class[64];
    float   pos[3];
    float   angles[3];
    char  (*keys)[64];
    char  (*vals)[128];
    int     num_props;
} pmap_entity_t;

typedef struct {
    char         (*textures)[64];
    int            num_textures;
    pmap_brush_t  *brushes;
    int            num_brushes;
    pmap_face_t   *faces;
    int            num_faces;
    pmap_entity_t *entities;
    int            num_entities;
    char           skybox[64];
} pmap_t;

bool pmap_load(pmap_t *p, const char *path);
void pmap_free(pmap_t *p);

/* Validación: cada brush debe ser un hull convexo cerrado */
bool pmap_validate(const pmap_t *p, char *err, size_t errcap);

#endif