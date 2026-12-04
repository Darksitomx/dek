/* SPDX-License-Identifier: Apache-2.0 */
/* ============================================================
   DEK-AUDIO — sintesis y mezcla. Sin archivos, sin librerias.
   Todo se genera con osciladores y ruido determinista.
   ============================================================ */
#include <math.h>
#include <string.h>

#include "dek_audio.h"

#define WAVE_SQUARE 0
#define WAVE_TRI    1
#define WAVE_SAW    2
#define WAVE_NOISE  3

typedef struct {
    double f0, f1;      /* frecuencia inicial y final (barrido) */
    int    n;           /* numero de notas (arpegio) */
    double step;        /* duracion de cada nota (s) */
    int    wave;
    double dur;         /* duracion total (s) */
    double decay;       /* 0 = sin decaimiento, 1 = cae lineal */
    double vol;
    double detune;      /* segunda voz desafinada (grosor) */
} sfx_t;

/* tabla de efectos: esto ES el diseno de sonido del juego */
static const sfx_t g_sfx[SFX_COUNT] = {
    /* disparo: sierra grave que cae de golpe, con cola corta */
    { 380, 90,  1, 0.00, WAVE_SAW,    0.14, 0.9, 0.55, 1.02 },
    /* impacto en pared: ruido seco */
    { 900, 300, 1, 0.00, WAVE_NOISE,  0.07, 1.0, 0.30, 1.00 },
    /* impacto en enemigo: cuadrado corto y brillante */
    { 620, 420, 1, 0.00, WAVE_SQUARE, 0.06, 1.0, 0.28, 1.01 },
    /* muerte de enemigo: sierra descendente larga */
    { 300, 45,  1, 0.00, WAVE_SAW,    0.55, 1.0, 0.50, 1.03 },
    /* enemigo herido: cuadrada picuda */
    { 520, 380, 2, 0.04, WAVE_SQUARE, 0.12, 1.0, 0.34, 1.01 },
    /* disparo enemigo: triangular ascendente, mas aguda */
    { 220, 640, 1, 0.00, WAVE_TRI,    0.16, 0.6, 0.30, 1.02 },
    /* jugador herido: sierra grave con caida */
    { 240, 70,  1, 0.00, WAVE_SAW,    0.28, 1.0, 0.46, 1.04 },
    /* recoger objeto: arpegio mayor ascendente */
    { 660, 660, 3, 0.055, WAVE_TRI,   0.22, 0.2, 0.34, 1.00 },
    /* llave: fanfarria corta */
    { 523, 523, 4, 0.075, WAVE_SQUARE,0.34, 0.3, 0.32, 1.00 },
    /* puerta: ruido filtrado descendente */
    { 180, 60,  1, 0.00, WAVE_NOISE,  0.45, 1.0, 0.34, 1.00 },
    /* nivel superado: arpegio de cuatro notas */
    { 523, 523, 4, 0.13, WAVE_SQUARE, 0.60, 0.4, 0.40, 1.00 },
    /* game over: descenso triste */
    { 330, 90,  4, 0.18, WAVE_SAW,    0.90, 0.6, 0.42, 1.02 },
    /* paso: ruido muy corto y grave */
    { 120, 60,  1, 0.00, WAVE_NOISE,  0.05, 1.0, 0.16, 1.00 }
};

/* escalas para arpegios */
static const int g_arp[4] = { 0, 4, 7, 12 };   /* mayor */
static const int g_arp_min[4] = { 0, 3, 7, 10 };

typedef struct {
    int    active;
    int    id;
    double t;          /* tiempo transcurrido */
    double phase;
    double phase2;
    double vol;
    unsigned seed;     /* ruido determinista por voz */
} voice_t;

static voice_t g_v[NA_VOICES];
static double g_rng = 12345.0;

static double noise(voice_t *v)
{
    /* xorshift rapido: mismo resultado en ARM y en x86 */
    v->seed ^= v->seed << 13;
    v->seed ^= v->seed >> 17;
    v->seed ^= v->seed << 5;
    return ((double)(v->seed & 0xFFFF) / 32768.0) - 1.0;
}

void dek_audio_init(void)
{
    memset(g_v, 0, sizeof(g_v));
}

int dek_audio_active(void)
{
    int i;
    for (i = 0; i < NA_VOICES; i++) if (g_v[i].active) return 1;
    return 0;
}

