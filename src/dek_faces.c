/* ============================================================
   DEK-FACES — rasterizador por vertices y caras.

   Cada vertice guarda dos cosas que lo enlazan con la malla:
     - `caras[]`  : que caras lo usan
     - `ady[]`    : que otros vertices comparten cara con el
   Asi la malla sabe donde coser y donde dejar un borde abierto.

   Las caras son cuadrilateros con textura y normal. Se proyectan con
   perspectiva real (division por profundidad) y se rasterizan como dos
   triangulos con coordenadas baricentricas e interpolacion de 1/w, que
   es lo que evita el efecto "textura torcida" del modo afin.

   El zbuffer es float y guarda distancia de camara: la oclusion es por
   pixel, no por columna como en el raycaster.
   ============================================================ */
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#include "dek.h"

#define DEK_MAXV      60000
#define DEK_MAXF      50000
#define DEK_MAXCELL   (DEK_MAP_W * DEK_MAP_H)
/* Banda de guarda en pantalla, en px. Se anaden coordenadas de recorte muy
   lejos del origen; sin acotarlas, un float pierde precision y un triangulo
   enorme puede acabar pintando 0 pixeles. MEDIDO: con y sin este clamp el
   barrido de 9360 frames da exactamente lo mismo (media 1 px, peor 47), asi
   que NO era la causa de los huecos; se queda como defensa barata. */
#define GUARDA      16384.0f
#define DEK_CERCA     0.08f
#define ESCALON      0.30f
#define ALTO_PARED   1.55f

typedef struct {
    float x, y, z;
    unsigned char caras[4];
    unsigned char ncaras;
    unsigned char ady[6];
    unsigned char nady;
} dek_vert_t;

typedef struct {
    int   v[4];
    int   nv;
    int   tex;
    int   ramp;
    float u[4], vv[4];
    float nx, ny;          /* normal en planta, para el sombreado */
    int   piso;            /* suelo o techo: no tapa sprites */
    int   dos_caras;
} dek_face_t;

typedef struct {
    int nv, nf;
    dek_vert_t v[DEK_MAXV];
    dek_face_t f[DEK_MAXF];
} dek_mesh_t;

static dek_mesh_t g_malla;
static float     g_zbuf[DEK_W * DEK_H];
static float     g_zpar[DEK_W * DEK_H];   /* solo paredes: oclusion de sprites */
static int       g_malla_sucia = 1;
static int       g_caras_dibujadas;

/* Filtrado bilineal opcional. Apagado = "pixel art" de los 90 (un texel por
   pixel). Encendido = lo que trajeron los aceleradores de 1996-97 (VQuake,
   GLQuake): promedio de los 4 texeles mas cercanos. Cuesta 3 sumas y 3
   productos por canal y pixel, igual que el lerp de las tarjetas fijas de
   la epoca. Conmutable con --bilineal para poder medirlo a los dos lados. */
int g_bilineal = 1;
int g_mipmaps  = 1;    /* 0 = sin mipmaps, para medir la diferencia */

/* Camara del frame en curso: la necesitan los modelos 3D para proyectarse
   con exactamente la misma transformacion que las caras del mundo. */
static float g_cam[6];   /* px, py, pz, ux, uy, pitch_r */

/* Vertices del modelo ya transformados a mundo. Tabla APARTE: escribir en
   g_malla.v corrompia los vertices del nivel (los indices se solapan). */
static dek_vert_t g_mv[DEK_MODELO_MAXV];

/* indice celda -> caras. Sin esto se recorren las 1094 caras cada frame;
   con el, solo las de las celdas que caen dentro del campo de vision. */
#define DEK_MAXCARA_CELDA 6
int g_caras_perdidas;
int g_desc[5];   /* 0 celda, 1 orientacion, 2 detras, 3 recorte, 4 dibujada */
   /* caras que no caben en el indice de celda (0 = bien) */
static short g_cel_cara[DEK_MAXCELL][DEK_MAXCARA_CELDA];
static unsigned char g_cel_num[DEK_MAXCELL];
static float g_cel_x0[DEK_MAXCELL], g_cel_x1[DEK_MAXCELL];
static float g_cel_y0[DEK_MAXCELL], g_cel_y1[DEK_MAXCELL];

/* diagnostico: cuantas caras tiene una celda y de que tipos son */
int dek_caras_celda(int cx, int cy, int *tex, int *n)
{
    int cel = cy * DEK_MAP_W + cx, k, num = g_cel_num[cel];
    if (n) *n = num;
    for (k = 0; k < num && k < DEK_MAXCARA_CELDA && tex; k++)
        tex[k] = g_malla.f[g_cel_cara[cel][k]].tex;
    return num;
}

/* --- lo que el motor presta al rasterizador --- */
extern int  dek_piso(int cx, int cy);
extern int  dek_techo(int cx, int cy);
extern int  dek_solido(int cx, int cy);
extern int  dek_es_puerta(int cx, int cy);
extern const unsigned char *dek_textura(int id);
extern unsigned char *dek_framebuffer(void);


/* ============================================================
   construccion de la malla
   ============================================================ */

static int dek_vertice(dek_mesh_t *m, float x, float y, float z)
{
    int i;
    if (m->nv >= DEK_MAXV) return -1;
    /* el vertice es unico por posicion: si ya existe se reutiliza, y asi las
       caras vecinas comparten indice en vez de duplicar geometria */
    for (i = 0; i < m->nv; i++) {
        if (m->v[i].x == x && m->v[i].y == y && m->v[i].z == z) return i;
    }
    memset(&m->v[m->nv], 0, sizeof(dek_vert_t));
    m->v[m->nv].x = x; m->v[m->nv].y = y; m->v[m->nv].z = z;
    return m->nv++;
}

static int g_celda_actual = -1;

