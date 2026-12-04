/* SPDX-License-Identifier: Apache-2.0 */
/*
   Juego CLASICO de DEK — el de siempre: matar N, coger la llave, abrir la
   puerta, llegar a la salida.

   Esto NO es el motor: es un juego que usa el motor. Vive en games/ y se
   engancha con dek_reglas_engancha(). Sin reglas enganchadas el motor es
   una caja de arena: se anda, se dispara y los scripts responden, pero
   nadie cuenta bajas ni abre puertas. Eso es lo correcto.

   Todo lo que antes estaba cableado en el motor y ahora vive aqui:
     - cuantas bajas hacen falta por nivel
     - la llave abre la puerta
     - la puerta + meta cumplida abre el paso a la salida
     - el paso al nivel siguiente
     - el cartel de nivel superado / partida ganada
*/
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "dek.h"
#include "dek_reglas.h"

#define NIVELES 3
static const int    g_meta[NIVELES]  = { 4, 6, 8 };
static const double g_llave[NIVELES][2]  = { {20.5, 2.5}, { 2.5,20.5}, {21.5, 2.5} };
static const int    g_puerta_f[NIVELES]  = { 22, 1, 22 };
static const int    g_puerta_c[NIVELES]  = { 13, 11, 13 };

static int  g_nivel;
static int  g_hecho;
static int  g_llave_cogida[NIVELES];
static int  g_puerta_abierta;
static int  g_salida_hecha;
static double g_fin_t;

/* ---- dirección de aparición (v9): esto ERA del motor (g_spawn/g_spawned
   en dek.c). Ahora es del kit: el motor solo expone dek_crea_enemigo(). ---- */
static const double g_spawn[][2] = {
    { 12.5, 12.5 }, { 18.5, 12.5 }, {  8.5,  8.5 }, { 16.5,  4.5 },
    {  2.5, 18.5 }, { 20.5, 19.5 }, { 10.5, 20.5 }, {  6.5,  2.5 },
    { 14.5, 17.5 }, { 21.5,  9.5 }
};
#define N_SPAWNS ((int)(sizeof(g_spawn) / sizeof(g_spawn[0])))
static int g_spawned;

static int meta_bajas(void) { return g_meta[g_nivel]; }

static void dirige_spawn(double dt)
{
    int meta = g_meta[g_nivel];
    (void)dt;

    /* si no queda ninguno vivo y falta para la meta, aparece uno ya */
    if (dek_bajas() < meta && dek_enemigos_vivos() == 0) {
        if (dek_hay_slot_enemigo()) {
            int k = g_spawned % N_SPAWNS, intento;
            for (intento = 0; intento < N_SPAWNS; intento++) {
                k = (g_spawned + intento) % N_SPAWNS;
                if (dek_celda_libre((int)g_spawn[k][0], (int)g_spawn[k][1])) break;
            }
            dek_crea_enemigo(EK_GRUNT, (int)g_spawn[k][0], (int)g_spawn[k][1]);
            g_spawned++;
        }
    }

    /* respawn: presión constante; los bichos malos solo salen después */
    if (dek_bajas() < meta && dek_bajas() + 1 > g_spawned && g_spawned < N_SPAWNS) {
        if (dek_hay_slot_enemigo() && (rand() % 100) < 40) {
            int k = g_spawned % N_SPAWNS;
            int r = rand() % 100, tipo;
            double ddx = g_spawn[k][0] + 0.5 - dek_player()->x;
            double ddy = g_spawn[k][1] + 0.5 - dek_player()->y;
            if (dek_celda_libre((int)g_spawn[k][0], (int)g_spawn[k][1]) &&
                ddx * ddx + ddy * ddy >= 25.0) {
                if (g_nivel == 0)      tipo = (r < 70) ? EK_GRUNT : EK_RUNNER;
                else if (g_nivel == 1) tipo = (r < 45) ? EK_GRUNT : (r < 80 ? EK_RUNNER : EK_SPITTER);
                else                   tipo = (r < 30) ? EK_GRUNT : (r < 55 ? EK_RUNNER : (r < 80 ? EK_SPITTER : EK_BRUTE));
                dek_crea_enemigo(tipo, (int)g_spawn[k][0], (int)g_spawn[k][1]);
            }
            g_spawned++;
        }
    }
}

