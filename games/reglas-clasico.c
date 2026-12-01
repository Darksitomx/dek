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
static const double g_salida[NIVELES][2] = { {21.5,21.5}, {21.5,21.5}, {2.5,2.5} };
static const double g_llave[NIVELES][2]  = { {20.5, 2.5}, { 2.5,20.5}, {21.5, 2.5} };
static const int    g_puerta_f[NIVELES]  = { 22, 1, 22 };
static const int    g_puerta_c[NIVELES]  = { 13, 11, 13 };

static int  g_nivel;
static int  g_hecho;
static int  g_llave_cogida[NIVELES];
static int  g_puerta_abierta;
static int  g_salida_hecha;
static double g_fin_t;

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
    dek_disparador_mueve(D_LlAVE, g_llave[g_nivel][0], g_llave[g_nivel][1]);
    dek_disparador_dibujo(D_LlAVE, 1);
    if (g_llave_cogida[g_nivel]) dek_disparador_quita(D_LlAVE);

    /* la puerta: el juego cierra las TRES celdas del pasillo y le dice al
       motor cuales son; el motor solo abre lo que el juego le deja */
    celdas[0] = g_puerta_c[g_nivel] - 1; celdas[1] = g_puerta_f[g_nivel];
    celdas[2] = g_puerta_c[g_nivel];     celdas[3] = g_puerta_f[g_nivel];
    celdas[4] = g_puerta_c[g_nivel] + 1; celdas[5] = g_puerta_f[g_nivel];
    dek_celda_pon(celdas[0], celdas[1], 9);
    dek_celda_pon(celdas[2], celdas[3], 9);
    dek_celda_pon(celdas[4], celdas[5], 9);
    dek_disparador_puerta(D_PUERTA, g_puerta_c[g_nivel] + 0.5,
                          g_puerta_f[g_nivel] + 0.5, 3, celdas);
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

static void dibuja_hud(void)
{
    char t[40];
    snprintf(t, sizeof t, "BAJAS %d/%d", dek_bajas(), g_meta[g_nivel]);
    dek_hud_texto(t);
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
    return &r;
}