static void dek_cara(dek_mesh_t *m, int a, int b, int c, int d,
                    int tex, int ramp, float nx, float ny, int dos_caras)
{
    dek_face_t *f;
    int idx[4], k;
    if (m->nf >= DEK_MAXF) return;
    idx[0] = a; idx[1] = b; idx[2] = c; idx[3] = d;
    f = &m->f[m->nf];
    memset(f, 0, sizeof(*f));
    f->nv = (d >= 0) ? 4 : 3;
    for (k = 0; k < f->nv; k++) {
        dek_vert_t *vv;
        if (idx[k] < 0) return;
        f->v[k] = idx[k];
        vv = &m->v[idx[k]];
        if (vv->ncaras < 4) vv->caras[vv->ncaras++] = (unsigned char)(m->nf & 255);
    }
    /* conectividad vertice-vertice: los de esta cara se conocen entre si */
    for (k = 0; k < f->nv; k++) {
        int j;
        for (j = 0; j < f->nv; j++) {
            dek_vert_t *vv;
            int q, ya = 0;
            if (j == k) continue;
            vv = &m->v[f->v[k]];
            for (q = 0; q < vv->nady; q++) if (vv->ady[q] == f->v[j]) { ya = 1; break; }
            if (!ya && vv->nady < 6) vv->ady[vv->nady++] = (unsigned char)(f->v[j] & 255);
        }
    }
    f->tex = tex; f->ramp = ramp;
    f->nx = nx; f->ny = ny;
    f->piso = (nx == 0.0f && ny == 0.0f);
    f->dos_caras = dos_caras;
    f->u[0] = 0; f->vv[0] = 0;
    f->u[1] = 1; f->vv[1] = 0;
    f->u[2] = 1; f->vv[2] = 1;
    f->u[3] = 0; f->vv[3] = 1;
    /* apuntar la cara en el indice de su celda */
    if (g_celda_actual >= 0) {
        if (g_cel_num[g_celda_actual] < DEK_MAXCARA_CELDA)
            g_cel_cara[g_celda_actual][g_cel_num[g_celda_actual]++] = (short)m->nf;
        else
            g_caras_perdidas++;   /* ojo: la cara existe pero nunca se dibuja */
    }
    m->nf++;
}

/* muro: solo las caras que dan a una celda abierta (las interiores no se ven) */
/* color de una cara de pared: manda el material de la celda solida; si esa
   celda no declara material, se usa el de la celda abierta (asi los niveles
   viejos, que solo ponian un material, siguen pintandose bien) */
static int ramp_pared(int cx, int cy, int nx, int ny)
{
    int m = dek_mat_pared(nx, ny);
    if (m <= 0) m = dek_mat_pared(cx, cy);
    return dek_ramp_material(m);
}

static void dek_muro(dek_mesh_t *m, int cx, int cy)
{
    static const int dx[4] = { 0, 0, -1, 1 };
    static const int dy[4] = { -1, 1, 0, 0 };
    float x0 = (float)cx, x1 = x0 + 1.0f, y0 = (float)cy, y1 = y0 + 1.0f;
    int puerta = dek_es_puerta(cx, cy);
    int k;

    for (k = 0; k < 4; k++) {
        int nx = cx + dx[k], ny = cy + dy[k];
        int zb, a, b, c, d;
        float z0, z1;
        if (dek_solido(nx, ny)) continue;
        zb = dek_piso(nx, ny);
        z0 = zb * ESCALON;
        /* La pared cubre de SU suelo al techo MAS ALTO de los dos lados.
           Antes usaba solo el techo propio: junto a una columna de techo
           alto quedaba una franja sin geometria (el cielo negro). */
        z1 = ALTO_PARED + (dek_techo(cx, cy) > dek_techo(nx, ny)
                           ? dek_techo(cx, cy) : dek_techo(nx, ny)) * ESCALON;
        if (k == 0) {
            a = dek_vertice(m, x0, y0, z0); b = dek_vertice(m, x1, y0, z0);
            c = dek_vertice(m, x1, y0, z1); d = dek_vertice(m, x0, y0, z1);
        } else if (k == 1) {
            a = dek_vertice(m, x1, y1, z0); b = dek_vertice(m, x0, y1, z0);
            c = dek_vertice(m, x0, y1, z1); d = dek_vertice(m, x1, y1, z1);
        } else if (k == 2) {
            a = dek_vertice(m, x0, y1, z0); b = dek_vertice(m, x0, y0, z0);
            c = dek_vertice(m, x0, y0, z1); d = dek_vertice(m, x0, y1, z1);
        } else {
            a = dek_vertice(m, x1, y0, z0); b = dek_vertice(m, x1, y1, z0);
            c = dek_vertice(m, x1, y1, z1); d = dek_vertice(m, x1, y0, z1);
        }
        dek_cara(m, a, b, c, d, puerta ? 2 : 3,
                puerta ? RAMP_AMBER : ramp_pared(cx, cy, nx, ny),
                (float)dx[k], (float)dy[k], 1);
    }
}

/* celda transitable: suelo, techo y las contrahuellas que la cierran.
   Se emiten escalones de SUELO (el vecino esta mas bajo) y de TECHO (el
   vecino esta mas alto). Sin los de techo, mirar hacia arriba en una zona
   con techos a distinta altura dejaba huecos negros enormes. */
