/* SPDX-License-Identifier: Apache-2.0 */
/* DEK — interfaz publica del nucleo, independiente de plataforma */
#ifndef DEK_ENGINE_H
#define DEK_ENGINE_H

/* Resolucion interna del framebuffer. Se puede sobrescribir al compilar
   (-DDEK_W=480 -DDEK_H=300) para medir el coste de subirla. */
#ifndef DEK_W
#define DEK_W     640
#endif
#ifndef DEK_H
#define DEK_H     400
#endif
#define DEK_MAP_W 48
#define DEK_MAP_H 48
#ifndef DEK_TEX_W
#define DEK_TEX_W 128
#endif
#ifndef DEK_TEX_H
#define DEK_TEX_H 128
#endif
#define DEK_NTEX  9
#define DEK_PI    3.14159265358979323846

/* ------------------------------------------------------------
   MODELOS 3D. Una malla suelta (vertedor/puerta/lo que sea) que se dibuja
   con el mismo rasterizador que el mundo: mismas caras, mismo z-buffer.
   La malla se define una vez en su espacio local (x,y en planta, z arriba)
   y se coloca con posicion, giro y escala.
   ------------------------------------------------------------ */
#define DEK_MODELO_MAXV 256
#define DEK_MODELO_MAXF 256

typedef struct {
    float x, y, z;          /* posicion LOCAL del vertice */
} dek_mv_t;

typedef struct {
    int   v[4];             /* indices de vertice (3 o 4) */
    int   nv;
    float u[4], vv[4];      /* coordenada de textura por vertice */
    int   tex, ramp;        /* textura y rampa de la paleta */
    float nx, ny, nz;       /* normal LOCAL, para el sombreado */
} dek_mf_t;

typedef struct {
    char       nombre[24];
    int        nv, nf;
    dek_mv_t  v[DEK_MODELO_MAXV];
    dek_mf_t  f[DEK_MODELO_MAXF];
} dek_modelo_t;

/* crea/rellena un modelo vacio por nombre y devuelve su indice (-1 si no cabe) */
int  dek_modelo_nuevo(const char *nombre);
/* anade un vertice al modelo y devuelve su indice */
int  dek_modelo_vertice(int modelo, float x, float y, float z);
/* anade una cara: 4 indices, o 3 si d < 0 */
int  dek_modelo_cara(int modelo, int a, int b, int c, int d,
                     int tex, int ramp, float nx, float ny, float nz);
/* lo coloca en el mundo. yaw en radianes, esc escala uniforme */
int  dek_modelo_dibuja(int modelo, float x, float y, float z,
                        float yaw, float esc);
/* cuantos modelos hay y sus datos (para pruebas) */
int  dek_modelo_cuantos(void);
const dek_modelo_t *dek_modelo(int i);

typedef struct {
    double x, y, dir;
    double move, strafe, turn;   /* -1..1 */
    int health, ammo, fps;
    double cool;              /* enfriamiento del disparo */
} dek_player_t;

typedef struct {
    double move, strafe, turn;   /* -1..1 */
    double pitch;                /* -1..1: mirar abajo/arriba */
    int    fire;                 /* 1 en el frame del disparo */
    int    fps;
} dek_input_t;

void  dek_init(void);
void  dek_tick(double dt, const dek_input_t *in);
void  dek_render(void);

const unsigned char *dek_frame(void);      /* DEK_W*DEK_H indices de paleta */
const unsigned char *dek_frame_rgb(void);  /* DEK_W*DEK_H*3 */
const unsigned char *dek_palette(void);    /* 256*3 */
dek_player_t *dek_player(void);

int  dek_nthings(void);
int  dek_thing_alive(int i);
void dek_thing_pos(int i, double *x, double *y);
int  dek_kills(void);

/* --- API genérica de entidades (v9): el juego crea enemigos sin tocar
   internals del motor. El motor ya no decide cuotas ni puntos de spawn. --- */
