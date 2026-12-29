#ifndef MAP3D_BSP_H
#define MAP3D_BSP_H

#include <stdint.h>

#define PBSP_MAGIC    0x50534250u   /* 'PBSP' LE */
#define PBSP_VERSION  1u
#define PBSP_TEXTURE_NAME_LEN 32

#define PBSP_CONTENTS_EMPTY 0
#define PBSP_CONTENTS_SOLID 1

#define PBSP_VAR_STR    0
#define PBSP_VAR_FLOAT  1
#define PBSP_VAR_INT    2
#define PBSP_VAR_TEXID  3

#pragma pack(push, 1)

typedef struct {
    float nx, ny, nz, d;
} pbsp_plane_t;

typedef struct {
    uint32_t plane_idx;
    int32_t  front;         /* >=0 nodo, <0 hoja = -(idx+1) */
    int32_t  back;
    float    aabb[6];       /* min xyz, max xyz */
} pbsp_node_t;

typedef struct {
    int32_t  contents;
    uint32_t first_face;
    uint32_t num_faces;
    float    aabb[6];
} pbsp_leaf_t;

typedef struct {
    uint32_t first_tri;
    uint32_t num_tris;
    uint16_t tex_id;
    uint8_t  flags;
    uint8_t  pad0;
    uint16_t onuse_tex_id;      /* 0xFFFF = none */
    uint8_t  onuse_flags;
    uint8_t  pad1[3];
    float    lm_origin[3];
    float    lm_s[3];
    float    lm_t[3];
    uint16_t lm_width;
    uint16_t lm_height;
    uint16_t lm_atlas_x;
    uint16_t lm_atlas_y;
    uint16_t num_vars;
    uint32_t first_var;
} pbsp_face_t;

typedef struct {
    int16_t  x, y, z;           /* pos cuantizada * vert_scale */
    int16_t  u, v;              /* UV base (texels) */
    uint16_t lmu, lmv;          /* UV lightmap (texels del atlas) */
} pbsp_vert_t;

typedef struct {
    uint16_t v[3];
} pbsp_tri_t;

typedef struct {
    uint16_t key_str;
    uint8_t  value_type;
    uint8_t  pad[3];
    uint32_t value;             /* string idx si STR, bits float si FLOAT, int si INT, tex idx si TEXID */
} pbsp_var_t;

typedef struct {
    uint16_t class_str;
    int16_t  pos[3];
    int16_t  angles[3];
    uint16_t num_props;
    uint32_t first_prop;
} pbsp_entity_t;

typedef struct {
    uint16_t key_str;
    uint16_t val_str;
} pbsp_prop_t;

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t num_textures;
    uint32_t num_planes;
    uint32_t num_nodes;
    uint32_t num_leaves;
    uint32_t num_faces;
    uint32_t num_verts;
    uint32_t num_tris;
    uint32_t num_vars;
    uint32_t num_entities;
    uint32_t num_props;
    uint32_t num_strings;
    uint32_t strings_data_len;
    uint32_t lm_width;
    uint32_t lm_height;
    float    vert_scale;        /* ej. 8.0 => int16 = world * 8 */
    uint32_t off_textures;      /* char[num_textures][32] */
    uint32_t off_planes;
    uint32_t off_nodes;
    uint32_t off_leaves;
    uint32_t off_faces;
    uint32_t off_verts;
    uint32_t off_tris;
    uint32_t off_vars;
    uint32_t off_strings;       /* uint32_t[num_strings] offsets en strings_data */
    uint32_t off_strings_data;
    uint32_t off_entities;
    uint32_t off_props;
    uint32_t off_lightmap;      /* uint16_t[lm_w * lm_h] RGB565 */
} pbsp_header_t;

#pragma pack(pop)

#endif