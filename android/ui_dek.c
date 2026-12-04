/* SPDX-License-Identifier: Apache-2.0 */
/* ============================================================
   DEK — pantallas de la aplicación: MENU, JUEGO y EDITOR.

   Esto NO es el motor. El motor pinta un mundo y punto; aquí se decide
   qué hay en pantalla y qué hacen los dedos:

     MENU    elegir juego, nivel, o entrar al editor
     JUEGO   el mundo con el juego clasico o con The Backrooms
     EDITOR  el mundo en 3D con barra de herramientas: pintar paredes,
             suelo y techo CON SU MATERIAL, poner spawn, salida y objetos
             donde miras, y COMPILAR (escribir el .json que come el motor).

   Todo se dibuja con los pinceles del motor (dek_rect, dek_texto,
   dek_barra, dek_color). Es justo lo que se separó en la 8.4.2: si el
   motor tuviera el HUD dentro, aquí no habría nada que construir.
   ============================================================ */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "dek.h"
#include "dek_reglas.h"

const dek_reglas_t *juego_clasico(void);
const dek_reglas_t *juego_backrooms(void);

#ifndef DEK_RUTA_SALIDA
#define DEK_RUTA_SALIDA "."
#endif

enum { PANT_MENU, PANT_JUEGO, PANT_EDITOR };

static int  g_pantalla = PANT_MENU;
static int  g_quiere_salir;
static int  g_sel_juego;            /* 0 = clasico, 1 = backrooms */
static char g_aviso[72];
static double g_aviso_t;

/* ---------------- editor ---------------- */
enum { H_PARED, H_BORRAR, H_SUELO, H_TECHO, H_MAT_PISO, H_MAT_TECHO,
       H_SPAWN, H_SALIDA, H_OBJETO, H_COMPILA };
static int g_herr = H_PARED;
static int g_mat = 1;

static const char *g_mat_nom[10] = {
    "SIN", "AMARILLO", "MOQUETA", "PLACAS", "LADRILLO",
    "METAL", "PANEL", "AZUL", "ROJO", "PUERTA"
};

typedef struct { int x, y, w, h; const char *txt; } boton_t;

void ui_aviso_pon(const char *t, double seg)
{
    snprintf(g_aviso, sizeof g_aviso, "%s", t);
    g_aviso_t = seg;
}
void ui_avanza(double dt) { if (g_aviso_t > 0.0) g_aviso_t -= dt; }
const char *ui_aviso(void) { return g_aviso_t > 0.0 ? g_aviso : ""; }
int   ui_pantalla(void)    { return g_pantalla; }
int   ui_juego_activo(void) { return g_pantalla == PANT_JUEGO; }
int   ui_quiere_salir(void) { return g_quiere_salir; }

/* ============================================================
   MENU
   ============================================================ */
static const boton_t g_bot_menu[] = {
    {  14,  64, 140, 17, "JUGAR CLASICO"     },
    {  14,  86, 140, 17, "JUGAR BACKROOMS"   },
    {  14, 108, 140, 17, "EDITOR DE NIVELES" },
    { 166,  64, 140, 17, "NIVEL BACKROOMS"   },
    { 166,  86, 140, 17, "COMPILAR NIVEL"    },
    { 166, 108, 140, 17, "SALIR"             }
};
#define N_BOT_MENU ((int)(sizeof g_bot_menu / sizeof g_bot_menu[0]))
static int g_hover = -1;

static int en_boton(const boton_t *b, int mx, int my)
{
    return mx >= b->x && mx < b->x + b->w && my >= b->y && my < b->y + b->h;
}

static void dibuja_menu(void)
{
    int i;
    char t[64];
    dek_rect(0, 0, DEK_HUD_W, DEK_HUD_H, dek_color(DEK_OSCURO, 2));
    dek_rect(0, 0, DEK_HUD_W, 1, dek_color(DEK_TURQUESA, 18));

    dek_texto(126, 14, "DEK", dek_color(DEK_AMBAR, 30), 4);
    dek_texto(64, 44, "MOTOR DE JUEGO LIBRE  -  EL JUEGO ES OTRO", dek_color(DEK_GRIS, 18), 1);
    dek_rect(14, 56, 292, 1, dek_color(DEK_GRIS, 12));

    for (i = 0; i < N_BOT_MENU; i++) {
        const boton_t *b = &g_bot_menu[i];
        int sel = (g_hover == i);
        dek_rect(b->x, b->y, b->w, b->h, sel ? dek_color(DEK_AMBAR, 8) : dek_color(DEK_OSCURO, 14));
        dek_rect(b->x, b->y, b->w, 1, dek_color(DEK_GRIS, sel ? 30 : 8));
        dek_texto(b->x + 6, b->y + 6, b->txt, sel ? dek_color(DEK_AMBAR, 31) : dek_color(DEK_GRIS, 24), 1);
    }

    snprintf(t, sizeof t, "JUEGO: %s", g_sel_juego ? "THE BACKROOMS" : "CLASICO");
    dek_texto(14, 136, t, dek_color(DEK_TURQUESA, 26), 1);
    if (ui_aviso()[0]) dek_texto(14, 148, ui_aviso(), dek_color(DEK_AMBAR, 30), 1);
    else               dek_texto(14, 148, "TOCA UN BOTON", dek_color(DEK_GRIS, 14), 1);

    dek_texto(14, 178, "DEK 8.5  -  MENU Y EDITOR HECHOS CON LOS PINCELES DEL MOTOR",
              dek_color(DEK_GRIS, 9), 1);
}

