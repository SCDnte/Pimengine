#include "pmap.h"
#include "map3d_bsp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

static char *skip_ws(char *s) { while (*s==' '||*s=='\t') s++; return s; }
static void rtrim(char *s) {
    size_t n = strlen(s);
    while (n && (s[n-1]==' '||s[n-1]=='\t'||s[n-1]=='\r')) s[--n]=0;
}

/* corta token al primer espacio y devuelve puntero al siguiente */
static char *next_tok(char *s, char *out, size_t cap) {
    s = skip_ws(s);
    size_t n = 0;
    while (*s && !isspace((unsigned char)*s) && n + 1 < cap) out[n++] = *s++;
    out[n] = 0;
    return skip_ws(s);
}

static bool flag_parse(const char *name, uint8_t *flags) {
    if (!strcmp(name,"usable"))      *flags |= MAP3D_FLAG_USABLE;
    else if (!strcmp(name,"passable"))   *flags |= MAP3D_FLAG_PASSABLE;
    else if (!strcmp(name,"nodraw"))     *flags |= MAP3D_FLAG_NODRAW;
    else if (!strcmp(name,"trigger"))    *flags |= MAP3D_FLAG_TRIGGER;
    else if (!strcmp(name,"sky"))        *flags |= MAP3D_FLAG_SKY;
    else if (!strcmp(name,"translucent"))*flags |= MAP3D_FLAG_TRANSLUCENT;
    else return false;
    return true;
}

/* parsea "translucent.alpha=0.6" aplicado a una face */
static void apply_var(pmap_face_t *f, const char *key, const char *val) {
    if (!strcmp(key,"translucent.alpha"))     f->translucency = (float)atof(val);
    else if (!strcmp(key,"translucent.rendermode")) f->rendermode = (uint8_t)atoi(val);
    else if (!strcmp(key,"usable.onuse"))     strncpy(f->onuse_tex, val, 63);
    else if (!strcmp(key,"usable.onuse_alpha")) f->onuse_alpha = (float)atof(val);
    else if (!strcmp(key,"usable.onuse_flags")) {
        /* coma-separado */
        char buf[64]; strncpy(buf, val, 63); buf[63]=0;
        char *p = buf, *c;
        while ((c = strchr(p, ','))) { *c = 0; flag_parse(p, &f->onuse_flags); p = c + 1; }
        if (*p) flag_parse(p, &f->onuse_flags);
    }
    else if (!strcmp(key,"trigger.classname")) strncpy(f->trigger_class, val, 63);
    else if (!strcmp(key,"trigger.damage"))    f->trigger_damage = atoi(val);
    else if (!strcmp(key,"trigger.target"))    strncpy(f->trigger_target, val, 63);
}

