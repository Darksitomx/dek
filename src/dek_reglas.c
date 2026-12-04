/* SPDX-License-Identifier: Apache-2.0 */
/* DEK — despachador de reglas de juego (sin logica: solo enganche) */
#include <stddef.h>
#include "dek_reglas.h"

static const dek_reglas_t *g_r;

void dek_reglas_engancha(const dek_reglas_t *r) { g_r = r; }
const dek_reglas_t *dek_reglas(void) { return g_r; }

int dek_reglas_puede_abrir(int id)
{
    if (!g_r || !g_r->puede_abrir) return 1;   /* sin juego, todo cede */
    return g_r->puede_abrir(id);
}

int dek_reglas_meta(void)
{
    if (!g_r || !g_r->meta_bajas) return 0;    /* sin juego, no hay cuota */
    return g_r->meta_bajas();
}

void dek_avisa_spawn(double dt)
{
    if (g_r && g_r->dirige_spawn) g_r->dirige_spawn(dt);
}

void dek_avisa_abrir(int id)       { if (g_r && g_r->al_abrir) g_r->al_abrir(id); }
void dek_avisa_salida(int nivel)   { if (g_r && g_r->al_llegar_salida) g_r->al_llegar_salida(nivel); }

void dek_avisa_nivel(int n)      { if (g_r && g_r->nivel_inicia) g_r->nivel_inicia(n); }
void dek_avisa_tick(double dt)   { if (g_r && g_r->tick) g_r->tick(dt); }
void dek_avisa_pickup(int t, double x, double y)
{ if (g_r && g_r->al_recoger) g_r->al_recoger(t, x, y); }
void dek_avisa_muerte_enemigo(int t, double x, double y)
{ if (g_r && g_r->al_matar_enemigo) g_r->al_matar_enemigo(t, x, y); }
void dek_avisa_disparo(void)     { if (g_r && g_r->al_disparar) g_r->al_disparar(); }
void dek_avisa_muerte_jugador(void)
{ if (g_r && g_r->al_morir_jugador) g_r->al_morir_jugador(); }