static void dek_abierta(dek_mesh_t *m, int cx, int cy)
{
    static const int dx[4] = { 0, 0, -1, 1 };
    static const int dy[4] = { -1, 1, 0, 0 };
    float x0 = (float)cx, x1 = x0 + 1.0f, y0 = (float)cy, y1 = y0 + 1.0f;
    int zp = dek_piso(cx, cy), zt = dek_techo(cx, cy);
    float fz = zp * ESCALON;
    float cz = ALTO_PARED + zt * ESCALON;
    int a, b, c, d, k;

    /* suelo */
    a = dek_vertice(m, x0, y1, fz); b = dek_vertice(m, x1, y1, fz);
    c = dek_vertice(m, x1, y0, fz); d = dek_vertice(m, x0, y0, fz);
    dek_cara(m, a, b, c, d, 0,
             (zp < 0) ? RAMP_DARK : dek_ramp_material(dek_mat_piso(cx, cy)), 0, 0, 1);

    /* techo */
    a = dek_vertice(m, x0, y0, cz); b = dek_vertice(m, x1, y0, cz);
    c = dek_vertice(m, x1, y1, cz); d = dek_vertice(m, x0, y1, cz);
    dek_cara(m, a, b, c, d, 1, dek_ramp_material(dek_mat_techo(cx, cy)), 0, 0, 1);

    for (k = 0; k < 4; k++) {
        int nx = cx + dx[k], ny = cy + dy[k];
        int zn, ztn;
        float zz0, zz1;
        if (dek_solido(nx, ny)) continue;
        zn = dek_piso(nx, ny);
        ztn = dek_techo(nx, ny);

        /* --- contrahuella de SUELO: el vecino esta mas bajo --- */
        if (zn < zp) {
            zz0 = zn * ESCALON; zz1 = fz;
            if (k == 0) {
                a = dek_vertice(m, x0, y0, zz0); b = dek_vertice(m, x1, y0, zz0);
                c = dek_vertice(m, x1, y0, zz1); d = dek_vertice(m, x0, y0, zz1);
            } else if (k == 1) {
                a = dek_vertice(m, x1, y1, zz0); b = dek_vertice(m, x0, y1, zz0);
                c = dek_vertice(m, x0, y1, zz1); d = dek_vertice(m, x1, y1, zz1);
            } else if (k == 2) {
                a = dek_vertice(m, x0, y1, zz0); b = dek_vertice(m, x0, y0, zz0);
                c = dek_vertice(m, x0, y0, zz1); d = dek_vertice(m, x0, y1, zz1);
            } else {
                a = dek_vertice(m, x1, y0, zz0); b = dek_vertice(m, x1, y1, zz0);
                c = dek_vertice(m, x1, y1, zz1); d = dek_vertice(m, x1, y0, zz1);
            }
            dek_cara(m, a, b, c, d, 3,
                     ramp_pared(cx, cy, nx, ny),
                     (float)dx[k], (float)dy[k], 1);
        }

        /* --- contrahuella de TECHO: el vecino esta mas alto --- */
        if (ztn > zt) {
            float zt_otro = ALTO_PARED + zn * 0 + ztn * ESCALON;
            zz0 = cz; zz1 = zt_otro;
            if (k == 0) {
                a = dek_vertice(m, x0, y0, zz0); b = dek_vertice(m, x1, y0, zz0);
                c = dek_vertice(m, x1, y0, zz1); d = dek_vertice(m, x0, y0, zz1);
            } else if (k == 1) {
                a = dek_vertice(m, x1, y1, zz0); b = dek_vertice(m, x0, y1, zz0);
                c = dek_vertice(m, x0, y1, zz1); d = dek_vertice(m, x1, y1, zz1);
            } else if (k == 2) {
                a = dek_vertice(m, x0, y1, zz0); b = dek_vertice(m, x0, y0, zz0);
                c = dek_vertice(m, x0, y0, zz1); d = dek_vertice(m, x0, y1, zz1);
            } else {
                a = dek_vertice(m, x1, y0, zz0); b = dek_vertice(m, x1, y1, zz0);
                c = dek_vertice(m, x1, y1, zz1); d = dek_vertice(m, x1, y0, zz1);
            }
            dek_cara(m, a, b, c, d, 1,
                     dek_ramp_material(dek_mat_techo(cx, cy)),
                     (float)dx[k], (float)dy[k], 1);
        }
    }
}

void dek_malla_sucia(void) { g_malla_sucia = 1; }

void dek_malla_construye(void)
{
    int cx, cy;
    g_malla.nv = g_malla.nf = 0;
    g_caras_perdidas = 0;
    for (cy = 0; cy < DEK_MAP_H; cy++) {
        for (cx = 0; cx < DEK_MAP_W; cx++) {
            int cel = cy * DEK_MAP_W + cx;
            g_celda_actual = cel;
            g_cel_num[cel] = 0;
            if (dek_solido(cx, cy)) dek_muro(&g_malla, cx, cy);
            else dek_abierta(&g_malla, cx, cy);
            g_cel_x0[cel] = (float)cx; g_cel_x1[cel] = (float)cx + 1.0f;
            g_cel_y0[cel] = (float)cy; g_cel_y1[cel] = (float)cy + 2.0f;
            g_celda_actual = -1;
        }
    }
    g_malla_sucia = 0;
}

int dek_vertices(void) { return g_malla.nv; }
int dek_caras(void)    { return g_malla.nf; }

/* cuantas caras comparten un vertice: mide si la malla esta cosida */
int dek_grado(int i)
{
    return (i >= 0 && i < g_malla.nv) ? g_malla.v[i].ncaras : 0;
}

/* ============================================================
   rasterizado
   ============================================================ */

typedef struct {
    float sx, sy;            /* posicion en pantalla */
    float invw, uw, vw, w;   /* interpolacion perspectiva */
    float vista, w0, h0;     /* coordenadas de camara sin inclinar */
    float u, vv;             /* uv sin dividir por w */
    float luzv;              /* luz en el vertice, se interpola */
    float pp;                /* profundidad tras inclinar, para el recorte */
} dek_pv_t;

/* Proyecta un triangulo de la cara y lo rasteriza. Devuelve los pixeles
   pintados (util para el banco de pruebas). */
/* promedio bilineal de 4 texeles. La rejilla es potencia de 2, asi que la
   mascara & (N-1) hace de envolvente sin comprobar bordes. */