bool pmap_load(pmap_t *p, const char *path) {
    memset(p, 0, sizeof *p);
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    fseek(fp, 0, SEEK_END); long sz = ftell(fp); fseek(fp, 0, SEEK_SET);
    char *data = malloc((size_t)sz + 1);
    if (!data) { fclose(fp); return false; }
    fread(data, 1, (size_t)sz, fp); data[sz] = 0; fclose(fp);

    /* contenedores dinámicos */
    size_t cap_tex=8, cap_brush=16, cap_face=32, cap_ent=16;
    p->textures   = calloc(cap_tex,   sizeof *p->textures);
    p->brushes    = calloc(cap_brush, sizeof *p->brushes);
    p->faces      = calloc(cap_face,  sizeof *p->faces);
    p->entities   = calloc(cap_ent,   sizeof *p->entities);

    int cur_brush = -1;
    int cur_face  = -1;   /* index dentro del brush actual */

    /* estado del brush actual para los vertices */
    pmap_vec3 *bverts = NULL; size_t bv_cap = 0, bv_n = 0;
    uint32_t  *bfids = NULL;  size_t bf_cap = 0, bf_n = 0;
    uint32_t  *bfidx = NULL;  size_t bfi_cap = 0, bfi_n = 0;  /* índices de caras del brush */

    char *line_save = NULL;
    for (char *ln = strtok_r(data, "\n", &line_save); ln; ln = strtok_r(NULL, "\n", &line_save)) {
        rtrim(ln);
        char *s = skip_ws(ln);
        if (!*s || *s == '#') continue;

        if (!strncmp(s, "PMAP", 4)) continue;

        if (!strncmp(s, "textures", 8)) {
            /* bloque hasta 'endtextures' */
            for (char *l2 = strtok_r(NULL, "\n", &line_save); l2; l2 = strtok_r(NULL, "\n", &line_save)) {
                rtrim(l2); char *t = skip_ws(l2);
                if (!strcmp(t, "endtextures")) break;
                if (!*t || *t == '#') continue;
                if ((size_t)p->num_textures >= cap_tex) {
                    cap_tex *= 2; p->textures = realloc(p->textures, cap_tex * sizeof *p->textures);
                }
                strncpy(p->textures[p->num_textures], t, 63);
                p->textures[p->num_textures][63] = 0;
                p->num_textures++;
            }
            continue;
        }

        char tok[64]; char *rest = next_tok(s, tok, sizeof tok);

        if (!strcmp(tok, "brush")) {
            /* cerrar brush anterior */
            if (cur_brush >= 0) {
                pmap_brush_t *b = &p->brushes[cur_brush];
                b->verts = malloc(bv_n * sizeof *b->verts);
                memcpy(b->verts, bverts, bv_n * sizeof *b->verts);
                b->num_verts = (uint32_t)bv_n;
                b->face_ids = malloc(bfi_n * sizeof *b->face_ids);
                memcpy(b->face_ids, bfidx, bfi_n * sizeof *b->face_ids);
                b->num_faces = (uint32_t)bfi_n;
                bv_n = bf_n = bfi_n = 0;
            }
            if ((size_t)p->num_brushes >= cap_brush) {
                cap_brush *= 2; p->brushes = realloc(p->brushes, cap_brush * sizeof *p->brushes);
            }
            cur_brush = p->num_brushes++;
            memset(&p->brushes[cur_brush], 0, sizeof p->brushes[cur_brush]);
            continue;
        }

        if (cur_brush < 0) { /* fuera de brush, solo entidades */ }

        if (!strcmp(tok, "v")) {
            float x, y, z;
            if (sscanf(rest, "%f %f %f", &x, &y, &z) == 3) {
                if (bv_n >= bv_cap) { bv_cap = bv_cap? bv_cap*2 : 16; bverts = realloc(bverts, bv_cap * sizeof *bverts); }
                bverts[bv_n++] = (pmap_vec3){x, y, z};
            }
            continue;
        }

        if (!strcmp(tok, "face")) {
            /* face i0 i1 i2 [i3...] tex=... [flags=...] [var.x=y] */
            /* parsear índices hasta el primer token con '=' */
            pmap_face_t f = {0};
            f.translucency = 0.5f;
            f.rendermode = MAP3D_RM_TEXTURE;
            f.onuse_alpha = 1.0f;

            uint32_t *idxs = NULL; size_t ni_cap = 0, ni_n = 0;
            char *q = rest;
            for (;;) {
                q = skip_ws(q);
                if (!*q) break;
                char *sp = q; while (*sp && !isspace((unsigned char)*sp)) sp++;
                if (*q == '=' || memchr(q, '=', sp - q)) break;  /* empiezan los key=val */
                if (ni_n >= ni_cap) { ni_cap = ni_cap? ni_cap*2 : 8; idxs = realloc(idxs, ni_cap * sizeof *idxs); }
                idxs[ni_n++] = (uint32_t)atoi(q);
                q = sp;
            }
            /* key=val tokens */
            for (;;) {
                q = skip_ws(q);
                if (!*q) break;
                char *sp = q; while (*sp && !isspace((unsigned char)*sp)) sp++;
                size_t tlen = (size_t)(sp - q);
                if (tlen > 0) {
                    char kv[128]; if (tlen >= sizeof kv) tlen = sizeof kv - 1;
                    memcpy(kv, q, tlen); kv[tlen] = 0;
                    char *eq = strchr(kv, '=');
                    if (eq) {
                        *eq = 0;
                        const char *k = kv, *v = eq + 1;
                        if (!strcmp(k,"tex")) strncpy(f.tex, v, 63);
                        else if (!strcmp(k,"flags")) {
                            char buf[64]; strncpy(buf, v, 63); buf[63]=0;
                            char *pp = buf, *c;
                            while ((c = strchr(pp, ','))) { *c = 0; flag_parse(pp, &f.flags); pp = c + 1; }
                            if (*pp) flag_parse(pp, &f.flags);
                        }
                        else if (!strncmp(k,"var.",4)) apply_var(&f, k + 4, v);
                    }
                }
                q = sp;
            }

            f.idx = idxs;
            f.n = (uint32_t)ni_n;

            /* registrar la face en el array global y en el brush actual */
            if ((size_t)p->num_faces >= cap_face) {
                cap_face *= 2; p->faces = realloc(p->faces, cap_face * sizeof *p->faces);
            }
            uint32_t fgid = (uint32_t)p->num_faces++;
            p->faces[fgid] = f;
            if (bfi_n >= bfi_cap) { bfi_cap = bfi_cap? bfi_cap*2 : 8; bfidx = realloc(bfidx, bfi_cap * sizeof *bfidx); }
            bfidx[bfi_n++] = fgid;
            continue;
        }

        if (!strcmp(tok, "entity")) {
            pmap_entity_t e = {0};
            char cls[64]; rest = next_tok(rest, cls, sizeof cls);
            strncpy(e.class, cls, 63);
            size_t pk_cap = 4;
            e.keys = calloc(pk_cap, sizeof *e.keys);
            e.vals = calloc(pk_cap, sizeof *e.vals);
            e.num_props = 0;
            char *q = rest;
            for (;;) {
                q = skip_ws(q);
                if (!*q) break;
                char *sp = q; while (*sp && !isspace((unsigned char)*sp)) sp++;
                char kv[256]; size_t tl = (size_t)(sp - q);
                if (tl >= sizeof kv) tl = sizeof kv - 1;
                memcpy(kv, q, tl); kv[tl] = 0;
                char *eq = strchr(kv, '=');
                if (eq) {
                    *eq = 0;
                    if (!strcmp(kv, "pos")) {
                        sscanf(eq + 1, "%f,%f,%f", &e.pos[0], &e.pos[1], &e.pos[2]);
                    } else if (!strcmp(kv, "angles")) {
                        sscanf(eq + 1, "%f,%f,%f", &e.angles[0], &e.angles[1], &e.angles[2]);
                    } else {
                        if ((size_t)e.num_props >= pk_cap) {
                            pk_cap *= 2;
                            e.keys = realloc(e.keys, pk_cap * sizeof *e.keys);
                            e.vals = realloc(e.vals, pk_cap * sizeof *e.vals);
                        }
                        strncpy(e.keys[e.num_props], kv, 63);
                        strncpy(e.vals[e.num_props], eq + 1, 127);
                        e.num_props++;
                    }
                }
                q = sp;
            }
            if ((size_t)p->num_entities >= cap_ent) {
                cap_ent *= 2; p->entities = realloc(p->entities, cap_ent * sizeof *p->entities);
            }
            p->entities[p->num_entities++] = e;
            /* worldspawn: capturar skybox si viene */
            if (!strcmp(e.class, "worldspawn")) {
                for (int i = 0; i < e.num_props; i++)
                    if (!strcmp(e.keys[i], "skybox"))
                        strncpy(p->skybox, e.vals[i], 63);
            }
            continue;
        }
    }

    /* cerrar último brush */
    if (cur_brush >= 0) {
        pmap_brush_t *b = &p->brushes[cur_brush];
        b->verts = malloc(bv_n * sizeof *b->verts);
        memcpy(b->verts, bverts, bv_n * sizeof *b->verts);
        b->num_verts = (uint32_t)bv_n;
        b->face_ids = malloc(bfi_n * sizeof *b->face_ids);
        memcpy(b->face_ids, bfidx, bfi_n * sizeof *b->face_ids);
        b->num_faces = (uint32_t)bfi_n;
    }
    free(bverts); free(bfidx); free(data);
    return true;
}

