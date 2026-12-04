/* SPDX-License-Identifier: Apache-2.0 */
/* ============================================================
   DEK — nivel desde datos (.dekn)
   El mapa deja de estar cosido en C. Un nivel es un JSON con:
     rejilla, alturas (RLE), muros, objetos, enemigos, meta.
   Aqui vive el parser JSON minimo (sin dependencias, sin malloc) y el
   contrato del formato "dek-nivel/1".
   ============================================================ */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "dek.h"

#define J_MAX   (512 * 1024)      /* un nivel de 192x192 con RLE cabe de sobra */

/* ---------------- mini parser JSON ---------------- */
typedef struct {
    const char *p;
    const char *fin;
} jcur_t;

static void j_salta(jcur_t *c)
{
    while (c->p < c->fin && isspace((unsigned char)*c->p)) c->p++;
}
static int j_ver(jcur_t *c, char ch)
{
    j_salta(c);
    if (c->p < c->fin && *c->p == ch) { c->p++; return 1; }
    return 0;
}
/* lee una cadena entre comillas y la copia en dst (con tope) */
static int j_cadena(jcur_t *c, char *dst, int tope)
{
    int n = 0;
    if (!j_ver(c, '"')) return 0;
    while (c->p < c->fin && *c->p != '"') {
        if (*c->p == '\\' && c->p + 1 < c->fin) c->p++;
        if (n < tope - 1) dst[n++] = *c->p;
        c->p++;
    }
    if (dst) dst[n] = 0;
    if (c->p < c->fin) c->p++;
    return 1;
}
static int j_num(jcur_t *c, double *v)
{
    char *end;
    j_salta(c);
    if (c->p >= c->fin) return 0;
    *v = strtod(c->p, &end);
    if (end == c->p) return 0;
    c->p = end;
    return 1;
}
/* salta un valor entero (objeto, array, cadena, numero) sin interpretarlo */
static void j_salta_valor(jcur_t *c)
{
    int prof = 0;
    j_salta(c);
    if (c->p < c->fin && *c->p == '"') { char t[8]; j_cadena(c, t, sizeof t); return; }
    if (c->p < c->fin && (*c->p == '{' || *c->p == '[')) {
        do {
            if (c->p >= c->fin) return;
            if (*c->p == '{' || *c->p == '[') prof++;
            else if (*c->p == '}' || *c->p == ']') prof--;
            c->p++;
        } while (prof > 0);
        return;
    }
    while (c->p < c->fin && *c->p != ',' && *c->p != '}' && *c->p != ']') c->p++;
}
/* recorre las claves de un objeto llamando a cb(clave, cursor) */
typedef int (*j_cb)(const char *clave, jcur_t *c, void *ud);

static int j_objeto(jcur_t *c, j_cb cb, void *ud)
{
    char clave[48];
    if (!j_ver(c, '{')) return 0;
    j_salta(c);
    if (j_ver(c, '}')) return 1;
    for (;;) {
        if (!j_cadena(c, clave, sizeof clave)) return 0;
        if (!j_ver(c, ':')) return 0;
        if (cb && cb(clave, c, ud)) return 1;   /* el callback ya consumio */
        else j_salta_valor(c);
        if (j_ver(c, ',')) continue;
        if (j_ver(c, '}')) return 1;
        return 0;
    }
}

/* ---------------- estado del nivel cargado ---------------- */
int g_nivel_ancho = DEK_MAP_W;
int g_nivel_alto  = DEK_MAP_H;

void dek_nivel_limpia(void)
{
    g_nivel_ancho = DEK_MAP_W;
    g_nivel_alto  = DEK_MAP_H;
    int y, x;
    for (y = 0; y < DEK_MAP_H; y++)
        for (x = 0; x < DEK_MAP_W; x++) {
            g_mapa[y][x] = 0;
            g_piso[y][x] = 0;
            g_techo[y][x] = 0;
            g_mat_piso[y][x] = 0;
            g_mat_pared[y][x] = 3;
            g_mat_techo[y][x] = 0;
        }
    g_nivel_nobj = 0;
    g_nivel_nenem = 0;
    g_nivel_ntags = 0;
    g_nivel_spawn_x = 2.5; g_nivel_spawn_y = 2.5; g_nivel_spawn_dir = 0.0;
    g_nivel_meta = 4;
    /* Un nivel sin salida/llave/puerta declaradas NO las hereda: si no
       vienen en los datos, no existen (antes el motor se inventaba una
       puerta en la celda 13,22 y una llave, y el bot iba a por ellas). */
    g_nivel_salida_x = -1; g_nivel_salida_y = -1;
    g_nivel_llave_x = -1;  g_nivel_llave_y = -1;
    g_nivel_puerta_c = -1; g_nivel_puerta_f = -1;
    g_nivel_techo_base = 0;
    g_nivel_cielo[0] = 0;
    g_nivel_nombre[0] = 0;
}