static int dek_texel_bilin(const unsigned char (*t)[DEK_TEX_W], float u, float v)
{
    float fx = u * (float)DEK_TEX_W - 0.5f;
    float fy = v * (float)DEK_TEX_H - 0.5f;
    int   x0 = (int)fx, y0 = (int)fy;
    float ax = fx - (float)x0, ay = fy - (float)y0;
    int   x1 = x0 + 1, y1 = y0 + 1;
    int   wx, wy, arriba, abajo;
    x0 &= (DEK_TEX_W - 1); x1 &= (DEK_TEX_W - 1);
    y0 &= (DEK_TEX_H - 1); y1 &= (DEK_TEX_H - 1);
    /* interpolacion con enteros de 8 bits: (a*(256-w) + b*w) >> 8 */
    wx = (int)(ax * 256.0f); wy = (int)(ay * 256.0f);
    arriba = (t[y0][x0] * (256 - wx) + t[y0][x1] * wx) >> 8;
    abajo  = (t[y1][x0] * (256 - wx) + t[y1][x1] * wx) >> 8;
    return (arriba * (256 - wy) + abajo * wy) >> 8;
}

/* --- mipmaps ------------------------------------------------------------
   El suelo visto en fuga junta 8 o 10 texeles en un solo pixel. Muestrear
   uno solo de ellos no es "nitido", es ruido: aparecen puntitos, lineas
   cortadas y parpadeo al mover. La solucion de 1996 (Quake) y la de
   cualquier GPU desde entonces es tener la textura pre-promediada en
   mitades sucesivas y elegir el nivel segun cuanto se encoge la textura en
   pantalla. Aqui se precalculan los 8 niveles al arrancar (2x128x128 a
   1x1, 43 KB) y se elige con la derivada de u,v respecto a la pantalla. */
#define DEK_NMIP 8
static unsigned char g_mip[DEK_NTEX][DEK_NMIP][DEK_TEX_H * DEK_TEX_W];
static int g_mip_listo = 0;

void dek_mipmaps_construye(void)
{
    int id, n, x, y;
    for (id = 0; id < DEK_NTEX; id++) {
        const unsigned char *t = dek_textura(id);
        memcpy(g_mip[id][0], t, (size_t)DEK_TEX_W * DEK_TEX_H);
        for (n = 1; n < DEK_NMIP; n++) {
            int lado = DEK_TEX_W >> n, ant = lado << 1;
            const unsigned char *pa = g_mip[id][n - 1];
            unsigned char *pb = g_mip[id][n];
            for (y = 0; y < lado; y++)
                for (x = 0; x < lado; x++) {
                    int a = pa[(y * 2) * ant + x * 2];
                    int b = pa[(y * 2) * ant + x * 2 + 1];
                    int cc = pa[(y * 2 + 1) * ant + x * 2];
                    int d = pa[(y * 2 + 1) * ant + x * 2 + 1];
                    pb[y * lado + x] = (unsigned char)((a + b + cc + d) >> 2);
                }
        }
    }
    g_mip_listo = 1;
}

/* promedio de los 4 texeles mas cercanos de un nivel concreto */
static int dek_texel_nivel(int id, int n, float u, float v)
{
    int lado = DEK_TEX_W >> n, mask = lado - 1;
    const unsigned char *t = g_mip[id][n];
    float fx = u * (float)lado - 0.5f;
    float fy = v * (float)lado - 0.5f;
    int x0 = (int)fx, y0 = (int)fy;
    int wx = (int)((fx - (float)x0) * 256.0f);
    int wy = (int)((fy - (float)y0) * 256.0f);
    int x1 = (x0 + 1) & mask, y1 = (y0 + 1) & mask;
    int arriba, abajo;
    x0 &= mask; y0 &= mask;
    arriba = (t[y0 * lado + x0] * (256 - wx) + t[y0 * lado + x1] * wx) >> 8;
    abajo  = (t[y1 * lado + x0] * (256 - wx) + t[y1 * lado + x1] * wx) >> 8;
    return (arriba * (256 - wy) + abajo * wy) >> 8;
}