void pmap_free(pmap_t *p) {
    for (int i = 0; i < p->num_brushes; i++) {
        free(p->brushes[i].verts);
        free(p->brushes[i].face_ids);
    }
    for (int i = 0; i < p->num_faces; i++) free(p->faces[i].idx);
    for (int i = 0; i < p->num_entities; i++) {
        free(p->entities[i].keys);
        free(p->entities[i].vals);
    }
    free(p->textures); free(p->brushes); free(p->faces); free(p->entities);
    memset(p, 0, sizeof *p);
}

/* Validación de convexidad: cada cara del brush define un plano;
   todos los vértices del brush deben estar del lado "interior" o sobre el plano.
   Se usa el centroide para decidir el lado interior. */
bool pmap_validate(const pmap_t *p, char *err, size_t errcap) {
    for (int bi = 0; bi < p->num_brushes; bi++) {
        const pmap_brush_t *b = &p->brushes[bi];
        if (b->num_verts < 4 || b->num_faces < 4) {
            snprintf(err, errcap, "brush %d: <4 verts o <4 caras", bi);
            return false;
        }
        /* centroide */
        float cx=0, cy=0, cz=0;
        for (uint32_t i = 0; i < b->num_verts; i++) {
            cx += b->verts[i].x; cy += b->verts[i].y; cz += b->verts[i].z;
        }
        cx /= b->num_verts; cy /= b->num_verts; cz /= b->num_verts;

        for (uint32_t fi = 0; fi < b->num_faces; fi++) {
            const pmap_face_t *f = &p->faces[b->face_ids[fi]];
            if (f->n < 3) { snprintf(err, errcap, "brush %d face %u: <3 índices", bi, fi); return false; }
            /* normal via producto cruz de los 3 primeros */
            const pmap_vec3 *v0 = &b->verts[f->idx[0]];
            const pmap_vec3 *v1 = &b->verts[f->idx[1]];
            const pmap_vec3 *v2 = &b->verts[f->idx[2]];
            float e1[3] = { v1->x-v0->x, v1->y-v0->y, v1->z-v0->z };
            float e2[3] = { v2->x-v0->x, v2->y-v0->y, v2->z-v0->z };
            float n[3] = { e1[1]*e2[2]-e1[2]*e2[1], e1[2]*e2[0]-e1[0]*e2[2], e1[0]*e2[1]-e1[1]*e2[0] };
            float nl = sqrtf(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
            if (nl < 1e-5f) { snprintf(err, errcap, "brush %d face %u: degenerada", bi, fi); return false; }
            n[0]/=nl; n[1]/=nl; n[2]/=nl;
            float d = -(n[0]*v0->x + n[1]*v0->y + n[2]*v0->z);

            /* decidir signo interior con el centroide */
            float sc = n[0]*cx + n[1]*cy + n[2]*cz + d;
            float sign = (sc > 0.0f) ? 1.0f : -1.0f;

            /* todos los vértices del brush deben estar del mismo lado que el centroide (o encima) */
            for (uint32_t vi = 0; vi < b->num_verts; vi++) {
                const pmap_vec3 *v = &b->verts[vi];
                float sd = (n[0]*v->x + n[1]*v->y + n[2]*v->z + d) * sign;
                if (sd < -1e-3f) {
                    snprintf(err, errcap, "brush %d: no convexo (vert %u fuera de plano face %u)", bi, vi, fi);
                    return false;
                }
            }
        }
    }
    return true;
}