/* SPDX-License-Identifier: Apache-2.0 */
/* ============================================================
   DEK — maquina virtual de DekScript
   Pila de valores, corrutinas para ~Pause (sin hilos: un solo hilo real
   y una lista de despertares) y presupuesto de tiempo por frame.
   Cada manejador !On corre en su propia corrutina: si hace ~Pause, se
   suspende y el frame sigue. Si el presupuesto se agota, las corrutinas
   que quedan esperan al frame siguiente (se ve un aviso, no se congela).
   ============================================================ */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "dek_script.h"
#include "dek.h"
#include "dek_audio.h"

#define VM_MAXCORR  64
#define VM_PILA     64
#define VM_PRESUP   1.0      /* ms por frame */


/* estas son las mismas constantes op_t de dek_script.c */
enum {
    VOP_FIN = 0, VOP_NUM, VOP_STR, VOP_SYM, VOP_NONE, VOP_TRUE, VOP_FALSE,
    VOP_CARGA, VOP_GUARDA, VOP_CAMPOS, VOP_CAMPO, VOP_INDEXA,
    VOP_SUMA, VOP_RESTA, VOP_MULT, VOP_DIV, VOP_MOD, VOP_NEG, VOP_NO,
    VOP_IG, VOP_DIST, VOP_MEN, VOP_MAY, VOP_MENIG, VOP_MAYIG,
    VOP_Y, VOP_O, VOP_SALTA, VOP_SALTA_NO, VOP_LLAMA, VOP_NATIVA,
    VOP_EMITE, VOP_DEVUELVE, VOP_PAUSA, VOP_FIN_EVENTO,
    VOP_CREA_LISTA, VOP_ANADE, VOP_CREA_DIC, VOP_PONE
};

typedef struct {
    int    usado;
    int    pc;
    int    espera;         /* frames de espera restantes (cuenta atras) */
    double t_espera;       /* segundos que faltan */
    int    pila_top;
    val_t  pila[VM_PILA];
    int    ret_pc;         /* direccion de vuelta si esta en una llamada */
} corr_t;

static corr_t  g_c[VM_MAXCORR];
static int     g_nc;
static double  g_dt;
static double  g_ms_frame;
static int     g_rt_err;
static char    g_rt_msg[160];
static double  g_tiempo;

/* variables globales del script (las de ambito de componente) */
#define VM_MAXVAR 128
static char  g_var_nom[VM_MAXVAR][DS_SIMLEN];
static val_t g_var_val[VM_MAXVAR];
static int   g_nvar;

static val_t *var_slot(int sym)
{
    const char *n = ds_simbolo_nombre(sym);
    int i;
    for (i = 0; i < g_nvar; i++) if (!strcmp(g_var_nom[i], n)) return &g_var_val[i];
    if (g_nvar >= VM_MAXVAR) return &g_var_val[0];
    strncpy(g_var_nom[g_nvar], n, DS_SIMLEN - 1);
    g_var_val[g_nvar].t = VT_NONE;
    g_var_val[g_nvar].n = 0;
    g_var_val[g_nvar].s = 0;
    return &g_var_val[g_nvar++];
}

static double a_num(val_t v)
{
    switch (v.t) {
    case VT_NUM: case VT_BOOL: case VT_SYM: return v.n;
    default: return 0.0;
    }
}
static int a_bool(val_t v)
{
    switch (v.t) {
    case VT_BOOL: case VT_NUM: return v.n != 0.0;
    case VT_SYM: return v.n != 0.0;
    case VT_STR: return v.s && v.s[0];
    default: return 0;
    }
}

static void rt_error(const char *m)
{
    if (g_rt_err < 40) {
        snprintf(g_rt_msg, sizeof g_rt_msg, "%s", m);
        g_rt_err++;
    }
}