/* ============================================================
   EDITOR
   ============================================================ */
static const boton_t g_bot_herr[] = {
    {   3, 184,  31, 13, "PARED" },
    {  35, 184,  31, 13, "BORRA" },
    {  67, 184,  31, 13, "SUELO" },
    {  99, 184,  31, 13, "TECHO" },
    { 131, 184,  31, 13, "MAT P" },
    { 163, 184,  31, 13, "MAT T" },
    { 195, 184,  31, 13, "SPAWN" },
    { 227, 184,  31, 13, "SALIDA" },
    { 259, 184,  29, 13, "OBJ"   },
    { 289, 184,  28, 13, "COMP"  }
};
#define N_BOT_HERR ((int)(sizeof g_bot_herr / sizeof g_bot_herr[0]))
#define MAT_Y 168
static int mat_x(int i) { return 3 + i * 34; }

static void editor_aplica(int cx, int cy)
{
    char t[64];
    if (cx < 0 || cy < 0 || cx >= dek_mapa_ancho() || cy >= dek_mapa_alto()) return;
    switch (g_herr) {
    case H_PARED:
        dek_celda_pon(cx, cy, 1);
        dek_material_pared_pon(cx, cy, g_mat);
        break;
    case H_BORRAR:
        dek_celda_pon(cx, cy, 0);
        break;
    case H_SUELO:
        dek_celda_pon(cx, cy, 0);
        dek_material_piso_pon(cx, cy, g_mat);
        break;
    case H_TECHO:
        dek_material_techo_pon(cx, cy, g_mat);
        break;
    case H_MAT_PISO:
        dek_material_piso_pon(cx, cy, g_mat);
        break;
    case H_MAT_TECHO:
        dek_material_techo_pon(cx, cy, g_mat);
        break;
    case H_SPAWN:
        dek_spawn_pon(cx + 0.5, cy + 0.5, dek_player()->dir);
        ui_aviso_pon("SPAWN PUESTO", 2.0);
        break;
    case H_SALIDA:
        dek_salida_pon(cx + 0.5, cy + 0.5);
        ui_aviso_pon("SALIDA PUESTA", 2.0);
        break;
    case H_OBJETO:
        if (dek_nivel_obj_pon("pilar", cx + 0.5, cy + 0.5, 1.8, 0.3, 0))
            ui_aviso_pon("OBJETO PUESTO", 2.0);
        else
            ui_aviso_pon("SIN SITIO PARA MAS OBJETOS", 2.0);
        break;
    default: break;
    }
    snprintf(t, sizeof t, "CELDA %d,%d", cx, cy);
    if (g_herr != H_SPAWN && g_herr != H_SALIDA && g_herr != H_OBJETO) ui_aviso_pon(t, 1.5);
}

static void editor_compila(void)
{
    char ruta[220], m[80];
    snprintf(ruta, sizeof ruta, "%s/nivel-editado.json", DEK_RUTA_SALIDA);
    if (dek_nivel_exporta(ruta)) {
        snprintf(m, sizeof m, "COMPILADO: %s", ruta);
        ui_aviso_pon(m, 3.5);
    } else {
        ui_aviso_pon("NO PUDE ESCRIBIR EL NIVEL", 3.0);
    }
}

static void dibuja_editor(void)
{
    char t[80];
    int i;

    dek_panel(166, 34, dek_color(DEK_OSCURO, 6));
    dek_rect(0, 166, DEK_HUD_W, 1, dek_color(DEK_GRIS, 16));

    for (i = 0; i < N_BOT_HERR; i++) {
        const boton_t *b = &g_bot_herr[i];
        int sel = (g_herr == i);
        dek_rect(b->x, b->y, b->w, b->h, sel ? dek_color(DEK_TURQUESA, 8) : dek_color(DEK_OSCURO, 15));
        dek_texto(b->x + 3, b->y + 4, b->txt, sel ? dek_color(DEK_TURQUESA, 31) : dek_color(DEK_GRIS, 22), 1);
    }

    /* paleta: el color REAL de cada material, sacado de la rampa del motor */
    for (i = 1; i <= 9; i++) {
        int x = mat_x(i - 1);
        dek_rect(x, MAT_Y, 30, 14, (unsigned char)(dek_ramp_de_material(i) + 18));
        if (i == g_mat) {
            dek_rect(x, MAT_Y, 30, 1, dek_color(DEK_GRIS, 31));
            dek_rect(x, MAT_Y + 13, 30, 1, dek_color(DEK_GRIS, 31));
        }
        snprintf(t, sizeof t, "%d", i);
        dek_texto(x + 12, MAT_Y + 5, t, dek_color(DEK_OSCURO, 3), 1);
    }
    snprintf(t, sizeof t, "%s", g_mat_nom[(g_mat >= 0 && g_mat <= 9) ? g_mat : 0]);
    dek_texto(3, 158, t, dek_color(DEK_GRIS, 26), 1);

    /* donde estas mirando: es donde se va a pintar */
    {
        int cx = 0, cy = 0;
        if (dek_celda_mirada(&cx, &cy)) {
            snprintf(t, sizeof t, "MIRANDO %d,%d", cx, cy);
            dek_texto(210, 158, t, dek_color(DEK_AMBAR, 28), 1);
        } else {
            dek_texto(210, 158, "MIRA A UNA PARED", dek_color(DEK_GRIS, 16), 1);
        }
    }
    if (ui_aviso()[0])
        dek_texto(3, 150, ui_aviso(), dek_color(DEK_TURQUESA, 30), 1);
}

