/* SPDX-License-Identifier: Apache-2.0 */
/* ============================================================
   DEK — nucleo del motor (C99, sin dependencias).

   Portabilidad: este archivo NO conoce ni la pantalla ni el
   sistema operativo. Expone:
       dek_init()
       dek_tick(dt, input)
       dek_frame()      -> puntero a framebuffer indexado
       dek_palette()    -> 256 colores RGB
       dek_present_rgb(rgb)  -> expande a RGB (lo llama cada plataforma)

   En el sandbox lo consume main() volcando a PPM; en Android lo
   consumira la capa NativeActivity + OpenGL ES subiendo la textura.

   Tecnica: raycasting con texturas + columnas de suelo/techo +
   billboards con z-test por columna. El mundo es una rejilla, que
   es lo que hace un motor de este tipo abordable sin BSP.
   ============================================================ */
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#include "dek.h"
#include "dek_audio.h"
#include "dek_script.h"
#include "dek_reglas.h"
#include "dek_camara.h"

#define FOV   (DEK_PI / 3.0)          /* 60 grados */
#define PLANE (0.5 / tan(FOV / 2.0))
#define MAX_STEPS 96
#define MOVE_SPEED 3.2
#define TURN_SPEED 2.6
#define COLL_R 0.24

/* ---------- estado global del juego ---------- */
#define GS_PLAY 0
#define GS_OVER 1
/* El motor solo conoce dos desenlaces propios: jugando y sin vidas. Los
   finales de nivel y de partida son JUEGO: los pone el modulo de reglas o
   un script. Antes vivian aqui y eso ataba el motor a un juego concreto. */
static int    g_state = GS_PLAY;
static double g_state_t;
static int    g_level, g_lives;

/* v9: los puntos de aparición y la cuota de bajas YA NO viven aquí. Los
   decide el kit de juego (games/fps-kit) a través de dek_reglas_t.dirige_spawn
   y meta_bajas. El motor solo expone dek_crea_enemigo()/dek_enemigos_vivos(). */

/* Fuente 5x3 en 15 bits (fila a fila, de arriba a abajo). El motor la usa
   para los rotulos de SU HUD; el juego puede usar dek_texto() con lo que
   quiera. Los indices 0..9 son los digitos, como siempre. */
static const unsigned short g_font[] = {
    0x7B6F,
    0x2C97,
    0x73E7,
    0x73CF,
    0x5BC9,
    0x79CF,
    0x79EF,
    0x7292,
    0x7BEF,
    0x7BCF,
    0x7BED,
    0x7BAF,
    0x7927,
    0x7B6F,
    0x79E7,
    0x79E4,
    0x796F,
    0x5BED,
    0x7497,
    0x126F,
    0x5BAD,
    0x4927,
    0x5FED,
    0x5FFD,
    0x7B6F,
    0x7BE4,
    0x7B79,
    0x7BF5,
    0x79CF,
    0x7492,
    0x5B6F,
    0x5B6A,
    0x5BFD,
    0x5AAD,
    0x5A92,
    0x72A7,
    0x0002,
    0x0012,
    0x0410,
    0x01C0,
    0x12A4,
    0x2482,
    0x72C2,
    0x05D0,
    0x52A5,
    0x1491,
    0x4494,
    0x2400,
    0x0000,
    0x5F7D,
};
static const char g_font_orden[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.,:-/!?+%()' #";


/* ---------- prototipos ---------- */
struct dek_thing_st;
typedef struct dek_thing_st dek_thing_t;
static void level_reset(void);
static void level_start(int n);
static void matar_jugador(void);
static void fire_enemy_shot(dek_thing_t *t);
static int  los(double x0, double y0, double x1, double y1);
static int  blocked(double x, double y);
static void spawn_parts(double x, double y, double z, int n, int color, double speed);
static int  free_thing(void);
static double dmax(double a, double b);
static int  max_int(int a, int b);
static void fire_shot(void);
static void update_shots(double dt);
static void update_ai(double dt);
static void update_parts(double dt);

/* rasterizador por vertices y caras */
int  dek_dibuja(float px, float py, float pz, float yaw, float pitch);
void dek_distancias(double *g_dist);
void dek_dibuja_malla(void);
void dek_malla_sucia(void);
int  dek_vertices(void);
int  dek_caras(void);
int  dek_grado(int i);
static void update_pickups(void);
static void spawn_thing(int slot, int xi, int yi, int kind);
static void draw_llave(int sx0, int sy0, int sw, int sh, double dist);
static void draw_text_big(int x, int y, const char *txt, int color, int esc);
static int glifo_idx(char ch);
void dek_rotulo(int x, int y, const char *txt, int ramp, int esc);
void dek_dibuja_enemigo(int sx0, int sy0, int sw, int sh, double dist, int kind, int estado);
static void draw_enemy(int sx0, int sy0, int sw, int sh, double dist, const dek_thing_t *t);
const char *dek_enemigo_nombre(int kind);
static void cerrar_puertas(void);
static int  piso_celda(int cx, int cy);
static int  techo_celda(int cx, int cy);
int  dek_piso(int cx, int cy);
int  dek_techo(int cx, int cy);
int  dek_solido(int cx, int cy);
int  dek_es_puerta(int cx, int cy);
const unsigned char *dek_textura(int id);
unsigned char *dek_framebuffer(void);
static void mover_hacia(dek_thing_t *t, double tx, double ty, double sp);
static int  piso_celda(int cx, int cy);
static int  techo_celda(int cx, int cy);

/* ---------- paleta: 8 rampas de 32 tonos ---------- */
#define RAMP_GREY   0
#define RAMP_BRICK  32
#define RAMP_TECH   64
#define RAMP_BLUE   96
#define RAMP_RED    128
#define RAMP_AMBER  160
#define RAMP_TEAL   192
#define RAMP_DARK   224

static unsigned char g_pal[256][3];
static int g_ramp_tex[9];

/* ============================================================
   ALTURAS. El suelo de cada celda se guarda en medios escalones
   (un escalon = 0.30 de alto). 0 = suelo normal, 1 = escalon bajo,
   2 = plataforma, 3.. = alta, -1.. = foso. El techo hace lo mismo.
   Lo solido (paredes, columnas) conserva g_map != 0.
   ============================================================ */
/* v8.3: estas tablas ya NO se llenan aqui. Las rellena el cargador de
   niveles (dek_nivel.c) desde un .dekn. Los nombres cortos se quedan como
   alias para no tocar las 200 referencias del motor. */
signed char g_piso[DEK_MAP_H][DEK_MAP_W];
signed char g_techo[DEK_MAP_H][DEK_MAP_W];
signed char g_mat_piso[DEK_MAP_H][DEK_MAP_W];
signed char g_mat_pared[DEK_MAP_H][DEK_MAP_W];
signed char g_mat_techo[DEK_MAP_H][DEK_MAP_W];
#define g_floor_z g_piso
#define g_ceil_z  g_techo
dek_obj_t  g_nivel_obj[DEK_MAX_OBJ];
int        g_nivel_nobj;
dek_enem_t g_nivel_enem[DEK_MAX_ENEM];
int        g_nivel_nenem;
char       g_nivel_nombre[40];
char       g_nivel_cielo[16];
char       g_nivel_tags[DEK_MAX_NOMBRES][24];
int        g_nivel_ntags;
double     g_nivel_spawn_x, g_nivel_spawn_y, g_nivel_spawn_dir;
int        g_nivel_meta;
double     g_nivel_salida_x, g_nivel_salida_y;
double     g_nivel_llave_x, g_nivel_llave_y;
int        g_nivel_puerta_c = -1, g_nivel_puerta_f = -1;  /* -1 = el nivel no tiene puerta */
int        g_nivel_techo_base;

#define Z_SUBIDA_MAX   2        /* medio escalones que se suben de golpe */
#define Z_ESCALON      0.30     /* altura real de un escalon */
#define Z_OJO          0.58     /* altura de los ojos del jugador */
#define Z_SALTO        0.34     /* caida maxima que el cuerpo admite */

signed char g_mapa[DEK_MAP_H][DEK_MAP_W];
#define g_map g_mapa
static unsigned char g_tex[DEK_NTEX][DEK_TEX_H][DEK_TEX_W];
/* Factor de escala de la interfaz. Todo el HUD y el arma se disenan en una
   rejilla de 320x200; esto los agranda cuando el framebuffer sube de
   resolucion. Antes el HUD era de 16 px fijos y al pasar a 480x300 se habria
   quedado diminuto. */
/* La interfaz se disena en una rejilla fija de 320x200 (la resolucion
   original) y se estira a la resolucion real. Antes cada coordenada era un
   pixel literal, asi que al subir el framebuffer el HUD se quedaba diminuto. */
/* DEK_HUD_W/DEK_HUD_H viven en dek.h: son la rejilla de diseno del juego */
#define HUD_E(v)  ((v) * DEK_H / DEK_HUD_H)          /* filas */
#define HUD_X(v)  ((v) * DEK_W / DEK_HUD_W)          /* columnas */
#define HUD_Y(v)  ((v) * DEK_H / DEK_HUD_H)

static unsigned char g_fb[DEK_H][DEK_W];
static unsigned char g_rgb[DEK_H * DEK_W * 3];

/* ---- backend GPU enganchado (Fase B). Sin backend, todo es software. ---- */
static const dek_gpu_t *g_gpu = NULL;
static int g_gpu_on = 0;
/* indice centinela: pixel que la capa software NO ha tocado en modo GPU.
 * En modo GPU el mundo lo pinta la GPU y g_fb se limpia a este valor; los
 * modelos/sprites/HUD escriben encima. dek_frame_rgb() compone: centinela ->
 * mundo GPU, otro valor -> paleta software. */
#define GPU_TRANSP 255

static dek_player_t g_p;
static double g_pz;            /* altura de los pies sobre el suelo de referencia */

static double g_dist[DEK_W];
static int    g_top[DEK_W];
static int    g_bot[DEK_W];

/* ---------- cosas del mundo ---------- */
#define MAX_THINGS 24
#define MAX_SHOTS  12
#define MAX_PARTS  160
#define MAX_PICKUP 8
#define AI_IDLE    0
#define AI_CHASE   1
#define AI_ATTACK  2
#define AI_HURT    3
#define AI_DEAD    4

/* ---- cuatro bichos, cuatro formas de jugarlos ---- */
#define EK_GRUNT   0   /* ya definidos en dek.h */
#define EK_RUNNER  1   /* rapido y fragil */
#define EK_SPITTER 2   /* se queda lejos y escupe */
#define EK_BRUTE   3   /* lento, duro, pega fuerte */

struct dek_thing_st {
    double x, y;
    int    alive, hp, state, frame, kind;
    double hurt_t, attack_t, cool, anim;
    double spit_t;
    int    slide;      /* hacia donde se desliza al chocar */
};

typedef struct {
    int hp, speed_x100, dmg, melee;
    int height, ramp;
} enemy_def_t;

static const enemy_def_t g_enemy[4] = {
    /* hp    vel  dmg  melee  alto rampa      */
    /* COLOR: cuatro rampas que no se confunden entre si ni con el muro.
       BRICK (naranja) y AMBER (dorado) eran demasiado parecidas: el runner
       pasa a TECH, verde, que no usa ninguna pared. */
    {  100,  135,  12,   1,    62,  RAMP_BRICK },  /* grunt   naranja */
    {   50,  265,   8,   1,    52,  RAMP_TECH  },  /* runner  verde   */
    {   75,   90,  11,   0,    58,  RAMP_TEAL  },  /* spitter azul-verde */
    {  150,   80,  26,   1,    74,  RAMP_RED   }   /* brute   rojo    */
};

typedef struct {
    double x, y, dx, dy, life;
    double z;              /* altura del proyectil sobre el suelo */
    int    active, enemy, dmg;
} dek_shot_t;

typedef struct {
    double x, y, z;        /* posicion en el mundo + altura */
    double vx, vy, vz;
    double life, maxlife;
    int    color;
} dek_part_t;

typedef struct { double x, y; int taken, kind; double bob; } dek_pickup_t;

static dek_thing_t  g_things[MAX_THINGS];
static int           g_nthings;
static dek_shot_t   g_shots[MAX_SHOTS];
static dek_part_t   g_parts[MAX_PARTS];
static dek_pickup_t g_pickup[MAX_PICKUP];
static int           g_npickup;

static struct { double x, y; int taken; } g_key;
static int    g_llave_antes[2];
static double g_vista_pitch;   /* mirar arriba/abajo, en radianes */
static dek_camara_t g_camara;  /* v9: modo de cámara (FPS por defecto) */
static int g_mira = 1;         /* la mira la pide el juego con dek_mira() */
static double g_sin_balas;      /* tiempo sin municion: evita el bloqueo */
int    g_sin_oclusion;    /* la hoja de sprites dibuja sin z-buffer (pruebas) */
static int    g_pain_flash;      /* frames de destello rojo */
static int    g_fire_flash;      /* frames de fogonazo */
static int    g_pending_shot;
static double g_hit_marker;      /* tiempo de marca de impacto */
static int    g_kills;           /* contador genérico de entidades abatidas */

/* tablas de trigonometria: 512 entradas, como Doom. Quita 640 cos/sin
   por frame y hace el render determinista entre plataformas. */
#define TRIG_N 1024
static double g_sin[TRIG_N], g_cos[TRIG_N];
static void trig_init(void)
{
    int i;
    for (i = 0; i < TRIG_N; i++) {
        g_sin[i] = sin(2.0 * DEK_PI * i / TRIG_N);
        g_cos[i] = cos(2.0 * DEK_PI * i / TRIG_N);
    }
}
static double fsin(double a) { return g_sin[((int)(a * (TRIG_N / (2.0 * DEK_PI)))) & (TRIG_N - 1)]; }
static double fcos(double a) { return g_cos[((int)(a * (TRIG_N / (2.0 * DEK_PI)))) & (TRIG_N - 1)]; }

/* ============================================================
   paleta
   ============================================================ */
static void level_reset(void);
static void level_start(int n);
static void matar_jugador(void);
static void fire_enemy_shot(dek_thing_t *t);
static int  los(double x0, double y0, double x1, double y1);
static int  blocked(double x, double y);
static void fire_shot(void);
static void update_shots(double dt);
static void update_ai(double dt)
{
    int i;
    for (i = 0; i < g_nthings; i++) {
        dek_thing_t *t = &g_things[i];
        const enemy_def_t *def = &g_enemy[t->kind];
        double dx, dy, dist;
        int can_see;
        if (!t->alive) continue;

        dx = g_p.x - t->x; dy = g_p.y - t->y;
        dist = sqrt(dx * dx + dy * dy);
        can_see = (dist < 15.0) && los(t->x, t->y, g_p.x, g_p.y);

        t->anim += dt;
        t->cool = dmax(0.0, t->cool - dt);
        t->spit_t += dt;
        if (t->hurt_t > 0) {
            t->hurt_t -= dt;
            if (t->hurt_t <= 0 && t->state == AI_HURT) t->state = AI_CHASE;
        }

        switch (t->state) {
        case AI_IDLE:
            if (can_see) {
                t->state = AI_CHASE;
                dek_audio_play(SFX_ENEMY_HURT, 0.45);
            }
            break;

        case AI_CHASE:
            /* si te pierde de vista, camina hacia tu ultima posicion conocida */
            if (!can_see && dist > 0.4) {
                mover_hacia(t, g_p.x, g_p.y, (def->speed_x100 / 100.0) * 0.6 * dt);
                break;
            }
            if (!def->melee) {
                /* el spitter mantiene distancia: retrocede si te acercas */
                if (can_see && dist < 3.2 && dist > 0.4) {
                    /* retrocede: mover_hacia con destino opuesto */
                    mover_hacia(t, t->x - dx, t->y - dy, 1.6 * dt);
                } else if (can_see && dist > 7.0 && dist > 0.4) {
                    mover_hacia(t, g_p.x, g_p.y, (def->speed_x100 / 100.0) * dt);
                }
                if (can_see && dist < 11.0 && t->spit_t > 1.6) {
                    t->spit_t = 0;
                    t->state = AI_ATTACK;
                    t->attack_t = 0.22;
                }
            } else {
                if (can_see && dist < 1.5) { t->state = AI_ATTACK; t->attack_t = 0; }
                else if (dist > 0.35) {
                    mover_hacia(t, g_p.x, g_p.y, (def->speed_x100 / 100.0) * dt);
                }
            }
            break;

        case AI_ATTACK:
            t->attack_t -= dt;
            if (t->attack_t <= 0) {
                if (!def->melee) {
                    fire_enemy_shot(t);
                    dek_audio_play(SFX_ENEMY_SHOOT, 0.5);
                    t->state = AI_CHASE;
                } else if (dist < 1.9 && can_see) {
                    g_p.health -= def->dmg;
                    g_pain_flash = 10;
                    dek_audio_play(SFX_PLAYER_HURT, 0.75);
                    spawn_parts(g_p.x, g_p.y, 0.42, 5, RAMP_RED + 30, 1.2);
                    if (g_p.health <= 0) matar_jugador();
                    t->state = AI_CHASE;
                } else {
                    t->state = AI_CHASE;
                }
            }
            break;
        default:
            break;
        }
    }

    /* v9: la dirección de aparición (cuándo, dónde y cuántos) es del JUEGO.
       El motor solo simula la IA de lo que ya existe y avisa al kit. */
    dek_avisa_spawn(dt);
}


static void update_parts(double dt);

/* rasterizador por vertices y caras */
void dek_dibuja_malla(void);
void dek_malla_sucia(void);
int  dek_vertices(void);
int  dek_caras(void);
int  dek_grado(int i);
static void update_pickups(void);
static void spawn_thing(int slot, int xi, int yi, int kind);
static void draw_llave(int sx0, int sy0, int sw, int sh, double dist);
static void draw_text_big(int x, int y, const char *txt, int color, int esc);
void dek_rotulo(int x, int y, const char *txt, int ramp, int esc);
void dek_dibuja_enemigo(int sx0, int sy0, int sw, int sh, double dist, int kind, int estado);
static void draw_enemy(int sx0, int sy0, int sw, int sh, double dist, const dek_thing_t *t);
const char *dek_enemigo_nombre(int kind);
static void cerrar_puertas(void);
static void mover_hacia(dek_thing_t *t, double tx, double ty, double sp);
static void spawn_parts(double x, double y, double z, int n, int color, double speed);

static void nan_audio_hook(void) { dek_audio_init(); }
static int max_int(int a, int b) { return a > b ? a : b; }
static double dmax(double a, double b) { return a > b ? a : b; }

static void set_ramp(int base, int kind)
{
    int i;
    for (i = 0; i < 32; i++) {
        int v = i * 8, r = 0, g = 0, b = 0;
        switch (kind) {
        case 0: r = g = b = v; break;                       /* gris */
        case 1: r = v; g = v * 55 / 100; b = v * 30 / 100; break; /* ladrillo */
        case 2: r = v * 30 / 100; g = v; b = v * 40 / 100; break; /* verde-tec */
        case 3: r = v * 25 / 100; g = v * 55 / 100; b = v; break; /* azul */
        case 4: r = v; g = v * 18 / 100; b = v * 18 / 100; break; /* rojo */
        case 5: r = v; g = v * 88 / 100; b = v * 38 / 100; break; /* amarillo */
        case 6: r = v * 20 / 100; g = v; b = v * 85 / 100; break; /* turquesa */
        default: r = v * 45 / 100; g = v * 45 / 100; b = v * 55 / 100; break;
        }
        if (r > 255) r = 255;
        if (g > 255) g = 255;
        if (b > 255) b = 255;
        g_pal[base + i][0] = (unsigned char)r;
        g_pal[base + i][1] = (unsigned char)g;
        g_pal[base + i][2] = (unsigned char)b;
    }
}

static void pal_init(void)
{
    set_ramp(RAMP_GREY,  0);
    set_ramp(RAMP_BRICK, 1);
    set_ramp(RAMP_TECH,  2);
    set_ramp(RAMP_BLUE,  3);
    set_ramp(RAMP_RED,   4);
    set_ramp(RAMP_AMBER, 5);
    set_ramp(RAMP_TEAL,  6);
    set_ramp(RAMP_DARK,  7);
}

/* ============================================================
   texturas procedurales: 0 = suelo, 1 = techo, 2..8 = paredes
   ============================================================ */

/* ============================================================
   MODELOS 3D DEL JUEGO
   Un pilar torneado de 12 lados, con basa, fuste y capitel. Es geometria
   de verdad: cilindro de 12 caras laterales + tapas, no un sprite. Sirve
   para demostrar que el rasterizador por caras puede con objetos que no
   estan alineados con la rejilla ni son verticales puros.
   ============================================================ */
#define LADOS_PILAR 12

static void crea_pilar(void)
{
    int m = dek_modelo_nuevo("pilar");
    int i, abajo, arriba, base0, base1, cap0, cap1;
    float r_fuste = 0.13f, r_basa = 0.21f, r_cap = 0.19f;
    float z0 = 0.0f, z1 = 0.10f;          /* basa */
    float z2 = 1.55f, z3 = 1.68f;         /* capitel */

    if (m < 0) return;

    /* anillos de vertices: base, arranque del fuste, final del fuste, capitel */
    abajo = dek_modelo_vertice(m, 0, 0, z0);     /* centro de la basa (tapa) */
    base0 = m;                                     /* marca */
    (void)base0;
    {
        int *anillo[4];
        int n;
        static int buf[4][LADOS_PILAR];
        for (n = 0; n < 4; n++) anillo[n] = buf[n];
        for (i = 0; i < LADOS_PILAR; i++) {
            float a = (float)(2.0 * DEK_PI * i / LADOS_PILAR);
            float ca = (float)cos((double)a), sa = (float)sin((double)a);
            anillo[0][i] = dek_modelo_vertice(m, ca * r_basa, sa * r_basa, z0);
            anillo[1][i] = dek_modelo_vertice(m, ca * r_fuste, sa * r_fuste, z1);
            anillo[2][i] = dek_modelo_vertice(m, ca * r_fuste, sa * r_fuste, z2);
            anillo[3][i] = dek_modelo_vertice(m, ca * r_cap, sa * r_cap, z3);
        }
        /* tapa inferior y superior (abanico desde el centro) */
        base1 = dek_modelo_vertice(m, 0, 0, z3);
        for (i = 0; i < LADOS_PILAR; i++) {
            int j = (i + 1) % LADOS_PILAR;
            dek_modelo_cara(m, abajo, anillo[0][j], anillo[0][i], -1,
                             0, RAMP_GREY, 0, 0, -1);
            dek_modelo_cara(m, base1, anillo[3][i], anillo[3][j], -1,
                             1, RAMP_BLUE, 0, 0, 1);
        }
        /* basa (tronco de cono) */
        for (i = 0; i < LADOS_PILAR; i++) {
            int j = (i + 1) % LADOS_PILAR;
            float a = (float)(2.0 * DEK_PI * (i + 0.5) / LADOS_PILAR);
            dek_modelo_cara(m, anillo[0][i], anillo[0][j], anillo[1][j], anillo[1][i],
                             3, RAMP_GREY, (float)cos((double)a), (float)sin((double)a), 0);
        }
        /* fuste */
        for (i = 0; i < LADOS_PILAR; i++) {
            int j = (i + 1) % LADOS_PILAR;
            float a = (float)(2.0 * DEK_PI * (i + 0.5) / LADOS_PILAR);
            dek_modelo_cara(m, anillo[1][i], anillo[1][j], anillo[2][j], anillo[2][i],
                             3, RAMP_GREY, (float)cos((double)a), (float)sin((double)a), 0);
        }
        /* capitel */
        for (i = 0; i < LADOS_PILAR; i++) {
            int j = (i + 1) % LADOS_PILAR;
            float a = (float)(2.0 * DEK_PI * (i + 0.5) / LADOS_PILAR);
            dek_modelo_cara(m, anillo[2][i], anillo[2][j], anillo[3][j], anillo[3][i],
                             3, RAMP_GREY, (float)cos((double)a), (float)sin((double)a), 0);
        }
        cap0 = cap1 = 0;
        (void)cap0; (void)cap1;
    }
}

/* Totem: caja base + columna estrecha + cabeza con ojos. Todo con caras
   planas, para que se vea la diferencia con el pilar torneado. */
static void crea_totem(void)
{
    int m = dek_modelo_nuevo("totem");
    int i;
    if (m < 0) return;
    /* helper local: caja de (x0,y0,z0) a (x1,y1,z1) con una rampa */
    #define CAJA(m, x0,y0,z0, x1,y1,z1, ramp) do {                  \
        int a = dek_modelo_vertice(m, x0,y0,z0);                    \
        int b = dek_modelo_vertice(m, x1,y0,z0);                    \
        int c = dek_modelo_vertice(m, x1,y1,z0);                    \
        int d = dek_modelo_vertice(m, x0,y1,z0);                    \
        int e = dek_modelo_vertice(m, x0,y0,z1);                    \
        int f = dek_modelo_vertice(m, x1,y0,z1);                    \
        int g = dek_modelo_vertice(m, x1,y1,z1);                    \
        int h = dek_modelo_vertice(m, x0,y1,z1);                    \
        dek_modelo_cara(m,a,b,c,d, 3, ramp, 0,0,-1);   /* suelo */  \
        dek_modelo_cara(m,e,f,g,h, 1, ramp, 0,0, 1);   /* techo */  \
        dek_modelo_cara(m,a,b,f,e, 3, ramp, 0,-1,0);   /* sur */    \
        dek_modelo_cara(m,b,c,g,f, 3, ramp, 1,0,0);    /* este */   \
        dek_modelo_cara(m,c,d,h,g, 3, ramp, 0,1,0);    /* norte */  \
        dek_modelo_cara(m,d,a,e,h, 3, ramp,-1,0,0);    /* oeste */  \
    } while (0)

    CAJA(m, -0.30f,-0.30f, 0.00f,  0.30f, 0.30f, 0.16f, RAMP_DARK);
    CAJA(m, -0.13f,-0.13f, 0.16f,  0.13f, 0.13f, 1.30f, RAMP_TECH);
    CAJA(m, -0.26f,-0.26f, 1.30f,  0.26f, 0.26f, 1.62f, RAMP_RED);
    #undef CAJA
    (void)i;
}

