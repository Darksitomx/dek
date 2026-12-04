/* SPDX-License-Identifier: Apache-2.0 */
/* ============================================================
   DEK-AUDIO — sintesis de sonido en C puro, cero archivos.
   Mezclador de 8 voces: cuadrada, triangular, sierra y ruido,
   con barrido de frecuencia y envolvente.

   La plataforma solo tiene que llamar a dek_audio_render() y
   enviar los samples a su salida (en Android: AAudio/OpenSL).
   En el sandbox se volcan a WAV para poder escucharlos.
   ============================================================ */
#ifndef DEK_AUDIO_H
#define DEK_AUDIO_H

#define NA_RATE 22050
#define NA_VOICES 8

/* efectos disponibles */
enum {
    SFX_SHOT = 0,
    SFX_HITWALL,
    SFX_HITENEMY,
    SFX_ENEMY_DIE,
    SFX_ENEMY_HURT,
    SFX_ENEMY_SHOOT,
    SFX_PLAYER_HURT,
    SFX_PICKUP,
    SFX_KEY,
    SFX_DOOR,
    SFX_LEVEL_DONE,
    SFX_GAME_OVER,
    SFX_STEP,
    SFX_COUNT
};

void dek_audio_init(void);
void dek_audio_play(int id, double vol);   /* vol 0..1 */
void dek_audio_render(short *out, int frames);
int  dek_audio_active(void);

#endif