/* RLE tipo "3a2b..": repite el caracter de material n veces.
   Acepta tambien "3:a2:b" — el separador ':' es OBLIGATORIO cuando el
   caracter es un digito (materiales 0..9), porque si no "50" + "1" se lee
   como 501 copias y el nivel entero se queda en la primera celda. */
static int lee_rle(const char *s, signed char *dst, int n, int escala)
{
    int i = 0;
    while (*s && i < n) {
        int rep = 0;
        while (*s >= '0' && *s <= '9') { rep = rep * 10 + (*s - '0'); s++; }
        if (*s == ':') s++;            /* separador opcional */
        if (!*s) break;
        if (rep < 1) rep = 1;
        while (rep-- && i < n) dst[i++] = (signed char)((*s - '0') * escala);
        s++;
    }
    return i;
}

/* Los datos de un nivel vienen fila a fila con SU ancho (24, 32, 48...), pero
   el mapa del motor es siempre DEK_MAP_W. Volcarlos linealmente desplazaba
   todas las filas a partir de la segunda: un nivel de 24 columnas metia sus
   filas 2..24 dentro de las filas 1..12 del mapa de 48, y el suelo y el techo
   salian con el material de otra celda (o con el de por defecto). */
static void vuelca_filas(signed char *dst_plano, int ancho_nivel)
{
    int y, x;
    signed char tmp[DEK_MAP_W * DEK_MAP_H];
    if (ancho_nivel <= 0 || ancho_nivel > DEK_MAP_W) ancho_nivel = DEK_MAP_W;
    for (y = 0; y < DEK_MAP_H * DEK_MAP_W; y++) tmp[y] = dst_plano[y];
    for (y = 0; y < DEK_MAP_H; y++)
        for (x = 0; x < DEK_MAP_W; x++) {
            int fi = y * ancho_nivel + x;      /* indice en el nivel */
            dst_plano[y * DEK_MAP_W + x] =
                (x < ancho_nivel) ? tmp[fi] : (signed char)0;
        }
}

static char jbuf[J_MAX];

/* el mapa actual viene de datos: dek_init no debe pisarlo */
extern int dek_nivel_marca_cargado(void);