/* ---------------- nativas del motor ---------------- */
static val_t nativa(int id, val_t *a, int n)
{
    (void)n;
    switch (id) {
    case 0:  /* audio::play */
        dek_audio_play(0, 0.8);
        return (val_t){ VT_NONE, 0, 0 };
    case 1:  /* ui::mensaje */
        if (n > 0 && a[0].s) dek_mensaje(a[0].s);
        return (val_t){ VT_NONE, 0, 0 };
    case 2:  /* ui::notificar */
        if (n > 0 && a[0].s) dek_mensaje(a[0].s);
        return (val_t){ VT_NONE, 0, 0 };
    case 3:  /* ui::barra */
        return (val_t){ VT_NUM, 0, 0 };
    case 4:  /* motor::rayo -> entidad? (no hay entidades aun: none) */
        return (val_t){ VT_NONE, 0, 0 };
    case 5:  /* motor::distancia */
        if (n >= 4) return (val_t){ VT_NUM, sqrt(pow(a[2].n - a[0].n, 2) + pow(a[3].n - a[1].n, 2)), 0 };
        return (val_t){ VT_NUM, 0, 0 };
    case 6:  /* motor::altura */
        if (n >= 2) return (val_t){ VT_NUM, dek_altura_suelo(a[0].n, a[1].n), 0 };
        return (val_t){ VT_NUM, 0, 0 };
    case 7:  /* motor::es_solido */
        if (n >= 2) return (val_t){ VT_BOOL, dek_solido((int)a[0].n, (int)a[1].n), 0 };
        return (val_t){ VT_BOOL, 0, 0 };
    case 8:  /* juego::suma_puntos */
        if (n >= 1) dek_suma_puntos((int)a[0].n);
        return (val_t){ VT_NONE, 0, 0 };
    case 9:  /* juego::puntos */
        return (val_t){ VT_NUM, (double)dek_puntos(), 0 };
    case 10: /* juego::tiempo */
        return (val_t){ VT_NUM, g_tiempo, 0 };
    case 11: /* juego::nivel */
        return (val_t){ VT_NUM, (double)dek_nivel(), 0 };
    case 12: /* juego::cambiar_nivel */
        return (val_t){ VT_NONE, 0, 0 };
    case 13: /* entidad::vida */
        return (val_t){ VT_NUM, (double)dek_vidas(), 0 };
    case 14: /* entidad::pon_vida */
        if (n >= 1) dek_pon_vida((int)a[0].n);
        return (val_t){ VT_NONE, 0, 0 };
    case 15: /* entidad::mover */
        return (val_t){ VT_NONE, 0, 0 };
    case 16: /* entidad::matar */
        return (val_t){ VT_NONE, 0, 0 };
    case 17: /* entidad::crear */
        return (val_t){ VT_NONE, 0, 0 };
    case 18: /* entrada::pulsado */
        return (val_t){ VT_BOOL, dek_tecla_pulsada(), 0 };
    case 19: /* entrada::mantenido */
        return (val_t){ VT_BOOL, dek_tecla_pulsada(), 0 };
    case 20: /* texto::numero */
        if (n >= 1) return (val_t){ VT_NUM, a[0].n, 0 };
        return (val_t){ VT_NUM, 0, 0 };
    case 21: /* texto::une */
        return (val_t){ VT_STR, 0, (char *)"?" };
    case 22: /* matematica::seno */
        if (n >= 1) return (val_t){ VT_NUM, sin(a[0].n), 0 };
        return (val_t){ VT_NUM, 0, 0 };
    case 23: /* matematica::coseno */
        if (n >= 1) return (val_t){ VT_NUM, cos(a[0].n), 0 };
        return (val_t){ VT_NUM, 0, 0 };
    case 24: /* matematica::raiz */
        if (n >= 1) return (val_t){ VT_NUM, sqrt(a[0].n < 0 ? 0 : a[0].n), 0 };
        return (val_t){ VT_NUM, 0, 0 };
    case 25: /* matematica::aleatorio */
        return (val_t){ VT_NUM, (double)(rand() % 1000) / 1000.0, 0 };
    case 26: /* matematica::abs */
        if (n >= 1) return (val_t){ VT_NUM, fabs(a[0].n), 0 };
        return (val_t){ VT_NUM, 0, 0 };
    default:
        return (val_t){ VT_NONE, 0, 0 };
    }
}

/* ---------------- corrutinas ---------------- */
static corr_t *nueva_corr(void)
{
    int i;
    for (i = 0; i < VM_MAXCORR; i++) if (!g_c[i].usado) {
        g_c[i].usado = 1; g_c[i].pc = 0; g_c[i].espera = 0;
        g_c[i].t_espera = 0; g_c[i].pila_top = 0; g_c[i].ret_pc = -1;
        if (i >= g_nc) g_nc = i + 1;
        return &g_c[i];
    }
    rt_error("demasiadas corrutinas: un !On se ha descartado");
    return 0;
}

static void libera_corr(corr_t *c)
{
    if (!c) return;
    c->usado = 0;
    while (g_nc > 0 && !g_c[g_nc - 1].usado) g_nc--;
}

static void empuja(corr_t *c, val_t v)
{
    if (c->pila_top >= VM_PILA) { rt_error("pila de la corrutina desbordada"); return; }
    c->pila[c->pila_top++] = v;
}
static val_t saca(corr_t *c)
{
    if (c->pila_top <= 0) { rt_error("pila vacia"); return (val_t){ VT_NONE, 0, 0 }; }
    return c->pila[--c->pila_top];
}

/* ejecuta una corrutina hasta que termina, se suspende o se acaba el
   presupuesto. Devuelve 1 si sigue viva. */
