/* SPDX-License-Identifier: Apache-2.0 */
/*
   THE BACKROOMS — un juego sobre DEK.
   ------------------------------------------------------------
   Esto NO es el motor. Es un juego que usa la API publica del motor y el
   despachador de reglas. Todo lo que aqui se ve, el motor no lo sabe:

     - la COR DURA: un numero que baja sola y que el HUD pinta como barra
     - los PASOS: suenan al andar, y el motor solo dice "te mueves a X"
     - el ZUMBIDO de los fluorescentes cuando te pegas a una pared
     - la LINTERNA: el motor sabe atenuar la niebla, el juego decide cuando
     - la SALIDA: no hay llave ni puerta; salir es encontrar la escalera

   Lo que este juego OBLIGO a anadir al motor (y por eso existe):
     - mapa de 48x48 (antes 24x24)  -> niveles grandes
     - material por celda de verdad (pared amarilla, moqueta, placas)
     - separador ':' en el RLE (los materiales son digitos: "50"+"1" = 501)
     - aviso de salida repetible (el juego puede decir que no y reintentar)
     - linterna (niebla con foco) y HUD de barra con rotulo
   ------------------------------------------------------------
*/
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "dek.h"
#include "dek_reglas.h"
#include "dek_audio.h"

#define CORDURA_MAX   100.0
#define PISO_AJUSTE   0.35      /* por segundo: la cordura no es un reloj */

static double g_cordura;
static double g_pasos_t;
static int    g_nivel;
static int    g_niveles_bajados;
static int    g_linterna;
static char   g_msg[64];

static int  objetivo_hecho(void) { return 0; }   /* aqui no hay "meta" */

static void nivel_inicia(int n)
{
    char ruta[128];
    g_nivel = n;

    /* el juego carga SUS niveles: la misma app sirve para el nivel 1 y el 2 */
    snprintf(ruta, sizeof ruta, "games/backrooms/nivel-%d.json", n + 1);
    if (dek_nivel_carga(ruta)) {
        snprintf(g_msg, sizeof g_msg, "NIVEL %d. No hay salida facil.", n + 1);
    } else {
        snprintf(g_msg, sizeof g_msg, "NIVEL %d.", n + 1);
    }
    g_cordura = CORDURA_MAX;
    g_pasos_t = 0;
    g_linterna = 1;
    dek_linterna(1, 9.0);           /* el haz de la linterna */
    dek_mensaje(g_msg);
    dek_audio_play(6, 0.4);         /* zumbido de fluorescente al entrar */
}

static void al_recoger(int tipo, double x, double y)
{
    (void)x; (void)y;
    /* no hay objetos que coger: si aparece uno, es un susto */
    if (tipo == 1) { g_cordura -= 5.0; dek_mensaje("Algo se ha movido."); }
}

static void al_disparar(void)
{
    /* en los Backrooms disparar no sirve de nada... y asusta */
    g_cordura -= 4.0;
}

static void al_morir_jugador(void)
{
    g_cordura = 0;
    dek_mensaje("Te has perdido del todo.");
}

static void al_llegar_salida(int nivel)
{
    (void)nivel;
    g_niveles_bajados++;
    dek_mensaje("Has encontrado la escalera. Nivel superado.");
    dek_audio_play(9, 0.9);
    dek_avanza_nivel();             /* el juego pide pasar de nivel */
}

/* la puerta no existe aqui: cualquier disparador que abra, cede */
static int puede_abrir(int id) { (void)id; return 1; }

static void tick(double dt)
{
    g_cordura -= dt * PISO_AJUSTE;
    if (g_cordura < 0) g_cordura = 0;

    /* pasos: cada 0.55 s andando */
    if (dek_velocidad_jugador() > 0.5) {
        g_pasos_t += dt;
        if (g_pasos_t > 0.55) {
            g_pasos_t = 0;
            dek_audio_play(5, 0.22);           /* pisada sobre moqueta */
            g_cordura -= 0.05;
        }
    }

    /* el zumbido sube al pegarse a una pared: no te dice donde estas,
       solo que sigues dentro */
    if (dek_pared_cerca() < 1.15) dek_audio_play(6, 0.10);

    /* la linterna parpadea cuando la cordura baja: el miedo es mecanico */
    if (!g_linterna && g_cordura < 25.0) {
        g_linterna = 1;
        dek_linterna(1, 9.0);
    } else if (g_linterna && g_cordura < 12.0 && ((int)(g_cordura * 7) & 1)) {
        dek_linterna(0, 0);                    /* se va la luz a ratos */
    } else if (g_linterna && g_cordura < 12.0 && !((int)(g_cordura * 7) & 1)) {
        dek_linterna(1, 6.0);
    }

    /* reabastecerse de cordura cuesta: hay que salir del nivel */
    if (g_cordura <= 0.0) {
        dek_mensaje("Cordura agotada. Vuelves a empezar.");
        dek_reinicia(g_nivel);
    }
}

/* La interfaz de The Backrooms: nada de barra de estado de Doom. Solo lo
   que este juego necesita saber: la cordura (una barra fina abajo), en que
   nivel estas y cuantas salidas llevas. El resto es la pantalla y el miedo. */
static void dibuja_hud(void)
{
    char t[48];
    int y0 = DEK_HUD_H - 14;

    dek_barra(8, y0, 90, 3, g_cordura / CORDURA_MAX,
              (unsigned char)(RAMP_TEAL + 24), (unsigned char)(RAMP_DARK + 2));
    snprintf(t, sizeof t, "CORDURA %d", (int)g_cordura);
    dek_texto(102, y0 - 3, t, (unsigned char)(RAMP_TEAL + 30), 2);

    snprintf(t, sizeof t, "NIVEL %d", g_nivel + 1);
    dek_texto(8, 5, t, (unsigned char)(RAMP_GREY + 28), 2);
    snprintf(t, sizeof t, "SALIDAS %d", g_niveles_bajados);
    dek_texto(8, 17, t, (unsigned char)(RAMP_GREY + 24), 2);
}

const dek_reglas_t *juego_backrooms(void)
{
    static dek_reglas_t r;
    r.nombre = "the-backrooms";
    r.nivel_inicia = nivel_inicia;
    r.tick = tick;
    r.al_recoger = al_recoger;
    r.al_matar_enemigo = NULL;
    r.al_disparar = al_disparar;
    r.al_morir_jugador = al_morir_jugador;
    r.al_tocar_pared = NULL;
    r.puede_abrir = puede_abrir;
    r.al_abrir = NULL;
    r.al_llegar_salida = al_llegar_salida;
    r.etiqueta_objetivo = "salida";
    r.objetivo_hecho = objetivo_hecho;
    r.dibuja_hud = dibuja_hud;
    return &r;
}