int dek_nivel_carga(const char *ruta)
{
    FILE *f = fopen(ruta, "rb");
    size_t n;
    jcur_t c;
    int ok = 0;
    int ancho_nivel = DEK_MAP_W, alto_nivel = DEK_MAP_H;

    if (!f) return 0;
    n = fread(jbuf, 1, J_MAX - 1, f);
    fclose(f);
    jbuf[n] = 0;
    dek_nivel_limpia();
    dek_nivel_marca_cargado();

    c.p = jbuf; c.fin = jbuf + n;

    /* El ancho y el alto hacen falta ANTES de colocar muros y materiales:
       se buscan primero, sin consumir el buffer. */
    {
        const char *q = strstr(jbuf, "\"ancho\"");
        if (q) { q = strchr(q, ':'); if (q) ancho_nivel = (int)strtod(q + 1, 0); }
        q = strstr(jbuf, "\"alto\"");
        if (q) { q = strchr(q, ':'); if (q) { int a = (int)strtod(q + 1, 0);
                 if (a > 0 && a < DEK_MAP_H) alto_nivel = a; } }
        if (ancho_nivel <= 0 || ancho_nivel > DEK_MAP_W) ancho_nivel = DEK_MAP_W;
        if (alto_nivel  <= 0 || alto_nivel  > DEK_MAP_H) alto_nivel  = DEK_MAP_H;
        g_nivel_ancho = ancho_nivel;
        g_nivel_alto  = alto_nivel;
    }

    {
        char clave[48];
        (void)0;
        if (!j_ver(&c, '{')) return 0;
        for (;;) {
            if (!j_cadena(&c, clave, sizeof clave)) break;
            if (!j_ver(&c, ':')) break;

            if (!strcmp(clave, "formato")) {
                char v[24]; j_cadena(&c, v, sizeof v);
                if (strncmp(v, "dek-nivel/", 10)) { /* version futura: seguimos */ }
                ok = 1;
            } else if (!strcmp(clave, "nombre")) {
                j_cadena(&c, g_nivel_nombre, sizeof g_nivel_nombre);
            } else if (!strcmp(clave, "ancho")) {
                double v; j_num(&c, &v);
            } else if (!strcmp(clave, "alto")) {
                double v; j_num(&c, &v);
            } else if (!strcmp(clave, "cielo")) {
                j_cadena(&c, g_nivel_cielo, sizeof g_nivel_cielo);
            } else if (!strcmp(clave, "muros")) {
                char v[J_MAX / 2];
                if (j_cadena(&c, v, sizeof v)) {
                    int i;
                    /* Todo piedra por defecto: lo que queda fuera del nivel
                       declarado no es mundo abierto, es roca. Asi un mapa de
                       32x28 no tiene un vacio jugable de 48x48 alrededor. */
                    for (i = 0; i < DEK_MAP_W * DEK_MAP_H; i++)
                        g_mapa[i / DEK_MAP_W][i % DEK_MAP_W] = 1;
                    for (i = 0; v[i] && i < ancho_nivel * alto_nivel; i++)
                        g_mapa[i / ancho_nivel][i % ancho_nivel] =
                            (v[i] == '0') ? 0 : (signed char)(v[i] - '0');
                }
            } else if (!strcmp(clave, "piso")) {
                char v[J_MAX / 2];
                if (j_cadena(&c, v, sizeof v))
                    { lee_rle(v, &g_piso[0][0], ancho_nivel * alto_nivel, 1);
                      vuelca_filas(&g_piso[0][0], ancho_nivel); }
            } else if (!strcmp(clave, "techo")) {
                char v[J_MAX / 2];
                if (j_cadena(&c, v, sizeof v))
                    { lee_rle(v, &g_techo[0][0], ancho_nivel * alto_nivel, 1);
                      vuelca_filas(&g_techo[0][0], ancho_nivel); }
            } else if (!strcmp(clave, "mat_piso")) {
                char v[J_MAX / 2];
                if (j_cadena(&c, v, sizeof v))
                    { lee_rle(v, &g_mat_piso[0][0], ancho_nivel * alto_nivel, 1);
                      vuelca_filas(&g_mat_piso[0][0], ancho_nivel); }
            } else if (!strcmp(clave, "mat_techo")) {
                char v[J_MAX / 2];
                if (j_cadena(&c, v, sizeof v))
                    { lee_rle(v, &g_mat_techo[0][0], ancho_nivel * alto_nivel, 1);
                      vuelca_filas(&g_mat_techo[0][0], ancho_nivel); }
            } else if (!strcmp(clave, "mat_pared")) {
                char v[J_MAX / 2];
                if (j_cadena(&c, v, sizeof v))
                    { lee_rle(v, &g_mat_pared[0][0], ancho_nivel * alto_nivel, 1);
                      vuelca_filas(&g_mat_pared[0][0], ancho_nivel); }
            } else if (!strcmp(clave, "spawn")) {
                double a, b, d = 0;
                j_ver(&c, '[');
                j_num(&c, &a);
                if (j_ver(&c, ',')) j_num(&c, &b);
                if (j_ver(&c, ',')) j_num(&c, &d);
                j_ver(&c, ']');
                g_nivel_spawn_x = a; g_nivel_spawn_y = b; g_nivel_spawn_dir = d;
            } else if (!strcmp(clave, "meta")) {
                double v; j_num(&c, &v); g_nivel_meta = (int)v;
            } else if (!strcmp(clave, "salida")) {
                double a = 21.5, b = 21.5;
                j_ver(&c, '[');
                j_num(&c, &a);
                if (j_ver(&c, ',')) j_num(&c, &b);
                j_ver(&c, ']');
                g_nivel_salida_x = a; g_nivel_salida_y = b;
            } else if (!strcmp(clave, "llave")) {
                double a = 20.5, b = 2.5;
                j_ver(&c, '[');
                j_num(&c, &a);
                if (j_ver(&c, ',')) j_num(&c, &b);
                j_ver(&c, ']');
                g_nivel_llave_x = a; g_nivel_llave_y = b;
            } else if (!strcmp(clave, "puerta")) {
                double a = 13, b = 22;
                j_ver(&c, '[');
                j_num(&c, &a);
                if (j_ver(&c, ',')) j_num(&c, &b);
                j_ver(&c, ']');
                g_nivel_puerta_c = (int)a; g_nivel_puerta_f = (int)b;
            } else if (!strcmp(clave, "objetos")) {
                /* [ {..}, {..} ]  o  []  (un editor puede dejarlo vacio) */
                if (j_ver(&c, '[')) {
                    if (j_ver(&c, ']')) {          /* lista vacia: nada que leer */
                        if (j_ver(&c, ',')) continue;
                        j_ver(&c, '}');
                        break;
                    }
                    for (;;) {
                        char nom[24] = "", tx[24] = "";
                        double x = 0, y = 0, alto = 1, radio = 0.3;
                        int bloquea = 0;
                        if (!j_ver(&c, '{')) break;
                        for (;;) {
                            char k2[32];
                            if (!j_cadena(&c, k2, sizeof k2)) break;
                            if (!j_ver(&c, ':')) break;
                            if (!strcmp(k2, "nombre")) j_cadena(&c, nom, sizeof nom);
                            else if (!strcmp(k2, "textura")) j_cadena(&c, tx, sizeof tx);
                            else if (!strcmp(k2, "x")) j_num(&c, &x);
                            else if (!strcmp(k2, "y")) j_num(&c, &y);
                            else if (!strcmp(k2, "alto")) {
                                double v; j_num(&c, &v); alto = v;
                            } else if (!strcmp(k2, "radio")) j_num(&c, &radio);
                            else if (!strcmp(k2, "bloquea")) {
                                j_salta(&c);
                                bloquea = (c.p < c.fin && *c.p == 't');
                                j_salta_valor(&c);
                            } else j_salta_valor(&c);
                            if (j_ver(&c, ',')) continue;
                            if (j_ver(&c, '}')) break;
                            break;
                        }
                        if (g_nivel_nobj < DEK_MAX_OBJ) {
                            dek_obj_t *o = &g_nivel_obj[g_nivel_nobj++];
                            strncpy(o->nombre, nom, sizeof o->nombre - 1);
                            strncpy(o->textura, tx, sizeof o->textura - 1);
                            o->x = x; o->y = y; o->alto = alto;
                            o->radio = radio; o->bloquea = bloquea;
                        }
                        if (j_ver(&c, ',')) continue;
                        j_ver(&c, ']');
                        break;
                    }
                }
            } else if (!strcmp(clave, "enemigos")) {
                if (j_ver(&c, '[')) {
                    if (j_ver(&c, ']')) {          /* lista vacia: no abortar */
                        if (j_ver(&c, ',')) continue;
                        j_ver(&c, '}');
                        break;
                    }
                    for (;;) {
                        double x = 0, y = 0, tipo = 0;
                        if (!j_ver(&c, '{')) break;
                        for (;;) {
                            char k2[32];
                            if (!j_cadena(&c, k2, sizeof k2)) break;
                            if (!j_ver(&c, ':')) break;
                            if (!strcmp(k2, "x")) j_num(&c, &x);
                            else if (!strcmp(k2, "y")) j_num(&c, &y);
                            else if (!strcmp(k2, "tipo")) j_num(&c, &tipo);
                            else j_salta_valor(&c);
                            if (j_ver(&c, ',')) continue;
                            if (j_ver(&c, '}')) break;
                            break;
                        }
                        if (g_nivel_nenem < DEK_MAX_ENEM) {
                            g_nivel_enem[g_nivel_nenem].x = x;
                            g_nivel_enem[g_nivel_nenem].y = y;
                            g_nivel_enem[g_nivel_nenem].tipo = (int)tipo;
                            g_nivel_nenem++;
                        }
                        if (j_ver(&c, ',')) continue;
                        j_ver(&c, ']');
                        break;
                    }
                }
            } else if (!strcmp(clave, "inventario")) {
                j_salta_valor(&c);
            } else {
                j_salta_valor(&c);
            }
            if (j_ver(&c, ',')) continue;
            j_ver(&c, '}');
            break;
        }
    }
    return ok;
}
