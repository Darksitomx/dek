/* SPDX-License-Identifier: Apache-2.0 */
/* ============================================================
   DEK — CÁMARA (v9). La cámara deja de ser "la de un FPS".
   El núcleo gira/cabecea según un modo configurable; un juego
   (platformer, top-down, puzzle) elige el suyo. El modo FPS
   reproduce EXACTAMENTE el comportamiento histórico.
   Los modos públicos (DEK_CAM_*) viven en dek.h.
   ============================================================ */
#ifndef DEK_CAMARA_H
#define DEK_CAMARA_H

#include "dek.h"   /* DEK_PI y los modos DEK_CAM_* */

typedef struct {
    int    modo;
    double pitch_min, pitch_max;  /* radianes */
    double auto_centrar;          /* 0 = no recentrar; 0.9 = como el FPS de siempre */
    double vel_giro;              /* rad/s con turn = 1 */
    double vel_pitch;             /* rad/s con pitch = 1 */
} dek_camara_t;

/* configura los presets */
void dek_camara_fps(dek_camara_t *c);
void dek_camara_libre(dek_camara_t *c);
void dek_camara_fija(dek_camara_t *c);

/* aplica un tick de cámara sobre yaw/pitch (en radianes). No toca el render:
   solo evoluciona los dos ángulos según el modo. */
void dek_camara_actualiza(dek_camara_t *c, double *yaw, double *pitch,
                         double turn, double pitch_in, double dt);

#endif /* DEK_CAMARA_H */