static int dek_triangulo(const dek_pv_t *a, const dek_pv_t *b, const dek_pv_t *c,
                        int tex, int ramp, int dos_caras, int es_piso)
{
    float area = (b->sx - a->sx) * (c->sy - a->sy) - (b->sy - a->sy) * (c->sx - a->sx);
    int x0, x1, y0, y1, x, y, pintados = 0;
    const unsigned char (*t)[DEK_TEX_W];
    unsigned char *fb;
    float ia;
    int mip = 0;

    if (fabsf(area) < 0.0001f) return 0;
    if (!dos_caras && area > 0) return 0;      /* cara de espaldas */
    ia = 1.0f / area;

    x0 = (int)(fminf(a->sx, fminf(b->sx, c->sx)));
    x1 = (int)(fmaxf(a->sx, fmaxf(b->sx, c->sx))) + 1;
    y0 = (int)(fminf(a->sy, fminf(b->sy, c->sy)));
    y1 = (int)(fmaxf(a->sy, fmaxf(b->sy, c->sy))) + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > DEK_W) x1 = DEK_W;
    if (y1 > DEK_H) y1 = DEK_H;
    if (x1 <= x0 || y1 <= y0) return 0;

    t = (const unsigned char (*)[DEK_TEX_W])dek_textura(tex);
    fb = dek_framebuffer();
    /* cuantas veces se encoge la textura por pixel de pantalla: se estima
       con el area del triangulo en texeles partida por su area en pixeles.
       Es el criterio clasico (equivale a la derivada de u,v) pero sale casi
       gratis: dos divisiones por triangulo, no por pixel. */
    if (g_mip_listo && g_mipmaps) {
        float area_tex = (float)((b->u - a->u) * (c->vv - a->vv) - (b->vv - a->vv) * (c->u - a->u));
        float area_px = fabsf(area) * 0.5f;
        float razon = (area_px > 0.0001f) ? (fabsf(area_tex) * (float)(DEK_TEX_W * DEK_TEX_H) / area_px) : 1.0f;
        float nivel = 0.0f;
        int n;
        if (razon > 1.0f) nivel = 0.5f * (float)(log((double)razon) / log(2.0));
        n = (int)(nivel + 0.5f);
        if (n < 0) n = 0;
        if (n > DEK_NMIP - 1) n = DEK_NMIP - 1;
        mip = n;
    }

    /* Las tres funciones de arista son lineales en (x,y), asi que en vez de
       recalcularlas por pixel se avanza con un paso constante en x y otro en
       y. Es exacto (nada de aproximar el area) y ahorra tres productos y
       tres restas por pixel. */
    {
        /* w0 = ((b-p) x (c-p)) / area, con p = (x, y) */
        float A0 = (b->sx * c->sy - b->sy * c->sx) * ia;
        float dx0 = (b->sy - c->sy) * ia, dy0 = (c->sx - b->sx) * ia;
        float A1 = (c->sx * a->sy - c->sy * a->sx) * ia;
        float dx1 = (c->sy - a->sy) * ia, dy1 = (a->sx - c->sx) * ia;

        for (y = y0; y < y1; y++) {
            float py = (float)y + 0.5f;
            float f0 = A0 + dx0 * 0.5f + dy0 * py;
            float f1 = A1 + dx1 * 0.5f + dy1 * py;
            float xa = 1e30f, xb = -1e30f;
            int k, ix0, ix1;

            for (k = 0; k < 3; k++) {
                const dek_pv_t *p = (k == 0) ? a : (k == 1) ? b : c;
                const dek_pv_t *q = (k == 0) ? b : (k == 1) ? c : a;
                float yP = p->sy, yQ = q->sy;
                if ((py >= yP && py <= yQ) || (py >= yQ && py <= yP)) {
                    float tt = (yQ == yP) ? 0.0f : (py - yP) / (yQ - yP);
                    float xx = p->sx + (q->sx - p->sx) * tt;
                    if (xx < xa) xa = xx;
                    if (xx > xb) xb = xx;
                }
            }
            if (xa > xb) continue;
            ix0 = (int)xa; ix1 = (int)xb + 1;
            if (ix0 < x0) ix0 = x0;
            if (ix1 > x1) ix1 = x1;
            if (ix0 >= ix1) continue;

            /* la base es el centro del pixel en x=0.5, asi que el salto es ix0 */
            f0 += dx0 * (float)ix0;
            f1 += dx1 * (float)ix0;
            for (x = ix0; x < ix1; x++, f0 += dx0, f1 += dx1) {
                float w0 = f0, w1 = f1, w2 = 1.0f - w0 - w1;
                float iw, invz, u, v, lz;
                int tu, tv, idx;

                if (w0 < 0.0f || w1 < 0.0f || w2 < 0.0f) {
                    if (!(w0 <= 0.0f && w1 <= 0.0f && w2 <= 0.0f)) continue;
                    w0 = -w0; w1 = -w1; w2 = -w2;
                }
                iw = a->invw * w0 + b->invw * w1 + c->invw * w2;
                if (iw <= 0.00001f) continue;
                invz = 1.0f / iw;
                if (invz > g_zbuf[y * DEK_W + x]) continue;

                u = (a->uw * w0 + b->uw * w1 + c->uw * w2) * invz;
                v = (a->vw * w0 + b->vw * w1 + c->vw * w2) * invz;
                tu = (int)(u * DEK_TEX_W) & (DEK_TEX_W - 1);
                tv = (int)(v * DEK_TEX_H) & (DEK_TEX_H - 1);
                /* luz interpolada por vertice: asi el suelo se oscurece con
                   la distancia y las paredes laterales con el angulo, en vez
                   de un tono plano por cara */
                lz = (a->luzv * w0 + b->luzv * w1 + c->luzv * w2);
                if (lz < 0.25f) lz = 0.25f;
                if (lz > 1.35f) lz = 1.35f;
                if (mip > 0) {
                    int texel = dek_texel_nivel(tex, mip, u, v);
                    idx = (int)(texel * lz * 0.124f);
                } else {
                    int texel = g_bilineal ? dek_texel_bilin(t, u, v) : t[tv][tu];
                    idx = (int)(texel * lz * 0.124f);
                }
                if (idx > 31) idx = 31;
                if (idx < 0) idx = 0;
                fb[y * DEK_W + x] = (unsigned char)(ramp + idx);
                g_zbuf[y * DEK_W + x] = invz;
                if (!es_piso) g_zpar[y * DEK_W + x] = invz;
                pintados++;
            }
        }
    }
    return pintados;
}

/* Recojo las celdas que caen dentro del frustum con un barrido en rejilla,
   no celda a celda: son 576 celdas y recorrerlas todas costaba mas que
   dibujar. Se calcula el cono de vision y se recorre solo su caja. */
static int celda_en_vista(int cx, int cy, float px, float py, float ux, float uy,
                          float rx, float ry, float tan_h, float cerca)
{
    float dx = (float)cx + 0.5f - px, dy = (float)cy + 0.5f - py;
    float adelante = dx * ux + dy * uy;
    float lado;
    /* margenes generosos: una celda pegada al jugador tiene su centro
       detras y aun asi se ve (era el triangulo negro bajo los pies) */
    if (adelante < cerca - 2.6f) return 0;
    if (adelante > 26.0f) return 0;
    lado = dx * rx + dy * ry;
    if (lado < 0) lado = -lado;
    if (adelante < 1.0f) adelante = 1.0f;
    return lado <= adelante * tan_h + 2.2f;
}


static int dek_proyecta_y_dibuja(const dek_face_t *f, dek_pv_t *pv,
                                float luzx, float luzy, float fov,
                                float pitch_r, float pz, int cuenta);

/* ============================================================
   Dibujo de una cara a partir de sus vertices YA en coordenadas de mundo.
   Sirve igual para las caras del nivel y para los modelos 3D: es el mismo
   camino (descarte, recorte, z-buffer, luz por vertice), solo cambia de
   donde salen las coordenadas.
   ============================================================ */
static const dek_vert_t *g_vtab = g_malla.v;   /* de donde salen los vertices */

