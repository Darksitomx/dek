#!/usr/bin/env python3
"""
Reaplica en dek.c todos los cambios del 8.4 (separacion motor/juego).
Se ejecuta sobre el dek.c del commit cb2afd4. Cada reemplazo comprueba que
el texto existe EXACTAMENTE una vez antes de tocar nada, y todo es atomico:
si algo falla, dek.c no se escribe.
"""
import sys

P = 'src/dek.c'
s = open(P).read()
orig = s


def rep(a, b, n=1):
    global s
    c = s.count(a)
    if c != n:
        print("FALLO: se esperaba %d aparicion(es), hay %d: %r" % (n, c, a[:70]))
        sys.exit(1)
    s = s.replace(a, b)


# ---------------------------------------------------------------- cabeceras
rep('#include "dek_audio.h"',
    '#include "dek_audio.h"\n#include "dek_script.h"\n#include "dek_reglas.h"')

# ---------------------------------------------------------------- estados
rep("""#define GS_LEVELDONE 2
#define GS_WIN 3
""", """/* El motor solo conoce dos desenlaces propios: jugando y sin vidas. Los
   finales de nivel y de partida son JUEGO: los pone el modulo de reglas o
   un script. Antes vivian aqui y eso ataba el motor a un juego concreto. */
""")

# ---------------------------------------------------------------- globals
rep("""static int    g_tiene_llave, g_puerta_abierta, g_nivel_hecho;
static double g_nivel_t;
static int    g_key_taken[NIVELES];
""", """static double g_nivel_t;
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
""")

# ---------------------------------------------------------------- BFS
rep("""    /* con la llave, el BFS puede planificar a traves de la puerta cerrada:
       sin esto el bot se queda plantado delante sin saber como llegar */
#define CELDA_OK(cx, cy) (dek_celda_libre((cx), (cy)) || \\
        (g_tiene_llave && (cx) >= 0 && (cy) >= 0 && \\
         (cx) < DEK_MAP_W && (cy) < DEK_MAP_H && g_map[(cy)][(cx)] == 9))""",
"""    /* Una puerta cerrada (material 9) es transitable para el planificador:
       el motor no sabe si el juego dara permiso para abrirla, y quedarse
       plantado delante sin planificar seria peor. Decide el juego. */
#define CELDA_OK(cx, cy) (dek_celda_libre((cx), (cy)) || \\
        ((cx) >= 0 && (cy) >= 0 && (cx) < DEK_MAP_W && (cy) < DEK_MAP_H && \\
         g_map[(cy)][(cx)] == 9))""")

# ---------------------------------------------------------------- map_init
rep("""    int y, x;
    for (y = 0; y < DEK_MAP_H; y++)
        for (x = 0; x < DEK_MAP_W; x++) {
            char c = rows[y][x];
            g_map[y][x] = (c == '.' || c == 0) ? 0 : (c - '0');
            g_floor_z[y][x] = 0;
            g_ceil_z[y][x] = 0;
        }
    alturas_init();""",
"""    int y, x;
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
    alturas_init();""")

# ---------------------------------------------------------------- level_start
rep("""    int i;
    if (n >= NIVELES) n = NIVELES - 1;
    g_level = n;
    g_tiene_llave = 0;
    g_puerta_abierta = 0;
    g_nivel_hecho = 0;
    g_nivel_t = 0;""",
"""    int i;
    if (n >= NIVELES) n = NIVELES - 1;
    g_level = n;
    g_nivel_t = 0;""")

rep("""    level_reset();
    cerrar_puertas();
    /* la puerta del nivel: 3 celdas cerradas que cortan el pasillo entero */
    {
        int fila = g_puerta_fila[n], col = g_puerta_col[n];
        set_cell(col - 1, fila, 9);
        set_cell(col,     fila, 9);
        set_cell(col + 1, fila, 9);
    }
    /* la llave del nivel, si no se habia cogido antes */
    if (!g_key_taken[n]) {
        g_key.x = g_llave_pos[n][0]; g_key.y = g_llave_pos[n][1];
        g_key.taken = 0;
    }
    for (i = 0; i < 2; i++) g_llave_antes[i] = 0;
}""",
"""    level_reset();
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
    (void)g_puerta_fila; (void)g_puerta_col; (void)g_llave_pos;
    /* el aviso va AL FINAL: el juego coloca sus disparadores y el motor no
       se los borra despues (antes iba al principio y se perdian) */
    dek_avisa_nivel(g_level);
}""")