int  dek_crea_enemigo(int kind, int cx, int cy);  /* devuelve slot o -1 */
int  dek_enemigos_vivos(void);                    /* cuántos siguen vivos */
int  dek_hay_slot_enemigo(void);                  /* 1 si cabe uno más */
void dek_gallery_clear(void);
void dek_gallery_sala(int x0, int y0, int x1, int y1);
/* tipos de enemigo (indices de g_enemy[]) */
#define EK_GRUNT    0
#define EK_RUNNER   1
#define EK_SPITTER  2
#define EK_BRUTE    3

void dek_gallery_add(double x, double y, int kind, int state);
void dek_dibuja_enemigo(int sx0, int sy0, int sw, int sh, double dist, int kind, int estado);
const char *dek_enemigo_nombre(int kind);
void dek_rotulo(int x, int y, const char *txt, int ramp, int esc);
/* rampas de color publicas, para quien dibuje en el framebuffer */
#define RAMP_GREY   0
#define RAMP_BRICK  32
#define RAMP_TECH   64
#define RAMP_BLUE   96
#define RAMP_RED    128
#define RAMP_AMBER  160
#define RAMP_TEAL   192
#define RAMP_DARK   224
void dek_set_player(double x, double y, double dir);
/* ---- cámara por modos (v9): el juego elige cómo se comporta la vista ---- */
enum { DEK_CAM_FPS = 0, DEK_CAM_LIBRE = 1, DEK_CAM_FIJA = 2 };
void   dek_camara_modo(int modo);
double dek_camara_pitch(void);
double dek_camara_yaw(void);
void   dek_fija_mirada(double r);   /* fija el pitch de la vista (radianes) */

/* ---- backend GPU (Fase B): el mundo 3D puede dibujarse por GPU ----
   El motor no depende de EGL: el backend se engancha con estos punteros
   (lo hace dek_gpu_conecta() desde dek_gpu.c). Sin backend, o si la GPU no
   arranca, el mundo sigue por el raycaster software y make test no cambia.
   Con GPU activa, dek_render() dibuja el mundo por GPU y deja la capa
   software (modelos, sprites, HUD) encima; dek_frame_rgb() compone ambas. */
typedef struct {
    int  (*init)(int w, int h);          /* 0 = GPU lista, -1 = software */
    int  (*disponible)(void);
    int  (*render)(void);                /* mundo 3D desde la camara actual */
    const unsigned char *(*rgb)(void);   /* w*h*3 del mundo GPU */
    const char *(*info)(void);
} dek_gpu_t;
void dek_gpu_engancha(const dek_gpu_t *gpu);  /* NULL = volver a software */
int  dek_gpu_activa(void);                    /* 1 = mundo por GPU */
int  dek_estado(void);
int  dek_nivel(void);
int  dek_tiene_llave(void);
int  dek_puerta_abierta(void);
int  dek_vidas(void);
int  dek_bajas(void);
int  dek_meta(void);
double dek_objetivo(double *x, double *y);
int  dek_celda_libre(int x, int y);
int  dek_ruta(double x1, double y1, double x2, double y2, double *wx, double *wy);
int  dek_vision(double x1, double y1, double x2, double y2);
int  dek_camino_libre(double x, double y, double tx, double ty, double ang, double largo);

double dek_time(void);
void   dek_advance_clock(double dt);

/* ------------------------------------------------------------
   NIVEL DESDE DATOS  (v8.3)
   El mapa deja de estar cosido en C: un nivel es un JSON dentro de un
   paquete .dekn. Estas son las tablas que el cargador rellena y que el
   resto del motor consulta en tiempo de ejecucion.
   ------------------------------------------------------------ */
#define DEK_MAX_OBJ    128
#define DEK_MAX_ENEM    64
#define DEK_MAX_NOMBRES 16

typedef struct {
    char   nombre[24];
    char   textura[24];
    double x, y, alto, radio;
    int    bloquea;
} dek_obj_t;