static int dek_cara_mundo(const dek_face_t *f)
{
    int r;
    /* Suelo y techo los pinta la pasada de planos de dek.c (perspectiva por
       fila, textura en el mundo y color por material). Aqui se pintaban
       encima, mal: dejaban justo la mitad inferior de la pantalla en negro.
       El rasterizador de caras se queda con paredes y modelos. */
    if (f->piso) return -1;
    const float px = g_cam[0], py = g_cam[1], pz = g_cam[2];
    const float ux = g_cam[3], uy = g_cam[4], pitch_r = g_cam[5];
    const float rx = -uy, ry = ux;            /* derecha = direccion girada 90 */
    const float fov = 1.0f;
    const float luzx = ux * 0.62f - uy * 0.78f;   /* foco fijo en el mundo */
    const float luzy = uy * 0.62f + ux * 0.78f;
    dek_pv_t pv[6];
    int q, total = 0;

    /* descarte por orientacion: el centro de la cara visto desde la camara */
    {
        float fcx = 0, fcy = 0;
        for (q = 0; q < f->nv; q++) {
            fcx += g_vtab[f->v[q]].x; fcy += g_vtab[f->v[q]].y;
        }
        fcx = fcx / f->nv - px; fcy = fcy / f->nv - py;
        /* suelo y techo (normal horizontal nula) no se descartan nunca:
           mirarlos de frente o de espaldas depende de la altura, no del
           rumbo. Con la prueba de siempre salian negros SIEMPRE. */
        if (f->nx != 0.0f || f->ny != 0.0f)
            if (!f->dos_caras && (fcx * f->nx + fcy * f->ny) >= 0) { g_desc[1]++; return 0; }
    }

    for (q = 0; q < f->nv; q++) {
        const dek_vert_t *v = &g_vtab[f->v[q]];
        float dx = v->x - px, dy = v->y - py;
        pv[q].vista = dx * rx + dy * ry;
        pv[q].w0 = dx * ux + dy * uy;
        pv[q].h0 = v->z - pz;
        pv[q].u = f->u[q];
        pv[q].vv = f->vv[q];
    }
    r = dek_proyecta_y_dibuja(f, pv, luzx, luzy, fov, pitch_r, pz, 1);
    if (getenv("DEK_TRAZA2") && (f->nx == 0.0f && f->ny == 0.0f)) {
        static int q;
        if (q < 4) { q++;
            printf("[horiz] tex %d ramp %d nv %d r %d  v0=(%.1f,%.1f,%.2f) cam=(%.1f,%.1f,%.2f)\n",
                   f->tex, f->ramp, f->nv, r,
                   g_vtab[f->v[0]].x, g_vtab[f->v[0]].y, g_vtab[f->v[0]].z, px, py, pz); }
    }
    if (r >= 0) g_caras_dibujadas++;
    return r;
}

/* Coloca los vertices (ya en camara) en pantalla: recorte + abanico de
   triangulos. Devuelve los pixeles pintados, o -1 si la cara no se ve. */
static int dek_proyecta_y_dibuja(const dek_face_t *f, dek_pv_t *pv,
                                float luzx, float luzy, float fov,
                                float pitch_r, float pz, int cuenta)
{
    int q, nv_clip = 0;
    float luz;
    int total = 0;
    (void)pz; (void)cuenta;

    {
        dek_pv_t ent[4], sal[6];
        int ne = 0, ns = 0, j;
        for (q = 0; q < f->nv; q++) {
            const dek_pv_t *v = &pv[q];
            float yv = v->w0 * cosf(pitch_r) - v->h0 * sinf(pitch_r);
            ent[ne] = *v;
            ent[ne].pp = yv;
            ne++;
        }
        for (j = 0; j < ne; j++) {
            const dek_pv_t *A = &ent[j], *B = &ent[(j + 1) % ne];
            int ina = A->pp >= DEK_CERCA, inb = B->pp >= DEK_CERCA;
            if (ina) sal[ns++] = *A;
            if (ina != inb) {
                float t = (DEK_CERCA - A->pp) / (B->pp - A->pp);
                dek_pv_t m;
                m.vista = A->vista + (B->vista - A->vista) * t;
                m.w0    = A->w0    + (B->w0    - A->w0)    * t;
                m.h0    = A->h0    + (B->h0    - A->h0)    * t;
                m.u     = A->u     + (B->u     - A->u)     * t;
                m.vv    = A->vv    + (B->vv    - A->vv)    * t;
                m.pp    = DEK_CERCA;
                sal[ns++] = m;
            }
        }
        if (ns < 3) return -1;
        for (j = 0; j < ns; j++) {
            float cy = cosf(pitch_r), sy = sinf(pitch_r);
            float yv = sal[j].w0 * cy - sal[j].h0 * sy;
            float zv = sal[j].w0 * sy + sal[j].h0 * cy;
            if (yv < DEK_CERCA) yv = DEK_CERCA;
            pv[j] = sal[j];
            pv[j].w = yv;
            pv[j].invw = 1.0f / yv;
            pv[j].uw = pv[j].u * pv[j].invw;
            pv[j].vw = pv[j].vv * pv[j].invw;
            pv[j].sx = DEK_W * 0.5f + (DEK_H * 0.5f) * (pv[j].vista / yv) * fov;
            pv[j].sy = DEK_H * 0.5f - (DEK_H * 0.5f) * (zv / yv) * fov;
            /* Banda de guarda: un vertice pegado al plano cercano proyecta a
               +-100000 px y ahi los productos de las funciones de arista
               (1e10) desbordan la precision del float: el triangulo acaba
               sin pintar NI UN pixel. Se acota a una banda generosa, fuera
               de pantalla igualmente, y los numeros vuelven a ser manejables. */
            if (pv[j].sx < -GUARDA) pv[j].sx = -GUARDA;
            if (pv[j].sx >  GUARDA) pv[j].sx =  GUARDA;
            if (pv[j].sy < -GUARDA) pv[j].sy = -GUARDA;
            if (pv[j].sy >  GUARDA) pv[j].sy =  GUARDA;
        }
        nv_clip = ns;
    }

    luz = 0.62f + 0.38f * fabsf(f->nx * luzx + f->ny * luzy);
    if (f->tex == 1) luz = 0.55f;
    for (q = 0; q < nv_clip; q++) {
        const dek_pv_t *v = &pv[q];
        float d = sqrtf(v->vista * v->vista + v->w0 * v->w0 +
                        v->h0 * v->h0 * 0.35f);
        float f_at = 1.0f / (1.0f + d * d * 0.030f);
        pv[q].luzv = luz * (0.30f + 0.70f * f_at) + 0.22f * f_at;
    }

    {
        int t;
        for (t = 1; t + 1 < nv_clip; t++)
            total += dek_triangulo(&pv[0], &pv[t], &pv[t + 1],
                                  f->tex, f->ramp, f->dos_caras, f->piso);
    }
    return total;
}