/* ids de disparador que usa este juego */
#define D_LlAVE   1
#define D_PUERTA  3

static int  puede_abrir(int id);
static void al_abrir(int id)
{
    if (getenv("DEK_TRAZA")) printf("[juego] ABRIO la puerta %d\n", id);
    (void)id; g_puerta_abierta = 1;
}
static void al_llegar_salida(int nivel);

static void nivel_inicia(int n)
{
    int celdas[6];

    g_nivel = (n < NIVELES) ? n : NIVELES - 1;
    g_hecho = 0;
    g_puerta_abierta = 0;
    g_salida_hecha = 0;
    g_fin_t = 0;

    /* los disparadores vienen de los DATOS del nivel; el juego solo los
       recoloca segun sus tablas y decide que significan */
    /* la llave tambien es del nivel historico: si el nivel es de datos, sus
       disparadores los pone su propio fichero */
    if (dek_nivel_es_historico()) {
        dek_disparador_mueve(D_LlAVE, g_llave[g_nivel][0], g_llave[g_nivel][1]);
        dek_disparador_dibujo(D_LlAVE, 1);
    }
    if (g_llave_cogida[g_nivel] && dek_nivel_es_historico()) dek_disparador_quita(D_LlAVE);

    /* la puerta: el juego cierra las TRES celdas del pasillo y le dice al
       motor cuales son; el motor solo abre lo que el juego le deja.
       SOLO si el nivel es el historico: si el nivel viene de datos (un
       .json del Studio o del editor del telefono) el juego no tiene por que
       saber donde esta el pasillo, y cerrar celdas a ciegas tapiaba el mapa
       del jugador. En ese caso la puerta no existe. */
    if (dek_nivel_es_historico()) {
        celdas[0] = g_puerta_c[g_nivel] - 1; celdas[1] = g_puerta_f[g_nivel];
        celdas[2] = g_puerta_c[g_nivel];     celdas[3] = g_puerta_f[g_nivel];
        celdas[4] = g_puerta_c[g_nivel] + 1; celdas[5] = g_puerta_f[g_nivel];
        dek_celda_pon(celdas[0], celdas[1], 9);
        dek_celda_pon(celdas[2], celdas[3], 9);
        dek_celda_pon(celdas[4], celdas[5], 9);
        dek_disparador_puerta(D_PUERTA, g_puerta_c[g_nivel] + 0.5,
                              g_puerta_f[g_nivel] + 0.5, 3, celdas);
    }
    /* el primer enemigo aparece delante del jugador (esto lo hacía el motor
       en level_reset; ahora es decisión del kit) */
    g_spawned = 0;
    dek_crea_enemigo(EK_GRUNT, 12, 12);
    g_spawned = 1;

    if (!g_llave_cogida[g_nivel]) dek_mensaje("Busca la llave.");
}

static void tick(double dt)
{
    (void)dt;
    g_hecho = g_salida_hecha;
    /* si el juego ha terminado, se queda unos segundos en el cartel y
       vuelve a empezar: eso lo decide el juego, no el motor */
    if (g_salida_hecha) {
        g_fin_t += dt;
        if (g_fin_t > 2.0) {
            g_salida_hecha = 0;
            g_llave_cogida[0] = g_llave_cogida[1] = g_llave_cogida[2] = 0;
            dek_reinicia(0);
        }
    }
}

static void al_recoger(int tipo, double x, double y)
{
    (void)x; (void)y;
    if (tipo == D_LlAVE) {
        g_llave_cogida[g_nivel] = 1;
        dek_mensaje("Llave roja. Ahora la puerta.");
    }
}