# ---------------------------------------------------------------- muerte
rep("""static void matar_jugador(void)
{
    g_p.health = 0;""",
"""static void matar_jugador(void)
{
    dek_avisa_muerte_jugador();
    g_p.health = 0;""")

# ---------------------------------------------------------------- tick: estados
rep("""        if (g_state == GS_LEVELDONE && g_state_t > 1.8) {
            level_start(g_level + 1);
            g_state = GS_PLAY;
        } else if (g_state == GS_OVER && g_state_t > 1.6) {""",
"""        if (g_state == GS_OVER && g_state_t > 1.6) {""")
rep("""        } else if (g_state == GS_WIN && g_state_t > 2.5) {
            if (in && (in->fire || in->move || in->turn)) {
                g_level = 0; g_lives = 3;
                level_start(0);
                g_state = GS_PLAY;
            }
        }
        return;""",
"""        }
        return;""")

# ---------------------------------------------------------------- tick: disparadores
rep("""    /* --- llave --- */
    if (!g_key.taken) {
        double dx = g_key.x - g_p.x, dy = g_key.y - g_p.y;
        if (dx * dx + dy * dy < 0.42) {
            g_key.taken = 1;
            g_tiene_llave = 1;
            g_key_taken[g_level] = 1;
            dek_audio_play(SFX_KEY, 1.0);
        }
    }
    /* --- puerta: al tocarla con la llave se abre --- */
    if (!g_puerta_abierta) {
        int fila = g_puerta_fila[g_level], col = g_puerta_col[g_level];
        int near = (abs((int)g_p.y - fila) <= 1 && abs((int)g_p.x - col) <= 2);
        if (near && g_tiene_llave) {
            abrir_puerta(col - 1, fila);
            abrir_puerta(col,     fila);
            abrir_puerta(col + 1, fila);
            g_puerta_abierta = 1;
            dek_audio_play(SFX_DOOR, 1.0);
        }
    }
    /* --- salida: solo con la meta cumplida y la puerta abierta --- */
    if (!g_nivel_hecho && g_puerta_abierta && g_kills >= g_meta[g_level]) {
        double dx = g_salida[g_level][0] - g_p.x, dy = g_salida[g_level][1] - g_p.y;
        if (dx * dx + dy * dy < 0.9) {
            g_nivel_hecho = 1;
            g_state_t = 0;
            g_state = (g_level + 1 >= NIVELES) ? GS_WIN : GS_LEVELDONE;
            dek_audio_play(SFX_LEVEL_DONE, 1.0);
        }
    }""",
"""    /* --- disparadores del mundo: el motor avisa, el juego decide ---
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
    }""")

# ---------------------------------------------------------------- billboards
rep("""    /* la llave del nivel */
    if (!g_key.taken) {
        bb[nb].x = g_key.x; bb[nb].y = g_key.y; bb[nb].z = 0.22;
        bb[nb].w = 30; bb[nb].h = 34;
        nb++;
    }""",
"""    /* los disparadores con dibujo (llave, salida, lo que ponga el juego) */
    for (i = 0; i < g_ndisp; i++) {
        if (g_disp[i].tomado || !g_disp[i].dibujo) continue;
        if (nb >= (int)(sizeof bb / sizeof bb[0])) break;
        bb[nb].x = g_disp[i].x; bb[nb].y = g_disp[i].y; bb[nb].z = 0.22;
        bb[nb].w = 30; bb[nb].h = 34;
        nb++;
    }""")
rep("""            if (!done && !g_key.taken && bb[i].x == g_key.x && bb[i].y == g_key.y) {
                draw_llave(sx0, sy0, sw, sh, dist); done = 1;
            }""",
"""            for (j = 0; j < g_ndisp && !done; j++) {
                dek_disparador_t *d = &g_disp[j];
                if (d->tomado || !d->dibujo) continue;
                if (bb[i].x == d->x && bb[i].y == d->y) {
                    draw_llave(sx0, sy0, sw, sh, dist); done = 1;
                }
            }""")
rep("billboard_t bb[MAX_THINGS + MAX_PICKUP + MAX_SHOTS];",
    "billboard_t bb[MAX_THINGS + MAX_PICKUP + MAX_SHOTS + DEK_MAX_DISP];")

# ---------------------------------------------------------------- API
rep("""int  dek_tiene_llave(void) { return g_tiene_llave; }
int  dek_puerta_abierta(void) { return g_puerta_abierta; }
""", "")