int dek_dibuja(float px, float py, float pz, float yaw, float pitch)
{
    float ux = (float)cos((double)yaw);
    float uy = (float)sin((double)yaw);
    float rx = (float)cos((double)yaw + 1.5707963);
    float ry = (float)sin((double)yaw + 1.5707963);
    const float fov = 1.0f;
    /* tangente del semiangulo horizontal: el plano de proyeccion mide
       DEK_H/2 * fov, y el ancho de pantalla la mitad del alto */
    float tan_h = (float)((1.0 / fov) * (DEK_W / 2.0) / (DEK_H / 2.0));
    int cel, i, total = 0;
    float pitch_r = -pitch;   /* ya viene en radianes; se gira al reves
                                 para que positivo = mirar arriba */

    g_cam[0] = px; g_cam[1] = py; g_cam[2] = pz;
    g_cam[3] = ux; g_cam[4] = uy; g_cam[5] = pitch_r;

    if (g_malla_sucia) dek_malla_construye();
    if (!g_mip_listo) dek_mipmaps_construye();
    for (i = 0; i < DEK_W * DEK_H; i++) { g_zbuf[i] = 1e30f; g_zpar[i] = 1e30f; }

    g_caras_dibujadas = 0;
    /* el mundo (paredes, suelo, techo) lo pinta dek.c por columnas y planos;
       aqui solo entran los modelos. */
    if (getenv("DEK_MUNDO_CARAS")) for (cel = 0; cel < DEK_MAXCELL; cel++) {
        int k, num = g_cel_num[cel];
        int cx = cel % DEK_MAP_W, cy = cel / DEK_MAP_W;
        if (!num) continue;
        if (!celda_en_vista(cx, cy, px, py, ux, uy, rx, ry, tan_h, 0.35f)) { g_desc[0] += num; continue; }

        for (k = 0; k < num; k++) {
            int r = dek_cara_mundo(&g_malla.f[g_cel_cara[cel][k]]);
            if (r > 0) total += r;
            if (r < 0) g_desc[3]++;
            if (r == 0) g_desc[2]++;
        }
    }
    return total;
}


/* ============================================================
   MODELOS 3D
   Una malla suelta con su propio espacio local. Se dibuja con el mismo
   camino que las caras del nivel, asi que comparte z-buffer: un modelo
   puede tapar a una pared y una pared puede tapar a un modelo, sin casos
   especiales. Coste por frame: transformar hasta 256 vertices (3 mul + 3
   sum por vertice con la rotacion precalculada).
   ============================================================ */

#define DEK_MAX_MODELOS 8
static dek_modelo_t g_modelo[DEK_MAX_MODELOS];
static int g_nmodelos = 0;

int dek_modelo_cuantos(void) { return g_nmodelos; }

const dek_modelo_t *dek_modelo(int i)
{
    if (i < 0 || i >= g_nmodelos) return 0;
    return &g_modelo[i];
}

int dek_modelo_nuevo(const char *nombre)
{
    int i;
    /* si ya existe uno con ese nombre se vacia y se reutiliza */
    for (i = 0; i < g_nmodelos; i++) {
        int k = 0;
        const char *a = g_modelo[i].nombre, *b = nombre;
        while (a[k] && b[k] && a[k] == b[k]) k++;
        if (a[k] == 0 && b[k] == 0) {
            g_modelo[i].nv = g_modelo[i].nf = 0;
            return i;
        }
    }
    if (g_nmodelos >= DEK_MAX_MODELOS) return -1;
    i = g_nmodelos++;
    memset(&g_modelo[i], 0, sizeof(dek_modelo_t));
    {
        int k = 0;
        while (nombre[k] && k < (int)sizeof(g_modelo[i].nombre) - 1) {
            g_modelo[i].nombre[k] = nombre[k];
            k++;
        }
        g_modelo[i].nombre[k] = 0;
    }
    return i;
}

int dek_modelo_vertice(int modelo, float x, float y, float z)
{
    dek_modelo_t *m;
    int i;
    if (modelo < 0 || modelo >= g_nmodelos) return -1;
    m = &g_modelo[modelo];
    /* igual que en el mundo, un vertice por posicion: malla cosida */
    for (i = 0; i < m->nv; i++)
        if (m->v[i].x == x && m->v[i].y == y && m->v[i].z == z) return i;
    if (m->nv >= DEK_MODELO_MAXV) return -1;
    m->v[m->nv].x = x; m->v[m->nv].y = y; m->v[m->nv].z = z;
    return m->nv++;
}

int dek_modelo_cara(int modelo, int a, int b, int c, int d,
                     int tex, int ramp, float nx, float ny, float nz)
{
    dek_modelo_t *m;
    dek_mf_t *f;
    int idx[4], k;
    if (modelo < 0 || modelo >= g_nmodelos) return -1;
    m = &g_modelo[modelo];
    if (m->nf >= DEK_MODELO_MAXF) return -1;
    idx[0] = a; idx[1] = b; idx[2] = c; idx[3] = d;
    f = &m->f[m->nf];
    memset(f, 0, sizeof(*f));
    f->nv = (d >= 0) ? 4 : 3;
    for (k = 0; k < f->nv; k++) {
        if (idx[k] < 0 || idx[k] >= m->nv) return -1;
        f->v[k] = idx[k];
    }
    f->tex = tex; f->ramp = ramp;
    f->nx = nx; f->ny = ny; f->nz = nz;
    f->u[0] = 0; f->vv[0] = 0;
    f->u[1] = 1; f->vv[1] = 0;
    f->u[2] = 1; f->vv[2] = 1;
    f->u[3] = 0; f->vv[3] = 1;
    return m->nf++;
}

