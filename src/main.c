/* SPDX-License-Identifier: Apache-2.0 */
/* Consola de pruebas del nucleo: corre una demo y vuelca PPM.
   Esta capa NO va al telefono; sirve para validar el motor aqui. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "dek.h"
#include "dek_reglas.h"
#include "dek_camara.h"
/* Enlaces DEBILES: la consola del motor no conoce ningun juego concreto.
   Si al enlazar no se aporta ninguno, quedan a NULL y el motor corre como
   caja de arena. Asi el binario del motor no arrastra logica de juego. */
const dek_reglas_t *juego_clasico(void)   __attribute__((weak));
const dek_reglas_t *juego_backrooms(void) __attribute__((weak));
/* backend GPU: solo existe si se enlaza dek_gpu.c (binarios -gpu). Si no,
   queda a NULL y --gpu avisa de que sigue en software. */
void dek_gpu_conecta(void) __attribute__((weak));
#include "dek_audio.h"
#include "dek_script.h"
void dek_vm_enciende(int on);
double ds_var_num(const char *nombre);

/* ---- escritor PNG minimo (zlib + CRC), sin librerias externas ---- */
#include <zlib.h>
#include <math.h>

static unsigned crc_table[256];
static void crc_init(void)
{
    unsigned c; int n, k;
    for (n = 0; n < 256; n++) { c = (unsigned)n; for (k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1; crc_table[n] = c; }
}
static unsigned crc_update(unsigned crc, const unsigned char *buf, size_t len)
{
    size_t i; unsigned c = crc ^ 0xFFFFFFFFu;
    for (i = 0; i < len; i++) c = crc_table[(c ^ buf[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
static void put_be32(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);  p[3] = (unsigned char)v;
}
void dek_fija_mirada(double r);
int  dek_marca_huecos(unsigned char*, int, int, int);
extern int g_sin_oclusion;
static const unsigned char png_sig[8] = {0x89,0x50,0x4E,0x47,0x0D,0x0A,0x1A,0x0A};

static int write_png(const char *path, int w, int h, int scale)
{
    FILE *f = fopen(path, "wb");
    unsigned char *raw, *zdata, *chunk;
    const unsigned char *rgb;
    uLongf zlen;
    int x, y, s, ow = w * scale, oh = h * scale, pitch = ow * 3 + 1;

    if (!f) { perror("fopen png"); return 1; }
    rgb = dek_frame_rgb();
    raw = (unsigned char *)malloc((size_t)pitch * oh);
    if (!raw) { fclose(f); return 1; }
    for (y = 0; y < oh; y++) {
        unsigned char *row = raw + (size_t)y * pitch;
        row[0] = 0;                                  /* filtro: ninguno */
        for (x = 0; x < ow; x++) {
            int sx = x / scale, sy = y / scale;
            const unsigned char *c = rgb + ((size_t)sy * w + sx) * 3;
            row[1 + x * 3] = c[0]; row[2 + x * 3] = c[1]; row[3 + x * 3] = c[2];
        }
    }
    zlen = compressBound((uLong)((size_t)pitch * oh));
    zdata = (unsigned char *)malloc(zlen);
    if (!zdata || compress2(zdata, &zlen, raw, (uLong)((size_t)pitch * oh), 9) != Z_OK) {
        free(raw); fclose(f); return 1;
    }
    free(raw);

    fwrite(png_sig, 1, 8, f);
    chunk = (unsigned char *)malloc((size_t)zlen + 16);
    if (!chunk) { free(zdata); fclose(f); return 1; }

    /* IHDR */
    put_be32(chunk, 13); memcpy(chunk + 4, "IHDR", 4);
    put_be32(chunk + 8, (unsigned)ow); put_be32(chunk + 12, (unsigned)oh);
    chunk[16] = 8; chunk[17] = 2; chunk[18] = 0; chunk[19] = 0; chunk[20] = 0;
    put_be32(chunk + 21, crc_update(0, chunk + 4, 17));
    fwrite(chunk, 1, 25, f);

    /* IDAT */
    put_be32(chunk, (unsigned)zlen); memcpy(chunk + 4, "IDAT", 4);
    memcpy(chunk + 8, zdata, zlen);
    put_be32(chunk + 8 + zlen, crc_update(0, chunk + 4, zlen + 4));
    fwrite(chunk, 1, (size_t)zlen + 12, f);

    /* IEND */
    put_be32(chunk, 0); memcpy(chunk + 4, "IEND", 4);
    put_be32(chunk + 8, crc_update(0, chunk + 4, 4));
    fwrite(chunk, 1, 12, f);

    free(chunk); free(zdata); fclose(f);
    (void)s;
    return 0;
}

static void write_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    const unsigned char *rgb;
    int i;
    if (!f) { perror("fopen"); return; }
    rgb = dek_frame_rgb();
    fprintf(f, "P6\n%d %d\n255\n", DEK_W, DEK_H);
    for (i = 0; i < DEK_W * DEK_H; i++)
        fwrite(rgb + i * 3, 1, 3, f);
    fclose(f);
}

/* prueba automatica: el motor no debe atravesar paredes ni salir del mapa */
static int test_colision(const char *ppm_dir)
{
    dek_input_t in;
    dek_player_t *p;
    int i, fallos = 0;

    dek_init();
    p = dek_player();

    /* 1) empujar hacia el norte durante 5 s: debe chocar con el muro */
    memset(&in, 0, sizeof(in));
    in.move = 1.0;
    p->dir = -DEK_PI / 2;               /* mirando al norte */
    for (i = 0; i < 150; i++) { dek_advance_clock(1.0 / 30); dek_tick(1.0 / 30, &in); }
    if (p->y < 1.0) { printf("  FALLA atraveso el muro norte (y=%.2f)\n", p->y); fallos++; }
    else printf("  OK   el muro norte detiene al jugador (y=%.2f)\n", p->y);

    /* 2) recorrer el mapa hacia el este 10 s: no debe salir de los limites */
    dek_init();
    p = dek_player();
    memset(&in, 0, sizeof(in));
    in.move = 1.0;
    for (i = 0; i < 300; i++) { dek_advance_clock(1.0 / 30); dek_tick(1.0 / 30, &in); }
    if (p->x <= 0 || p->x >= DEK_MAP_W || p->y <= 0 || p->y >= DEK_MAP_H) {
        printf("  FALLA salio del mapa (%.2f, %.2f)\n", p->x, p->y); fallos++;
    } else printf("  OK   sigue dentro del mapa (%.2f, %.2f)\n", p->x, p->y);

    /* 3) girar mucho no debe romper el angulo */
    for (i = 0; i < 600; i++) { in.turn = 1.0; dek_tick(1.0 / 30, &in); }
    if (p->dir < -DEK_PI - 0.001 || p->dir > DEK_PI + 0.001) {
        printf("  FALLA angulo fuera de rango (%.3f)\n", p->dir); fallos++;
    } else printf("  OK   angulo normalizado (%.3f rad)\n", p->dir);

    /* 4) render estable: 60 frames sin valores fuera de paleta */
    dek_init();
    for (i = 0; i < 60; i++) { dek_advance_clock(1.0 / 60); dek_tick(1.0 / 60, &in); dek_render(); }
    {
        const unsigned char *fb = dek_frame();
        int n = DEK_W * DEK_H, negros = 0;
        for (i = 0; i < n; i++) if (fb[i] == 0) negros++;
        if (negros > n / 2) { printf("  FALLA imagen casi negra (%d px)\n", negros); fallos++; }
        else printf("  OK   imagen poblada (%d px en negro de %d)\n", negros, n);
    }

    (void)ppm_dir;
    return fallos;
}

/* ---- prueba de juego: un bot apunta al enemigo mas cercano y dispara ---- */
static int test_juego(void)
{
    dek_input_t in;
    dek_player_t *p;
    int i, fallos = 0, disparos = 0;

    dek_init();
    p = dek_player();
    memset(&in, 0, sizeof(in));

    /* el enemigo inicial esta en (12.5,12.5); el jugador en (2.5,12.5) */
    for (i = 0; i < 90 * 20; i++) {          /* 20 segundos a 90 Hz */
        {
            /* apuntar al enemigo vivo mas cercano */
            double bx = 0, by = 0, best = 1e9;
            int k, found = 0;
            for (k = 0; k < dek_nthings(); k++) {
                double ex, ey, d;
                if (!dek_thing_alive(k)) continue;
                dek_thing_pos(k, &ex, &ey);
                d = (ex - p->x) * (ex - p->x) + (ey - p->y) * (ey - p->y);
                if (d < best) { best = d; bx = ex; by = ey; found = 1; }
            }
            if (found) {
                double want = atan2(by - p->y, bx - p->x);
                double diff = want - p->dir;
                while (diff > 3.14159265) diff -= 6.2831853;
                while (diff < -3.14159265) diff += 6.2831853;
                in.turn = (diff > 0.05) ? 1.0 : (diff < -0.05 ? -1.0 : 0.0);
                /* acercarse hasta 3 celdas y disparar */
                in.move = (best > 9.0) ? 1.0 : 0.0;
                in.fire = (fabs(diff) < 0.12 && best < 64.0) ? 1 : 0;
                if (in.fire) disparos++;
            } else {
                in.turn = 0.5; in.move = 1.0; in.fire = 0;
            }
        }
        dek_advance_clock(1.0 / 90);
        dek_tick(1.0 / 90, &in);
    }
    return fallos;
}

/* ---- el bot juega un nivel entero: llave -> puerta -> salida ---- */
static int test_nivel(void)
{
    dek_input_t in;
    dek_player_t *p;
    int i, fallos = 0, fases[4] = {0,0,0,0};
    int nivel_final;
    int stuck = 0, llave_cogida = 0;
    double lastx, lasty;

    dek_init();
    p = dek_player();
    memset(&in, 0, sizeof(in));
    lastx = p->x; lasty = p->y;

    for (i = 0; i < 90 * 120; i++) {
        double ox = 0, oy = 0, tx, ty, want, diff;
        double bx = 0, by = 0, best = 1e9;
        int fase = 0, k, found = 0, vis = 0, cazar, enganchado;

        /* enemigo vivo mas cercano y si hay linea de vision hasta el */
        for (k = 0; k < dek_nthings(); k++) {
            double ex, ey, d;
            if (!dek_thing_alive(k)) continue;
            dek_thing_pos(k, &ex, &ey);
            d = (ex - p->x) * (ex - p->x) + (ey - p->y) * (ey - p->y);
            if (d < best) { best = d; bx = ex; by = ey; found = 1; }
        }
        if (found) vis = dek_vision(p->x, p->y, bx, by);

        /* Mientras falte para la meta se caza al mas cercano aunque este
           detras de una pared (hay que ir a por el). Solo se dispara con
           linea de vision: si no, el cargador se vacia contra el muro. */
        cazar = found && (dek_bajas() < dek_meta() || (vis && best < 36.0));
        if (cazar) {
            tx = bx; ty = by;
        } else {
            fase = (int)dek_objetivo(&ox, &oy);
            fases[fase]++;
            tx = ox; ty = oy;
        }

        /* navegacion: si no hay linea de vision al destino, seguir la ruta
           del BFS celda a celda. Con vision, ir recto. */
        {
            double ax = tx, ay = ty;
            if (!vis || !cazar) {
                double wx, wy;
                if (dek_ruta(p->x, p->y, tx, ty, &wx, &wy)) { ax = wx; ay = wy; }
            }
            want = atan2(ay - p->y, ax - p->x);
        }
        diff = want - p->dir;
        while (diff > 3.14159265) diff -= 6.2831853;
        while (diff < -3.14159265) diff += 6.2831853;
        (void)ox; (void)oy;

        in.turn = (diff > 0.06) ? 1.0 : (diff < -0.06 ? -1.0 : 0.0);
        /* se para a disparar solo si esta encarado y con vision */
        enganchado = cazar && vis && fabs(diff) < 0.09;
        in.move = enganchado ? 0.0 : 1.0;
        in.fire = enganchado ? 1 : 0;

        if (getenv("DEK_TRAZA") && (i % 900) == 0)
            printf("[bot] f%d pos %.1f,%.1f fase %d target %.1f,%.1f bajas %d\n",
                   i, p->x, p->y, fase, ox, oy, dek_bajas());
        dek_advance_clock(1.0 / 90);
        dek_tick(1.0 / 90, &in);
        /* detectar atasco: si apenas se movio, contar */
        {
            double d = (p->x - lastx) * (p->x - lastx) + (p->y - lasty) * (p->y - lasty);
            if (d < 0.0004) stuck++; else stuck = 0;
            lastx = p->x; lasty = p->y;
        }
        /* el nivel esta superado cuando el juego ha pasado al siguiente:
           eso ahora lo decide el modulo de reglas, no el motor */
        if (dek_disparador_tomado(1)) llave_cogida = 1;
        if (dek_nivel() > 0) break;
        if (dek_estado() == 1) break;            /* fin de partida (sin vidas) */
    }
    nivel_final = dek_nivel() > 0 ? dek_nivel() + 1 : dek_nivel();

    printf("  bot jugando el nivel 1: fase disparador %d, %d, %d frames\n",
           fases[1], fases[2], fases[3]);
    printf("  posicion final (%.1f, %.1f) bajas %d meta %d\n", p->x, p->y, dek_bajas(), dek_meta());
    printf("  llave=%d nivel=%d estado=%d vida=%d\n",
           llave_cogida, dek_nivel(), dek_estado(), p->health);
    /* La llave y la puerta son ideas del juego CLASICO, no del motor: este
       test solo tiene sentido con el. Para The Backrooms la prueba es
       partida.sh, que recorre el nivel hasta la salida. */
    if (!llave_cogida) { printf("  FALLA no consiguio la llave\n"); fallos++; }
    else printf("  OK   consiguio la llave\n");
    if (nivel_final < 1) { printf("  FALLA no supero el nivel\n"); fallos++; }
    else printf("  OK   supero el nivel (%d)\n", nivel_final);
    return fallos;
}

/* banco de rendimiento: mide el coste real de rasterizar aqui */

/* ---- volcado WAV: para poder escuchar el audio sin dispositivo ---- */
static void put32(unsigned char *p, unsigned int v)
{ p[0] = v & 255; p[1] = (v >> 8) & 255; p[2] = (v >> 16) & 255; p[3] = (v >> 24) & 255; }
static void put16(unsigned char *p, unsigned int v)
{ p[0] = v & 255; p[1] = (v >> 8) & 255; }

static int write_wav(const char *path, const short *s, int n)
{
    FILE *f = fopen(path, "wb");
    unsigned char h[44];
    int i, pk = 0;
    if (!f) return 0;
    for (i = 0; i < n; i++) { int a = s[i] < 0 ? -s[i] : s[i]; if (a > pk) pk = a; }
    memcpy(h, "RIFF", 4);
    put32(h + 4, 36u + (unsigned)n * 2u);
    memcpy(h + 8, "WAVEfmt ", 8);
    put32(h + 16, 16); put16(h + 20, 1); put16(h + 22, 1);
    put32(h + 24, NA_RATE); put32(h + 28, NA_RATE * 2);
    put16(h + 32, 2); put16(h + 34, 16);
    memcpy(h + 36, "data", 4);
    put32(h + 40, (unsigned)n * 2u);
    fwrite(h, 1, 44, f);
    fwrite(s, 2, (size_t)n, f);
    fclose(f);
    printf("WAV: %s  (%d muestras, %.2f s, pico %d)\n", path, n, (double)n / NA_RATE, pk);
    return 1;
}

/* reproduce en secuencia los 13 efectos y los guarda en un WAV.
   Cada efecto ocupa exactamente un tramo de 0,92 s, asi que se puede
   comprobar tramo a tramo que ninguno ha salido mudo. */
#define TRAMO (NA_RATE * 11 / 13)
/* Un nivel puede ser de 24, 32 o 48 columnas, pero el mapa del motor es
   siempre DEK_MAP_W. Si los datos se vuelcan linealmente, las filas se
   descolocan a partir de la segunda y los materiales salen de otra celda
   (fue justo el fallo de "el suelo tiene el color del techo"). Este test
   genera niveles de 24 y 32 con materiales a bandas y comprueba celda a
   celda que cada una tiene el material que le toca. */
/* v9: la cámara es genérica por modos. FPS reproduce lo de siempre;
   libre no recentra; fija no gira. Esto prueba que el núcleo ya no ata
   la vista a un FPS. */
static int test_camara(void)
{
    dek_camara_t c;
    double yaw, pitch;
    int fallos = 0, k;

    /* FPS: la mirada vuelve al centro (autocompensado) */
    dek_camara_fps(&c); yaw = 0.0; pitch = 0.30;
    for (k = 0; k < 90; k++) dek_camara_actualiza(&c, &yaw, &pitch, 0, 0, 1.0 / 30);
    if (pitch < 0.10) printf("  OK   camara FPS recentra la mirada (%.3f)\n", pitch);
    else { printf("  FALLA camara FPS no recentra (%.3f)\n", pitch); fallos++; }

    /* FPS: el pitch no pasa del tope */
    pitch = 5.0;
    dek_camara_actualiza(&c, &yaw, &pitch, 0, 0, 1.0 / 30);
    if (pitch <= 0.421) printf("  OK   camara FPS acota el pitch (%.3f)\n", pitch);
    else { printf("  FALLA pitch sin acotar (%.3f)\n", pitch); fallos++; }

    /* LIBRE: no recentra; el jugador mira donde quiera */
    dek_camara_libre(&c); pitch = 0.30;
    for (k = 0; k < 90; k++) dek_camara_actualiza(&c, &yaw, &pitch, 0, 0, 1.0 / 30);
    if (pitch > 0.25) printf("  OK   camara LIBRE mantiene la mirada (%.3f)\n", pitch);
    else { printf("  FALLA camara LIBRE recentro (%.3f)\n", pitch); fallos++; }

    /* FIJA: el núcleo no gira ni cabecea; el juego manda */
    dek_camara_fija(&c); yaw = 0.5; pitch = 0.2;
    for (k = 0; k < 30; k++) dek_camara_actualiza(&c, &yaw, &pitch, 1.0, 1.0, 1.0 / 30);
    if (fabs(yaw - 0.5) < 0.001 && fabs(pitch - 0.2) < 0.001)
        printf("  OK   camara FIJA no se mueve (%.3f, %.3f)\n", yaw, pitch);
    else { printf("  FALLA camara FIJA se movio (%.3f, %.3f)\n", yaw, pitch); fallos++; }

    return fallos;
}

static int test_anchos(void)
{
    static const int anchos[2] = { 24, 32 };
    const dek_reglas_t *guardado = dek_reglas();
    int k, fallos = 0;
    char ruta[64];

    /* dek_init() avisa al juego enganchado, y un juego puede recargar SU
       nivel en ese aviso (The Backrooms lo hace). Durante esta prueba no
       hay juego: se mide el CARGADOR, no lo que haga un juego con el. */
    dek_reglas_engancha(NULL);

    for (k = 0; k < 2; k++) {
        int an = anchos[k], al = anchos[k], y, x, malos = 0;
        FILE *f;
        /* en Android/Termux no hay /tmp: se escribe al lado del binario */
        {
            const char *dir = getenv("TMPDIR");
            if (!dir || !*dir) dir = ".";
            snprintf(ruta, sizeof ruta, "%s/dek-test-ancho%d.json", dir, an);
        }
        f = fopen(ruta, "wb");
        if (!f) { printf("  FALLO no puedo escribir %s\n", ruta); return 1; }
        fprintf(f, "{\"formato\":\"dek-nivel/1\",\"nombre\":\"ancho%d\",\"ancho\":%d,\"alto\":%d,",
                an, an, al);
        fprintf(f, "\"muros\":\"");
        for (y = 0; y < al; y++)
            for (x = 0; x < an; x++)
                fputc((x == 0 || y == 0 || x == an - 1 || y == al - 1) ? '1' : '0', f);
        fprintf(f, "\",\"mat_piso\":\"");
        for (y = 0; y < al; y++)                   /* bandas de 4 filas: 2,4,6,8 */
            fprintf(f, "%d:%d", an, 2 + ((y / 4) % 4) * 2);
        fprintf(f, "\",\"mat_pared\":\"%d:1", an * al);
        fprintf(f, "\",\"spawn\":[2.5,2.5,0],\"salida\":[%d.5,%d.5]}\n", an - 2, al - 2);
        fclose(f);

        if (!dek_nivel_carga(ruta)) {
            printf("  FALLO no carga un nivel de %dx%d\n", an, an);
            fallos++;
            continue;
        }
        dek_init();
        for (y = 0; y < al; y++)
            for (x = 0; x < an; x++) {
                int esperado = 2 + ((y / 4) % 4) * 2;
                if (g_mat_piso[y][x] != esperado) malos++;
            }
        if (malos) {
            printf("  FALLO nivel %dx%d: %d celdas con el material de otra fila\n",
                   an, an, malos);
            fallos++;
        } else {
            printf("  OK   nivel %dx%d: las %d celdas caen en su fila\n",
                   an, an, an * al);
        }
        remove(ruta);
        dek_nivel_olvida();      /* que la siguiente prueba parta del nivel historico */
        dek_init();
    }
    dek_reglas_engancha(guardado);
    return fallos;
}

/* The Backrooms no tiene llave, pero SI tiene que poder recorrerse: se
   carga el nivel del juego, se suelta al bot con el objetivo que da el
   juego y se comprueba que llega a la salida y pasa de nivel. Esto es lo
   que de verdad prueba un nivel: que se puede terminar. */
static int test_backrooms(void)
{
    dek_input_t in;
    dek_player_t *p;
    int i, fallos = 0, paso = 0;
    const char *ruta = "games/backrooms/nivel-1.json";

    if (!dek_nivel_carga(ruta)) {
        printf("  FALLO no carga %s\n", ruta);
        return 1;
    }
    dek_reglas_engancha(juego_backrooms());
    dek_init();
    p = dek_player();
    memset(&in, 0, sizeof in);

    for (i = 0; i < 90 * 240; i++) {
        double ox = 0, oy = 0, wx, wy, want, diff;
        dek_objetivo(&ox, &oy);
        if (!dek_vision(p->x, p->y, ox, oy) && dek_ruta(p->x, p->y, ox, oy, &wx, &wy)) {
            ox = wx; oy = wy;
        }
        want = atan2(oy - p->y, ox - p->x);
        diff = want - p->dir;
        while (diff > 3.14159265) diff -= 6.2831853;
        while (diff < -3.14159265) diff += 6.2831853;
        in.turn = (diff > 0.06) ? 1.0 : (diff < -0.06 ? -1.0 : 0.0);
        in.move = 1.0;
        dek_advance_clock(1.0 / 90);
        dek_tick(1.0 / 90, &in);
        if (dek_nivel() > 0) { paso = 1; break; }
    }
    if (paso) printf("  OK   The Backrooms: recorrio el nivel y paso al siguiente (%.0f s)\n", i / 90.0);
    else { printf("  FALLO The Backrooms: el bot no llego a la salida en 240 s\n"); fallos++; }

    dek_nivel_olvida();
    dek_reglas_engancha(NULL);
    dek_init();
    return fallos;
}

/* Ida y vuelta de datos: cargar un nivel, exportarlo con el motor y volver
   a cargarlo tiene que dar EXACTAMENTE el mismo mapa, alturas y materiales.
   Es lo que hace el boton COMPILAR del editor. */
static int test_exporta(void)
{
    const dek_reglas_t *guardado = dek_reglas();
    signed char mp[DEK_MAP_H][DEK_MAP_W], mt[DEK_MAP_H][DEK_MAP_W], mw[DEK_MAP_H][DEK_MAP_W];
    int y, x, fallos = 0, malos = 0;
    const char *dir = getenv("TMPDIR");
    char ruta[256];
    if (!dir || !*dir) dir = ".";

    dek_reglas_engancha(NULL);
    dek_nivel_carga("games/backrooms/nivel-2.json");
    dek_init();
    for (y = 0; y < DEK_MAP_H; y++)
        for (x = 0; x < DEK_MAP_W; x++) {
            mp[y][x] = g_mat_piso[y][x]; mt[y][x] = g_mat_techo[y][x]; mw[y][x] = g_mat_pared[y][x];
        }

    snprintf(ruta, sizeof ruta, "%s/dek-test-export.json", dir);
    if (!dek_nivel_exporta(ruta)) {
        printf("  FALLO no pude exportar el nivel\n");
        dek_reglas_engancha(guardado);
        return 1;
    }
    dek_nivel_olvida();
    if (!dek_nivel_carga(ruta)) {
        printf("  FALLO el nivel exportado no se puede volver a cargar\n");
        remove(ruta);
        dek_reglas_engancha(guardado);
        return 1;
    }
    dek_init();
    for (y = 0; y < DEK_MAP_H; y++)
        for (x = 0; x < DEK_MAP_W; x++)
            if (mp[y][x] != g_mat_piso[y][x] || mt[y][x] != g_mat_techo[y][x] ||
                mw[y][x] != g_mat_pared[y][x]) malos++;
    if (malos) { printf("  FALLO ida y vuelta: %d celdas cambiaron\n", malos); fallos++; }
    else printf("  OK   ida y vuelta del nivel (%dx%d) sin perder una celda\n", DEK_MAP_W, DEK_MAP_H);

    remove(ruta);
    dek_nivel_olvida();
    dek_reglas_engancha(guardado);
    dek_init();
    return fallos;
}

static int test_audio(const char *ruta)
{
    static short buf[TRAMO * SFX_COUNT];
    static short blk[256];
    int total = 0, e;
    dek_audio_init();
    for (e = 0; e < SFX_COUNT; e++) {
        int k;
        dek_audio_play(e, 0.9);
        for (k = 0; k < TRAMO; k += 256) {
            int n = (TRAMO - k < 256) ? (TRAMO - k) : 256;
            dek_audio_render(blk, n);
            memcpy(buf + total, blk, (size_t)n * sizeof(short));
            total += n;
        }
        /* silencio hasta que la voz muera, para no ensuciar el tramo siguiente */
        while (dek_audio_active()) {
            dek_audio_render(blk, 256);
        }
    }
    if (!write_wav(ruta, buf, total)) { printf("no pude escribir %s\n", ruta); return 1; }
    return 0;
}

static int bench(void)
{
    dek_input_t in;
    int i, frames = 400;
    double t0, t1;
    memset(&in, 0, sizeof(in));
    in.move = 1.0;
    dek_init();
    t0 = (double)clock() / CLOCKS_PER_SEC;
    for (i = 0; i < frames; i++) {
        in.turn = (i / 40) % 2 ? 0.3 : -0.3;
        dek_advance_clock(1.0 / 60);
        dek_tick(1.0 / 60, &in);
        dek_render();
    }
    t1 = (double)clock() / CLOCKS_PER_SEC;
    {
        double ms = (t1 - t0) * 1000.0 / frames;
        printf("%d frames en %.3f s\n", frames, t1 - t0);
        printf("%.3f ms por frame (%.0f fps teoricos)\n", ms, 1000.0 / ms);
        printf("pixeles por frame: %d  (pared+suelo+techo+sprites+arma)\n", DEK_W * DEK_H);
        printf("presupuesto a 60 fps: 16.67 ms -> margen x%.0f en este equipo\n", 16.67 / ms);
    }
    return 0;
}

int dek_captura(const char *p, int sc) { return write_png(p, DEK_W, DEK_H, sc); }

int main(int argc, char **argv)
{
    int modo_test = (argc > 1 && strcmp(argv[1], "--test") == 0);
    int i;

    if (argc > 1 && strcmp(argv[1], "--bench") == 0) return bench();

    if (argc > 1 && strcmp(argv[1], "--gpu") == 0) {
        /* mundo 3D por GPU con el HUD/sprites software encima: --gpu [salida.png]
           Requiere enlazar dek_gpu.c (binarios -gpu). Sin GPU, sigue software. */
        dek_input_t in;
        int k;
        const char *out = (argc > 2) ? argv[2] : "gpu.png";
        memset(&in, 0, sizeof(in));
        if (juego_clasico) dek_reglas_engancha(juego_clasico());
        else if (juego_backrooms) dek_reglas_engancha(juego_backrooms());
        dek_init();
        if (dek_gpu_conecta) dek_gpu_conecta();
        printf("GPU: %s\n", dek_gpu_activa() ? "activa (mundo por GPU)" : "no disponible (software)");
        in.move = 1.0;
        for (k = 0; k < 75; k++) {
            in.turn = (k > 45) ? 0.55 : 0.0;
            dek_advance_clock(1.0 / 30); dek_tick(1.0 / 30, &in);
        }
        dek_render();
        crc_init();
        if (write_png(out, DEK_W, DEK_H, 2)) return 1;
        printf("%s escrito (%dx%d)\n", out, DEK_W * 2, DEK_H * 2);
        return 0;
    }

    if (argc > 2 && strcmp(argv[1], "--compila") == 0) {
        /* compila un .dks: --compila fuente.dks [salida.dksc] */
        FILE *f = fopen(argv[2], "rb");
        static char src[1 << 20];
        char errs[1024];
        int n, e;
        if (!f) { printf("no se pudo abrir %s\n", argv[2]); return 1; }
        n = (int)fread(src, 1, sizeof src - 1, f);
        fclose(f);
        src[n] = 0;
        e = ds_compila(src);
        if (e) {
            ds_errores(errs, sizeof errs);
            printf("%s\n", errs);
            printf("%d error(es)\n", e);
            return 1;
        }
        printf("compila: %d componentes, %d objetos, %d instrucciones (%d bytes)\n",
               ds_num_componentes(), ds_num_objetos(), ds_ncodigo(), ds_codigo_tam());
        {
            int i, k;
            for (i = 0; i < ds_num_componentes(); i++) {
                printf("  #Component %s  [%s]\n", ds_componente_nombre(i), ds_componente_categoria(i));
                for (k = 0; k < ds_componente_nparams(i); k++)
                    printf("    %%param %s: %s\n", ds_param_nombre(i, k), ds_param_tipo(i, k));
                for (k = 0; k < ds_componente_neventos(i); k++)
                    printf("    !Event %s\n", ds_evento_nombre(i, k));
            }
        }
        if (argc > 3) {
            if (ds_guarda_bytecode(argv[3])) printf("bytecode -> %s\n", argv[3]);
            {
                static char man[16384];
                ds_manifiesto(man, sizeof man);
                {
                    char ruta[256];
                    snprintf(ruta, sizeof ruta, "%s.manifiesto.json", argv[3]);
                    { FILE *m = fopen(ruta, "wb"); if (m) { fwrite(man, 1, strlen(man), m); fclose(m);
                      printf("manifiesto -> %s\n", ruta); } }
                }
            }
        }
        return 0;
    }

    if (argc > 2 && strcmp(argv[1], "--ejecuta") == 0) {
        /* compila un .dks y dispara un evento, imprimiendo el resultado */
        FILE *f = fopen(argv[2], "rb");
        static char src[1 << 20];
        char errs[1024];
        int n;
        if (!f) return 1;
        n = (int)fread(src, 1, sizeof src - 1, f); fclose(f); src[n] = 0;
        if (ds_compila(src)) { ds_errores(errs, sizeof errs); printf("%s\n", errs); return 1; }
        printf("[compilado] %d componentes, %d instrucciones\n", ds_num_componentes(), ds_ncodigo());
        crc_init(); dek_init();
        ds_ini();
        dek_vm_enciende(1);
        {
            val_t a1, a2;
            int k;
            /* dos intentos: llave correcta y llave equivocada */
            a1.t = VT_NUM; a1.n = 0; a1.s = 0;
            a2.t = VT_SYM; a2.n = ds_simbolo("llave_roja"); a2.s = 0;
            printf("IntentarAbrir(llave_roja) -> %d receptor(es)\n",
                   ds_emite("IntentarAbrir", 2, (val_t[]){ a1, a2 }));
            for (k = 0; k < 120; k++) ds_frame(1.0 / 90);
            printf("  tras 1.3 s: intentos=%g abierta=%g puntos=%d corrutinas=%d\n",
                   ds_var_num("state.intentos"), ds_var_num("state.abierta"),
                   dek_puntos(), ds_corrutinas());
            a2.n = ds_simbolo("llave_azul");
            printf("IntentarAbrir(llave_azul) -> %d receptor(es)\n",
                   ds_emite("IntentarAbrir", 2, (val_t[]){ a1, a2 }));
            for (k = 0; k < 120; k++) ds_frame(1.0 / 90);
            printf("  tras 2.6 s: intentos=%g abierta=%g puntos=%d corrutinas=%d\n",
                   ds_var_num("state.intentos"), ds_var_num("state.abierta"),
                   dek_puntos(), ds_corrutinas());
            printf("  errores en ejecucion: %d   ms/frame VM: %.4f\n",
                   ds_errores_runtime(), ds_ms_ultimo_frame());
        }
        return 0;
    }

    if (argc > 1 && strcmp(argv[1], "--exporta") == 0) {
        /* vuelca el nivel historico a datos: --exporta salida.json */
        const char *out = (argc > 2) ? argv[2] : "nivel.json";
        crc_init(); dek_init();
        if (!dek_nivel_exporta(out)) { printf("no se pudo escribir %s\n", out); return 1; }
        printf("%s escrito\n", out);
        return 0;
    }

    if (argc > 3 && strcmp(argv[1], "--partida") == 0) {
        /* carga un nivel, engancha el juego que venga enlazado, simula dos
           segundos y hace una captura: --partida nivel.json salida.png */
        dek_input_t in;
        int k;
        memset(&in, 0, sizeof in);
        if (!dek_nivel_carga(argv[2])) { printf("no se pudo cargar %s\n", argv[2]); return 1; }
        if (juego_backrooms) dek_reglas_engancha(juego_backrooms());
        else if (juego_clasico) dek_reglas_engancha(juego_clasico());
        dek_init();
        in.move = 1.0;
        for (k = 0; k < 90; k++) { dek_advance_clock(1.0 / 45); dek_tick(1.0 / 45, &in); }
        dek_render();
        crc_init();
        if (write_png(argv[3], DEK_W, DEK_H, 2)) return 1;
        printf("%s escrito: nivel \"%s\" juego \"%s\"\n", argv[3], g_nivel_nombre,
               dek_reglas() ? dek_reglas()->nombre : "ninguno");
        return 0;
    }

    if (argc > 2 && strcmp(argv[1], "--nivel-datos") == 0) {
        /* carga un nivel desde datos y hace una captura desde la salida:
           --nivel-datos nivel.json captura.png */
        const char *out = (argc > 3) ? argv[3] : "nivel-datos.png";
        if (!dek_nivel_carga(argv[2])) {
            printf("no se pudo cargar %s\n", argv[2]);
            return 1;
        }
        dek_init();
        dek_render();
        crc_init();
        if (write_png(out, DEK_W, DEK_H, 2)) return 1;
        printf("%s escrito: nivel \"%s\" en (%.1f,%.1f)\n",
               out, g_nivel_nombre, dek_player()->x, dek_player()->y);
        return 0;
    }

    if (argc > 2 && strcmp(argv[1], "--juega") == 0) {
        /* carga un .dekn o un nivel.json suelto y hace una captura */
        const char *out = (argc > 3) ? argv[3] : "juega.png";
        dek_input_t in;
        memset(&in, 0, sizeof in);
        crc_init(); dek_init();
        if (!dek_paquete_carga(argv[2])) {
            printf("no se pudo cargar %s\n", argv[2]);
            return 1;
        }
        dek_set_player(g_nivel_spawn_x, g_nivel_spawn_y, g_nivel_spawn_dir);
        dek_render();
        if (write_png(out, DEK_W, DEK_H, 2)) return 1;
        printf("%s escrito desde (%.1f,%.1f)  nivel \"%s\"  %d objetos, %d enemigos\n",
               out, g_nivel_spawn_x, g_nivel_spawn_y, g_nivel_nombre,
               g_nivel_nobj, g_nivel_nenem);
        return 0;
    }

    if (argc > 1 && strcmp(argv[1], "--audio") == 0)
        return test_audio((argc > 2) ? argv[2] : "sonidos.wav");

    if (argc > 1 && strcmp(argv[1], "--galeria") == 0) {
        /* enemigos a distancias fijas, quietos, para juzgar el dibujo */
        dek_init();
        crc_init();
        dek_gallery_clear();
        dek_gallery_sala(3, 5, 21, 20);        /* sala grande y abierta */
        dek_set_player(4.5, 12.5, 0.0);        /* mirando al este */
        /* los cuatro tipos, de cerca a lejos, para juzgar silueta y color */
        /* Separados en angulo y distancia para que ninguno tape a otro */
        /* los cuatro sobre el pasillo abierto de la fila 12, a distancias
           crecientes y con desnivel para que ninguno tape a otro */
        dek_gallery_add( 7.0, 12.0, EK_GRUNT,  1);   /* naranja,  2.5 celdas */
        dek_gallery_add(10.0, 13.8, EK_RUNNER, 1);   /* verde,    5.5 celdas */
        dek_gallery_add(13.0, 15.2, EK_SPITTER, 1);  /* azulverd, 9 celdas   */
        dek_gallery_add(17.5, 13.0, EK_BRUTE,  1);   /* rojo,    13 celdas   */
        dek_render();
        write_png("galeria.png", DEK_W, DEK_H, 3);
        printf("galeria.png escrito\n");
        return 0;
    }

    if (argc > 1 && strcmp(argv[1], "--hoja") == 0) {
        /* hoja de sprites: cada tipo en grande, con su nombre, para juzgar
           la silueta de cerca. Usa el framebuffer directamente. */
        int k, i;
        unsigned char *fb;
        dek_init();
        dek_render();                   /* fotograma completo de fondo */
        crc_init();                      /* sin esto el PNG sale con CRC invalido */
        fb = (unsigned char *)dek_frame();
        /* los cuatro en una fila: el lienzo es 320x200, no cabe mas */
        for (k = 0; k < 4; k++) {
            int cx = 40 + k * 80, cy = 92;
            int bx, by;
            for (by = 6; by < DEK_H - 24; by++)
                for (bx = cx - 39; bx < cx + 39; bx++)
                    if (by >= 0 && bx >= 0 && bx < DEK_W)
                        fb[by * DEK_W + bx] = RAMP_DARK + 3;
            dek_dibuja_enemigo(cx - 32, cy - 66, 64, 116, 1.0, k, (k == 2) ? 3 : 1);
            dek_rotulo(cx - 17, DEK_H - 42, dek_enemigo_nombre(k), RAMP_GREY + 27, 2);
        }
        (void)i;
        if (write_png("hoja-enemigos.png", DEK_W, DEK_H, 3)) return 1;
        printf("hoja-enemigos.png escrito (4 tipos a tamano grande)\n");
        return 0;
    }

    if (argc > 1 && strcmp(argv[1], "--combate") == 0) {
        /* secuencia de combate: el bot se acerca, dispara y mata */
        dek_input_t in;
        dek_player_t *p;
        int i, f = 0;
        memset(&in, 0, sizeof(in));
        dek_init();
        p = dek_player();
        crc_init();
        for (i = 0; i < 90 * 8; i++) {
            double bx = 0, by = 0, best = 1e9;
            int k, found = 0;
            for (k = 0; k < dek_nthings(); k++) {
                double ex, ey, d;
                if (!dek_thing_alive(k)) continue;
                dek_thing_pos(k, &ex, &ey);
                d = (ex - p->x) * (ex - p->x) + (ey - p->y) * (ey - p->y);
                if (d < best) { best = d; bx = ex; by = ey; found = 1; }
            }
            if (found) {
                double want = atan2(by - p->y, bx - p->x), diff = want - p->dir;
                while (diff > 3.14159265) diff -= 6.2831853;
                while (diff < -3.14159265) diff += 6.2831853;
                in.turn = (diff > 0.04) ? 1.0 : (diff < -0.04 ? -1.0 : 0.0);
                in.move = (best > 4.0) ? 1.0 : 0.0;
                in.fire = (fabs(diff) < 0.10 && best < 40.0) ? 1 : 0;
            } else { in.turn = 0.4; in.move = 1.0; in.fire = 0; }
            dek_advance_clock(1.0 / 90);
            dek_tick(1.0 / 90, &in);
            if (i % 60 == 0) {
                char name[64];
                dek_render();
                sprintf(name, "comb%02d.png", f++);
                write_png(name, DEK_W, DEK_H, 2);
            }
        }
        printf("secuencia de combate: %d frames, %d bajas, salud %d\n", f, dek_kills(), p->health);
        return 0;
    }

    if (argc > 1 && strcmp(argv[1], "--nivel") == 0) {
        /* captura del HUD con la llave ya cogida */
        dek_input_t in;
        dek_player_t *p;
        int k;
        memset(&in, 0, sizeof(in));
        dek_init(); crc_init();
        p = dek_player();
        dek_set_player(20.5, 2.5, 0.0);      /* encima de la llave del nivel 1 */
        in.move = 0; in.turn = 0; in.fire = 0;
        for (k = 0; k < 20; k++) dek_tick(1.0 / 90, &in);   /* recoger */
        /* mirar hacia donde haya mas recorrido libre: la toma mas buena
           sin depender de a mano donde cae el pasillo */
        {
            int a, mejor = 0;
            double mejor_largo = -1.0;
            for (a = 0; a < 32; a++) {
                double ang = a * 6.2831853 / 32.0;
                double dx = cos(ang), dy = sin(ang), largo = 0;
                while (largo < 18.0 &&
                       dek_celda_libre((int)(p->x + dx * largo), (int)(p->y + dy * largo)))
                    largo += 0.25;
                if (largo > mejor_largo) { mejor_largo = largo; mejor = a; }
            }
            p->dir = mejor * 6.2831853 / 32.0;
        }
        for (k = 0; k < 10; k++) dek_tick(1.0 / 90, &in);
        dek_render();
        if (write_png("nivel-llave.png", DEK_W, DEK_H, 3)) return 1;
        printf("nivel-llave.png escrito: llave=%d en (%.1f,%.1f) dir %.2f\n",
               dek_disparador_tomado(1), p->x, p->y, p->dir);
        return 0;
    }

    if (argc > 1 && strcmp(argv[1], "--alturas") == 0) {
        /* tres vistas del anfiteatro: de frente, dentro y ante el foso */
        dek_input_t in;
        int k;
        memset(&in, 0, sizeof(in));
        dek_init(); crc_init();
        dek_set_player(9.5, 9.5, 0.0);        /* mirando al este: terraza delante */
        for (k = 0; k < 20; k++) dek_tick(1.0 / 90, &in);
        dek_render();
        write_png("vista-terrazas.png", DEK_W, DEK_H, 3);
        dek_set_player(17.5, 12.5, -1.5708);  /* dentro del anfiteatro, al norte */
        for (k = 0; k < 20; k++) dek_tick(1.0 / 90, &in);
        dek_render();
        write_png("vista-anfiteatro.png", DEK_W, DEK_H, 3);
        dek_set_player(12.5, 18.35, 1.5708);   /* ante el foso, al sur (mirando a +y) */
        for (k = 0; k < 20; k++) dek_tick(1.0 / 90, &in);
        dek_fija_mirada(-0.35);                  /* mirando un poco abajo */
        dek_render();
        write_png("vista-foso.png", DEK_W, DEK_H, 3);
        printf("tres vistas escritas\n");
        return 0;
    }

    if (argc > 2 && strcmp(argv[1], "--foso") == 0) {
        /* captura del foso: sentado en el borde, mirando al sur */
        crc_init();
        dek_init();
        dek_set_player(12.5, 18.35, 1.5708);
        dek_fija_mirada(atof(argv[2]));
        dek_render();
        if (write_png("foso.png", DEK_W, DEK_H, 3)) return 1;
        printf("foso.png escrito (mirada %.2f)\n", atof(argv[2]));
        return 0;
    }

    if (argc > 1 && strcmp(argv[1], "--enemigo") == 0) {
        /* captura con un enemigo delante: el bot camina 40 frames y luego
           se gira hacia el enemigo mas cercano */
        dek_input_t in;
        dek_player_t *p;
        int i;
        memset(&in, 0, sizeof in);
        crc_init();
        dek_init();
        in.move = 1.0;
        for (i = 0; i < 40; i++) { dek_advance_clock(1.0 / 60); dek_tick(1.0 / 60, &in); }
        p = dek_player();
        {
            int k; double best = 1e9, bx = 0, by = 0;
            for (k = 0; k < dek_nthings(); k++) {
                double ex, ey, d;
                if (!dek_thing_alive(k)) continue;
                dek_thing_pos(k, &ex, &ey);
                d = (ex - p->x) * (ex - p->x) + (ey - p->y) * (ey - p->y);
                if (d < best) { best = d; bx = ex; by = ey; }
            }
            if (best < 1e8) p->dir = atan2(by - p->y, bx - p->x);
        }
        if (argc > 2 && strcmp(argv[2], "--sinocl") == 0) g_sin_oclusion = 1;
        dek_render();
        if (write_png("enemigo-3d.png", DEK_W, DEK_H, 3)) return 1;
        printf("enemigo-3d.png escrito\n");
        return 0;
    }

    if (argc > 5 && strcmp(argv[1], "--huecos2") == 0) {
        /* --huecos2 x y dir mirada */
        dek_input_t in;
        int n;
        memset(&in, 0, sizeof in);
        extern int g_bilineal;
        const char *bl = getenv("DEK_BILINEAL");
        if (bl && bl[0] == '0') g_bilineal = 0;
        crc_init();
        dek_init();
        dek_set_player(atof(argv[2]), atof(argv[3]), atof(argv[4]));
        dek_fija_mirada(atof(argv[5]));
        dek_render();
        n = dek_marca_huecos((unsigned char *)dek_frame(), DEK_W, DEK_H, 129);
        if (write_png("huecos.png", DEK_W, DEK_H, 2)) return 1;
        printf("huecos.png: %d pixeles sin pintar (%.1f%%)\n",
               n, 100.0 * n / (DEK_W * DEK_H));
        return 0;
    }

    if (argc > 4 && strcmp(argv[1], "--huecos") == 0) {
        /* dibuja desde una posicion y marca en magenta los pixeles que
           ninguna cara ha tocado: los agujeros reales del render */
        dek_input_t in;
        int n;
        memset(&in, 0, sizeof in);
        extern int g_bilineal;
        const char *bl = getenv("DEK_BILINEAL");
        if (bl && bl[0] == '0') g_bilineal = 0;
        crc_init();
        dek_init();
        dek_set_player(atof(argv[2]), atof(argv[3]), atof(argv[4]));
        dek_render();
        n = dek_marca_huecos((unsigned char *)dek_frame(), DEK_W, DEK_H, 129);
        if (write_png("huecos.png", DEK_W, DEK_H, 2)) return 1;
        printf("huecos.png: %d pixeles sin pintar de %d (%.2f%%)\n",
               n, DEK_W * DEK_H, 100.0 * n / (DEK_W * DEK_H));
        return 0;
    }

    if (argc > 4 && strcmp(argv[1], "--coloca") == 0) {
        /* captura desde una posicion concreta: --coloca x y dir [fichero]
           variable de entorno DEK_BILINEAL=0 apaga el filtrado para
           comparar las dos capturas */
        dek_input_t in;
        memset(&in, 0, sizeof in);
        extern int g_bilineal;
        const char *bl = getenv("DEK_BILINEAL");
        if (bl && bl[0] == '0') g_bilineal = 0;
        crc_init();
        dek_init();
        dek_set_player(atof(argv[2]), atof(argv[3]), atof(argv[4]));
        dek_render();
        {
            const char *out = (argc > 5) ? argv[5] : "coloca.png";
            if (write_png(out, DEK_W, DEK_H, 2)) return 1;
            printf("%s escrito desde (%.2f,%.2f) dir %.2f\n",
                   out, atof(argv[2]), atof(argv[3]), atof(argv[4]));
        }
        return 0;
    }

    if (argc > 2 && strcmp(argv[1], "--mira") == 0) {
        /* captura con la mirada inclinada: --mira <radianes> <fichero> */
        dek_input_t in; double r = atof(argv[2]);
        const char *out = (argc > 3) ? argv[3] : "mira.png";
        memset(&in, 0, sizeof in);
        crc_init();
        dek_init();
        dek_fija_mirada(r);
        dek_render();
        if (write_png(out, DEK_W, DEK_H, 3)) return 1;
        printf("%s escrito (mirada %.2f rad)\n", out, r);
        return 0;
    }

    if (argc > 1 && strcmp(argv[1], "--png") == 0) {
        /* una sola imagen grande, sin dependencias externas */
        dek_input_t in;
        int k;
        const char *out = (argc > 2) ? argv[2] : "dek.png";
        int scale = (argc > 3) ? atoi(argv[3]) : 2;
        memset(&in, 0, sizeof(in));
        dek_init();
        in.move = 1.0;
        for (k = 0; k < 75; k++) { in.turn = (k > 45) ? 0.55 : 0.0; dek_advance_clock(1.0 / 30); dek_tick(1.0 / 30, &in); }
        dek_render();
        crc_init();
        if (write_png(out, DEK_W, DEK_H, scale)) return 1;
        printf("PNG escrito: %s (%dx%d)\n", out, DEK_W * scale, DEK_H * scale);
        return 0;
    }

    if (modo_test) {
        int fallos;
        printf("Pruebas del nucleo DEK\n");
        /* si el binario trae un juego (games/), se engancha; si no, el
           motor se prueba como lo que es: una caja de arena */
        if (juego_clasico) dek_reglas_engancha(juego_clasico());
        else if (juego_backrooms) dek_reglas_engancha(juego_backrooms());
        else printf("  (sin juego enlazado: caja de arena, se saltan las pruebas de juego)\n");
        fallos = test_colision(NULL);
        fallos += test_camara();
        fallos += test_anchos();
        fallos += test_exporta();
        if (juego_clasico) {          /* llave, puerta y meta son SUYAS */
            fallos += test_juego();
            fallos += test_nivel();
        } else if (juego_backrooms) {
            fallos += test_backrooms();
        }
        if (fallos) { printf("\n%d FALLOS\n", fallos); return 1; }
        printf("\nTODO OK\n");
        return 0;
    }

    dek_init();
    {
        dek_input_t in;
        memset(&in, 0, sizeof(in));
        in.fps = 30;
        for (i = 0; i < 120; i++) {
            /* guion: avanza 2 s, gira a la derecha 1 s, avanza 1 s */
            in.move = (i < 60) ? 1.0 : (i > 90 ? 1.0 : 0.0);
            in.turn = (i >= 60 && i <= 90) ? 0.6 : 0.0;
            dek_advance_clock(1.0 / 30);
            dek_tick(1.0 / 30, &in);
            dek_render();
            if (i % 15 == 0) {
                char name[64];
                sprintf(name, "seq%02d.ppm", i / 15);
                write_ppm(name);
            }
        }
        {
            dek_player_t *p = dek_player();
            printf("demo lista: pos (%.2f, %.2f) dir %.2f rad\n", p->x, p->y, p->dir);
        }
    }
    return 0;
}