typedef struct {
    double x, y;
    int    tipo;
} dek_enem_t;

extern signed char g_mapa[DEK_MAP_H][DEK_MAP_W];       /* 0 libre, >0 pared, 9 puerta */
extern signed char g_piso[DEK_MAP_H][DEK_MAP_W];       /* altura del suelo, en escalones */
extern signed char g_techo[DEK_MAP_H][DEK_MAP_W];      /* altura del techo, en escalones */
extern signed char g_mat_piso[DEK_MAP_H][DEK_MAP_W];   /* id de material del suelo */
extern signed char g_mat_pared[DEK_MAP_H][DEK_MAP_W];  /* id de material de la pared */
extern signed char g_mat_techo[DEK_MAP_H][DEK_MAP_W];  /* id de material del techo */

extern dek_obj_t  g_nivel_obj[DEK_MAX_OBJ];
extern int        g_nivel_nobj;
extern dek_enem_t g_nivel_enem[DEK_MAX_ENEM];
extern int        g_nivel_nenem;
extern char       g_nivel_nombre[40];
extern char       g_nivel_cielo[16];
extern char       g_nivel_tags[DEK_MAX_NOMBRES][24];
extern int        g_nivel_ntags;
extern double     g_nivel_spawn_x, g_nivel_spawn_y, g_nivel_spawn_dir;
extern int        g_nivel_meta;
extern double     g_nivel_salida_x, g_nivel_salida_y;
extern double     g_nivel_llave_x, g_nivel_llave_y;
extern int        g_nivel_puerta_c, g_nivel_puerta_f;
extern int        g_nivel_techo_base;
/* medidas REALES del nivel cargado (el mapa vive en 48x48, pero un nivel
   de datos puede ser mas pequeno: esto es lo que se exporta y se recorre) */
extern int        g_nivel_ancho, g_nivel_alto;

void dek_nivel_limpia(void);
void dek_nivel_olvida(void);   /* vuelve al nivel historico (quita el de datos) */
int  dek_nivel_marca_cargado(void);
int  dek_nivel_es_historico(void);  /* 1 = nivel cosido en el motor, 0 = de datos */
int  dek_nivel_carga(const char *ruta);
int  dek_paquete_carga(const char *ruta_dekn);
int  dek_nivel_exporta(const char *ruta);       /* vuelca el nivel actual a JSON */

/* --- puentes para DekScript (la API que el lenguaje puede tocar) --- */
void   dek_mensaje(const char *txt);            /* mensaje en el HUD */
double dek_altura_suelo(double x, double y);    /* altura del suelo en un punto */
int    dek_solido(int cx, int cy);
void   dek_suma_puntos(int n);
int    dek_puntos(void);
void   dek_pon_vida(int v);
int    dek_tecla_pulsada(void);
void   dek_hud_mensaje(const char *txt);
int    dek_hud_mensaje_vivo(void);

/* --- material de una celda y su rampa de color (lo usa el rasterizador) --- */
int dek_mat_pared(int cx, int cy);
int dek_mat_piso(int cx, int cy);
int dek_mat_techo(int cx, int cy);
int dek_ramp_material(int material);
/* textura del motor en crudo (DEK_TEX_W*DEK_TEX_H, luminancia 0..255).
 * La usa el rasterizador software y el backend GPU (dek_gpu.c). */
const unsigned char *dek_textura(int id);

/* --- disparadores: lo que el motor sabe de un nivel, sin saber de juego ---
   Un disparador es un punto con radio. Si es de toma, el motor lo marca
   tomado y avisa. Si abre celdas, pregunta al juego antes de abrir. Si es
   la salida, solo avisa. El significado (llave, puerta, meta) es del juego. */
