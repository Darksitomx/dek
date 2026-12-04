/* SPDX-License-Identifier: Apache-2.0 */
/* DEK — cámara genérica por modos (v9). Ver dek_camara.h. */
#include "dek_camara.h"

void dek_camara_fps(dek_camara_t *c)
{
    c->modo = DEK_CAM_FPS;
    c->pitch_min = -0.34;
    c->pitch_max =  0.42;
    c->auto_centrar = 0.9;     /* el FPS recentra la mirada (pantalla táctil) */
    c->vel_giro = 2.6;
    c->vel_pitch = 1.6;
}

void dek_camara_libre(dek_camara_t *c)
{
    c->modo = DEK_CAM_LIBRE;
    c->pitch_min = -1.50;
    c->pitch_max =  1.50;
    c->auto_centrar = 0.0;     /* no recentra: el jugador mira donde quiera */
    c->vel_giro = 2.6;
    c->vel_pitch = 1.6;
}

void dek_camara_fija(dek_camara_t *c)
{
    c->modo = DEK_CAM_FIJA;
    c->pitch_min = -1.50;
    c->pitch_max =  1.50;
    c->auto_centrar = 0.0;
    c->vel_giro = 0.0;
    c->vel_pitch = 0.0;
}

void dek_camara_actualiza(dek_camara_t *c, double *yaw, double *pitch,
                         double turn, double pitch_in, double dt)
{
    if (c->modo == DEK_CAM_FIJA) return;   /* el juego manda; el núcleo no toca */

    *pitch += pitch_in * c->vel_pitch * dt;
    if (*pitch > c->pitch_max) *pitch = c->pitch_max;
    if (*pitch < c->pitch_min) *pitch = c->pitch_min;
    if (c->auto_centrar > 0.0) *pitch *= (1.0 - c->auto_centrar * dt);

    *yaw += turn * c->vel_giro * dt;
    while (*yaw >  DEK_PI) *yaw -= 2 * DEK_PI;
    while (*yaw < -DEK_PI) *yaw += 2 * DEK_PI;
}