rep("""/* devuelve el punto al que el bot debe ir, y 0 si no hay objetivo */
double dek_objetivo(double *x, double *y)
{
    if (!g_key.taken) { *x = g_key.x; *y = g_key.y; return 1.0; }
    if (!g_puerta_abierta) {
        *x = g_puerta_col[g_level] + 0.5;
        *y = g_puerta_fila[g_level] + 0.5;
        return 2.0;
    }
    *x = g_salida[g_level][0]; *y = g_salida[g_level][1];
    return 3.0;
}""",
"""/* Devuelve el punto al que el bot debe ir. Ya no sabe de llaves ni de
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
}""")

rep("""        /* icono de llave cuando la tienes */
        if (g_tiene_llave) {
            int i2;
            for (i2 = 0; i2 < 12; i2++) {
                poner_esc(DEK_HUD_W - 40 + i2, y + 1, RAMP_AMBER + (i2 % 3 ? 26 : 18));
                poner_esc(DEK_HUD_W - 40 + i2, y + 4, RAMP_AMBER + (i2 % 3 ? 26 : 18));
            }
        }
""", """        /* el HUD del juego se pinta aparte (reglas->dibuja_hud) */
""")

rep("""int  dek_vidas(void) { return g_lives; }""",
"""/* El juego manda sobre el avance: pasar de nivel, reiniciar y escribir en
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
void dek_hud_barra(double frac, const char *etiqueta)
{
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    draw_bar(6, DEK_HUD_H - 22 + 4, 46, 4, frac, RAMP_TEAL, RAMP_DARK + 2);
    if (etiqueta && etiqueta[0])
        dek_rotulo(6 + 50, DEK_HUD_H - 22 + 2, etiqueta, RAMP_GREY + 26, 1);
    if (g_msg_t > 0.0 && g_msg[0])
        dek_rotulo(DEK_HUD_W / 2 - 40, DEK_HUD_H - 30, g_msg, RAMP_AMBER + 26, 1);
}
void dek_hud_texto(const char *t)
{
    dek_rotulo(6, DEK_HUD_H - 12, t, RAMP_GREY + 26, 1);   /* rejilla 320x200 */
}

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

int  dek_vidas(void) { return g_lives; }""")

# ---------------------------------------------------------------- disparadores API
rep("""int  dek_nthings(void) { return g_nthings; }""",
"""/* ---- API de disparadores: lo que un juego usa para montar su nivel ---- */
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

int  dek_nthings(void) { return g_nthings; }""")

# ---------------------------------------------------------------- niebla
rep("""    /* niebla: factor de atenuacion por distancia */
    shade = 1.0 / (1.0 + perp * 0.28);""",
"""    /* niebla: atenuacion por distancia, con foco de linterna si el juego la
       ha pedido. Sin linterna esto es exactamente lo de antes. */
    shade = 1.0 / (1.0 + perp * (0.28 + g_linterna * 1.6));
    if (g_linterna > 0.0) {
        double centro = 1.0 - (double)abs(sx - DEK_W / 2) / (DEK_W * 0.62);
        if (centro < 0) centro = 0;
        shade *= (1.0 - g_linterna) + g_linterna * (0.22 + 0.78 * centro * centro);
    }""")
rep("""        double shade = 1.0 / (1.0 + rd * 0.16);""",
    """        double shade = 1.0 / (1.0 + rd * (0.16 + g_linterna * 0.9));""")
rep("""        double shade = 1.0 / (1.0 + rd * 0.20) * 0.75;""",
    """        double shade = 1.0 / (1.0 + rd * (0.20 + g_linterna * 0.9)) * 0.75;""")

# ---------------------------------------------------------------- material
rep("""unsigned char *dek_framebuffer(void) { return &g_fb[0][0]; }""",
"""unsigned char *dek_framebuffer(void) { return &g_fb[0][0]; }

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
        RAMP_GREY,    /* 2 moqueta */
        RAMP_TECH,    /* 3 placas de techo */
        RAMP_BRICK,   /* 4 ladrillo */
        RAMP_TECH,    /* 5 metal */
        RAMP_TECH,    /* 6 panel verde */
        RAMP_BLUE,    /* 7 azul */
        RAMP_RED,     /* 8 rojo */
        RAMP_AMBER    /* 9 puerta */
    };
    if (material < 0 || material > 9) material = 0;
    return tabla[material];
}""")