#define DEK_MAX_DISP     32
#define DEK_DISP_MAXC    8
typedef struct {
    int    id;
    double x, y, radio;
    int    tomado;        /* ya cogido por el jugador */
    int    activo;        /* ya disparado (puerta abierta) */
    int    dibujo;        /* se pinta como llave en el mundo */
    int    es_salida;     /* avisa al juego al llegar */
    int    abre_celdas;   /* puerta: abre celdas si el juego lo permite */
    int    nceldas;
    int    celda[DEK_DISP_MAXC][2];
} dek_disparador_t;

int  dek_pon_disparador(int id, double x, double y, double radio);
void dek_disparador_dibujo(int id, int dibujo);
void dek_disparador_puerta(int id, double x, double y, int nc, const int *celdas);
void dek_disparador_mueve(int id, double x, double y);
void dek_disparador_quita(int id);
int  dek_disparador_tomado(int id);
void dek_celda_pon(int cx, int cy, int material);   /* el juego cierra/abre */

/* ---- API de EDICION (editor de niveles dentro del motor) ---- */
int  dek_mapa_ancho(void);
int  dek_mapa_alto(void);
void dek_material_pared_pon(int cx, int cy, int m);
void dek_material_piso_pon(int cx, int cy, int m);
void dek_material_techo_pon(int cx, int cy, int m);
void dek_altura_suelo_pon(int cx, int cy, int z);
void dek_altura_techo_pon(int cx, int cy, int z);
void dek_spawn_pon(double x, double y, double dir);
void dek_salida_pon(double x, double y);
int  dek_ramp_de_material(int m);

/* ---- rampas y colores: el juego colorea su interfaz ---- */
enum {
    DEK_GRIS = 0, DEK_LADRILLO = 1, DEK_TEC = 2, DEK_AZUL = 3,
    DEK_ROJO = 4, DEK_AMBAR = 5, DEK_TURQUESA = 6, DEK_OSCURO = 7
};
unsigned char dek_color(int rampa, int tono);   /* tono 0..31 */
void dek_limpia(unsigned char color);          /* borra el framebuffer */
void dek_capa_ui(void);   /* capa superior (menu/editor); la define la app */

/* que celda estas mirando (para editar y para apuntar) */
int  dek_celda_mirada(int *cx, int *cy);

/* objetos del nivel desde fuera (editor) */
int  dek_nivel_obj_pon(const char *nombre, double x, double y,
                       double alto, double radio, int bloquea);
int  dek_nivel_exporta(const char *ruta);
void ds_evento(const char *nombre, int valor);      /* reglas en DekScript */

/* --- luz del jugador (el juego decide si hay linterna) --- */
void   dek_linterna(int on, double alcance);
double dek_luz_en(double x, double y);
int    dek_linterna_estado(double *alcance);  /* 1 = encendida (backend GPU) */

/* --- lo que un juego necesita del motor --- */
double dek_velocidad_jugador(void);     /* 0 = parado, ~1 = andando */
double dek_pared_cerca(void);           /* distancia a la pared mas cercana */
double dek_cerca_salida(void);          /* distancia a la salida del nivel */
/* ---- pinceles: la interfaz la compone EL JUEGO ---- */
#define DEK_HUD_W 320           /* rejilla de diseno: el motor la escala */
#define DEK_HUD_H 200
void dek_rect(int x, int y, int w, int h, unsigned char color);
void dek_panel(int y0, int alto, unsigned char fondo);
void dek_barra(int x, int y, int w, int h, double frac, unsigned char relleno, unsigned char fondo);
int  dek_texto(int x, int y, const char *txt, unsigned char color, int esc);
void dek_mira(int activa);      /* 1 = el motor dibuja la mira del centro */
int  dek_fogonazo(void);        /* frames restantes del fogonazo del disparo */
double dek_salud(void);         /* lo que el juego necesita para SU barra */
double dek_municion(void);
int    dek_golpe(void);         /* 1 = acabas de dar a algo (marca de impacto) */

void   dek_avanza_nivel(void);              /* el juego pide pasar de nivel */
void   dek_reinicia(int nivel);             /* el juego pide reiniciar */

#endif /* DEK_ENGINE_H */