static int ejecuta(corr_t *c, vin_t *code, int ncode, double *restante)
{
    int pasos = 0;
    while (c->pc >= 0 && c->pc < ncode) {
        vin_t *in = &code[c->pc];
        val_t a, b, r;
        r.t = VT_NONE; r.n = 0; r.s = 0;

        if ((++pasos & 63) == 0) {
            if (*restante <= 0.0) return 1;     /* se queda para el proximo frame */
            *restante -= 0.02;
        }
        c->pc++;
        switch (in->op) {
        case VOP_NUM: { extern double ds_knum(int);
                        a = (val_t){ VT_NUM, ds_knum(in->a), 0 }; empuja(c, a); break; }
        case VOP_STR: empuja(c, (val_t){ VT_STR, in->a, (char *)ds_simbolo_nombre(in->a) }); break;
        case VOP_SYM: empuja(c, (val_t){ VT_SYM, (double)in->a, 0 }); break;
        case VOP_NONE: empuja(c, (val_t){ VT_NONE, 0, 0 }); break;
        case VOP_TRUE: empuja(c, (val_t){ VT_BOOL, 1, 0 }); break;
        case VOP_FALSE: empuja(c, (val_t){ VT_BOOL, 0, 0 }); break;

        case VOP_CARGA:
            if (in->b == 1) { empuja(c, (val_t){ VT_NONE, 0, 0 }); break; }   /* param del receptor */
            empuja(c, *var_slot(in->a));
            break;
        case VOP_GUARDA: {
            val_t v = saca(c);
            *var_slot(in->a) = v;      /* el destino viaja en 'a' */
            break;
        }
        case VOP_CAMPO: {
            val_t o = saca(c);
            /* campos: x, y, z, vida, abierta... se resuelven como variables
               con nombre "campo" si no hay objeto */
            const char *cn = ds_simbolo_nombre(in->a);
            if (o.t == VT_NONE) {
                if (in->b == 1) { empuja(c, (val_t){ VT_NONE, 0, 0 }); break; }
                empuja(c, *var_slot(in->a));
            } else {
                empuja(c, (val_t){ VT_NUM, o.n, 0 });
            }
            (void)cn;
            break;
        }
        case VOP_INDEXA: {
            saca(c);            /* indice */
            a = saca(c);        /* coleccion */
            empuja(c, (val_t){ VT_NONE, a.n, 0 });
            break;
        }

        case VOP_SUMA: {
            b = saca(c); a = saca(c);
            if (a.t == VT_SYM) a = (val_t){ VT_NUM, a.n, 0 };
            if (b.t == VT_SYM) b = (val_t){ VT_NUM, b.n, 0 };
            empuja(c, (val_t){ VT_NUM, a_num(a) + a_num(b), 0 });
            break;
        }
        case VOP_RESTA: b = saca(c); a = saca(c); empuja(c, (val_t){ VT_NUM, a_num(a) - a_num(b), 0 }); break;
        case VOP_MULT:  b = saca(c); a = saca(c); empuja(c, (val_t){ VT_NUM, a_num(a) * a_num(b), 0 }); break;
        case VOP_DIV:   b = saca(c); a = saca(c);
                        empuja(c, (val_t){ VT_NUM, a_num(b) == 0 ? 0 : a_num(a) / a_num(b), 0 }); break;
        case VOP_NEG:   a = saca(c); empuja(c, (val_t){ VT_NUM, -a_num(a), 0 }); break;
        case VOP_NO:    a = saca(c); empuja(c, (val_t){ VT_BOOL, !a_bool(a), 0 }); break;

        case VOP_IG:    b = saca(c); a = saca(c);
                        if (a.t == VT_STR || b.t == VT_STR)
                            empuja(c, (val_t){ VT_BOOL, a.s && b.s && !strcmp(a.s, b.s), 0 });
                        else empuja(c, (val_t){ VT_BOOL, a_num(a) == a_num(b), 0 });
                        break;
        case VOP_DIST:  b = saca(c); a = saca(c);
                        if (a.t == VT_STR || b.t == VT_STR)
                            empuja(c, (val_t){ VT_BOOL, !(a.s && b.s && !strcmp(a.s, b.s)), 0 });
                        else empuja(c, (val_t){ VT_BOOL, a_num(a) != a_num(b), 0 });
                        break;
        case VOP_MEN:   b = saca(c); a = saca(c); empuja(c, (val_t){ VT_BOOL, a_num(a) <  a_num(b), 0 }); break;
        case VOP_MAY:   b = saca(c); a = saca(c); empuja(c, (val_t){ VT_BOOL, a_num(a) >  a_num(b), 0 }); break;
        case VOP_MENIG: b = saca(c); a = saca(c); empuja(c, (val_t){ VT_BOOL, a_num(a) <= a_num(b), 0 }); break;
        case VOP_MAYIG: b = saca(c); a = saca(c); empuja(c, (val_t){ VT_BOOL, a_num(a) >= a_num(b), 0 }); break;
        case VOP_Y:     b = saca(c); a = saca(c); empuja(c, (val_t){ VT_BOOL, a_bool(a) && a_bool(b), 0 }); break;
        case VOP_O:     b = saca(c); a = saca(c); empuja(c, (val_t){ VT_BOOL, a_bool(a) || a_bool(b), 0 }); break;

        case VOP_SALTA:     c->pc = in->a; break;
        case VOP_SALTA_NO:  a = saca(c); if (!a_bool(a)) c->pc = in->a; break;

        case VOP_NATIVA: {
            val_t args[8];
            int k, n = in->b;
            for (k = n - 1; k >= 0; k--) args[k] = saca(c);
            empuja(c, nativa(in->a, args, n));
            break;
        }
        case VOP_LLAMA: {
            int npar = 0;
            int ini = ds_busca_fn(ds_simbolo_nombre(in->a), &npar);
            int k;
            for (k = 0; k < in->b; k++) saca(c);   /* argumentos: v1 sin ambito */
            if (ini < 0) { rt_error("funcion no encontrada"); empuja(c, (val_t){ VT_NONE, 0, 0 }); break; }
            c->ret_pc = c->pc;
            c->pc = ini;
            break;
        }
        case VOP_DEVUELVE: {
            val_t v = saca(c);
            if (c->ret_pc >= 0) { c->pc = c->ret_pc; c->ret_pc = -1; empuja(c, v); }
            else { libera_corr(c); return 0; }
            break;
        }
        case VOP_EMITE: {
            val_t args[8];
            int k, n = in->b;
            const char *ev = ds_simbolo_nombre(in->a);
            for (k = n - 1; k >= 0; k--) args[k] = saca(c);
            ds_emite(ev, n, args);
            break;
        }
        case VOP_PAUSA:
            a = saca(c);
            c->t_espera = a_num(a);
            return 1;
        case VOP_FIN_EVENTO:
            libera_corr(c);
            return 0;
        case VOP_FIN:
            libera_corr(c);
            return 0;
        default:
            rt_error("opcode desconocido");
            libera_corr(c);
            return 0;
        }
        (void)r;
    }
    libera_corr(c);
    return 0;
}