void dek_audio_play(int id, double vol)
{
    int i;
    if (id < 0 || id >= SFX_COUNT) return;
    for (i = 0; i < NA_VOICES; i++) {
        if (!g_v[i].active) {
            g_v[i].active = 1;
            g_v[i].id = id;
            g_v[i].t = 0;
            g_v[i].phase = 0;
            g_v[i].phase2 = 0;
            g_v[i].vol = vol * g_sfx[id].vol;
            g_v[i].seed = 2463534242u ^ (unsigned)(id * 7919 + i * 104729);
            return;
        }
    }
    /* si estan todas ocupadas, roba la mas vieja */
    {
        int oldest = 0;
        double best = -1;
        for (i = 0; i < NA_VOICES; i++) if (g_v[i].t > best) { best = g_v[i].t; oldest = i; }
        g_v[oldest].active = 1;
        g_v[oldest].id = id;
        g_v[oldest].t = 0;
        g_v[oldest].phase = 0;
        g_v[oldest].phase2 = 0;
        g_v[oldest].vol = vol * g_sfx[id].vol;
        g_v[oldest].seed = 2463534242u ^ (unsigned)(id * 7919 + oldest * 104729);
    }
    (void)g_rng;
}

static double wave_value(int type, double phase, voice_t *v)
{
    double x = phase - floor(phase);
    switch (type) {
    case WAVE_SQUARE: return x < 0.5 ? 1.0 : -1.0;
    case WAVE_TRI:    return 4.0 * fabs(x - 0.5) - 1.0;
    case WAVE_SAW:    return 2.0 * x - 1.0;
    default:          return noise(v);
    }
}

void dek_audio_render(short *out, int frames)
{
    int i, s;
    for (s = 0; s < frames; s++) out[s] = 0;

    for (i = 0; i < NA_VOICES; i++) {
        voice_t *v = &g_v[i];
        const sfx_t *e;
        int k;
        double total, note_dur, note_idx, f, env, amp;
        if (!v->active) continue;
        e = &g_sfx[v->id];
        total = e->dur;
        note_dur = e->n > 1 ? total / e->n : total;
        note_idx = floor(v->t / note_dur);
        if (note_idx >= e->n) note_idx = e->n - 1;
        /* arpegio: cada nota sube por la escala */
        {
            int semis = 0;
            int ni = (int)note_idx;
            if (v->id == SFX_LEVEL_DONE) semis = g_arp[ni & 3];
            else if (v->id == SFX_GAME_OVER) semis = -g_arp_min[ni & 3];
            else if (v->id == SFX_PICKUP) semis = ni * 4;
            else if (v->id == SFX_KEY) semis = g_arp[ni & 3];
            else if (v->id == SFX_ENEMY_HURT) semis = ni * 2;
            f = e->f0 * pow(2.0, semis / 12.0);
        }
        /* barrido dentro de la nota */
        {
            double local = (v->t - note_idx * note_dur) / note_dur;
            if (local < 0) local = 0;
            if (local > 1) local = 1;
            f += (e->f1 - e->f0) * local * (e->n > 1 ? 0.25 : 1.0);
        }
        if (f < 20) f = 20;
        if (f > NA_RATE / 2.5) f = NA_RATE / 2.5;

        for (k = 0; k < frames; k++) {
            double t = v->t + (double)k / NA_RATE;
            double rel = t / total;
            if (rel > 1.0) rel = 1.0;
            /* envolvente: ataque de 4 ms y caida lineal */
            env = 1.0;
            if (t < 0.004) env = t / 0.004;
            env *= 1.0 - e->decay * rel;
            if (env < 0) env = 0;
            amp = v->vol * env;

            v->phase += f / NA_RATE;
            v->phase2 += f * e->detune / NA_RATE;
            {
                double s1 = wave_value(e->wave, v->phase, v);
                double s2 = (e->detune != 1.0) ? wave_value(e->wave, v->phase2, v) : s1;
                double val = (s1 * 0.65 + s2 * 0.35) * amp;
                int cur = out[k] + (int)(val * 26000.0);
                if (cur > 32767) cur = 32767;
                if (cur < -32768) cur = -32768;
                out[k] = (short)cur;
            }
        }
        v->t += (double)frames / NA_RATE;
        if (v->t >= total) v->active = 0;
    }
}