static void al_matar_enemigo(int tipo, double x, double y)
{
    (void)tipo; (void)x; (void)y;
    dek_suma_puntos(10);
}

static int puede_abrir(int id)
{
    if (getenv("DEK_TRAZA")) printf("[juego] intento abrir %d llave %d bajas %d/%d jx %.1f jy %.1f\n", id, g_llave_cogida[g_nivel], dek_bajas(), g_meta[g_nivel], dek_player()->x, dek_player()->y);
    if (id != D_PUERTA) return 1;
    if (!g_llave_cogida[g_nivel]) {
        dek_mensaje("La puerta esta cerrada. Falta la llave.");
        return 0;
    }
    return (dek_bajas() >= g_meta[g_nivel]);
}

static void al_llegar_salida(int nivel)
{
    (void)nivel;
    if (getenv("DEK_TRAZA")) { extern int printf(const char*,...); printf("[juego] salida, puerta %d bajas %d meta %d\n", g_puerta_abierta, dek_bajas(), g_meta[g_nivel]); }
    if (!g_puerta_abierta || dek_bajas() < g_meta[g_nivel]) {
        dek_mensaje("Aun queda bichos que matar.");
        return;
    }
    g_salida_hecha = 1;
    if (g_nivel + 1 >= NIVELES) {
        dek_mensaje("PARTIDA GANADA");
        g_llave_cogida[0] = g_llave_cogida[1] = g_llave_cogida[2] = 0;
    } else {
        dek_mensaje("Nivel superado.");
        dek_avanza_nivel();
    }
}

static void dibuja_arma(void)
{
    int cx = DEK_HUD_W / 2;                 /* centro en la rejilla de diseno */
    int floor_y = DEK_HUD_H - 22;           /* apoyada en el panel del HUD */
    int j, i;

    /* Arma pegada al suelo: cubre solo el 20% inferior, como en Doom.
       Todo lo que suba mas de floor_y-34 tapa a los enemigos. */

    /* culata: trapecio ancho apoyado en la barra */
    for (j = 0; j < 20; j++) {
        int y = floor_y - j;
        int halfw = 30 - j / 3;
        int x0 = cx - halfw, x1 = cx + halfw;
        for (i = x0; i <= x1; i++) {
            int edge = (i <= x0 + 1 || i >= x1 - 1);
            int shade = edge ? 22 : (i < cx - 6 ? 9 : (i > cx + 6 ? 12 : 5));
            dek_rect(i, y, 1, 1, (unsigned char)(RAMP_DARK + shade));
        }
    }
    /* cuerpo: sube estrechandose */
    for (j = 0; j < 12; j++) {
        int y = floor_y - 20 - j;
        int halfw = 16 - j / 2;
        int x0 = cx - halfw, x1 = cx + halfw;
        for (i = x0; i <= x1; i++) {
            int edge = (i <= x0 + 1 || i >= x1 - 1);
            dek_rect(i, y, 1, 1, (unsigned char)(RAMP_DARK + (edge ? 24 : 11)));
        }
    }
    /* dos canones cortos */
    for (j = 0; j < 14; j++) {
        int y = floor_y - 32 - j;
        for (i = -8; i <= 8; i++) {
            int shade;
            if (i == -8 || i == 8 || i == 0) shade = 20;
            else if (i == -7 || i == 7 || i == -1 || i == 1) shade = 3;
            else shade = 14;
            dek_rect(cx + i, y, 1, 1, (unsigned char)(RAMP_DARK + shade));
        }
    }
    /* manos: dos manchas a los lados de la culata */
    for (j = 0; j < 10; j++) {
        int y = floor_y - 6 - j;
        int w = 8 - j / 2;
        for (i = 0; i < w; i++) {
            dek_rect(cx - 34 + i, y, 1, 1, (unsigned char)(RAMP_BRICK + 10 + j / 3));
            dek_rect(cx + 34 - i, y, 1, 1, (unsigned char)(RAMP_BRICK + 10 + j / 3));
        }
    }
    /* fogonazo en la boca del arma */
    if (dek_fogonazo() > 0) {
        int my = floor_y - 46;
        int r = 3 + dek_fogonazo();
        for (j = -r; j <= r; j++)
            for (i = -r; i <= r; i++) {
                int px = cx + i, py = my + j;
                double d2 = (double)(i * i + j * j);
                if (d2 > (double)(r * r)) continue;
                if (d2 < r * r * 0.3) dek_rect(px, py, 1, 1, (unsigned char)(RAMP_GREY + 31));
                else if (d2 < r * r * 0.65) dek_rect(px, py, 1, 1, (unsigned char)(RAMP_AMBER + 31));
                else dek_rect(px, py, 1, 1, (unsigned char)(RAMP_AMBER + 18));
            }
    }
}