rep("""signed char g_mat_pared[DEK_MAP_H][DEK_MAP_W];""",
"""signed char g_mat_pared[DEK_MAP_H][DEK_MAP_W];
signed char g_mat_techo[DEK_MAP_H][DEK_MAP_W];""")

# ---------------------------------------------------------------- ambar
rep("""        case 5: r = v; g = v * 72 / 100; b = v * 15 / 100; break; /* ambar */""",
    """        case 5: r = v; g = v * 88 / 100; b = v * 38 / 100; break; /* amarillo */""")

# ---------------------------------------------------------------- objetos
rep("""static const float g_objetos[][4] = {
    { 0.0f,  6.5f, 10.5f, 0.00f },   /* pilar */
    { 0.0f,  6.5f, 14.5f, 0.35f },
    { 1.0f, 10.5f, 10.5f, 0.00f },   /* totem */
    { 1.0f, 10.5f, 14.5f, 0.60f }
};""",
"""/* Los objetos 3D historicos. Van en PASILLO: si caen dentro de una
   habitacion cerrada (como estaban: 10.5,10.5 y 6.5,14.5) no se ven nunca
   y parece que el motor no dibuja modelos. */
static const float g_objetos[][4] = {
    { 0.0f,  8.5f,  7.5f, 0.00f },   /* pilar */
    { 0.0f, 15.5f,  7.5f, 0.35f },
    { 1.0f, 11.5f,  7.5f, 0.00f },   /* totem */
    { 1.0f, 18.5f,  7.5f, 0.60f }
};""")

# ---------------------------------------------------------------- overlay
rep("""    int color = (g_state == GS_WIN) ? (RAMP_TEAL + 28)
              : (g_state == GS_LEVELDONE) ? (RAMP_AMBER + 28) : (RAMP_RED + 28);""",
    """    int color = RAMP_RED + 28;   /* el unico final propio del motor */""")
rep("""    if (g_state == GS_LEVELDONE) {
        draw_text_big(DEK_W / 2 - 20, DEK_H / 2 - 12, "0", color, 3);   /* 0 = sigue */
    } else if (g_state == GS_OVER) {
        draw_text_big(DEK_W / 2 - 60, DEK_H / 2 - 12, "000", color, 3);
    } else {
        draw_text_big(DEK_W / 2 - 40, DEK_H / 2 - 12, "00", color, 3);
    }""",
    """    draw_text_big(DEK_W / 2 - 40, DEK_H / 2 - 12, "00", color, 3);""")

# ---------------------------------------------------------------- spawn
rep("""    g_p.health = 100;
    g_p.ammo = 60;
    g_p.x = 2.5; g_p.y = 12.5; g_p.dir = 0.0;
    g_p.cool = 0;""",
"""    g_p.health = 100;
    g_p.ammo = 60;
    /* el punto de salida del jugador lo dicen los DATOS del nivel; si no
       hay datos, el de siempre */
    g_p.x = (g_nivel_spawn_x != 0.0) ? g_nivel_spawn_x : 2.5;
    g_p.y = (g_nivel_spawn_y != 0.0) ? g_nivel_spawn_y : 12.5;
    g_p.dir = g_nivel_spawn_dir;
    g_p.cool = 0;""")

rep("""    level_start(0);          /* sin esto la llave se queda en (0,0) */""",
"""    /* el nivel por defecto trae sus propios datos de salida, llave y puerta */
    g_nivel_salida_x = 21.5; g_nivel_salida_y = 21.5;
    g_nivel_llave_x = 20.5;  g_nivel_llave_y = 2.5;
    g_nivel_puerta_c = 13;   g_nivel_puerta_f = 22;
    level_start(0);""")

# ---------------------------------------------------------------- raycaster
rep("""            g_fb[y][sx] = (unsigned char)(g_ramp_tex[cell] + idx);""",
"""            {
                /* el material del nivel tambien manda aqui */
                int ramp_cel = (g_map[mapy][mapx] == 9)
                             ? RAMP_AMBER
                             : dek_ramp_material(dek_mat_pared(mapx, mapy));
                if (g_map[mapy][mapx] != 9 && dek_mat_pared(mapx, mapy) == 0)
                    ramp_cel = g_ramp_tex[cell];
                g_fb[y][sx] = (unsigned char)(ramp_cel + idx);
            }""")

if s == orig:
    print("no se cambio nada")
    sys.exit(1)
open(P, 'w').write(s)
print("dek.c reescrito: %d lineas" % s.count('\n'))