/* pilares del salon central: se colocan a mano, no estan en la rejilla */
/* {modelo, x, y, giro} — objetos 3D sueltos colocados a mano sobre el mapa.
   No estan en la rejilla: pueden estar girados y a media celda. */
/* Los objetos 3D historicos. Van en PASILLO: si caen dentro de una
   habitacion cerrada (como estaban: 10.5,10.5 y 6.5,14.5) no se ven nunca
   y parece que el motor no dibuja modelos. */
static const float g_objetos[][4] = {
    { 0.0f,  8.5f,  7.5f, 0.00f },   /* pilar */
    { 0.0f, 15.5f,  7.5f, 0.35f },
    { 1.0f, 11.5f,  7.5f, 0.00f },   /* totem */
    { 1.0f, 18.5f,  7.5f, 0.60f }
};
#define N_OBJETOS ((int)(sizeof(g_objetos) / sizeof(g_objetos[0])))

/* --- ruido de valor con interpolacion suave, para las texturas de piedra ---
   El hash cruzado que habia antes ((x*37+y*61)^(x*y)) no es ruido: genera
   interferencias periodicas (moire) y al acercarse se ve una trama de ondas,
   no una superficie. Esto es ruido de verdad: rejilla de valores aleatorios
   con interpolacion coseno y tres octavas (fBm). Es aritmetica pura, sin
   tablas ni ficheros, y solo se calcula una vez al arrancar. */