/* Dibuja el modelo colocado en (x,y,z), girado `yaw` y escalado. Los
   vertices transformados se escriben en g_malla.v (buffer de trabajo y
   comparten codigo con el mundo); las caras son una copia de las del
   modelo. Devuelve los pixeles pintados. */
int dek_modelo_dibuja(int modelo, float x, float y, float z,
                       float yaw, float esc)
{
    const dek_modelo_t *m;
    float ca, sa;
    int i, total = 0;
    static dek_face_t cara;

    if (modelo < 0 || modelo >= g_nmodelos) return 0;
    m = &g_modelo[modelo];
    if (!m->nv || !m->nf) return 0;
    if (m->nv > DEK_MAXV) return 0;

    ca = cosf(yaw); sa = sinf(yaw);
    g_vtab = g_mv;      /* a partir de aqui las caras leen los vertices moviles */

    /* transformacion: escala, giro en planta, traslacion. Se escribe en la
       tabla de vertices del mundo porque el rasterizador lee de ahi. */
    for (i = 0; i < m->nv; i++) {
        float lx = m->v[i].x * esc, ly = m->v[i].y * esc, lz = m->v[i].z * esc;
        g_mv[i].x = x + lx * ca - ly * sa;
        g_mv[i].y = y + lx * sa + ly * ca;
        g_mv[i].z = z + lz;
    }

    for (i = 0; i < m->nf; i++) {
        const dek_mf_t *lf = &m->f[i];
        float nx, ny;
        int q;
        int en_frente;

        /* normal girada: la de la cara local pasada a mundo */
        nx = lf->nx * ca - lf->ny * sa;
        ny = lf->nx * sa + lf->ny * ca;

        /* centro de la cara en mundo, para el descarte y la luz */
        {
            float cx = 0, cy = 0, cz = 0;
            for (q = 0; q < lf->nv; q++) {
                cx += g_mv[lf->v[q]].x;
                cy += g_mv[lf->v[q]].y;
                cz += g_mv[lf->v[q]].z;
            }
            cx /= lf->nv; cy /= lf->nv; cz /= lf->nv;
            /* descarte rapido: detras de la camara o fuera del cono */
            {
                float dx = cx - g_cam[0], dy = cy - g_cam[1];
                float adelante = dx * g_cam[3] + dy * g_cam[4];
                float lado = -dx * g_cam[4] + dy * g_cam[3];
                if (adelante < -1.5f) continue;
                if (lado < 0) lado = -lado;
                if (lado > (adelante > 0 ? adelante : 0) * 1.8f + 2.5f) continue;
                /* Las caras HORIZONTALES (suelo y techo) tienen normal
                   horizontal nula: con la prueba de producto escalar salian
                   siempre "de espaldas" y no se dibujaban NUNCA. Por eso el
                   suelo y el techo eran dos triangulos negros. Las caras
                   horizontales se aceptan siempre; las verticales, segun su
                   normal. */
                if (nx == 0.0f && ny == 0.0f) en_frente = 1;
                else en_frente = (dx * nx + dy * ny) < 0;
            }
            (void)cz;
        }
        if (!en_frente) continue;

        memset(&cara, 0, sizeof(cara));
        cara.nv = lf->nv;
        cara.tex = lf->tex;
        cara.ramp = lf->ramp;
        cara.nx = nx; cara.ny = ny;
        /* las caras del modelo se dibujan por ambos lados: el sentido de
           giro de una malla hecha a mano es facil de equivocar y descartarla
           por winding dejaba el objeto invisible. El descarte bueno ya lo
           hizo `en_frente` con la normal. */
        cara.dos_caras = 1;
        cara.piso = 0;
        for (q = 0; q < lf->nv; q++) {
            cara.v[q] = lf->v[q];
            cara.u[q] = lf->u[q];
            cara.vv[q] = lf->vv[q];
        }
        {
            int r = dek_cara_mundo(&cara);
            if (r > 0) total += r;
            if (r < 0) g_desc[3]++;
        }
    }
    g_vtab = g_malla.v;   /* se devuelve la tabla del mundo */
    return total;
}

int dek_caras_dibujadas(void) { return g_caras_dibujadas; }

/* Diagnostico: pinta en magenta los pixeles que NINGUNA cara ha tocado
   (agujeros de verdad) y devuelve cuantos son. Sirve para cazar caras que
   faltan sin tener que adivinar mirando la imagen. */
int dek_marca_huecos(unsigned char *fb, int w, int h, int indice_marca)
{
    int i, n = 0;
    for (i = 0; i < w * h; i++) {
        if (g_zbuf[i] >= 1e29f) { fb[i] = (unsigned char)indice_marca; n++; }
    }
    return n;
}

/* ============================================================
   utilidades para el resto del motor
   ============================================================ */

/* la distancia de oclusion por columna que usan los sprites: se saca del
   zbuffer, tomando la fila central de la columna */
void dek_distancias(double *g_dist)
{
    /* Distancia de oclusion para los sprites. Se mide en la banda de los
       ojos (y no el minimo de toda la columna): antes el suelo y el techo
       cercanos tapaban absolutamente todos los sprites. */
    int x, y, y0 = DEK_H / 2 - 24, y1 = DEK_H / 2 + 30;
    if (y0 < 0) y0 = 0;
    if (y1 > DEK_H - 22) y1 = DEK_H - 22;
    for (x = 0; x < DEK_W; x++) {
        float m = 1e30f;
        for (y = y0; y < y1; y++) {
            float z = g_zpar[y * DEK_W + x];
            if (z < m) m = z;
        }
        if (m > 1e20f) m = 1e20f;
        g_dist[x] = (double)m;
    }
}