/* ============================================================
   PULSACIONES (ya en coordenadas de la rejilla 320x200)
   ============================================================ */
static void menu_pulsa(int mx, int my)
{
    int i;
    for (i = 0; i < N_BOT_MENU; i++)
        if (en_boton(&g_bot_menu[i], mx, my)) {
            switch (i) {
            case 0:
                g_sel_juego = 0;
                dek_reglas_engancha(juego_clasico());
                dek_nivel_olvida();
                dek_init();
                dek_mira(1);
                g_pantalla = PANT_JUEGO;
                ui_aviso_pon("CLASICO", 1.5);
                break;
            case 1:
                g_sel_juego = 1;
                dek_reglas_engancha(juego_backrooms());
                dek_nivel_olvida();
                dek_init();
                dek_mira(1);
                g_pantalla = PANT_JUEGO;
                ui_aviso_pon("THE BACKROOMS", 1.5);
                break;
            case 2:
                dek_reglas_engancha(NULL);
                dek_nivel_olvida();
                dek_init();
                dek_mira(1);
                g_herr = H_PARED;
                g_pantalla = PANT_EDITOR;
                ui_aviso_pon("EDITOR: PINTA LO QUE MIRAS", 3.0);
                break;
            case 3:
                ui_aviso_pon("EL JUEGO LLEVA SUS NIVELES", 2.0);
                break;
            case 4:
                editor_compila();
                break;
            default:
                g_quiere_salir = 1;      /* el glue llama a ANativeActivity_finish */
            }
            return;
        }
}

static void editor_pulsa(int mx, int my)
{
    int i;
    for (i = 0; i < N_BOT_HERR; i++)
        if (en_boton(&g_bot_herr[i], mx, my)) {
            if (i == H_COMPILA) { editor_compila(); return; }
            g_herr = i;
            return;
        }
    if (my >= MAT_Y && my < MAT_Y + 14) {
        for (i = 0; i < 9; i++) {
            int x = mat_x(i);
            if (mx >= x && mx < x + 30) { g_mat = i + 1; return; }
        }
    }
    /* fuera de la barra: editar la celda que se mira */
    {
        int cx = 0, cy = 0;
        if (dek_celda_mirada(&cx, &cy)) editor_aplica(cx, cy);
        else ui_aviso_pon("NADA QUE PINTAR AHI", 1.5);
    }
}

/* llamada desde el glue de Android; mx,my ya en rejilla 320x200 */
void ui_pulsa(int mx, int my, int tipo)
{
    if (tipo == 0) {                 /* toque */
        if (g_pantalla == PANT_MENU) menu_pulsa(mx, my);
        else if (g_pantalla == PANT_EDITOR) editor_pulsa(mx, my);
        return;
    }
    if (tipo == 1) {                 /* arrastre: en el editor pinta en serie */
        if (g_pantalla == PANT_EDITOR) {
            int cx = 0, cy = 0;
            if (dek_celda_mirada(&cx, &cy)) editor_aplica(cx, cy);
        }
    }
    if (tipo == 3) {                 /* mantener pulsado: vuelta al menu */
        dek_reglas_engancha(NULL);
        dek_nivel_olvida();
        dek_init();
        dek_mira(1);
        g_pantalla = PANT_MENU;
        ui_aviso_pon("MENU", 1.5);
    }
}

/* Capa encima del mundo: la llama el motor al final de dek_render(). Si la
   pantalla ocupa todo, se limpia antes para que el mundo no se vea detras. */
void dek_capa_ui(void)
{
    if (g_pantalla == PANT_MENU)   { dek_limpia(dek_color(DEK_OSCURO, 2)); dibuja_menu(); }
    if (g_pantalla == PANT_EDITOR) dibuja_editor();
}

void ui_hover(int mx, int my)
{
    int i;
    g_hover = -1;
    if (g_pantalla != PANT_MENU) return;
    for (i = 0; i < N_BOT_MENU; i++)
        if (en_boton(&g_bot_menu[i], mx, my)) g_hover = i;
}