static void dibuja_arma(void);

/* La interfaz del clasico: barra de estado con salud, municion, bajas,
   posicion y el arma en primera persona. Todo esto ERA del motor (estaba
   cableado en dek.c) y por eso salia hasta en The Backrooms. Ahora lo pinta
   el juego con los pinceles del motor: dek_panel, dek_barra, dek_texto. */
static void dibuja_hud(void)
{
    char t[48];
    int y0 = DEK_HUD_H - 22;

    dek_panel(y0, 22, (unsigned char)(RAMP_DARK + 5));
    dek_rect(0, y0, DEK_HUD_W, 2, (unsigned char)(RAMP_DARK + 26));

    /* salud y municion */
    dek_barra(6, y0 + 4,  46, 4, dek_salud() / 100.0,
              (unsigned char)(RAMP_TEAL + 26), (unsigned char)(RAMP_DARK + 2));
    dek_barra(6, y0 + 13, 46, 4, dek_municion() / 60.0,
              (unsigned char)(RAMP_AMBER + 26), (unsigned char)(RAMP_DARK + 2));
    snprintf(t, sizeof t, "%d", (int)dek_salud());
    dek_texto(56, y0 + 4, t, (unsigned char)(RAMP_TEAL + 28), 2);
    snprintf(t, sizeof t, "%d", (int)dek_municion());
    dek_texto(56, y0 + 12, t, (unsigned char)(RAMP_AMBER + 28), 2);

    /* bajas y objetivo, arriba a la izquierda */
    snprintf(t, sizeof t, "NIVEL %d", dek_nivel() + 1);
    dek_texto(6, 4, t, (unsigned char)(RAMP_TEAL + 28), 1);
    snprintf(t, sizeof t, "BAJAS %d/%d", dek_bajas(), dek_meta());
    dek_texto(6, 14, t, (unsigned char)(RAMP_RED + 28), 1);

    /* posicion y fps: informacion de depuracion, pero la pide el juego */
    snprintf(t, sizeof t, "%d %d", (int)(dek_player()->x * 10), (int)(dek_player()->y * 10));
    dek_texto(DEK_HUD_W - 40, y0 + 4, t, (unsigned char)(RAMP_GREY + 22), 2);

    dibuja_arma();
}


const dek_reglas_t *juego_clasico(void)
{
    static dek_reglas_t r;
    r.nombre = "clasico";
    r.nivel_inicia = nivel_inicia;
    r.tick = tick;
    r.al_recoger = al_recoger;
    r.al_matar_enemigo = al_matar_enemigo;
    r.al_disparar = NULL;
    r.al_morir_jugador = NULL;
    r.al_tocar_pared = NULL;
    r.puede_abrir = puede_abrir;
    r.al_abrir = al_abrir;
    r.al_llegar_salida = al_llegar_salida;
    r.etiqueta_objetivo = "llave";
    r.objetivo_hecho = NULL;
    r.dibuja_hud = dibuja_hud;
    r.meta_bajas = meta_bajas;
    r.dirige_spawn = dirige_spawn;
    return &r;
}