/* ---------------- API ---------------- */
void ds_ini(void)
{
    int i;
    g_nc = 0; g_nvar = 0; g_tiempo = 0; g_rt_err = 0;
    for (i = 0; i < VM_MAXCORR; i++) g_c[i].usado = 0;
    srand(12345);   /* semilla fija: la simulacion es reproducible */
}

void ds_frame(double dt)
{
    vin_t *code = ds_codigo();
    int ncode = ds_ncodigo();
    double restante = VM_PRESUP;
    int i;
    clock_t t0 = clock();

    g_dt = dt;
    g_tiempo += dt;
    if (!code) return;

    for (i = 0; i < g_nc; i++) {
        corr_t *c = &g_c[i];
        if (!c->usado) continue;
        if (c->t_espera > 0.0) {
            c->t_espera -= dt;
            if (c->t_espera > 0.0) continue;
            c->t_espera = 0.0;
        }
        ejecuta(c, code, ncode, &restante);
        if (restante <= 0.0) break;
    }
    g_ms_frame = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
}

int ds_emite(const char *evento, int nargs, const val_t *args)
{
    int i, disparos = 0;
    for (i = 0; i < ds_num_componentes(); i++) {
        int k, nev = ds_componente_neventos(i);
        for (k = 0; k < nev; k++) {
            if (!strcmp(ds_evento_nombre(i, k), evento)) {
                int ini = ds_busca_receptor(i, k);
                if (ini >= 0) {
                    corr_t *c = nueva_corr();
                    if (c) {
                        int q;
                        c->pc = ini;
                        /* los argumentos entran como variables con el nombre
                           que declara el !Event: asi el cuerpo los ve tal cual */
                        for (q = 0; q < nargs && q < 8; q++) {
                            const char *pn = ds_evento_param(i, k, q);
                            if (pn && pn[0]) *var_slot(ds_simbolo(pn)) = args[q];
                        }
                        disparos++;
                    }
                }
            }
        }
    }
    return disparos;
}

/* lectura de variables para las pruebas y el depurador */
double ds_var_num(const char *nombre)
{
    int i;
    for (i = 0; i < g_nvar; i++) if (!strcmp(g_var_nom[i], nombre)) return g_var_val[i].n;
    return 0.0;
}
int   ds_corrutinas(void)     { int i, n = 0; for (i = 0; i < g_nc; i++) if (g_c[i].usado) n++; return n; }
double ds_ms_ultimo_frame(void){ return g_ms_frame; }
int   ds_errores_runtime(void){ return g_rt_err; }
const char *ds_error_runtime(void){ return g_rt_msg; }