static unsigned dek_hash2(int x, int y, unsigned semilla)
{
    unsigned h = (unsigned)(x * 374761393) + (unsigned)(y * 668265263) + semilla * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
static float dek_ruido(float x, float y, unsigned semilla)
{
    int xi = (int)floorf(x), yi = (int)floorf(y);
    float fx = x - (float)xi, fy = y - (float)yi;
    float ux = fx * fx * (3.0f - 2.0f * fx);   /* suavizado, derivada continua */
    float uy = fy * fy * (3.0f - 2.0f * fy);
    float a = (float)(dek_hash2(xi,     yi,     semilla) & 255) / 255.0f;
    float b = (float)(dek_hash2(xi + 1, yi,     semilla) & 255) / 255.0f;
    float c = (float)(dek_hash2(xi,     yi + 1, semilla) & 255) / 255.0f;
    float d = (float)(dek_hash2(xi + 1, yi + 1, semilla) & 255) / 255.0f;
    float ab = a + (b - a) * ux;
    float cd = c + (d - c) * ux;
    return ab + (cd - ab) * uy;
}
/* tres octavas: la primera da la mancha grande, las otras el grano */
static float dek_fbm(float x, float y, unsigned semilla)
{
    return dek_ruido(x, y, semilla) * 0.55f
         + dek_ruido(x * 2.13f, y * 2.13f, semilla + 71) * 0.30f
         + dek_ruido(x * 4.37f, y * 4.37f, semilla + 149) * 0.15f;
}

static void tex_init(void)
{
    int x, y;
    /* Los periodos del dibujo se escalan con el tamano de la textura: asi al
       pasar de 64 a 128 px por lado se gana detalle fino, no una textura
       "mas pequena". T4 y T2 valen 16/32 con 64 px y 32/64 con 128 px. */
    const int T4 = DEK_TEX_W / 4;
    const int T2 = DEK_TEX_W / 2;
    const int fin = DEK_TEX_W / 64;          /* 1 con 64 px, 2 con 128 px */

    /* --- suelo: losas con juntas y grano --- */
    for (y = 0; y < DEK_TEX_H; y++) {
        for (x = 0; x < DEK_TEX_W; x++) {
            int joint = (x % T2 < 2) || (y % T2 < 2);
            float n = dek_fbm((float)x * 0.16f, (float)y * 0.16f, 11u);
            int v = joint ? (70 + (int)(n * 30.0f))
                          : (120 + (int)(n * 70.0f));   /* losa: manchas suaves */
            if (!joint && ((x / T2 + y / T2) & 1)) v -= 14;
            g_tex[0][y][x] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
    }
    /* --- techo: paneles oscuros con una luz cada T2 px --- */
    for (y = 0; y < DEK_TEX_H; y++) {
        for (x = 0; x < DEK_TEX_W; x++) {
            int dx = x % T2 - T4, dy = y % T2 - T4;
            int d2 = dx * dx + dy * dy;
            int r1 = 12 * fin * fin, r2 = 40 * fin * fin;
            int v;
            if (d2 < r1) v = 250;
            else if (d2 < r2) v = 170;
            else if ((x % T2 < 1) || (y % T2 < 1)) v = 40;
            else v = 80 + (((x * 13 + y * 7) & 7) * 3) + (((x * 7 + y * 23) & 3) * fin);
            g_tex[1][y][x] = (unsigned char)(v > 255 ? 255 : v);
        }
    }
    /* --- pared de ladrillo --- */
    for (y = 0; y < DEK_TEX_H; y++) {
        for (x = 0; x < DEK_TEX_W; x++) {
            int row = y / T4;
            int off = (row & 1) ? T4 : 0;
            int bx = (x + off) % T2;
            int mortar = (y % T4 < 2) || (bx < 2);
            int v;
            if (mortar) v = 60 + ((x * 3 + y) & 7);
            else {
                v = 140 + ((x * 7 + y * 13) & 31);
                if (y % T4 == 2) v += 30;              /* luz superior del ladrillo */
                v += ((x * 23 + y * 41) & 3) * fin;    /* vetas de la ceramica */
            }
            g_tex[2][y][x] = (unsigned char)(v > 255 ? 255 : v);
        }
    }
    /* --- panel metalico con remaches --- */
    for (y = 0; y < DEK_TEX_H; y++) {
        for (x = 0; x < DEK_TEX_W; x++) {
            int seam = (x % T2 < 2) || (y % T2 < 2);
            int rivet = ((x % T2 == T4 / 8 * 3 || x % T2 == T2 - T4 / 8 * 3) &&
                         (y % T2 == T4 / 8 * 3 || y % T2 == T2 - T4 / 8 * 3));
            int v;
            if (rivet) v = 235;
            else if (seam) v = 45;
            else v = 110 + (((x + y) & 7) * 6) + (((x * 5 + y * 9) & 3) * fin);
            g_tex[3][y][x] = (unsigned char)(v > 255 ? 255 : v);
        }
    }
    /* --- paneles con costuras verticales (variante) --- */
    for (y = 0; y < DEK_TEX_H; y++) {
        for (x = 0; x < DEK_TEX_W; x++) {
            float n = dek_fbm((float)x * 0.25f, (float)y * 0.25f, 55u);
            int v = 96 + ((x % T4 < 1) ? 55 : 0) + (int)(n * 55.0f);
            g_tex[4][y][x] = (unsigned char)(v > 255 ? 255 : v);
        }
    }
    /* --- rejilla / ventilacion --- */
    for (y = 0; y < DEK_TEX_H; y++) {
        for (x = 0; x < DEK_TEX_W; x++) {
            int slot = ((y % (T4 / 2) < T4 / 4) && ((x % T4) < T4 - T4 / 4));
            g_tex[5][y][x] = (unsigned char)(slot ? 50 + ((x * 5) & 15) : 150);
        }
    }
    /* --- piedra rugosa --- */
    for (y = 0; y < DEK_TEX_H; y++) {
        for (x = 0; x < DEK_TEX_W; x++) {
            float n = dek_fbm((float)x * 0.07f, (float)y * 0.07f, 907u);
            float g = dek_ruido((float)x * 0.55f, (float)y * 0.55f, 331u);
            int v = 70 + (int)(n * 120.0f + g * 40.0f);
            g_tex[6][y][x] = (unsigned char)(v > 255 ? 255 : v);
        }
    }
    /* --- emblema: circulo con cruz --- */
    for (y = 0; y < DEK_TEX_H; y++) {
        for (x = 0; x < DEK_TEX_W; x++) {
            int dx = x - T2, dy = y - T2;
            int d2 = dx * dx + dy * dy;
            int rc = 300 * fin * fin;
            int cross = (abs(dx) < 5 * fin && abs(dy) < 20 * fin) ||
                        (abs(dy) < 5 * fin && abs(dx) < 20 * fin);
            int v = (d2 < rc) ? (cross ? 250 : 120) : 70;
            if (d2 > rc && d2 < rc + 80 * fin * fin) v = 200;
            g_tex[7][y][x] = (unsigned char)v;
        }
    }
    /* --- tuberias --- */
    for (y = 0; y < DEK_TEX_H; y++) {
        for (x = 0; x < DEK_TEX_W; x++) {
            int p = x % T4;
            int v = 80 + (int)(50 * sin(p * 0.39)) + ((y % T4 == 0) ? 60 : 0);
            g_tex[8][y][x] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
    }
}

/* ============================================================
   mapa
   ============================================================ */
/* La geometria vertical del mapa. Todo esto era imposible con el motor
   plano: el suelo y el techo ya no son una sola altura.
     - anfiteatro al este: tres terrazas que suben hacia el muro (filas 7-10)
     - escalones para subir a cada terraza, y el borde alto corta el paso
     - foso al sur (filas 19-21, columnas 11-13) que obliga a rodear
     - torre de techo alto (filas 8-11, columnas 16-19): el techo sube
   Los valores son medios escalones (0.30 por escalon). */
static void alturas_init(void)
{
    int x, y;

    /* --- ANFITEATRO (este del mapa, filas 7-10, columnas 15-21) ---
       Tres terrazas que suben hacia el norte. La 3 (la mas alta) corre
       pegada al muro de la fila 7, que es donde esta la llave del nivel 1.
       La rampa de subida usa la columna 20, que esta libre en toda la
       franja (la columna 18 no: hay un bloque solido en (18..19, 4..5)). */
    for (x = 15; x <= 21; x++) g_floor_z[10][x] = 1;      /* terraza 1 */
    for (x = 15; x <= 21; x++) g_floor_z[9][x]  = 2;      /* terraza 2 */
    for (x = 15; x <= 21; x++) g_floor_z[8][x]  = 3;      /* terraza 3 */

    /* rampa por la columna 20: medio escalon por celda, subible siempre */
    g_floor_z[10][20] = 1;
    g_floor_z[9][20]  = 1;
    g_floor_z[8][20]  = 2;

    /* bajada secundaria por la columna 15, para no tener un solo camino */
    g_floor_z[10][15] = 0;
    g_floor_z[9][15]  = 1;

    /* --- FOSO (sur, filas 19-21, columnas 11-13) ---
       Un escalon y luego dos abajo: se entra y se sale por el lado oeste,
       pero no se salta directo desde el borde. */
    for (y = 19; y <= 21; y++)
        for (x = 11; x <= 13; x++)
            if (g_map[y][x] == 0) g_floor_z[y][x] = (y == 19) ? -1 : -2;

    /* --- TORRE de techo alto (filas 8-11, columnas 16-19) ---
       El techo sube cuatro escalones: el pasillo se ve mucho mas alto. */
    for (y = 8; y <= 11; y++)
        for (x = 16; x <= 19; x++)
            if (g_map[y][x] == 0) g_ceil_z[y][x] = 4;
}

#define NIVELES 3
/* v9: la cuota de bajas (g_meta), los puntos de salida/llave/puerta por nivel
   y los puntos de spawn YA NO viven en el motor. Son datos del kit de juego
   (games/fps-kit). Aqui solo queda el contador generico de nivel. */
static double g_nivel_t;
static int    g_key_taken[NIVELES];

/* ---- disparadores del mundo -------------------------------------------
   El motor solo sabe de disparadores: un punto con radio que el jugador
   puede tocar. Si el juego no pone ninguno, no hay nada que tocar y el
   nivel es una caja de arena. El SIGNIFICADO (llave, puerta, meta) lo pone
   el juego; aqui solo se guardan y se avisan. */
static dek_disparador_t g_disp[DEK_MAX_DISP];
static int g_ndisp;
static int g_salida_avisada;
static int g_cerca_salida_dirty = 1;
/* linterna: 0 = luz de siempre, 1 = solo el haz del jugador */
static double g_linterna;
static double g_alcance;
/* 1 = el mapa actual viene de un nivel cargado desde datos */
static int g_nivel_cargado;
int dek_nivel_marca_cargado(void) { g_nivel_cargado = 1; return 1; }
/* Volver al nivel historico de pruebas. Sin esto, tras cargar un nivel de
   datos el motor se quedaba pegado a el para siempre: las pruebas que
   cargan un nivel y luego llaman a dek_init() se encontraban con el mapa
   de la prueba anterior (fallaba en el telefono, donde el orden de las
   pruebas es el mismo pero el estado pesa mas). */
int  dek_nivel_es_historico(void) { return g_nivel_cargado ? 0 : 1; }

void dek_nivel_olvida(void)
{
    int y, x;
    g_nivel_cargado = 0;
    /* No basta con bajar la bandera: los DATOS del nivel cargado siguen en
       las tablas. Si se dejan, el nivel historico hereda spawn, salida,
       materiales y objetos del otro (el bot del clasico aparecia dentro de
       una pared y moria). Se vuelve todo a cero y map_init reconstruye. */
    for (y = 0; y < DEK_MAP_H; y++)
        for (x = 0; x < DEK_MAP_W; x++) {
            g_mat_piso[y][x] = 0;
            g_mat_pared[y][x] = 3;
            g_mat_techo[y][x] = 0;
        }
    g_nivel_spawn_x = 0; g_nivel_spawn_y = 0; g_nivel_spawn_dir = 0;
    g_nivel_salida_x = -1; g_nivel_salida_y = -1;
    g_nivel_llave_x = -1;  g_nivel_llave_y = -1;
    g_nivel_puerta_c = -1; g_nivel_puerta_f = -1;
    g_nivel_nobj = 0;
    g_nivel_nenem = 0;
    g_nivel_nombre[0] = 0;
}

/* ============================================================
   v8.3 — EXPORTAR EL NIVEL A DATOS
   Escribe el nivel actual (el que estaba cosido arriba) como nivel.json
   del formato dek-nivel/1. Sirve para dos cosas: convertir de una vez el
   nivel historico a datos, y dejar al editor un ejemplo real del formato.
   RLE: "12a3b" = 12 celdas de valor a y 3 de valor b, sobre el caracter
   '0'+valor. Un nivel entero son ~2 KB en vez de 576 numeros.
   ============================================================ */
static void escribe_rle(FILE *f, signed char *t, int n)
{
    int i = 0;
    while (i < n) {
        int j = i, v = t[i];
        while (j < n && t[j] == v) j++;
        /* separador ':' OBLIGATORIO: los materiales son digitos y sin el,
           "50"+":"+"1" se leeria como 501 copias de 1 */
        fprintf(f, "%d:%d", j - i, v < 0 ? 0 : (v > 9 ? 9 : v));
        i = j;
    }
}

/* Guarda el nivel ACTUAL (el que sea: el historico, uno cargado de datos o
   el que se acaba de editar) en formato dek-nivel/1. Esto es lo que usa el
   editor para "compilar": el fichero que sale es el que come el motor. */
static void escribe_cadena_json(FILE *f, const char *txt)
{
    for (; *txt; txt++) {
        if (*txt == '"' || *txt == '\\') fputc('\\', f);
        fputc(*txt, f);
    }
}

/* Medidas reales del nivel. El mapa vive en una tabla de 48x48, pero un
   nivel de datos puede ser mas pequeno; lo que sobra no es mapa. */
static int nivel_an(void) { return g_nivel_ancho > 0 ? g_nivel_ancho : DEK_MAP_W; }
static int nivel_al(void) { return g_nivel_alto  > 0 ? g_nivel_alto  : DEK_MAP_H; }

/* RLE de una tabla 48x48 recortada a ancho x alto: recorre fila a fila el
   trozo que de verdad pertenece al nivel. */
static void escribe_rle_filas(FILE *f, const signed char *tabla, int an, int al)
{
    int x, y, n = 0, v = 0, primero = 1;
    for (y = 0; y < al; y++) {
        for (x = 0; x < an; x++) {
            int c = tabla[y * DEK_MAP_W + x];
            if (c < 0) c = 0;
            if (c > 9) c = 9;
            if (!primero && c == v) { n++; continue; }
            if (!primero) fprintf(f, "%d:%d", n, v);
            primero = 0; n = 1; v = c;
        }
    }
    if (!primero) fprintf(f, "%d:%d", n, v);
}

int dek_nivel_exporta(const char *ruta)
{
    FILE *f = fopen(ruta, "wb");
    int x, y, k, primero;
    if (!f) return 0;

    fprintf(f, "{\n  \"formato\": \"dek-nivel/1\",\n  \"nombre\": \"");
    escribe_cadena_json(f, g_nivel_nombre[0] ? g_nivel_nombre : "sin-titulo");
    fprintf(f, "\",\n");
    fprintf(f, "  \"ancho\": %d, \"alto\": %d, \"celda\": 1.0, \"escalon\": 0.30,\n",
            nivel_an(), nivel_al());
    fprintf(f, "  \"cielo\": \"%s\",\n", g_nivel_cielo[0] ? g_nivel_cielo : "negro");

    fprintf(f, "  \"muros\": \"");
    for (y = 0; y < nivel_al(); y++)
        for (x = 0; x < nivel_an(); x++)
            fprintf(f, "%d", g_map[y][x] ? 1 : 0);
    fprintf(f, "\",\n");

    fprintf(f, "  \"piso\": \"");     escribe_rle_filas(f, &g_floor_z[0][0], nivel_an(), nivel_al());
    fprintf(f, "\",\n  \"techo\": \"");  escribe_rle_filas(f, &g_ceil_z[0][0], nivel_an(), nivel_al());
    fprintf(f, "\",\n  \"mat_piso\": \""); escribe_rle_filas(f, &g_mat_piso[0][0], nivel_an(), nivel_al());
    fprintf(f, "\",\n  \"mat_pared\": \""); escribe_rle_filas(f, &g_mat_pared[0][0], nivel_an(), nivel_al());
    fprintf(f, "\",\n  \"mat_techo\": \""); escribe_rle_filas(f, &g_mat_techo[0][0], nivel_an(), nivel_al());
    fprintf(f, "\",\n");

    fprintf(f, "  \"spawn\": [%g, %g, %g],\n", g_nivel_spawn_x, g_nivel_spawn_y, g_nivel_spawn_dir);
    fprintf(f, "  \"meta\": %d,\n", g_nivel_meta);
    if (g_nivel_salida_x > 0.0)
        fprintf(f, "  \"salida\": [%g, %g],\n", g_nivel_salida_x, g_nivel_salida_y);
    if (g_nivel_llave_x > 0.0)
        fprintf(f, "  \"llave\": [%g, %g],\n", g_nivel_llave_x, g_nivel_llave_y);
    if (g_nivel_puerta_f > 0)
        fprintf(f, "  \"puerta\": [%d, %d],\n", g_nivel_puerta_c, g_nivel_puerta_f);

    fprintf(f, "  \"enemigos\": [");
    primero = 1;
    for (k = 0; k < g_nivel_nenem; k++) {
        fprintf(f, "%s{\"tipo\":%d,\"x\":%g,\"y\":%g}", primero ? "" : ", ",
                g_nivel_enem[k].tipo, g_nivel_enem[k].x, g_nivel_enem[k].y);
        primero = 0;
    }
    fprintf(f, "],\n  \"objetos\": [");
    primero = 1;
    for (k = 0; k < g_nivel_nobj; k++) {
        const dek_obj_t *o = &g_nivel_obj[k];
        fprintf(f, "%s{\"nombre\":\"", primero ? "\n    " : ",\n    ");
        escribe_cadena_json(f, o->nombre);
        fprintf(f, "\",\"textura\":\"");
        escribe_cadena_json(f, o->textura);
        fprintf(f, "\",\"x\":%g,\"y\":%g,\"alto\":%g,\"radio\":%g,\"bloquea\":%s}",
                o->x, o->y, o->alto, o->radio, o->bloquea ? "true" : "false");
        primero = 0;
    }
    fprintf(f, "%s]\n}\n", primero ? "" : "\n  ");
    fclose(f);
    return 1;
}

static void map_init(void)
{
    static const char *rows[DEK_MAP_H] = {
        "111111111111111111111111",
        "1......................1",
        "1..22222....11111......1",
        "1..2...2....1...1......1",
        "1..2...2....1...1..333.1",
        "1..2...2....1...1..3...1",
        "1..22222....11111..3...1",
        "1..................3...1",
        "1..........44444....5..1",
        "1..........4...4.......1",
        "1..........4...4.......1",
        "1..........44444.......1",
        "1......................1",
        "1..7777................1",
        "1..7..7....66666.......1",
        "1..7..7....6...6.......1",
        "1..7777....6...6.......1",
        "1..........66666.......1",
        "1......................1",
        "1....8888..............1",
        "1....8..8..............1",
        "1....8888..............1",
        "1......................1",
        "111111111111111111111111"
    };
    int y, x;
    /* Si ya hay un nivel cargado desde datos (.dekn/.json), el mapa, los
       materiales y el spawn son SUYOS: el motor no los pisa con el nivel
       historico de pruebas. */
    if (g_nivel_cargado) { alturas_init(); return; }
    /* El nivel historico ocupa la esquina superior izquierda del mapa
       grande; el resto es roca maciza. Antes esto leia rows[y] con y hasta
       DEK_MAP_H-1 sobre un array de 24 filas: desbordamiento real que solo
       se veia al agrandar el mapa (lo caza ASan). */
    for (y = 0; y < DEK_MAP_H; y++)
        for (x = 0; x < DEK_MAP_W; x++) {
            char c = (y < 24 && x < 24) ? rows[y][x] : '#';
            g_map[y][x] = (c == '.' || c == 0) ? 0
                        : (c == '#') ? 1 : (c - '0');
            g_floor_z[y][x] = 0;
            g_ceil_z[y][x] = 0;
        }
    alturas_init();

    level_reset();
}

/* puntos de aparicion de enemigos: en pasillos con linea de vision */

static void spawn_thing(int slot, int xi, int yi, int kind)
{
    dek_thing_t *t = &g_things[slot];
    t->x = xi + 0.5; t->y = yi + 0.5;
    t->alive = 1; t->hp = g_enemy[kind].hp; t->state = AI_IDLE;
    t->frame = 0; t->kind = kind;
    t->hurt_t = 0; t->attack_t = 0; t->cool = 0; t->anim = 0; t->spit_t = 0;
    g_nthings = max_int(g_nthings, slot + 1);
}

/* devuelve el slot libre, o -1 */
static int free_thing(void)
{
    int i;
    for (i = 0; i < MAX_THINGS; i++) if (!g_things[i].alive) return i;
    return -1;
}

/* ---- API genérica de entidades (v9) -------------------------------------
   El juego crea enemigos con esto; el motor no decide cuotas ni sitios. */
int dek_crea_enemigo(int kind, int cx, int cy)
{
    int slot = free_thing();
    if (slot < 0) return -1;
    if (kind < 0 || kind > 3) kind = 0;
    spawn_thing(slot, cx, cy, kind);
    return slot;
}

int dek_enemigos_vivos(void)
{
    int i, n = 0;
    for (i = 0; i < g_nthings; i++) if (g_things[i].alive) n++;
    return n;
}

int dek_hay_slot_enemigo(void) { return free_thing() >= 0; }

static void level_reset(void)
{
    int i;
    g_nthings = 0; g_npickup = 0;
    g_kills = 0;
    for (i = 0; i < MAX_THINGS; i++) g_things[i].alive = 0;
    for (i = 0; i < MAX_SHOTS; i++) g_shots[i].active = 0;
    for (i = 0; i < MAX_PARTS; i++) g_parts[i].life = 0;
    g_pain_flash = 0; g_fire_flash = 0; g_pending_shot = 0; g_hit_marker = 0;

    g_pickup[g_npickup].x = 4.5;  g_pickup[g_npickup].y = 20.5;
    g_pickup[g_npickup].kind = 0; g_pickup[g_npickup].taken = 0; g_npickup++;
    g_pickup[g_npickup].x = 20.5; g_pickup[g_npickup].y = 2.5;
    g_pickup[g_npickup].kind = 1; g_pickup[g_npickup].taken = 0; g_npickup++;
    g_pickup[g_npickup].x = 10.5; g_pickup[g_npickup].y = 4.5;
    g_pickup[g_npickup].kind = 2; g_pickup[g_npickup].taken = 0; g_npickup++;
}

/* ============================================================
   niveles: objetivo = matar N, coger la llave, abrir la puerta
   y llegar a la salida
   ============================================================ */
/* coloca la puerta cerrada en el mapa del nivel */
static int set_cell(int cx, int cy, int v)
{
    if (cx < 0 || cy < 0 || cx >= DEK_MAP_W || cy >= DEK_MAP_H) return 0;
    g_map[cy][cx] = v;
    return 1;
}

void level_start(int n)
{
    int i;
    if (n >= NIVELES) n = NIVELES - 1;
    g_level = n;
    g_nivel_t = 0;
    g_sin_balas = 0;
    g_p.health = 100;
    g_p.ammo = 60;
    /* el punto de salida del jugador lo dicen los DATOS del nivel; si no
       hay datos, el de siempre */
    g_p.x = (g_nivel_spawn_x != 0.0) ? g_nivel_spawn_x : 2.5;
    g_p.y = (g_nivel_spawn_y != 0.0) ? g_nivel_spawn_y : 12.5;
    g_p.dir = g_nivel_spawn_dir;
    g_p.cool = 0;
    g_pain_flash = 0;

    level_reset();
    cerrar_puertas();
    /* Los disparadores salen de los DATOS del nivel (.dekn/.json): el motor
       no inventa llaves ni salidas, solo las coloca donde le digan. El
       juego puede despues moverlas, quitarlas o reinterpretarlas. */
    g_ndisp = 0;
    if (g_nivel_llave_x > 0.0) {
        dek_disparador_t *d = &g_disp[g_ndisp++];
        memset(d, 0, sizeof *d);
        d->id = 1; d->x = g_nivel_llave_x; d->y = g_nivel_llave_y;
        d->radio = 0.65; d->tomado = g_key_taken[n]; d->dibujo = 1;
    }
    if (g_nivel_salida_x > 0.0) {
        dek_disparador_t *d = &g_disp[g_ndisp++];
        memset(d, 0, sizeof *d);
        d->id = 2; d->x = g_nivel_salida_x; d->y = g_nivel_salida_y;
        d->radio = 0.9; d->es_salida = 1;
    }
    if (g_nivel_puerta_f > 0) {
        dek_disparador_t *d = &g_disp[g_ndisp++];
        memset(d, 0, sizeof *d);
        d->id = 3; d->x = g_nivel_puerta_c + 0.5; d->y = g_nivel_puerta_f + 0.5;
        /* radio de 3 celdas: la puerta corta el pasillo y hay que poder
           abrirla desde donde uno se queda parado, no solo de narices */
        d->radio = 3.0; d->abre_celdas = 1; d->nceldas = 3;
        d->celda[0][0] = g_nivel_puerta_c - 1; d->celda[0][1] = g_nivel_puerta_f;
        d->celda[1][0] = g_nivel_puerta_c;     d->celda[1][1] = g_nivel_puerta_f;
        d->celda[2][0] = g_nivel_puerta_c + 1; d->celda[2][1] = g_nivel_puerta_f;
    }
    g_salida_avisada = 0;
    g_cerca_salida_dirty = 1;
    (void)i;
    /* el aviso va AL FINAL: el juego coloca sus disparadores y el motor no
       se los borra despues (antes iba al principio y se perdian) */
    dek_avisa_nivel(g_level);
}

static void matar_jugador(void)
{
    dek_avisa_muerte_jugador();
    g_p.health = 0;
    dek_audio_play(SFX_GAME_OVER, 1.0);
    g_lives--;
    if (g_lives <= 0) { g_state = GS_OVER; g_state_t = 0; }
    else {
        /* respawn suave: mismo nivel, vida y municion recargadas */
        level_start(g_level);
        g_pain_flash = 22;
    }
}

/* ============================================================
   inicializacion publica
   ============================================================ */
void dek_init(void)
{
    trig_init();
    pal_init();
    tex_init();
    map_init();
    dek_camara_fps(&g_camara);   /* v9: cámara FPS por defecto (lo de siempre) */
    g_p.x = 2.5; g_p.y = 12.5; g_p.dir = 0.0;
    g_p.move = 0; g_p.strafe = 0; g_p.turn = 0;
    g_state = GS_PLAY;
    g_lives = 3;
    g_level = 0;
    nan_audio_hook();
    if (!g_nivel_cargado) {
        /* el nivel por defecto trae sus propios datos de salida, llave y
           puerta; si el mapa vino de datos, mandan los datos */
        g_nivel_salida_x = 21.5; g_nivel_salida_y = 21.5;
        g_nivel_llave_x = 20.5;  g_nivel_llave_y = 2.5;
        g_nivel_puerta_c = 13;   g_nivel_puerta_f = 22;
    }
    level_start(0);
    g_p.health = 100; g_p.ammo = 60; g_p.fps = 0; g_p.cool = 0;
    crea_pilar();            /* mallas 3D, ver MODELOS 3D del juego */
    crea_totem();
}

/* ---- API de disparadores: lo que un juego usa para montar su nivel ---- */
int dek_pon_disparador(int id, double x, double y, double radio)
{
    dek_disparador_t *d;
    if (g_ndisp >= DEK_MAX_DISP) return 0;
    d = &g_disp[g_ndisp++];
    memset(d, 0, sizeof *d);
    d->id = id; d->x = x; d->y = y; d->radio = radio;
    return 1;
}
void dek_disparador_dibujo(int id, int dibujo)
{
    int i;
    for (i = 0; i < g_ndisp; i++) if (g_disp[i].id == id) g_disp[i].dibujo = dibujo;
}
/* el juego recoloca un disparador que viene de los datos del nivel */
void dek_disparador_mueve(int id, double x, double y)
{
    int i;
    for (i = 0; i < g_ndisp; i++)
        if (g_disp[i].id == id) { g_disp[i].x = x; g_disp[i].y = y; return; }
}
void dek_disparador_puerta(int id, double x, double y, int nc, const int *celdas)
{
    int i;
    for (i = 0; i < g_ndisp; i++) if (g_disp[i].id == id) {
        int k;
        g_disp[i].abre_celdas = 1; g_disp[i].radio = 3.0;
        g_disp[i].x = x; g_disp[i].y = y;
        g_disp[i].nceldas = (nc > DEK_DISP_MAXC) ? DEK_DISP_MAXC : nc;
        for (k = 0; k < g_disp[i].nceldas; k++) {
            g_disp[i].celda[k][0] = celdas[k * 2];
            g_disp[i].celda[k][1] = celdas[k * 2 + 1];
        }
        return;
    }
}
void dek_disparador_quita(int id)
{
    int i;
    for (i = 0; i < g_ndisp; i++) if (g_disp[i].id == id) {
        g_disp[i].tomado = 1; g_disp[i].activo = 1;
    }
}
int dek_disparador_tomado(int id)
{
    int i;
    for (i = 0; i < g_ndisp; i++) if (g_disp[i].id == id)
        return g_disp[i].tomado || g_disp[i].activo;
    return 0;
}
void dek_celda_pon(int cx, int cy, int material)
{
    if (cx < 0 || cy < 0 || cx >= DEK_MAP_W || cy >= DEK_MAP_H) return;
    g_map[cy][cx] = (signed char)material;
}

/* ---- lo que necesita un EDITOR: tocar el mundo desde fuera ---- */
int dek_mapa_ancho(void) { return g_nivel_ancho > 0 ? g_nivel_ancho : DEK_MAP_W; }
int dek_mapa_alto(void)  { return g_nivel_alto  > 0 ? g_nivel_alto  : DEK_MAP_H; }

void dek_material_pared_pon(int cx, int cy, int m) { if (cx>=0&&cy>=0&&cx<DEK_MAP_W&&cy<DEK_MAP_H) g_mat_pared[cy][cx]=(signed char)m; }
void dek_material_piso_pon(int cx, int cy, int m)  { if (cx>=0&&cy>=0&&cx<DEK_MAP_W&&cy<DEK_MAP_H) g_mat_piso[cy][cx]=(signed char)m; }
void dek_material_techo_pon(int cx, int cy, int m) { if (cx>=0&&cy>=0&&cx<DEK_MAP_W&&cy<DEK_MAP_H) g_mat_techo[cy][cx]=(signed char)m; }
void dek_altura_suelo_pon(int cx, int cy, int z)   { if (cx>=0&&cy>=0&&cx<DEK_MAP_W&&cy<DEK_MAP_H) g_floor_z[cy][cx]=(signed char)z; }
void dek_altura_techo_pon(int cx, int cy, int z)   { if (cx>=0&&cy>=0&&cx<DEK_MAP_W&&cy<DEK_MAP_H) g_ceil_z[cy][cx]=(signed char)z; }

void dek_spawn_pon(double x, double y, double dir)
{
    g_nivel_spawn_x = x; g_nivel_spawn_y = y; g_nivel_spawn_dir = dir;
    g_p.x = x; g_p.y = y; g_p.dir = dir;          /* el editor ve donde lo pone */
}
void dek_salida_pon(double x, double y)
{
    int i;
    g_nivel_salida_x = x; g_nivel_salida_y = y;
    for (i = 0; i < g_ndisp; i++) if (g_disp[i].es_salida) {
        g_disp[i].x = x; g_disp[i].y = y; return;
    }
}

/* color de la rampa de un material, para que el editor pinte la paleta */
int dek_ramp_de_material(int m) { return dek_ramp_material(m); }

/* ---- tablas publicas para que el juego coloree SU interfaz ---- */
static const int g_ramp_base[8] = { RAMP_GREY, RAMP_BRICK, RAMP_TECH, RAMP_BLUE,
                                    RAMP_RED, RAMP_AMBER, RAMP_TEAL, RAMP_DARK };

unsigned char dek_color(int rampa, int tono)
{
    if (rampa < 0 || rampa > 7) rampa = 0;
    if (tono < 0) tono = 0;
    if (tono > 31) tono = 31;
    return (unsigned char)(g_ramp_base[rampa] + tono);
}

void dek_limpia(unsigned char color)
{
    int y, x;
    for (y = 0; y < DEK_H; y++)
        for (x = 0; x < DEK_W; x++) g_fb[y][x] = color;
}

/* Que celda estas mirando: avanza por el rayo de la vista hasta chocar con
   una pared solida o recorrer el alcance. Sirve para editar en 3D (pintar
   lo que ves) y para cualquier juego que quiera saberlo. */
int dek_celda_mirada(int *cx, int *cy)
{
    double dx = fcos(g_p.dir), dy = fsin(g_p.dir);
    double x = g_p.x, y = g_p.y;
    double alcance = 8.0, paso = 0.08;
    while (alcance > 0.0) {
        int cxi = (int)x, cyi = (int)y;
        if (cxi < 0 || cyi < 0 || cxi >= DEK_MAP_W || cyi >= DEK_MAP_H) return 0;
        if (g_map[cyi][cxi] != 0) { *cx = cxi; *cy = cyi; return 1; }
        x += dx * paso; y += dy * paso;
        alcance -= paso;
    }
    return 0;
}

int dek_nivel_obj_pon(const char *nombre, double x, double y,
                      double alto, double radio, int bloquea)
{
    dek_obj_t *o;
    if (g_nivel_nobj >= DEK_MAX_OBJ) return 0;
    o = &g_nivel_obj[g_nivel_nobj++];
    snprintf(o->nombre, sizeof o->nombre, "%s", nombre ? nombre : "objeto");
    snprintf(o->textura, sizeof o->textura, "piedra");
    o->x = x; o->y = y; o->alto = alto; o->radio = radio; o->bloquea = bloquea ? 1 : 0;
    return 1;
}

int  dek_nthings(void) { return g_nthings; }
int  dek_thing_alive(int i) { return (i >= 0 && i < g_nthings) ? g_things[i].alive : 0; }
void dek_thing_pos(int i, double *x, double *y)
{
    if (i >= 0 && i < g_nthings) { *x = g_things[i].x; *y = g_things[i].y; }
}
int  dek_kills(void) { return g_kills; }

/* utilidades de banco de pruebas: colocar cosas a mano */
void dek_gallery_clear(void)
{
    int i;
    for (i = 0; i < MAX_THINGS; i++) g_things[i].alive = 0;
    g_nthings = 0; g_npickup = 0;
}
/* deja una sala rectangular despejada: sirve para juzgar los sprites
   sin que el laberinto tape a los enemigos */
void dek_gallery_sala(int x0, int y0, int x1, int y1)
{
    int x, y;
    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++)
            if (x > 0 && y > 0 && x < DEK_MAP_W - 1 && y < DEK_MAP_H - 1)
                set_cell(x, y, 0);
}

void dek_gallery_add(double x, double y, int kind, int state)
{
    int slot = free_thing();
    if (slot < 0) return;
    g_things[slot].x = x; g_things[slot].y = y;
    g_things[slot].alive = 1; g_things[slot].hp = 100;
    g_things[slot].state = state; g_things[slot].kind = kind;
    g_things[slot].hurt_t = (state == 3) ? 0.5 : 0;
    g_things[slot].attack_t = 0; g_things[slot].cool = 0;
    g_things[slot].anim = 1.0;
    g_nthings = max_int(g_nthings, slot + 1);
}
/* ---------------- puentes para DekScript ---------------- */
static dek_input_t g_in_actual;
static int ds_vm_activa(void);
static int g_vm_on;
static int ds_vm_activa(void) { return g_vm_on; }
void dek_vm_enciende(int on) { g_vm_on = on; }
static char g_msg[96];
static double g_msg_t;
static int  g_puntos;

void dek_mensaje(const char *txt)
{
    if (!txt) return;
    strncpy(g_msg, txt, sizeof g_msg - 1);
    g_msg[sizeof g_msg - 1] = 0;
    g_msg_t = 3.5;                      /* segundos en pantalla */
}
int dek_hud_mensaje_vivo(void) { return g_msg_t > 0.0; }
void dek_hud_mensaje(const char *txt) { dek_mensaje(txt); }
double dek_altura_suelo(double x, double y);   /* declarada abajo */
void   dek_suma_puntos(int n)        { g_puntos += n; }
int    dek_puntos(void)              { return g_puntos; }
void   dek_pon_vida(int v)
{
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    g_p.health = v;
}
int dek_tecla_pulsada(void) { return g_in_actual.fire; }
void dek_input_copia(const dek_input_t *in) { if (in) g_in_actual = *in; }

void dek_set_player(double x, double y, double dir)
{
    g_p.x = x; g_p.y = y; g_p.dir = dir;
    /* La altura de los pies tiene que salir del suelo de la celda. Sin esto
       la camara se quedaba a z=0: en una terraza de 3 escalones (0.90) la
       camara acababa 1.20 m POR DEBAJO del suelo y la mitad de la pantalla
       salia negra. Cualquier captura o prueba con esta funcion estaba
       midiendo un caso imposible. */
    g_pz = (double)piso_celda((int)x, (int)y) * Z_ESCALON;
}

/* linea de vision libre entre dos puntos: muestreo denso del segmento */
int dek_vision(double x1, double y1, double x2, double y2)
{
    int i, n = (int)(sqrt((x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1)) / 0.12);
    if (n < 2) n = 2;
    if (n > 400) n = 400;
    for (i = 1; i < n; i++) {
        double t = (double)i / n;
        if (blocked(x1 + (x2 - x1) * t, y1 + (y2 - y1) * t)) return 0;
    }
    return 1;
}

int dek_celda_libre(int x, int y)
{
    if (x < 0 || y < 0 || x >= DEK_MAP_W || y >= DEK_MAP_H) return 0;
    return g_map[y][x] == 0;
}

/* Ruta mas corta en el mapa (BFS de 576 celdas: cuesta nada).
   Devuelve en (*wx,*wy) el centro de la siguiente celda a la que ir.
   Sirve al bot de prueba y, si hiciera falta, a la IA. */
int dek_ruta(double x1, double y1, double x2, double y2,
              double *wx, double *wy)
{
    static int cola[DEK_MAP_W * DEK_MAP_H];
    static short prev[DEK_MAP_H][DEK_MAP_W];
    int cabeza = 0, cola_n = 0;
    int sx = (int)x1, sy = (int)y1, gx = (int)x2, gy = (int)y2;
    int dxs[4] = { 1, -1, 0, 0 }, dys[4] = { 0, 0, 1, -1 };
    int i, d;

    /* Una puerta cerrada (material 9) es transitable para el planificador:
       el motor no sabe si el juego dara permiso para abrirla, y quedarse
       plantado delante sin planificar seria peor. Decide el juego. */
#define CELDA_OK(cx, cy) (dek_celda_libre((cx), (cy)) || \
        ((cx) >= 0 && (cy) >= 0 && (cx) < DEK_MAP_W && (cy) < DEK_MAP_H && \
         g_map[(cy)][(cx)] == 9))

    /* El destino suele ser un disparador en medio de una celda: si el punto
       exacto cae en una esquina solida (gx=46 con la celda 46 libre pero el
       punto 46.5 justo en el borde), el BFS se negaba a planificar. Se
       buscan las celdas libres alrededor del destino. */
    if (!CELDA_OK(sx, sy)) {
        int k;
        static const int dx8[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
        static const int dy8[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
        for (k = 0; k < 8 && !CELDA_OK(sx, sy); k++)
            if (CELDA_OK(sx + dx8[k], sy + dy8[k])) { sx += dx8[k]; sy += dy8[k]; }
        if (!CELDA_OK(sx, sy)) return 0;
    }
    if (!CELDA_OK(gx, gy)) {
        int k;
        static const int dx8[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
        static const int dy8[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
        for (k = 0; k < 8 && !CELDA_OK(gx, gy); k++)
            if (CELDA_OK(gx + dx8[k], gy + dy8[k])) { gx += dx8[k]; gy += dy8[k]; }
        if (!CELDA_OK(gx, gy)) return 0;
    }

    for (i = 0; i < DEK_MAP_H; i++)
        for (d = 0; d < DEK_MAP_W; d++) prev[i][d] = -1;

    prev[sy][sx] = (short)(sy * DEK_MAP_W + sx);   /* marca de visitado */
    cola[cola_n++] = sy * DEK_MAP_W + sx;

    while (cabeza < cola_n) {
        int cel = cola[cabeza++];
        int cx = cel % DEK_MAP_W, cy = cel / DEK_MAP_W;
        if (cx == gx && cy == gy) break;
        for (d = 0; d < 4; d++) {
            int nx = cx + dxs[d], ny = cy + dys[d];
            if (!CELDA_OK(nx, ny)) continue;
            if (prev[ny][nx] != -1) continue;
            /* alturas: el bot no planea rutas que suban un escalon
               demasiado alto ni que se despeñen por un borde */
            {
                int dz = piso_celda(nx, ny) - piso_celda(cx, cy);
                if (dz > Z_SUBIDA_MAX || dz < -(int)(Z_SALTO / Z_ESCALON) - 1) continue;
            }
            prev[ny][nx] = (short)cel;
            cola[cola_n++] = ny * DEK_MAP_W + nx;
        }
    }
    if (prev[gy][gx] == -1) return 0;               /* sin ruta */

    /* retroceder desde la meta hasta la primera celda tras la salida */
    {
        int cel = gy * DEK_MAP_W + gx;
        int inicio = sy * DEK_MAP_W + sx;
        while (prev[cel / DEK_MAP_W][cel % DEK_MAP_W] != inicio &&
               cel != inicio)
            cel = prev[cel / DEK_MAP_W][cel % DEK_MAP_W];
        if (cel == inicio) return 0;                /* ya estamos encima */
        *wx = (cel % DEK_MAP_W) + 0.5;
        *wy = (cel / DEK_MAP_W) + 0.5;
    }
    return 1;
}

/* hay sitio para caminar 1.2 celdas en esa direccion? */
int dek_camino_libre(double x, double y, double tx, double ty, double ang, double largo)
{
    double dx = fcos(ang), dy = fsin(ang);
    int i, n = (int)(largo / 0.15);
    (void)tx; (void)ty;
    if (n < 1) n = 1;
    if (n > 60) n = 60;
    for (i = 1; i <= n; i++) {
        double t = i * 0.15;
        if (blocked(x + dx * t, y + dy * t)) return 0;
    }
    return 1;
}

int  dek_estado(void) { return g_state; }
int  dek_nivel(void) { return g_level; }
/* El juego manda sobre el avance: pasar de nivel, reiniciar y escribir en
   el HUD son peticiones SUYAS al motor, no decisiones del motor. */
void dek_avanza_nivel(void) { level_start(g_level + 1); g_state = GS_PLAY; }
void dek_reinicia(int nivel)
{
    g_lives = 3;
    level_start(nivel);
    g_state = GS_PLAY;
}

/* --- lo que un juego necesita saber del mundo, sin saber del motor --- */
double dek_velocidad_jugador(void)
{
    double v = fabs(g_p.move) + fabs(g_p.strafe) * 0.8;
    return (v > 1.0) ? 1.0 : v;
}
double dek_pared_cerca(void)
{
    /* distancia a la pared mas cercana en las 4 direcciones, en celdas */
    double d = 99.0;
    int k;
    static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
    for (k = 0; k < 4; k++) {
        double t;
        for (t = 0.15; t < 4.0; t += 0.15)
            if (blocked(g_p.x + dx[k] * t, g_p.y + dy[k] * t)) {
                if (t < d) d = t;
                break;
            }
    }
    return d;
}
double dek_cerca_salida(void)
{
    double dx = g_nivel_salida_x - g_p.x, dy = g_nivel_salida_y - g_p.y;
    return sqrt(dx * dx + dy * dy);
}
static void draw_bar(int x, int y, int w, int h, double frac, int ramp, int bg);

/* Aviso a DekScript de un evento del mundo con un numero: asi un juego
   puede escribir sus reglas en el lenguaje en vez de en C. */
void ds_evento(const char *nombre, int valor)
{
    val_t v[1];
    v[0].t = VT_NUM; v[0].n = (double)valor; v[0].s = NULL;
    if (ds_ncodigo() > 0) ds_emite(nombre, 1, v);
}

/* linterna: si el juego la enciende, la niebla se vuelve un haz */
void dek_linterna(int on, double alcance)
{
    g_linterna = on ? 1.0 : 0.0;
    g_alcance = alcance > 0 ? alcance : 14.0;
}
double dek_luz_en(double x, double y)
{
    double d = (x - g_p.x) * (x - g_p.x) + (y - g_p.y) * (y - g_p.y);
    if (g_linterna <= 0.0) return 1.0;
    return 1.0 / (1.0 + d * 0.5 / (g_alcance * g_alcance * 0.1));
}
/* estado de la linterna para el backend GPU: 1 = encendida, alcance en
   celdas. El juego la controla con dek_linterna(); el render GPU la usa
   como foco dinamico en la posicion del jugador. */
int dek_linterna_estado(double *alcance)
{
    if (alcance) *alcance = g_alcance > 0 ? g_alcance : 14.0;
    return g_linterna > 0.0;
}

int  dek_vidas(void) { return g_lives; }
int  dek_bajas(void) { return g_kills; }
int  dek_meta(void) { return dek_reglas_meta(); }

/* Devuelve el punto al que el bot debe ir. Ya no sabe de llaves ni de
   puertas: recorre los disparadores que haya puesto el juego y devuelve el
   primero pendiente (la salida, la ultima). El id se conserva para que el
   bot pueda distinguirlos; el motor no le da significado. */
double dek_objetivo(double *x, double *y)
{
    int i;
    for (i = 0; i < g_ndisp; i++) {
        dek_disparador_t *d = &g_disp[i];
        if (d->tomado || d->activo || d->es_salida) continue;
        *x = d->x; *y = d->y;
        return (double)d->id;
    }
    if (g_nivel_salida_x > 0.0) {
        *x = g_nivel_salida_x; *y = g_nivel_salida_y; return 2.0;
    }
    return 0.0;
}

/* ============================================================
   API DE DIBUJO PARA EL JUEGO
   El motor no tiene HUD propio: tiene pinceles. Un juego compone su
   interfaz con estas cuatro llamadas y las rejillas de diseno
   (DEK_HUD_W x DEK_H_H), y el motor las escala a la resolucion real.
   ============================================================ */
/* Capa de la aplicación encima del mundo. El motor no sabe que puede
   existir un menú; si no hay nadie enganchado, no hace nada. */
void dek_capa_ui(void) __attribute__((weak));
void dek_capa_ui(void) { }

void dek_mira(int activa) { g_mira = activa ? 1 : 0; }
double dek_salud(void)    { return g_p.health; }
double dek_municion(void) { return g_p.ammo; }
int    dek_golpe(void)    { return g_hit_marker > 0.0; }
int  dek_fogonazo(void) { return g_fire_flash; }   /* el arma del juego mira aqui */

void dek_rect(int x, int y, int w, int h, unsigned char color)
{
    int j, i;
    x = HUD_X(x); y = HUD_Y(y); w = HUD_X(w); h = HUD_Y(h);
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > DEK_W) w = DEK_W - x;
    if (y + h > DEK_H) h = DEK_H - y;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            g_fb[y + j][x + i] = color;
}

void dek_panel(int y0, int alto, unsigned char fondo)
{
    dek_rect(0, y0, DEK_HUD_W, alto, fondo);
}

void dek_barra(int x, int y, int w, int h, double frac, unsigned char relleno, unsigned char fondo)
{
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    dek_rect(x, y, w, h, fondo);
    dek_rect(x, y, (int)(w * frac), h, relleno);
}

/* texto en la rejilla de diseno; devuelve cuantos pixeles avanzo */
int dek_texto(int x, int y, const char *txt, unsigned char color, int esc)
{
    int i;
    for (i = 0; txt[i]; i++) {
        int d = glifo_idx(txt[i]);
        if (d >= 0) {
            int r, c2, e1, e2;
            for (r = 0; r < 5; r++)
                for (c2 = 0; c2 < 3; c2++) {
                    int bit = (g_font[d] >> (14 - (r * 3 + c2))) & 1;
                    if (!bit) continue;
                    for (e1 = 0; e1 < esc; e1++)
                        for (e2 = 0; e2 < esc; e2++) {
                            int px = HUD_X(x + c2 * esc + e2), py = HUD_Y(y + r * esc + e1);
                            if (px >= 0 && px < DEK_W && py >= 0 && py < DEK_H)
                                g_fb[py][px] = color;
                        }
                }
        }
        x += 4 * esc;
    }
    return HUD_X(x) - HUD_X(0);
}

const unsigned char *dek_palette(void) { return &g_pal[0][0]; }
const unsigned char *dek_frame(void) { return &g_fb[0][0]; }
const unsigned char *dek_frame_rgb(void)
{
    int i, n = DEK_W * DEK_H;
    if (g_gpu_on) {
        /* compone: mundo GPU de fondo, capa software (modelos/sprites/HUD)
           encima. El centinela marca lo que la capa software no toco. */
        const unsigned char *mundo = g_gpu->rgb();
        for (i = 0; i < n; i++) {
            unsigned char idx = g_fb[i / DEK_W][i % DEK_W];
            const unsigned char *c = (idx == GPU_TRANSP) ? mundo + i * 3
                                                         : g_pal[idx];
            g_rgb[i * 3] = c[0]; g_rgb[i * 3 + 1] = c[1]; g_rgb[i * 3 + 2] = c[2];
        }
    } else {
        for (i = 0; i < n; i++) {
            const unsigned char *c = g_pal[g_fb[i / DEK_W][i % DEK_W]];
            g_rgb[i * 3] = c[0]; g_rgb[i * 3 + 1] = c[1]; g_rgb[i * 3 + 2] = c[2];
        }
    }
    return g_rgb;
}
dek_player_t *dek_player(void) { return &g_p; }

/* ============================================================
   colision
   ============================================================ */
static int blocked(double x, double y)
{
    int cx = (int)floor(x), cy = (int)floor(y);
    if (cx < 0 || cy < 0 || cx >= DEK_MAP_W || cy >= DEK_MAP_H) return 1;
    return g_map[cy][cx] != 0;
}

/* nivel del suelo de una celda, en medios escalones */
static int piso_celda(int cx, int cy)
{
    if (cx < 0 || cy < 0 || cx >= DEK_MAP_W || cy >= DEK_MAP_H) return 0;
    return g_floor_z[cy][cx];
}

static int techo_celda(int cx, int cy)
{
    if (cx < 0 || cy < 0 || cx >= DEK_MAP_W || cy >= DEK_MAP_H) return 0;
    return g_ceil_z[cy][cx];
}

/* nivel del suelo en un punto continuo */
static double piso_en(double x, double y)
{
    return piso_celda((int)floor(x), (int)floor(y)) * Z_ESCALON;
}

/* z del cuerpo (los pies) */
double dek_altura(void) { return g_pz; }
double dek_altura_suelo(double x, double y) { return piso_en(x, y); }

/* camina de (x,y) a (nx,ny)? bloquea pared, escalon demasiado alto o
   caida al vacio mayor de la permitida */
#define ALTO_PARED_M 1.55   /* alto base de pared (igual que ALTO_PARED de la malla) */

/* altura libre de una celda, en unidades de mundo. Una celda con el suelo
   mas alto que su techo (p.ej. suelo 3 / techo 0 = 0.65 m) no es
   transitable: la camara mide 1.48 m y la malla, correctamente, solo tiene
   suelo y techo, asi que se ve el borde del poligono y "desaparece" el mapa.
   Bug reportado: "partes del mapa bugeadas". */
double dek_altura_libre(int cx, int cy)
{
    if (!CELDA_OK(cx, cy)) return 0.0;
    return (ALTO_PARED_M + techo_celda(cx, cy) * Z_ESCALON)
           - piso_celda(cx, cy) * Z_ESCALON;
}
#define ALTO_MINIMO 1.10   /* por debajo de esto el jugador no cabe */

static int puede_pisar(double x, double y, double nx, double ny)
{
    double dz;
    if (blocked(nx, ny)) return 0;
    if (dek_altura_libre((int)floor(nx), (int)floor(ny)) < ALTO_MINIMO) return 0;
    dz = piso_en(nx, ny) - piso_en(x, y);
    if (dz > Z_SUBIDA_MAX * Z_ESCALON) return 0;    /* escalon alto: no sube */
    if (dz < -Z_SALTO) return 0;                    /* borde de plataforma: se cae */
    return 1;
}

/* la celda 9 es la puerta: bloquea hasta que tengas la llave */
static void abrir_puerta(int cx, int cy)
{
    if (cx >= 0 && cy >= 0 && cx < DEK_MAP_W && cy < DEK_MAP_H)
        if (g_map[cy][cx] == 9) g_map[cy][cx] = 0;
}
static void cerrar_puertas(void)
{
    int y, x;
    for (y = 0; y < DEK_MAP_H; y++)
        for (x = 0; x < DEK_MAP_W; x++)
            if (g_map[y][x] == 10) g_map[y][x] = 9;   /* 10 = puerta marcada */
}

void dek_tick(double dt, const dek_input_t *in)
{
    if (in) g_in_actual = *in;
    /* la VM de DekScript corre cada frame con su propio presupuesto */
    if (ds_vm_activa()) {
        extern void ds_frame(double);
        ds_frame(dt);
        if (g_msg_t > 0.0) g_msg_t -= dt;
    }
    if (g_state != GS_PLAY) {
        g_state_t += dt;
        if (g_state == GS_OVER && g_state_t > 1.6) {
            /* toque o disparo reinicia la partida entera */
            if (in && (in->fire || in->move || in->turn)) {
                g_level = 0; g_lives = 3;
                level_start(0);
                g_state = GS_PLAY;
            }
        }
        return;
    }

    double dirx, diry, nx, ny, vx, vy;

    if (dt > 0.1) dt = 0.1;   /* un frame largo no debe teletransportar */

    if (in) {
        g_p.move = in->move;
        g_p.strafe = in->strafe;
        g_p.turn = in->turn;
        if (in->fire && g_p.ammo > 0 && g_p.cool <= 0) {
            fire_shot();
            g_p.ammo--;
            g_p.cool = 0.18;
            g_fire_flash = 4;
            dek_audio_play(SFX_SHOT, 0.9);
            g_hit_marker = 0.18;
        }
        g_p.fps = in->fps;
    }
    if (g_p.cool > 0) g_p.cool -= dt;
    if (g_fire_flash > 0) g_fire_flash--;
    if (g_pain_flash > 0) g_pain_flash--;
    if (g_hit_marker > 0) g_hit_marker -= dt;

    /* cámara (v9): el modo decide cómo gira/cabecea la vista. El modo FPS
       reproduce exactamente el comportamiento histórico (pitch acotado y
       autocompensado). Un kit no-FPS elige dek_camara_modo(DEK_CAM_LIBRE/FIJA). */
    dek_camara_actualiza(&g_camara, &g_p.dir, &g_vista_pitch,
                         g_p.turn, in ? in->pitch : 0.0, dt);

    dirx = fcos(g_p.dir); diry = fsin(g_p.dir);
    vx = dirx * g_p.move - diry * g_p.strafe;
    vy = diry * g_p.move + dirx * g_p.strafe;
    nx = g_p.x + vx * MOVE_SPEED * dt;
    ny = g_p.y + vy * MOVE_SPEED * dt;

    /* eje por eje: asi se desliza por las paredes en vez de atascarse.
       puede_pisar anade la altura: no se sube un escalon alto ni se cae
       por el borde de una terraza. */
    if (puede_pisar(g_p.x, g_p.y, nx + (vx > 0 ? COLL_R : -COLL_R), g_p.y)) g_p.x = nx;
    if (puede_pisar(g_p.x, g_p.y, g_p.x, ny + (vy > 0 ? COLL_R : -COLL_R))) g_p.y = ny;

    /* los pies siguen al suelo con una rampa corta: subir un escalon se
       nota como un salto, no como un teletransporte */
    {
        double objetivo = piso_en(g_p.x, g_p.y);
        double d = objetivo - g_pz;
        if (d > 0) g_pz += (d < 6.0 * dt) ? d : 6.0 * dt;
        else       g_pz += (d > -10.0 * dt) ? d : -10.0 * dt;
    }

    g_nivel_t += dt;

    /* --- reabastecimiento: sin esto, quedarse a cero es un callejon sin salida --- */
    if (g_p.ammo <= 0) {
        g_sin_balas += dt;
        if (g_sin_balas > 1.6) {
            g_p.ammo = 8;
            g_sin_balas = 0;
            dek_audio_play(SFX_PICKUP, 0.5);
        }
    } else g_sin_balas = 0;

    /* --- disparadores del mundo: el motor avisa, el juego decide ---
       Una llave es un disparador con dibujo y toma. Una puerta es un
       disparador que abre celdas si el juego lo permite. La salida solo
       avisa; pasar de nivel lo pide el juego. Nada de esto esta cableado. */
    {
        int di;
        for (di = 0; di < g_ndisp; di++) {
            dek_disparador_t *d = &g_disp[di];
            double dx, dy;
            if (d->tomado || d->activo) continue;
            dx = d->x - g_p.x; dy = d->y - g_p.y;
            if (dx * dx + dy * dy > d->radio * d->radio) continue;
            if (d->abre_celdas) {
                if (dek_reglas_puede_abrir(d->id)) {
                    int k;
                    for (k = 0; k < d->nceldas && k < DEK_DISP_MAXC; k++)
                        abrir_puerta(d->celda[k][0], d->celda[k][1]);
                    d->activo = 1;
                    dek_audio_play(SFX_DOOR, 1.0);
                    dek_avisa_abrir(d->id);
                }
            } else if (!d->es_salida) {
                d->tomado = 1;
                dek_audio_play(SFX_KEY, 1.0);
                dek_avisa_pickup(d->id, d->x, d->y);
                ds_evento("AlRecoger", d->id);
            }
        }
    }
    /* la salida avisa CADA VEZ que se entra (y se rearma al alejarse): el
       juego puede decir que no —falta la llave, faltan bajas— y el jugador
       tiene que poder volver a intentarlo sin reiniciar el nivel. */
    if (g_nivel_salida_x > 0.0) {
        double dx = g_nivel_salida_x - g_p.x, dy = g_nivel_salida_y - g_p.y;
        if (dx * dx + dy * dy > 4.0) g_salida_avisada = 0;
        if (dx * dx + dy * dy < 1.35 && !g_salida_avisada) {
            g_salida_avisada = 1;
            dek_avisa_salida(g_level);
            ds_evento("AlLlegarSalida", g_level);
        }
    }

    /* el mundo vive */
    update_shots(dt);
    update_ai(dt);
    update_parts(dt);
    update_pickups();
}

/* reloj monotono sustituible: en el sandbox lo define main, en
   Android lo dara clock_gettime; por defecto solo avanza por tick */
static double g_clock;
double dek_time(void) { return g_clock; }
void dek_advance_clock(double dt) { g_clock += dt; }

/* ============================================================
   linea de vision: muestreo discreto, suficiente para la IA
   ============================================================ */
static int los(double x0, double y0, double x1, double y1)
{
    double dx = x1 - x0, dy = y1 - y0;
    double len = sqrt(dx * dx + dy * dy);
    int steps = (int)(len / 0.12), i;
    if (steps < 1) return 1;
    for (i = 1; i < steps; i++) {
        double t = (double)i / steps;
        if (blocked(x0 + dx * t, y0 + dy * t)) return 0;
    }
    return 1;
}

/* ============================================================
   efectos: chispas en 3D con gravedad
   ============================================================ */
static void spawn_parts(double x, double y, double z, int n, int color, double speed)
{
    int i;
    for (i = 0; i < MAX_PARTS && n > 0; i++) {
        dek_part_t *p = &g_parts[i];
        double a;
        if (p->life > 0) continue;
        a = (rand() % 628) / 100.0;
        p->x = x; p->y = y; p->z = z;
        p->vx = fcos(a) * speed * (0.3 + (rand() % 100) / 140.0);
        p->vy = fsin(a) * speed * (0.3 + (rand() % 100) / 140.0);
        p->vz = 0.4 + (rand() % 100) / 90.0;
        p->maxlife = 0.45 + (rand() % 100) / 160.0;
        p->life = p->maxlife;
        p->color = color;
        n--;
    }
}

/* ============================================================
   disparos: proyectiles rapidos con deteccion por pasos
   ============================================================ */
static void fire_shot(void)
{
    int i;
    for (i = 0; i < MAX_SHOTS; i++) {
        if (!g_shots[i].active) {
            g_shots[i].x = g_p.x;
            g_shots[i].y = g_p.y;
            g_shots[i].z = g_pz + Z_OJO - 0.10;
            g_shots[i].dx = fcos(g_p.dir);
            g_shots[i].dy = fsin(g_p.dir);
            g_shots[i].life = 0.85;
            g_shots[i].active = 1;
            break;
        }
    }
}

/* proyectil enemigo: viaja lento y se puede esquivar */
static void fire_enemy_shot(dek_thing_t *t)
{
    int i;
    double dx = g_p.x - t->x, dy = g_p.y - t->y, d = sqrt(dx * dx + dy * dy);
    if (d < 0.01) d = 0.01;
    for (i = 0; i < MAX_SHOTS; i++) {
        if (!g_shots[i].active) {
            g_shots[i].x = t->x; g_shots[i].y = t->y;
            g_shots[i].dx = dx / d; g_shots[i].dy = dy / d;
            g_shots[i].life = 1.8;
            g_shots[i].active = 1;
            g_shots[i].enemy = 1;
            g_shots[i].dmg = g_enemy[t->kind].dmg;
            break;
        }
    }
}

static void kill_thing(dek_thing_t *t)
{
    t->alive = 0;
    t->state = AI_DEAD;
    g_kills++;
    spawn_parts(t->x, t->y, 0.35, 14, RAMP_RED + 22, 2.6);
    /* al morir suelta un cargador la mitad de las veces */
    if ((rand() & 1) && g_npickup < MAX_PICKUP) {
        g_pickup[g_npickup].x = t->x;
        g_pickup[g_npickup].y = t->y;
        g_pickup[g_npickup].kind = 1;
        g_pickup[g_npickup].taken = 0;
        g_npickup++;
    }
}

static void update_shots(double dt)
{
    int i, j;
    for (i = 0; i < MAX_SHOTS; i++) {
        dek_shot_t *sh = &g_shots[i];
        int steps, s;
        if (!sh->active) continue;
        steps = 6;                       /* subdivision: no atraviesa paredes finas */
        for (s = 0; s < steps && sh->active; s++) {
            double nx = sh->x + sh->dx * 22.0 * dt / steps;
            double ny = sh->y + sh->dy * 22.0 * dt / steps;
            /* el proyectil vuela a una altura: si el suelo de la celda sube
               por encima de el, impacta en la cara del escalon */
            if (blocked(nx, ny) || piso_en(nx, ny) > sh->z ||
                piso_en(nx, ny) + 1.55 < sh->z) {
                spawn_parts(nx, ny, 0.42, 4, RAMP_AMBER + 20, 1.4);
                sh->active = 0;
                break;
            }
            sh->x = nx; sh->y = ny;
            for (j = 0; j < g_nthings; j++) {
                dek_thing_t *t = &g_things[j];
                double d;
                if (!t->alive) continue;
                d = (t->x - sh->x) * (t->x - sh->x) + (t->y - sh->y) * (t->y - sh->y);
                /* altura: si estas en una terraza y el bicho tres escalones
                   mas abajo, el tiro pasa por encima de su cabeza */
                {
                    double ze = piso_en(t->x, t->y) + (g_enemy[t->kind].height / 100.0) * 0.5;
                    if (sh->z > ze + 0.62 || sh->z < ze - 0.55) continue;
                }
                /* radio de impacto generoso: en pantalla de telefono apuntar
                   a 0.45 celdas gastaba ~20 balas por enemigo */
                if (d < 0.55) {
                    t->hp -= 34;
                    t->state = AI_HURT;
                    t->hurt_t = 0.22;
                    spawn_parts(sh->x, sh->y, 0.45, 6, RAMP_RED + 28, 1.8);
                    if (t->hp <= 0) kill_thing(t);
                    sh->active = 0;
                    break;
                }
            }
        }
        sh->life -= dt;
        if (sh->life <= 0) sh->active = 0;
    }
}

/* Avanza hacia (tx,ty). Si el eje directo esta tapado, resbala por el otro
   y, si los dos lo estan, se desplaza de lado. Sin esto se quedan
   pegados a las esquinas y el jugador puede ignorarlos. */
static void mover_hacia(dek_thing_t *t, double tx, double ty, double sp)
{
    double dx = tx - t->x, dy = ty - t->y, d = sqrt(dx * dx + dy * dy);
    double nx, ny;
    if (d < 0.0001) return;
    dx /= d; dy /= d;

    nx = t->x + dx * sp;
    ny = t->y + dy * sp;
    if (!blocked(nx, ny)) { t->x = nx; t->y = ny; return; }

    /* solo un eje */
    if (!blocked(nx, t->y)) { t->x = nx; return; }
    if (!blocked(t->x, ny)) { t->y = ny; return; }

    /* ambos tapados: deslizar perpendicular */
    if (!t->slide) t->slide = (rand() & 1) ? 1 : -1;
    nx = t->x - dy * sp * t->slide;
    ny = t->y + dx * sp * t->slide;
    if (!blocked(nx, ny)) { t->x = nx; t->y = ny; }
    else t->slide = -t->slide;
}

/* ============================================================
   IA: despertar por linea de vision, perseguir, atacar de cerca
   ============================================================ */
static void update_parts(double dt)
{
    int i;
    for (i = 0; i < MAX_PARTS; i++) {
        dek_part_t *p = &g_parts[i];
        if (p->life <= 0) continue;
        p->life -= dt;
        p->vz -= 4.5 * dt;
        p->x += p->vx * dt; p->y += p->vy * dt; p->z += p->vz * dt;
        if (p->z < 0.02) { p->z = 0.02; p->vz = -p->vz * 0.35; p->vx *= 0.6; p->vy *= 0.6; }
    }
}

static void update_pickups(void)
{
    int i;
    for (i = 0; i < g_npickup; i++) {
        dek_pickup_t *k = &g_pickup[i];
        double dx, dy;
        if (k->taken) continue;
        dx = k->x - g_p.x; dy = k->y - g_p.y;
        if (dx * dx + dy * dy < 0.30) {
            k->taken = 1;
            dek_audio_play(SFX_PICKUP, 0.8);
            if (k->kind == 0) { if (g_p.health < 100) g_p.health += 25; else g_p.ammo += 8; }
            else if (k->kind == 1) g_p.ammo += 20;
            else { g_p.health = 100; g_p.ammo += 24; }
        }
    }
}

/* ============================================================
   raycasting de una columna
   ============================================================ */
static int g_solo_medidas;
static void cast_column(int sx, double camx, double dirx, double diry, double planex, double planey)
{
    double posx = g_p.x, posy = g_p.y;
    double rayx = dirx + planex * camx;
    double rayy = diry + planey * camx;
    int mapx = (int)floor(posx), mapy = (int)floor(posy);
    double ddx = (rayx == 0) ? 1e30 : fabs(1.0 / rayx);
    double ddy = (rayy == 0) ? 1e30 : fabs(1.0 / rayy);
    double sidex, sidey, perp, wallx, shade;
    int stepx, stepy, side = 0, cell = 0, steps = 0, tex_x;
    int y0, y1, y, tv, idx, texid;
    double HF = DEK_H / 2.0;         /* altura focal en pixeles por celda */
    double eye = g_pz + Z_OJO;        /* altura de la camara */
    double sx0f, sx1f, ysf, yif, line;
    int sy0, sy1;

    if (rayx < 0) { stepx = -1; sidex = (posx - mapx) * ddx; }
    else          { stepx =  1; sidex = (mapx + 1.0 - posx) * ddx; }
    if (rayy < 0) { stepy = -1; sidey = (posy - mapy) * ddy; }
    else          { stepy =  1; sidey = (mapy + 1.0 - posy) * ddy; }

    while (steps < MAX_STEPS) {
        if (sidex < sidey) { sidex += ddx; mapx += stepx; side = 0; }
        else               { sidey += ddy; mapy += stepy; side = 1; }
        if (mapx < 0 || mapy < 0 || mapx >= DEK_MAP_W || mapy >= DEK_MAP_H) { cell = 1; break; }
        cell = g_map[mapy][mapx];
        if (cell) break;
        steps++;
    }
    if (cell < 1 || cell > 9) cell = 1;
    texid = (cell == 9) ? 2 : cell + 1;      /* la puerta usa textura de puerta */

    perp = (side == 0) ? (sidex - ddx) : (sidey - ddy);
    if (perp < 0.02) perp = 0.02;

    /* La pared que acaba de golpear el rayo tiene DOS alturas: el suelo de
       su propia celda y el de la celda desde la que venimos. Sin esto, una
       terraza de 3 escalones se ve como un muro de 3 pisos de alto. */
    {
        int vx = mapx - stepx, vy = mapy - stepy;      /* celda de origen */
        int z_de = piso_celda(vx, vy);                  /* suelo del observador */
        int z_a  = piso_celda(mapx, mapy);              /* suelo al otro lado */
        int alto = (z_a < z_de) ? z_a : z_de;           /* el mas bajo manda */
        sx0f = (alto - z_de) * Z_ESCALON;
        sx1f = 1.55 - z_de * Z_ESCALON;
        if (sx1f <= sx0f) { sx0f = 0.0; sx1f = 1.55; }  /* caso degenerado */
        /* el sprite de la columna llega a y = g_bot; de ahi la niebla/mirilla
           hasta g_dist. El muro empieza en g_top. */
        ysf = HF - (sx1f - eye) * HF / perp;
        yif = HF - (sx0f - eye) * HF / perp;
        if (ysf < -4096) ysf = -4096;
        if (yif >  4096) yif =  4096;
        sy0 = (int)(ysf + 0.5);
        sy1 = (int)(yif + 0.5);
        line = (yif - ysf);
    }

    wallx = (side == 0) ? (posy + perp * rayy) : (posx + perp * rayx);
    wallx -= floor(wallx);
    tex_x = (int)(wallx * DEK_TEX_W);
    if ((side == 0 && rayx > 0) || (side == 1 && rayy < 0)) tex_x = DEK_TEX_W - tex_x - 1;
    if (tex_x < 0) tex_x = 0;
    if (tex_x >= DEK_TEX_W) tex_x = DEK_TEX_W - 1;

    g_dist[sx] = perp;
    g_top[sx] = sy0;
    g_bot[sx] = sy1;

    if (g_solo_medidas) return;   /* pasada de profundidad: no se pinta */

    /* niebla: atenuacion por distancia, con foco de linterna si el juego la
       ha pedido. Sin linterna esto es exactamente lo de antes. */
    shade = 1.0 / (1.0 + perp * (0.28 + g_linterna * 1.6));
    if (g_linterna > 0.0) {
        double centro = 1.0 - (double)abs(sx - DEK_W / 2) / (DEK_W * 0.62);
        if (centro < 0) centro = 0;
        shade *= (1.0 - g_linterna) + g_linterna * (0.22 + 0.78 * centro * centro);
    }
    if (side == 1) shade *= 0.68;     /* cara en sombra: se nota el volumen */

    y0 = sy0 < 0 ? 0 : sy0;
    y1 = sy1 > DEK_H ? DEK_H : sy1;
    if (line < 1.0 || y1 <= y0) {
        /* muro demasiado bajo en pantalla: al menos una linea si toca */
        if (y1 - y0 < 1) { y1 = y0 + 1; if (y1 > DEK_H) y1 = DEK_H; }
        line = 1.0;
    }
    {
        /* la textura recorre la altura del muro, no la pantalla entera */
        double paso_v = (double)DEK_TEX_H / line;
        double texpos = (y0 - ysf) * paso_v;
        for (y = y0; y < y1; y++) {
            tv = (int)texpos & (DEK_TEX_H - 1);
            texpos += paso_v;
            idx = (int)(g_tex[texid][tv][tex_x] * shade * 0.124);
            if (idx > 31) idx = 31;
            if (idx < 0) idx = 0;
            {
                /* el material del nivel tambien manda aqui */
                int ramp_cel = (g_map[mapy][mapx] == 9)
                             ? RAMP_AMBER
                             : dek_ramp_material(dek_mat_pared(mapx, mapy));
                if (g_map[mapy][mapx] != 9 && dek_mat_pared(mapx, mapy) == 0)
                    ramp_cel = g_ramp_tex[cell];
                g_fb[y][sx] = (unsigned char)(ramp_cel + idx);
            }
        }
    }
}

/* ============================================================
   suelo y techo con perspectiva real (por fila, no gradiente)
   ============================================================ */
/* piso_celda sin comprobacion de limites: solo para el bucle interior,
   con las coordenadas ya acotadas. Quita una rama por pixel. */
static int piso_rapido(int cx, int cy)
{
    return g_floor_z[cy][cx];
}

static void draw_planes(double dirx, double diry, double planex, double planey)
{
    double rdx0 = dirx - planex, rdy0 = diry - planey;
    double rdx1 = dirx + planex, rdy1 = diry + planey;
    double HF = DEK_H / 2.0;
    double eye = g_pz + Z_OJO;
    int y, x;

    /* Antes habia dos floor() y una division por pixel: 64 000 llamadas por
       frame, y ahi se iba el 80 % del tiempo. Aqui el cast a int sustituye a
       floor (las coordenadas dentro del mapa son positivas) y la textura se
       avanza con mascaras. Mismo resultado, sin perder calidad. */
    for (y = (int)HF + 1; y < DEK_H; y++) {
        double p = y - HF;
        double rd = eye * HF / p;
        double stepx = rd * (rdx1 - rdx0) / DEK_W;
        double stepy = rd * (rdy1 - rdy0) / DEK_W;
        double fx = g_p.x + rd * rdx0;
        double fy = g_p.y + rd * rdy0;
        double shade = 1.0 / (1.0 + rd * (0.16 + g_linterna * 0.9));
        double ts = shade * 0.124;
        int zprev = -999;

        for (x = 0; x < DEK_W; x++) {
            int cx, cy, z, tono, ramp;
            unsigned char col;

            if (y < g_bot[x]) { fx += stepx; fy += stepy; zprev = -999; continue; }

            cx = (int)fx; cy = (int)fy;
            if (cx < 0) cx = 0; else if (cx >= DEK_MAP_W) cx = DEK_MAP_W - 1;
            if (cy < 0) cy = 0; else if (cy >= DEK_MAP_H) cy = DEK_MAP_H - 1;
            z = piso_rapido(cx, cy);

            {
                double u = fx - (int)fx, v = fy - (int)fy;   /* fase 0..1 */
                tono = (int)(g_tex[0][(int)(v * DEK_TEX_H) & (DEK_TEX_H - 1)]
                                   [(int)(u * DEK_TEX_W) & (DEK_TEX_W - 1)] * ts);
            }
            {
                int mp = g_mat_piso[cy][cx];
                ramp = (mp >= 1 && mp <= 9) ? dek_ramp_material(mp) : RAMP_GREY;
            }
            if (z < 0) { ramp = RAMP_DARK; tono = tono / 2 + 4; }
            else tono += z * 6;
            if (tono > 31) tono = 31;
            if (tono < 0) tono = 0;
            col = (unsigned char)(ramp + tono);

            /* borde del escalon: linea oscura donde cambia el nivel */
            if (zprev != -999 && zprev != z) col = (unsigned char)(RAMP_DARK + 4);
            zprev = z;

            g_fb[y][x] = col;
            fx += stepx; fy += stepy;
        }
    }

    /* ---------------- TECHO ---------------- */
    for (y = (int)HF - 1; y >= 0; y--) {
        double p = HF - y;
        double rd = eye * HF / p;
        double stepx = rd * (rdx1 - rdx0) / DEK_W;
        double stepy = rd * (rdy1 - rdy0) / DEK_W;
        double fx = g_p.x + rd * rdx0;
        double fy = g_p.y + rd * rdy0;
        double shade = 1.0 / (1.0 + rd * (0.20 + g_linterna * 0.9)) * 0.75;
        double ts = shade * 0.124;
        int zprev = -999;

        for (x = 0; x < DEK_W; x++) {
            int cx, cy, zc, tono;
            unsigned char col;

            if (y >= g_top[x]) { fx += stepx; fy += stepy; zprev = -999; continue; }

            cx = (int)fx; cy = (int)fy;
            if (cx < 0) cx = 0; else if (cx >= DEK_MAP_W) cx = DEK_MAP_W - 1;
            if (cy < 0) cy = 0; else if (cy >= DEK_MAP_H) cy = DEK_MAP_H - 1;
            zc = g_ceil_z[cy][cx];

            {
                double u = fx - (int)fx, v = fy - (int)fy;
                tono = (int)(g_tex[1][(int)(v * DEK_TEX_H) & (DEK_TEX_H - 1)]
                                   [(int)(u * DEK_TEX_W) & (DEK_TEX_W - 1)] * ts);
            }
            if (tono > 31) tono = 31;
            if (tono < 0) tono = 0;
            {
                int mt = g_mat_techo[cy][cx];
                int ramp_t = (mt >= 1 && mt <= 9) ? dek_ramp_material(mt) : RAMP_BLUE;
                col = (unsigned char)(ramp_t + tono);
            }
            if (zprev != -999 && zprev != zc) col = (unsigned char)(RAMP_DARK + 6);
            zprev = zc;

            g_fb[y][x] = col;
            fx += stepx; fy += stepy;
        }
    }
}

/* ============================================================
   billboards: un solo camino para enemigos, objetos y disparos
   ============================================================ */
typedef struct {
    double x, y, z;        /* z = altura sobre el suelo (0..1) */
    int    w, h;           /* tamano en "unidades de sprite" (64 = 1 celda) */
    double dist;
} billboard_t;

static void sprite_to_screen(const billboard_t *b, double dirx, double diry,
                             double planex, double planey,
                             int *sx0, int *sy0, int *sw, int *sh, double *dist)
{
    double dx = b->x - g_p.x, dy = b->y - g_p.y;
    double invdet = 1.0 / (planex * diry - dirx * planey);
    double tx = invdet * (diry * dx - dirx * dy);
    double ty = invdet * (-planey * dx + planex * dy);
    int w, h;
    if (ty <= 0.22) { *sw = 0; return; }
    *dist = ty;
    w = (int)(DEK_H * (b->w / 64.0) / ty);
    h = (int)(DEK_H * (b->h / 64.0) / ty);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    *sw = w; *sh = h;
    *sx0 = (int)((DEK_W / 2) * (1 + tx / ty)) - w / 2;

    /* Proyeccion igual que la de las caras: la camara se inclina girando
       (vy,vz), asi el sprite no se despega del suelo al mirar arriba o
       abajo. Antes era un simple desplazamiento del horizonte. */
    {
        double suelo_w = piso_en(b->x, b->y);
        double eye_w = g_pz + Z_OJO;
        double vy = ty, vz = suelo_w - eye_w;        /* base del sprite */
        double cy = cos(g_vista_pitch), sy = sin(g_vista_pitch);
        double py = vy * cy + vz * sy;               /* profundidad */
        double pz = -vy * sy + vz * cy;              /* altura en vista */
        double base_y;
        if (py < 0.05) py = 0.05;
        base_y = DEK_H / 2 - (DEK_H / 2) * (pz / py) - (DEK_H * b->z) / py;
        *sy0 = (int)(base_y) - h;
        *dist = py;
    }
}

/* ---- un enemigo: silueta con ojos, brazos y estado visible ---- */
/* Dibuja un enemigo de un tipo concreto en un rectangulo dado. La usa el
   juego desde draw_sprites y la hoja de sprites desde main.c. */
/* ---------- dibujo de enemigos -------------------------------------------------
   Cada tipo tiene SILUETA propia, no solo color: grunt humanoide con hombreras,
   runner escualido con antena y alas, spitter con caparazon triple ojo y
   cañon, brute de hombros enormes con pinchos. La animacion (piernas, alas,
   pinchos, carga del cañon) va con t->anim, que ya se incrementa en el tick.
   ------------------------------------------------------------------------- */
/* El titulo de cada tipo para la hoja de sprites (main.c solo ve enteros). */
/* rotulo en el framebuffer actual (lo usa la hoja de sprites) */
void dek_rotulo(int x, int y, const char *txt, int ramp, int esc)
{
    draw_text_big(x, y, txt, ramp, esc);
}

const char *dek_enemigo_nombre(int kind)
{
    static const char *n[4] = { "GRUNT", "RUNNER", "SPITTER", "BRUTE" };
    return (kind >= 0 && kind < 4) ? n[kind] : "?";
}

void dek_dibuja_enemigo(int sx0, int sy0, int sw, int sh, double dist,
                         int kind, int estado)
{
    dek_thing_t t;
    memset(&t, 0, sizeof(t));
    t.x = -99; t.y = -99;                 /* fuera del mapa: no casa con nada */
    t.alive = 1;
    t.kind = kind;
    t.state = estado;
    t.hp = 100;
    t.anim = (double)estado * 0.7;        /* variar el fotograma de animacion */
    t.spit_t = (estado == 3) ? 1.5 : 0.0; /* el spitter carga el cañon */
    g_sin_oclusion = 1;                   /* en la hoja no hay mundo detras */
    draw_enemy(sx0, sy0, sw, sh, dist, &t);
    g_sin_oclusion = 0;
}

static void draw_enemy(int sx0, int sy0, int sw, int sh, double dist, const dek_thing_t *t)
{
    const enemy_def_t *def = &g_enemy[t->kind];
    double shade = 1.0 / (1.0 + dist * 0.20);
    int hurt = (t->hurt_t > 0);
    int atk = (t->state == AI_ATTACK);
    int kind = t->kind;
    int base_ramp = hurt ? RAMP_RED : def->ramp;
    double bob = fsin(t->anim * 6.0) * (kind == EK_RUNNER ? 0.030 : 0.014);
    double fase = fsin(t->anim * 8.0);
    int x, y;

    for (y = 0; y < sh; y++) {
        int py = sy0 + y;
        double v = (double)y / sh + bob;   /* 0 arriba, 1 abajo */
        if (py < 0 || py >= DEK_H - HUD_Y(22)) continue;
        for (x = 0; x < sw; x++) {
            int px = sx0 + x;
            double u = (double)x / sw;
            double cu = u - 0.5;              /* -0.5 .. 0.5 */
            int color = -1;                   /* -1 = transparente */
            double acu = fabs(cu);

            if (px < 0 || px >= DEK_W) continue;
            if (!g_sin_oclusion && dist >= g_dist[px]) continue;   /* oclusion por columna */

            switch (kind) {
            case EK_GRUNT:
                /* --- grunt: torso macizo, hombreras, casco con visera --- */
                {
                    double halfw = 0.30 - 0.10 * v;
                    if (v > 0.24 && v < 0.97 && acu < halfw) {
                        color = base_ramp + (int)((26.0 - 14.0 * acu / halfw) * shade);
                        if (acu > halfw * 0.80) color = RAMP_DARK + 1;
                    }
                    /* hombreras salientes */
                    if (v > 0.22 && v < 0.34 && acu > halfw * 0.80 && acu < 0.40) {
                        color = base_ramp + (int)(14 * shade);
                        if (acu > 0.36) color = RAMP_DARK + 2;
                    }
                    /* piernas: dos columnas que alternan al andar */
                    if (v >= 0.80 && v < 0.99) {
                        double off = fase * 0.05 * (v - 0.86) / 0.13;
                        if (fabs(cu - 0.13 + off) < 0.085 || fabs(cu + 0.13 + off) < 0.085)
                            color = base_ramp + (int)(8 * shade);
                    }
                    /* casco */
                    if (v >= 0.03 && v < 0.23) {
                        double d2 = cu * cu * 2.4 + (v - 0.12) * (v - 0.12) * 3.2;
                        if (d2 < 0.028) color = (d2 > 0.020) ? RAMP_DARK + 1
                                                           : base_ramp + (int)(22 * shade);
                    }
                    /* visera: dos ojos encendidos, no una barra (parecia un sombrero) */
                    if (v > 0.095 && v < 0.135 && acu > 0.055 && acu < 0.135)
                        color = RAMP_RED + (atk ? 31 : 24);
                    /* franja del pecho */
                    if (color >= 0 && v > 0.44 && v < 0.50 && acu < 0.16) color = RAMP_AMBER + 24;
                }
                break;

            case EK_RUNNER:
                /* --- runner: escualido, cabeza atrasada, antena, alas --- */
                {
                    double halfw = 0.17 - 0.05 * v;
                    if (v > 0.20 && v < 0.90 && acu < halfw) {
                        color = base_ramp + (int)((24.0 - 12.0 * acu / halfw) * shade);
                        if (acu > halfw * 0.80) color = RAMP_DARK + 1;
                    }
                    /* alas batientes: dos triangulos a los lados */
                    if (v > 0.26 && v < 0.60) {
                        double span = (0.60 - v) * 0.55 + 0.06 * fase;
                        if (acu > halfw && acu < halfw + span) {
                            color = base_ramp + (int)((12.0 + 10.0 * v) * shade);
                            if (acu > halfw + span - 0.04) color = RAMP_DARK + 2;
                        }
                    }
                    /* piernas muy finas y rapidas */
                    if (v >= 0.78 && v < 0.99) {
                        double off = fase * 0.09;
                        if (fabs(cu - 0.07 + off) < 0.045 || fabs(cu + 0.07 + off) < 0.045)
                            color = base_ramp + (int)(6 * shade);
                    }
                    /* cabeza pequeña, echada hacia delante */
                    if (v >= 0.04 && v < 0.19 && cu * cu * 3.0 + (v - 0.11) * (v - 0.11) * 3.0 < 0.020)
                        color = base_ramp + (int)(20 * shade);
                    /* antena que oscila */
                    if (v > 0.0 && v < 0.05 && fabs(cu - fase * 0.06) < 0.018)
                        color = RAMP_AMBER + 26;
                    /* ojos: dos puntos muy juntos y brillantes */
                    if (v > 0.08 && v < 0.12 && acu > 0.02 && acu < 0.075)
                        color = RAMP_AMBER + (atk ? 31 : 26);
                }
                break;

            case EK_SPITTER:
                /* --- spitter: caparazon redondo, tres ojos, cañon frontal --- */
                {
                    double body = cu * cu * 1.5 + (v - 0.60) * (v - 0.60) * 1.05;
                    if (body < 0.115) {
                        color = base_ramp + (int)((22.0 - 16.0 * body) * shade);
                        /* segmentos del caparazon */
                        if ((int)(v * 9.0) % 2 == 0) color = base_ramp + (int)(10 * shade);
                        if (body > 0.098) color = RAMP_DARK + 1;
                    }
                    /* patas: cuatro soportes cortos */
                    if (v > 0.86 && v < 0.98 &&
                        (acu < 0.05 || (acu > 0.14 && acu < 0.22)))
                        color = RAMP_DARK + 2;
                    /* cañon: tubo que sale del centro hacia delante */
                    if (v > 0.52 && v < 0.68 && acu < 0.085) {
                        color = RAMP_DARK + 3;
                        /* carga: el cañon se ilumina justo antes de disparar */
                        if (t->spit_t > 1.2) color = RAMP_AMBER + 30;
                    }
                    if (v > 0.55 && v < 0.65 && acu < 0.05 && t->spit_t > 1.2)
                        color = RAMP_AMBER + 31;
                    /* tres ojos en arco */
                    if (v > 0.30 && v < 0.37 &&
                        (acu < 0.035 || (acu > 0.09 && acu < 0.15)))
                        color = RAMP_AMBER + (atk ? 31 : 27);
                    if (v > 0.24 && v < 0.30 && acu < 0.035)
                        color = RAMP_AMBER + (atk ? 31 : 27);
                }
                break;

            default: /* EK_BRUTE */
                /* --- brute: hombros enormes, pinchos, puños gigantes --- */
                {
                    double halfw = 0.40 - 0.13 * v;
                    if (v > 0.18 && v < 0.97 && acu < halfw) {
                        color = base_ramp + (int)((22.0 - 16.0 * acu / halfw) * shade);
                        if (acu > halfw * 0.82) color = RAMP_DARK + 1;
                    }
                    /* hombreras monstruosas con pinchos */
                    if (v > 0.16 && v < 0.36) {
                        double sp = 0.34 + 0.05 * fsin(t->anim * 4.0 + cu * 12.0);
                        if (acu > halfw * 0.75 && acu < sp) color = base_ramp + (int)(9 * shade);
                        if (v < 0.24 && acu > halfw * 0.80 && acu < sp &&
                            fsin(acu * 40.0) > 0.3) color = RAMP_DARK + 4;
                    }
                    /* brazos: salen del hombro y acaban en un puño grueso.
                       Antes el puño flotaba separado del cuerpo. */
                    {
                        double vy = atk ? 0.32 : 0.54;      /* el puño sube al atacar */
                        if (acu > halfw * 0.90 && acu < 0.46 &&
                            v > (atk ? 0.24 : 0.40) && v < vy + 0.08) {
                            color = base_ramp + (int)(10 * shade);
                            if (fabs(v - vy) < 0.075 && acu > 0.32)
                                color = base_ramp + (int)(27 * shade);   /* el puño */
                            if (acu > 0.43) color = RAMP_DARK + 2;
                        }
                    }
                    /* piernas gruesas */
                    if (v >= 0.84 && v < 0.99) {
                        double off = fase * 0.04;
                        if (fabs(cu - 0.15 + off) < 0.11 || fabs(cu + 0.15 + off) < 0.11)
                            color = base_ramp + (int)(7 * shade);
                    }
                    /* cabeza hundida entre los hombros */
                    if (v >= 0.04 && v < 0.20 && cu * cu * 3.0 + (v - 0.11) * (v - 0.11) * 3.4 < 0.026)
                        color = base_ramp + (int)(18 * shade);
                    /* ojos: dos brasas separadas */
                    if (v > 0.085 && v < 0.135 && acu > 0.06 && acu < 0.15)
                        color = RAMP_AMBER + (atk ? 31 : 28);
                }
                break;
            }

            if (color >= 0) g_fb[py][px] = (unsigned char)color;
        }
    }
}

/* ---- objeto del suelo: caja que flota y gira (no hay animacion real) ---- */
static void draw_pickup(int sx0, int sy0, int sw, int sh, double dist, const dek_pickup_t *k)
{
    double shade = 1.0 / (1.0 + dist * 0.20);
    double spin = fabs(fsin(dek_time() * 2.2 + k->x));
    int w = (int)(sw * (0.35 + 0.65 * spin));
    int x0 = sx0 + (sw - w) / 2;
    int base;
    int x, y;
    if (w < 1) w = 1;
    if (k->kind == 0) base = RAMP_TEAL;
    else if (k->kind == 1) base = RAMP_AMBER;
    else base = RAMP_RED;

    for (y = 0; y < sh; y++) {
        int py = sy0 + y;
        double v = (double)y / sh;
        if (py < 0 || py >= DEK_H - HUD_Y(22)) continue;
        for (x = 0; x < w; x++) {
            int px = x0 + x;
            double u = (double)x / w;
            int edge, idx;
            if (px < 0 || px >= DEK_W) continue;
            if (dist >= g_dist[px]) continue;
            if (v < 0.15 || v > 0.72) continue;
            edge = (u < 0.14 || u > 0.86);
            idx = edge ? (int)(26 * shade) : (int)((70 + 30 * fabs(u - 0.5) * 2) * shade * 0.124);
            g_fb[py][px] = (unsigned char)(base + (idx > 31 ? 31 : idx));
        }
    }
}

/* ---- llave del nivel: forma reconocible, gira y flota ---- */
static void draw_llave(int sx0, int sy0, int sw, int sh, double dist)
{
    double shade = 1.0 / (1.0 + dist * 0.18);
    double spin = fsin(dek_time() * 2.6);
    int cx = sx0 + sw / 2;
    int x, y;
    int anillo_r = sw / 3;
    int body_w = (int)(sw * (0.16 + 0.10 * fabs(spin)));
    int base = RAMP_AMBER;
    if (sw < 3) return;

    /* cabeza: anillo */
    for (y = -anillo_r; y <= anillo_r; y++)
        for (x = -anillo_r; x <= anillo_r; x++) {
            double d2 = (double)(x * x + y * y);
            int px = cx + x, py = sy0 + sh / 3 + y;
            if (d2 > anillo_r * anillo_r) continue;
            if (d2 < (anillo_r * 0.55) * (anillo_r * 0.55)) continue;
            if (px < 0 || px >= DEK_W || py < 0 || py >= DEK_H - HUD_Y(22)) continue;
            if (dist >= g_dist[px]) continue;
            g_fb[py][px] = (unsigned char)(base + (int)(26 * shade));
        }
    /* caña y dientes */
    for (y = 0; y < sh / 2; y++)
        for (x = -body_w; x <= body_w; x++) {
            int px = cx + x, py = sy0 + sh * 2 / 3 + y;
            int diente = (y > sh / 4 && (x > body_w - 3 || x < -body_w + 3));
            if (px < 0 || px >= DEK_W || py < 0 || py >= DEK_H - HUD_Y(22)) continue;
            if (dist >= g_dist[px]) continue;
            g_fb[py][px] = (unsigned char)(base + (diente ? 30 : (int)(20 * shade)));
        }
}

/* ---- disparo del jugador: bola de plasma con estela ---- */
static void draw_shot(int sx0, int sy0, int sw, int sh, double dist)
{
    int x, y;
    int cx = sx0 + sw / 2, cy = sy0 + sh / 2;
    int r = sw / 2 + 1;
    if (dist >= g_dist[cx < 0 ? 0 : (cx >= DEK_W ? DEK_W - 1 : cx)] && dist > 0.4) return;
    for (y = -r; y <= r; y++) {
        for (x = -r; x <= r; x++) {
            int px = cx + x, py = cy + y;
            double d2 = (double)(x * x + y * y);
            if (d2 > (double)(r * r)) continue;
            if (px < 0 || px >= DEK_W || py < 0 || py >= DEK_H - HUD_Y(22)) continue;
            if (d2 < r * r * 0.25) g_fb[py][px] = (unsigned char)(RAMP_GREY + 31);
            else if (d2 < r * r * 0.62) g_fb[py][px] = (unsigned char)(RAMP_AMBER + 30);
            else g_fb[py][px] = (unsigned char)(RAMP_AMBER + 16);
        }
    }
}

/* ---- chispas: puntos proyectados con perspectiva ---- */
static void draw_parts(double dirx, double diry, double planex, double planey)
{
    int i;
    for (i = 0; i < MAX_PARTS; i++) {
        dek_part_t *p = &g_parts[i];
        double dx, dy, invdet, tx, ty, sx, sy;
        int px, py, r, life_k;
        if (p->life <= 0) continue;
        dx = p->x - g_p.x; dy = p->y - g_p.y;
        invdet = 1.0 / (planex * diry - dirx * planey);
        tx = invdet * (diry * dx - dirx * dy);
        ty = invdet * (-planey * dx + planex * dy);
        if (ty <= 0.18) continue;

        sx = (DEK_W / 2) * (1 + tx / ty);
        /* mismo criterio que los billboards: mundo z=0..1 -> pantalla */
        sy = DEK_H / 2 + (DEK_H * (0.5 - p->z)) / ty;

        px = (int)sx; py = (int)sy;
        if (px < 0 || px >= DEK_W || py < 0 || py >= DEK_H - HUD_Y(22)) continue;
        if (px < DEK_W && ty >= g_dist[px] + 0.05) continue;   /* detras de pared */

        r = ty < 1.6 ? 1 : 0;
        life_k = (int)((p->life / p->maxlife) * 10);
        {
            int c = p->color - (10 - life_k);
            int ox, oy;
            for (oy = -r; oy <= r; oy++)
                for (ox = -r; ox <= r; ox++) {
                    int qx = px + ox, qy = py + oy;
                    if (qx < 0 || qx >= DEK_W || qy < 0 || qy >= DEK_H - HUD_Y(22)) continue;
                    g_fb[qy][qx] = (unsigned char)c;
                }
        }
    }
}

/* ---- ordena y dibuja todos los billboards de lejos a cerca ---- */
static void draw_sprites(double dirx, double diry, double planex, double planey)
{
    billboard_t bb[MAX_THINGS + MAX_PICKUP + MAX_SHOTS + DEK_MAX_DISP];
    int nb = 0, i, j;

    for (i = 0; i < g_nthings; i++) {
        dek_thing_t *t = &g_things[i];
        if (!t->alive) continue;
        bb[nb].x = t->x; bb[nb].y = t->y; bb[nb].z = 0.0;
        bb[nb].w = 52 + t->kind * 6; bb[nb].h = 62 + t->kind * 6;
        nb++;
    }
    for (i = 0; i < g_npickup; i++) {
        dek_pickup_t *k = &g_pickup[i];
        if (k->taken) continue;
        bb[nb].x = k->x; bb[nb].y = k->y; bb[nb].z = 0.14;
        bb[nb].w = 26; bb[nb].h = 30;
        nb++;
    }
    for (i = 0; i < MAX_SHOTS; i++) {
        if (!g_shots[i].active) continue;
        bb[nb].x = g_shots[i].x; bb[nb].y = g_shots[i].y; bb[nb].z = 0.42;
        bb[nb].w = g_shots[i].enemy ? 16 : 14; bb[nb].h = 14;
        nb++;
    }
    /* los disparadores con dibujo (llave, salida, lo que ponga el juego) */
    for (i = 0; i < g_ndisp; i++) {
        if (g_disp[i].tomado || !g_disp[i].dibujo) continue;
        if (nb >= (int)(sizeof bb / sizeof bb[0])) break;
        bb[nb].x = g_disp[i].x; bb[nb].y = g_disp[i].y; bb[nb].z = 0.22;
        bb[nb].w = 30; bb[nb].h = 34;
        nb++;
    }

    /* insertion sort por distancia: nb es pequeno */
    for (i = 1; i < nb; i++) {
        billboard_t tmp = bb[i];
        double d = (tmp.x - g_p.x) * (tmp.x - g_p.x) + (tmp.y - g_p.y) * (tmp.y - g_p.y);
        j = i - 1;
        while (j >= 0) {
            double dj = (bb[j].x - g_p.x) * (bb[j].x - g_p.x) + (bb[j].y - g_p.y) * (bb[j].y - g_p.y);
            if (dj >= d) break;
            bb[j + 1] = bb[j];
            j--;
        }
        bb[j + 1] = tmp;
    }

    /* dibujar de lejos a cerca, reutilizando los indices */
    for (i = 0; i < nb; i++) {
        int sx0 = 0, sy0 = 0, sw = 0, sh = 0;
        double dist = 0;
        sprite_to_screen(&bb[i], dirx, diry, planex, planey, &sx0, &sy0, &sw, &sh, &dist);
        if (sw <= 0) continue;
        /* identificar que billboard es: se recorre otra vez (nb es pequeno) */
        {
            int done = 0;
            for (j = 0; j < g_nthings && !done; j++) {
                dek_thing_t *t = &g_things[j];
                if (t->alive && t->x == bb[i].x && t->y == bb[i].y) {
                    draw_enemy(sx0, sy0, sw, sh, dist, t); done = 1;
                }
            }
            for (j = 0; j < g_npickup && !done; j++) {
                dek_pickup_t *k = &g_pickup[j];
                if (!k->taken && k->x == bb[i].x && k->y == bb[i].y && bb[i].w == 26) {
                    draw_pickup(sx0, sy0, sw, sh, dist, k); done = 1;
                }
            }
            for (j = 0; j < g_ndisp && !done; j++) {
                dek_disparador_t *d = &g_disp[j];
                if (d->tomado || !d->dibujo) continue;
                if (bb[i].x == d->x && bb[i].y == d->y) {
                    draw_llave(sx0, sy0, sw, sh, dist); done = 1;
                }
            }
            if (!done) draw_shot(sx0, sy0, sw, sh, dist);
        }
    }
}

/* El arma se disena en la rejilla de 320x200 y se estira a la resolucion
   real: cada punto se convierte en un bloque de (paso x, paso y) pixeles. */
static void poner_esc(int x, int y, int color)
{
    int x0 = HUD_X(x), y0 = HUD_Y(y);
    int x1 = HUD_X(x + 1), y1 = HUD_Y(y + 1);
    int dx, dy;
    if (x1 <= x0) x1 = x0 + 1;
    if (y1 <= y0) y1 = y0 + 1;
    for (dy = y0; dy < y1; dy++)
        for (dx = x0; dx < x1; dx++)
            if (dx >= 0 && dx < DEK_W && dy >= 0 && dy < DEK_H)
                g_fb[dy][dx] = (unsigned char)color;
}

/* ============================================================
   fuente 3x5 para la barra de estado
   ============================================================ */
static void draw_glyph(int px, int py, int digit, int color)
{
    int r, c;
    if (digit < 0 || digit > 9) return;
    for (r = 0; r < 5; r++)
        for (c = 0; c < 3; c++) {
            int bit = (g_font[digit] >> (14 - (r * 3 + c))) & 1;
            if (bit) poner_esc(px + c, py + r, color);   /* escala sola */
        }
}

static void bar_digit(char *buf, int *n, int d) { buf[(*n)++] = (char)('0' + d); }

static void draw_number(int px, int py, int value, int color)
{
    char buf[12];
    int n = 0, i;
    if (value < 0) value = 0;
    if (value == 0) bar_digit(buf, &n, 0);
    while (value > 0) { bar_digit(buf, &n, value % 10); value /= 10; }
    for (i = n - 1; i >= 0; i--) {
        draw_glyph(px, py, buf[i] - '0', color);
        px += 4;
    }
}
static void draw_bar(int x, int y, int w, int h, double frac, int ramp, int bg)
{
    int i, j;
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    x = HUD_X(x); y = HUD_Y(y); w = HUD_X(w); h = HUD_Y(h);
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) {
            int px = x + i, py = y + j;
            if (px < 0 || px >= DEK_W || py < 0 || py >= DEK_H) continue;
            if (i < (int)(w * frac)) g_fb[py][px] = (unsigned char)(ramp + 22);
            else g_fb[py][px] = (unsigned char)(bg);
        }
}

static void draw_hud(void)
{
    /* El motor NO dibuja barra, salud, municion, bajas ni posicion: eso es
       la interfaz de un juego concreto y aqui estaba cableada (era el HUD
       de las pruebas de Doom). Lo que queda es lo que si es del MOTOR:

         - el mensaje del propio motor (errores, avisos), que ningun juego
           deberia tener que reproducir
         - la mira, si el juego la pide con dek_mira(1)
         - el destello de dano, mientras el horizonte no tenga post-proceso

       El juego pinta lo suyo desde reglas->dibuja_hud con dek_panel(),
       dek_barra(), dek_texto() y dek_rect(). */

    if (g_msg_t > 0.0 && g_msg[0]) {
        int an = 0;
        const char *q;
        for (q = g_msg; *q; q++) an++;
        /* arriba y centrado: la franja de abajo es del juego */
        dek_texto((DEK_HUD_W - an * 4) / 2, 8, g_msg, (unsigned char)(RAMP_AMBER + 28), 2);
    }

    if (g_mira) {
        int cx = DEK_W / 2, cy = DEK_H / 2;
        int mk = (g_hit_marker > 0) ? RAMP_RED + 30 : RAMP_GREY + 26;
        g_fb[cy][cx - HUD_X(3)] = (unsigned char)mk; g_fb[cy][cx + HUD_X(3)] = (unsigned char)mk;
        g_fb[cy - HUD_Y(3)][cx] = (unsigned char)mk; g_fb[cy + HUD_Y(3)][cx] = (unsigned char)mk;
    }

    if (g_pain_flash > 0) {
        int k = g_pain_flash;
        int y, x;
        int band = 3 + k * 2;
        for (y = 0; y < DEK_H; y++)
            for (x = 0; x < DEK_W; x++) {
                int dx = abs(x - DEK_W / 2), dy = abs(y - DEK_H / 2);
                if (dx > DEK_W / 2 - band || dy > DEK_H / 2 - band) {
                    int cur = g_fb[y][x];
                    if (g_gpu_on && cur == GPU_TRANSP) {
                        /* borde rojo sobre el mundo GPU (pixel transparente) */
                        g_fb[y][x] = (unsigned char)(RAMP_RED + 8);
                    } else {
                        /* sobre el HUD/sprites la mezcla es identica a software */
                        g_fb[y][x] = (unsigned char)((cur & 0xE0) | (RAMP_RED + 8));
                    }
                }
            }
    }
}

/* ============================================================
   arma en primera persona (silueta simple al pie de pantalla)
   ============================================================ */


/* ============================================================
   frame completo
   ============================================================ */
/* texto grande con la fuente 3x5 ampliada: XXL para pantallas de estado */
/* indice del glifo de un caracter (minusculas = mayusculas) */
static int glifo_idx(char ch)
{
    const char *q;
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    q = strchr(g_font_orden, ch);
    return q ? (int)(q - g_font_orden) : -1;
}

static void draw_text_big(int x, int y, const char *txt, int color, int esc)
{
    int i, cx = x;
    for (i = 0; txt[i]; i++) {
        int d = glifo_idx(txt[i]);
        if (d >= 0) {
            int r, c2;
            for (r = 0; r < 5; r++)
                for (c2 = 0; c2 < 3; c2++) {
                    int bit = (g_font[d] >> (14 - (r * 3 + c2))) & 1;
                    int px, py, e1, e2;
                    if (!bit) continue;
                    for (e1 = 0; e1 < esc; e1++)
                        for (e2 = 0; e2 < esc; e2++) {
                            px = cx + c2 * esc + e2; py = y + r * esc + e1;
                            if (px >= 0 && px < DEK_W && py >= 0 && py < DEK_H - HUD_Y(22))
                                g_fb[py][px] = (unsigned char)color;
                        }
                }
        }
        cx += 4 * esc;
    }
}

static void draw_overlay(void)
{
    int y, x, i;
    int color = RAMP_RED + 28;   /* el unico final propio del motor */
    /* velo oscuro */
    for (y = 0; y < DEK_H - HUD_Y(22); y++)
        for (x = 0; x < DEK_W; x++)
            if (((x + y) & 3) == 0 || (g_state == GS_OVER))
                g_fb[y][x] = (unsigned char)((g_fb[y][x] & 0xE0) | 3);

    /* barra de color con el mensaje: solo numeros, no hay letras */
    for (i = 0; i < DEK_W; i++) {
        g_fb[DEK_H / 2 - 26][i] = (unsigned char)color;
        g_fb[DEK_H / 2 + 26][i] = (unsigned char)color;
    }
    draw_text_big(DEK_W / 2 - 40, DEK_H / 2 - 12, "00", color, 3);
}

/* Envoltorio: pasa la camara del jugador al rasterizador por caras y
   actualiza las distancias por columna que usan los sprites. */
/* solo para las capturas de prueba: fija la mirada vertical */
void dek_fija_mirada(double r) { g_vista_pitch = r; }

/* ---- API de cámara (v9): el juego elige el modo ---- */
void dek_camara_modo(int modo)
{
    if (modo == DEK_CAM_LIBRE)      dek_camara_libre(&g_camara);
    else if (modo == DEK_CAM_FIJA)  dek_camara_fija(&g_camara);
    else                            dek_camara_fps(&g_camara);
}
double dek_camara_pitch(void) { return g_vista_pitch; }
double dek_camara_yaw(void)   { return g_p.dir; }

void dek_dibuja_malla(void)
{
    int x;
    dek_dibuja((float)g_p.x, (float)g_p.y, (float)(g_pz + Z_OJO),
              (float)g_p.dir, (float)g_vista_pitch);

    /* objetos 3D: se dibujan despues del mundo y comparten z-buffer, asi que
       se ocluyen correctamente con paredes y suelos en los dos sentidos */
    {
        int k;
        /* v8.3: si el nivel vino de datos, mandan SUS objetos; si no, los
           historicos que estaban cosidos aqui. Asi el mismo binario sirve
           para el nivel de siempre y para cualquier .dekn. */
        /* si el nivel vino de datos, mandan SUS objetos; un nivel de datos
           con cero objetos no hereda los del nivel de pruebas (si no, los
           pilares del clasico aparecen en The Backrooms) */
        int nobj = (g_nivel_nobj > 0) ? g_nivel_nobj
                 : (g_nivel_cargado ? 0 : N_OBJETOS);
        for (k = 0; k < nobj; k++) {
            int mod;
            float ox, oy;
            if (g_nivel_nobj > 0) {
                mod = (k % 2);
                ox = (float)g_nivel_obj[k].x;
                oy = (float)g_nivel_obj[k].y;
            } else {
                mod = (int)g_objetos[k][0];
                ox = g_objetos[k][1]; oy = g_objetos[k][2];
            }
            float zz = (float)(piso_en(ox, oy) - piso_en(g_p.x, g_p.y));
            /* los totems giran despacio: se ve que son 3D y no un sprite */
            float giro = (g_nivel_nobj > 0 ? 0.3f : g_objetos[k][3])
                       + (mod == 1 ? (float)dek_time() * 0.5f : 0.0f);
            dek_modelo_dibuja(mod, ox, oy, zz, giro, 1.0f);
        }
    }
    dek_distancias(g_dist);
    for (x = 0; x < DEK_W; x++) {
        g_top[x] = 0;
        g_bot[x] = 0;
        if (g_dist[x] > 1e20) g_dist[x] = 1e20;
    }
}

void dek_gpu_engancha(const dek_gpu_t *gpu)
{
    g_gpu = gpu;
    g_gpu_on = 0;
    if (gpu && gpu->init && gpu->disponible && gpu->render && gpu->rgb) {
        if (gpu->init(DEK_W, DEK_H) == 0 && gpu->disponible())
            g_gpu_on = 1;
    }
}
int dek_gpu_activa(void) { return g_gpu_on; }

void dek_render(void)
{
    double dirx = cos(g_p.dir), diry = sin(g_p.dir);
    double planex = -diry * PLANE, planey = dirx * PLANE;
    int x;

    /* pasada 1: profundidad por columna (no pinta) — los planos y los
       sprites necesitan g_dist/g_top/g_bot antes de dibujar */
    g_solo_medidas = 1;
    for (x = 0; x < DEK_W; x++) {
        double camx = 2.0 * x / DEK_W - 1.0;
        cast_column(x, camx, dirx, diry, planex, planey);
    }
    g_solo_medidas = 0;
    if (g_gpu_on) {
        /* el mundo 3D lo dibuja la GPU; la capa software (modelos, sprites,
           HUD) se compone encima. g_fb queda transparente (centinela). */
        g_gpu->render();
        memset(g_fb, GPU_TRANSP, sizeof g_fb);
    } else {
        /* pasada 2: suelo y techo con perspectiva real */
        draw_planes(dirx, diry, planex, planey);
        /* pasada 3: paredes por columna, ENCIMA (antes se pintaban primero y el
           techo las tapaba: solo se veia el muro de la izquierda) */
        for (x = 0; x < DEK_W; x++) {
            double camx = 2.0 * x / DEK_W - 1.0;
            cast_column(x, camx, dirx, diry, planex, planey);
        }
    }
    /* pasada 3: solo MODELOS 3D (comparten zbuffer, tapan y son tapados) */
    dek_dibuja_malla();
    draw_parts(dirx, diry, planex, planey);
    draw_sprites(dirx, diry, planex, planey);
    /* La interfaz la pinta EL JUEGO. El motor solo aporta lo suyo: mira,
       destello de dano y sus propios mensajes. Si no hay juego enganchado
       (out/dek: caja de arena), no hay interfaz: pantalla limpia. */
    {
        const dek_reglas_t *r = dek_reglas();
        if (r && r->dibuja_hud) r->dibuja_hud();
    }
    /* la capa de la aplicacion (menu, editor) va encima de todo y, si
       ocupa la pantalla, no se pinta el mundo: para eso está dek_limpia */
    dek_capa_ui();
    draw_hud();
    if (g_state != GS_PLAY) draw_overlay();
}

/* --- puentes para el rasterizador por caras (dek_faces.c) --- */
int  dek_piso(int cx, int cy)     { return piso_celda(cx, cy); }
int  dek_techo(int cx, int cy)    { return techo_celda(cx, cy); }
int  dek_solido(int cx, int cy)
{
    if (cx < 0 || cy < 0 || cx >= DEK_MAP_W || cy >= DEK_MAP_H) return 1;
    return g_map[cy][cx] != 0;
}
int  dek_es_puerta(int cx, int cy)
{
    if (cx < 0 || cy < 0 || cx >= DEK_MAP_W || cy >= DEK_MAP_H) return 0;
    return g_map[cy][cx] == 9;
}
const unsigned char *dek_textura(int id)
{
    if (id < 0 || id >= DEK_NTEX) id = 0;
    return &g_tex[id][0][0];
}
unsigned char *dek_framebuffer(void) { return &g_fb[0][0]; }

/* ---- material del nivel -> color. El nivel dice que material tiene cada
   celda (mat_pared/mat_piso/mat_techo); el motor solo traduce a una rampa
   de paleta. Esto es lo que hace que un Backrooms sea amarillo. ---- */
int dek_mat_pared(int cx, int cy)
{
    if (cx < 0 || cy < 0 || cx >= DEK_MAP_W || cy >= DEK_MAP_H) return 0;
    return g_mat_pared[cy][cx];
}
int dek_mat_piso(int cx, int cy)
{
    if (cx < 0 || cy < 0 || cx >= DEK_MAP_W || cy >= DEK_MAP_H) return 0;
    return g_mat_piso[cy][cx];
}
int dek_mat_techo(int cx, int cy)
{
    if (cx < 0 || cy < 0 || cx >= DEK_MAP_W || cy >= DEK_MAP_H) return 0;
    return g_mat_techo[cy][cx];
}
int dek_ramp_material(int material)
{
    /* 1 amarillo oficina, 2 moqueta, 3 placas de techo, 4 ladrillo,
       5 metal, 6 panel verde, 7 azul, 8 rojo, 9 puerta; 0 = el de siempre */
    static const int tabla[10] = {
        RAMP_BRICK,   /* 0 sin material: lo de siempre */
        RAMP_AMBER,   /* 1 amarillo oficina */
        RAMP_BRICK,   /* 2 moqueta (marron-calido) */
        RAMP_GREY,    /* 3 placas de techo (claras) */
        RAMP_BRICK,   /* 4 ladrillo */
        RAMP_TECH,    /* 5 metal */
        RAMP_TECH,    /* 6 panel verde */
        RAMP_BLUE,    /* 7 azul */
        RAMP_RED,     /* 8 rojo */
        RAMP_AMBER    /* 9 puerta */
    };
    if (material < 0 || material > 9) material = 0;
    return tabla[material];
}

