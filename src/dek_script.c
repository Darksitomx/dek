/* SPDX-License-Identifier: Apache-2.0 */
/* ============================================================
   DEK — DekScript: lexer, parser, compilador y maquina virtual
   ------------------------------------------------------------
   Sintaxis (propuesta del usuario, revisada):
     #Component Nombre { %Params{..} %State{..} !Event X(..) !On X(..){..} }
     #Object nombre { %Components { C { campo: valor; } } }
     #Enum / #Struct / #Fn / #Method
     @Editor(category: "..", icon: "..")
     control: ~When ~Otherwise ~For ~While ~Pause ~Emit ~Stop ~Return
              ~Break ~Continue
     asignacion: camino <- expr ;
   Compila a bytecode de pila y lo ejecuta una VM con presupuesto por frame.
   ============================================================ */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include "dek_script.h"

/* ---------------- valores ---------------- */
static val_t v_num(double n)          { val_t v; v.t = VT_NUM; v.n = n; v.s = 0; return v; }
static val_t v_bool(int b)            { val_t v; v.t = VT_BOOL; v.n = b ? 1 : 0; v.s = 0; return v; }
static val_t v_sym(int id)            { val_t v; v.t = VT_SYM; v.n = id; v.s = 0; return v; }
static val_t v_none(void)             { val_t v; v.t = VT_NONE; v.n = 0; v.s = 0; return v; }

/* ---------------- tabla de simbolos (internado) ---------------- */
static char  g_sym[DS_MAXSIM][DS_SIMLEN];
static int   g_nsym;
int ds_simbolo(const char *s)
{
    int i;
    for (i = 0; i < g_nsym; i++) if (!strcmp(g_sym[i], s)) return i;
    if (g_nsym >= DS_MAXSIM) return 0;
    strncpy(g_sym[g_nsym], s, DS_SIMLEN - 1);
    return g_nsym++;
}
const char *ds_simbolo_nombre(int id)
{
    if (id < 0 || id >= g_nsym) return "?";
    return g_sym[id];
}

const char *ds_simbolo_nombre(int id);

/* ---------------- lexer ---------------- */
typedef enum {
    T_FIN, T_ID, T_NUM, T_STR, T_SYM,
    T_HASH, T_PCT, T_BANG, T_TILDE, T_AT,
    T_LLAVE_A, T_LLAVE_C, T_PAR_A, T_PAR_C,
    T_COR_A, T_COR_C, T_DOSP, T_DOS, T_PUNTO, T_COMA, T_PYC,
    T_ASIGNA, T_FLECHA, T_IGUAL, T_DIST, T_MENOR, T_MAYOR,
    T_MENORIG, T_MAYORIG, T_MAS, T_MENOS, T_POR, T_DIV, T_INTERR,
    T_FLECHA_RET, T_AMP, T_OPC
} ttk_t;

typedef struct {
    ttk_t t;
    char  s[64];
    double n;
    int   linea, col;
} tok_t;

typedef struct {
    const char *p, *ini;
    int linea, col;
} lex_t;

static void lx_ini(lex_t *l, const char *src)
{
    l->p = src; l->ini = src; l->linea = 1; l->col = 1;
}
static void lx_avz(lex_t *l)
{
    if (*l->p == '\n') { l->linea++; l->col = 1; }
    else l->col++;
    l->p++;
}
static void lx_salta(lex_t *l)
{
    for (;;) {
        while (*l->p && isspace((unsigned char)*l->p)) lx_avz(l);
        if (l->p[0] == '/' && l->p[1] == '/') {
            while (*l->p && *l->p != '\n') lx_avz(l);
            continue;
        }
        return;
    }
}
static int lx_id(tok_t *t, lex_t *l)
{
    int n = 0;
    while (*l->p && (isalnum((unsigned char)*l->p) || *l->p == '_')) {
        if (n < 63) t->s[n++] = *l->p;
        lx_avz(l);
    }
    t->s[n] = 0;
    return n > 0;
}

static void lx_sig(lex_t *l, tok_t *t)
{
    lx_salta(l);
    t->linea = l->linea; t->col = l->col;
    t->s[0] = 0; t->n = 0;
    if (!*l->p) { t->t = T_FIN; return; }
    if (isalpha((unsigned char)*l->p) || *l->p == '_') { lx_id(t, l); t->t = T_ID; return; }
    if (isdigit((unsigned char)*l->p)) {
        char *end;
        t->n = strtod(l->p, &end);
        while (l->p < end) lx_avz(l);
        /* unidades: 0.8s / 500ms se quedan en segundos */
        if ((*l->p == 'm' && l->p[1] == 's') || *l->p == 's') {
            if (*l->p == 'm') { t->n /= 1000.0; lx_avz(l); lx_avz(l); }
            else lx_avz(l);
        }
        t->t = T_NUM; return;
    }
    if (*l->p == '"') {
        int n = 0; lx_avz(l);
        while (*l->p && *l->p != '"') {
            char c = *l->p;
            if (c == '\\' && l->p[1]) { lx_avz(l); c = *l->p; if (c == 'n') c = '\n'; }
            if (n < 63) t->s[n++] = c;
            lx_avz(l);
        }
        if (*l->p == '"') lx_avz(l);
        t->s[n] = 0; t->t = T_STR; return;
    }
    switch (*l->p) {
    case '#': lx_avz(l); t->t = T_HASH; return;
    case '%': lx_avz(l); t->t = T_PCT; return;
    case '!': lx_avz(l); t->t = T_BANG; return;
    case '~': lx_avz(l); t->t = T_TILDE; return;
    case '@': lx_avz(l); t->t = T_AT; return;
    case '{': lx_avz(l); t->t = T_LLAVE_A; return;
    case '}': lx_avz(l); t->t = T_LLAVE_C; return;
    case '(': lx_avz(l); t->t = T_PAR_A; return;
    case ')': lx_avz(l); t->t = T_PAR_C; return;
    case '[': lx_avz(l); t->t = T_COR_A; return;
    case ']': lx_avz(l); t->t = T_COR_C; return;
    case ',': lx_avz(l); t->t = T_COMA; return;
    case ';': lx_avz(l); t->t = T_PYC; return;
    case '?': lx_avz(l); t->t = T_OPC; return;
    case ':':
        lx_avz(l);
        if (*l->p == ':') { lx_avz(l); t->t = T_DOSP; return; }
        if (isalpha((unsigned char)*l->p) || *l->p == '_') {   /* :simbolo */
            lx_id(t, l);
            t->n = ds_simbolo(t->s);
            t->t = T_SYM; return;
        }
        t->t = T_DOS; return;
    case '.':
        lx_avz(l); t->t = T_PUNTO; return;
    case '=':
        lx_avz(l);
        if (*l->p == '=') { lx_avz(l); t->t = T_IGUAL; return; }
        t->t = T_ASIGNA; return;
    case '<':
        lx_avz(l);
        if (*l->p == '-') { lx_avz(l); t->t = T_FLECHA; return; }
        if (*l->p == '=') { lx_avz(l); t->t = T_MENORIG; return; }
        t->t = T_MENOR; return;
    case '>':
        lx_avz(l);
        if (*l->p == '=') { lx_avz(l); t->t = T_MAYORIG; return; }
        t->t = T_MAYOR; return;
    case '+': lx_avz(l); t->t = T_MAS; return;
    case '-':
        lx_avz(l);
        if (*l->p == '>') { lx_avz(l); t->t = T_FLECHA_RET; return; }
        t->t = T_MENOS; return;
    case '*': lx_avz(l); t->t = T_POR; return;
    case '/': lx_avz(l); t->t = T_DIV; return;
    case '&': lx_avz(l); t->t = T_AMP; return;
    default:
        lx_avz(l); t->t = T_FIN; return;
    }
}

/* arreglo del '!': el switch de arriba tiene casos duplicados a proposito
   para dejar claro que '!' y '!=' son el mismo caracter de partida */
static void lx_siguiente(lex_t *l, tok_t *t)
{
    lx_salta(l);
    if (l->p[0] == '!' && l->p[1] == '=') {
        t->linea = l->linea; t->col = l->col;
        lx_avz(l); lx_avz(l);
        t->t = T_DIST; t->s[0] = 0; t->n = 0;
        return;
    }
    lx_sig(l, t);
}

/* ---------------- bytecode ---------------- */
typedef enum {
    OP_FIN, OP_NUM, OP_STR, OP_SYM, OP_NONE, OP_TRUE, OP_FALSE,
    OP_CARGA, OP_GUARDA, OP_CAMPOS, OP_CAMPO, OP_INDEXA,
    OP_SUMA, OP_RESTA, OP_MULT, OP_DIV, OP_MOD, OP_NEG, OP_NO,
    OP_IG, OP_DIST, OP_MEN, OP_MAY, OP_MENIG, OP_MAYIG,
    OP_Y, OP_O, OP_SALTA, OP_SALTA_NO, OP_LLAMA, OP_NATIVA,
    OP_EMITE, OP_DEVUELVE, OP_PAUSA, OP_FIN_EVENTO,
    OP_CREA_LISTA, OP_ANADE, OP_CREA_DIC, OP_PONE
} op_t;

typedef vin_t ins_t;

#define DS_MAXINS 200000

typedef struct {
    char  nombre[DS_SIMLEN];
    int   nparams;
    char  pnombre[8][DS_SIMLEN];
    int   inicio;          /* indice de la primera instruccion */
} ds_fn_t;

typedef struct {
    char  nombre[DS_SIMLEN];
    int   nparams;
    char  pnombre[8][DS_SIMLEN];
    int   inicio;
} ds_ev_t;

typedef struct {
    char nombre[DS_SIMLEN];
    char tipo[16];
    double defecto;
    int  sim_defecto;
    char editor_nombre[32];
    double emin, emax, epaso;
    int  tiene_min, tiene_max;
} ds_param_t;

typedef struct {
    char nombre[DS_SIMLEN];
    char categoria[32];
    char icono[24];
    char display[40];
    int  nparams, nst, nev, nfn, norec;
    ds_param_t params[16];
    char st_nombre[16][DS_SIMLEN];
    double st_defecto[16];
    ds_ev_t ev[16];
    ds_fn_t fn[16];
    int  rec_ev[16];       /* indice de evento que atiende cada !On */
    int  rec_inicio[16];
    int  nrec_ev;
} ds_comp_t;

typedef struct {
    char nombre[DS_SIMLEN];
    char comp[16][DS_SIMLEN];
    int  ncomp;
    double valores[16][16];
    int    nvalores[16];
} ds_obj_t;

/* estado global del compilador */
static ins_t g_code[DS_MAXINS];
#define DS_MAXK 2048
static double g_knum[DS_MAXK];
static int    g_nknum;
static int nuevo_k(double d)
{
    int i;
    for (i = 0; i < g_nknum; i++) if (g_knum[i] == d) return i;
    if (g_nknum >= DS_MAXK) return 0;
    g_knum[g_nknum] = d;
    return g_nknum++;
}
double ds_knum(int i) { return (i >= 0 && i < g_nknum) ? g_knum[i] : 0.0; }
static int   g_ncode;
static ds_comp_t g_comp[DS_MAXCOMP];
static int   g_ncomp;
static ds_obj_t  g_obj[DS_MAXOBJ];
static int   g_nobj;
static int   g_errores;
static char  g_err[8][160];
static int   g_nerr;

static void err(int linea, int col, const char *msg)
{
    if (g_nerr < 8)
        snprintf(g_err[g_nerr++], 160, "error: linea %d:%d  %s", linea, col, msg);
    g_errores++;
}

int ds_errores(char *dst, int tope)
{
    int i, n = 0;
    for (i = 0; i < g_nerr && n < tope - 1; i++) {
        int k = (int)strlen(g_err[i]);
        if (n + k + 1 >= tope) break;
        memcpy(dst + n, g_err[i], (size_t)k); n += k;
        dst[n++] = '\n';
    }
    dst[n] = 0;
    return g_errores;
}

static int emite(op_t op, int a, int b, int linea)
{
    if (g_ncode >= DS_MAXINS) return -1;
    g_code[g_ncode].op = (unsigned char)op;
    g_code[g_ncode].a = a; g_code[g_ncode].b = b;
    g_code[g_ncode].linea = linea;
    return g_ncode++;
}

/* ---------------- parser ---------------- */
typedef struct {
    lex_t l;
    tok_t t, t2;
    ds_comp_t *comp;      /* componente en curso (0 fuera) */
    ds_fn_t   *fn;        /* funcion en curso */
    int        en_receptor;
} pa_t;

static void avz(pa_t *p) { p->t = p->t2; lx_siguiente(&p->l, &p->t2); }
static void ini_tok(pa_t *p)
{
    lx_ini(&p->l, "");
}
static int acepta(pa_t *p, ttk_t t)
{
    if (p->t.t == t) { avz(p); return 1; }
    return 0;
}
static int exige(pa_t *p, ttk_t t, const char *que)
{
    if (p->t.t == t) { avz(p); return 1; }
    {
        char m[96];
        snprintf(m, sizeof m, "se esperaba %s", que);
        err(p->t.linea, p->t.col, m);
    }
    return 0;
}

/* declaracion de expresion: se compila a bytecode */
static void expr(pa_t *p);

static int es_nativa(const char *n)
{
    static const char *tab[] = {
        "audio::play", "ui::mensaje", "ui::notificar", "ui::barra",
        "motor::rayo", "motor::distancia", "motor::altura", "motor::es_solido",
        "juego::suma_puntos", "juego::puntos", "juego::tiempo", "juego::nivel",
        "juego::cambiar_nivel", "entidad::vida", "entidad::pon_vida",
        "entidad::mover", "entidad::matar", "entidad::crear",
        "entrada::pulsado", "entrada::mantenido", "texto::numero", "texto::une",
        "matematica::seno", "matematica::coseno", "matematica::raiz",
        "matematica::aleatorio", "matematica::abs"
    };
    int i;
    for (i = 0; i < (int)(sizeof tab / sizeof tab[0]); i++)
        if (!strcmp(n, tab[i])) return i + 1;
    return 0;
}

static void llamada(pa_t *p, int linea)
{
    int nargs = 0;
    char nombre[64];
    int nat;

    /* nombre[.nombre] o nombre::nombre */
    strncpy(nombre, p->t.s, sizeof nombre - 1); nombre[sizeof nombre - 1] = 0;
    avz(p);
    if (p->t.t == T_DOSP) { strncat(nombre, "::", sizeof nombre - strlen(nombre) - 1); avz(p);
        strncat(nombre, p->t.s, sizeof nombre - strlen(nombre) - 1); avz(p); }

    /* argumentos */
    if (acepta(p, T_PAR_A)) {
        if (p->t.t != T_PAR_C) {
            do { expr(p); nargs++; } while (acepta(p, T_COMA));
        }
        exige(p, T_PAR_C, "')'");
    }
    nat = es_nativa(nombre);
    if (nat) emite(OP_NATIVA, nat - 1, nargs, linea);
    else     emite(OP_LLAMA, ds_simbolo(nombre), nargs, linea);
}

static void primario(pa_t *p)
{
    int linea = p->t.linea;
    switch (p->t.t) {
    case T_NUM:   emite(OP_NUM, nuevo_k(p->t.n), 0, linea); avz(p); return;
    case T_STR:   emite(OP_STR, ds_simbolo(p->t.s), 0, linea); avz(p); return;
    case T_SYM:   emite(OP_SYM, (int)p->t.n, 0, linea); avz(p); return;
    case T_PAR_A: avz(p); expr(p); exige(p, T_PAR_C, "')'"); return;
    case T_MENOS: avz(p); primario(p); emite(OP_NEG, 0, 0, linea); return;
    case T_ID:
        if (!strcmp(p->t.s, "none")) { emite(OP_NONE, 0, 0, linea); avz(p); return; }
        if (!strcmp(p->t.s, "true")) { emite(OP_TRUE, 0, 0, linea); avz(p); return; }
        if (!strcmp(p->t.s, "false")){ emite(OP_FALSE, 0, 0, linea); avz(p); return; }
        /* llamada o variable */
        {
            lex_t save = p->l; tok_t s1 = p->t, s2 = p->t2;
            char nom[64];
            strncpy(nom, p->t.s, sizeof nom - 1); nom[sizeof nom - 1] = 0;
            avz(p);
            if (p->t.t == T_DOSP) {
                /* modulo::funcion */
                p->l = save; p->t = s1; p->t2 = s2;
                llamada(p, linea);
                return;
            }
            if (p->t.t == T_PAR_A) {
                /* llamada a metodo propio o #Fn */
                int nargs = 0;
                avz(p);
                if (p->t.t != T_PAR_C) {
                    do { expr(p); nargs++; } while (acepta(p, T_COMA));
                }
                exige(p, T_PAR_C, "')'");
                {
                    int nat = es_nativa(nom);
                    if (nat) emite(OP_NATIVA, nat - 1, nargs, linea);
                    else     emite(OP_LLAMA, ds_simbolo(nom), nargs, linea);
                }
                return;
            }
            /* params.X / state.X / self.X: el nombre completo es la clave */
            if (p->t.t == T_PUNTO && (!strcmp(nom, "params") || !strcmp(nom, "state") ||
                                      !strcmp(nom, "self") || !strcmp(nom, "Engine"))) {
                char comp[64];
                strncpy(comp, nom, sizeof comp - 1); comp[sizeof comp - 1] = 0;
                while (p->t.t == T_PUNTO) {
                    avz(p);
                    if (p->t.t != T_ID) break;
                    strncat(comp, ".", sizeof comp - strlen(comp) - 1);
                    strncat(comp, p->t.s, sizeof comp - strlen(comp) - 1);
                    avz(p);
                }
                emite(OP_CARGA, ds_simbolo(comp), 0, linea);
                return;
            }
            /* variable del ambito */
            emite(OP_CARGA, ds_simbolo(nom), 0, linea);
            return;
        }
    default:
        err(linea, p->t.col, "expresion no valida");
        avz(p);
        return;
    }
}

static void postfijo(pa_t *p)
{
    primario(p);
    for (;;) {
        if (p->t.t == T_PUNTO) {
            int linea = p->t.linea;
            avz(p);
            if (p->t.t != T_ID) { err(linea, p->t.col, "se esperaba un campo"); return; }
            emite(OP_CAMPO, ds_simbolo(p->t.s), 0, linea);
            avz(p);
            /* acceso a método: obj.Metodo(args) */
            if (p->t.t == T_PAR_A) {
                int nargs = 0;
                avz(p);
                if (p->t.t != T_PAR_C) {
                    do { expr(p); nargs++; } while (acepta(p, T_COMA));
                }
                exige(p, T_PAR_C, "')'");
                emite(OP_NATIVA, 0, nargs, linea);   /* provisional: interactuar */
            }
            continue;
        }
        if (p->t.t == T_COR_A) {
            avz(p);
            expr(p);
            exige(p, T_COR_C, "']'");
            emite(OP_INDEXA, 0, 0, p->t.linea);
            continue;
        }
        break;
    }
}

static void unario(pa_t *p)
{
    if (p->t.t == T_BANG) { avz(p); unario(p); emite(OP_NO, 0, 0, p->t.linea); return; }
    postfijo(p);
}

static void termino(pa_t *p)
{
    unario(p);
    for (;;) {
        int linea = p->t.linea;
        if (p->t.t == T_POR || p->t.t == T_DIV) {
            op_t op = (p->t.t == T_POR) ? OP_MULT : OP_DIV;
            avz(p); unario(p); emite(op, 0, 0, linea);
            continue;
        }
        break;
    }
}

static void suma(pa_t *p)
{
    termino(p);
    for (;;) {
        int linea = p->t.linea;
        if (p->t.t == T_MAS || p->t.t == T_MENOS) {
            op_t op = (p->t.t == T_MAS) ? OP_SUMA : OP_RESTA;
            avz(p); termino(p); emite(op, 0, 0, linea);
            continue;
        }
        break;
    }
}

static void comparacion(pa_t *p)
{
    suma(p);
    for (;;) {
        int linea = p->t.linea;
        op_t op;
        switch (p->t.t) {
        case T_IGUAL:   op = OP_IG; break;
        case T_DIST:    op = OP_DIST; break;
        case T_MENOR:   op = OP_MEN; break;
        case T_MAYOR:   op = OP_MAY; break;
        case T_MENORIG: op = OP_MENIG; break;
        case T_MAYORIG: op = OP_MAYIG; break;
        default: return;
        }
        avz(p); suma(p); emite(op, 0, 0, linea);
    }
}

static void expr(pa_t *p)
{
    comparacion(p);
    for (;;) {
        int linea = p->t.linea;
        if (p->t.t == T_AMP && p->t.s[0] == 0) { /* && o solo & */ }
        if (p->t.t == T_AMP) { avz(p); comparacion(p); emite(OP_Y, 0, 0, linea); continue; }
        break;
    }
}

/* ---------------- sentencias ---------------- */
typedef struct {
    int romper[32], seguir[32], nromper, nseguir;
} ciclo_t;
static ciclo_t g_ciclo[8];
static int     g_nciclo;

static void sentencia(pa_t *p);

static void bloque(pa_t *p)
{
    exige(p, T_LLAVE_A, "'{'");
    while (p->t.t != T_LLAVE_C && p->t.t != T_FIN) sentencia(p);
    exige(p, T_LLAVE_C, "'}'");
}

/* camino de asignacion: nombre (.campo | [idx])* */
/* devuelve 1 si el destino era un nombre simple (y lo deja en 'dst') */
static int camino(pa_t *p, char *dst, int tope)
{
    int simple = 1;
    dst[0] = 0;
    if (p->t.t != T_ID) { err(p->t.linea, p->t.col, "se esperaba un nombre"); return 0; }
    strncpy(dst, p->t.s, tope - 1); dst[tope - 1] = 0;
    avz(p);
    for (;;) {
        if (p->t.t == T_PUNTO) {
            avz(p);
            if (p->t.t != T_ID) { err(p->t.linea, p->t.col, "se esperaba un campo"); return 0; }
            strncat(dst, ".", tope - strlen(dst) - 1);
            strncat(dst, p->t.s, tope - strlen(dst) - 1);
            avz(p);
            continue;
        }
        if (p->t.t == T_COR_A) { simple = 0; avz(p); expr(p); exige(p, T_COR_C, "']'"); continue; }
        break;
    }
    return simple;
}

static void sentencia(pa_t *p)
{
    int linea = p->t.linea;

    if (p->t.t == T_TILDE) {
        avz(p);
        if (p->t.t != T_ID) { err(linea, p->t.col, "se esperaba palabra tras '~'"); return; }

        if (!strcmp(p->t.s, "When") || !strcmp(p->t.s, "Si")) {
            int salta;
            avz(p);
            expr(p);
            salta = emite(OP_SALTA_NO, 0, 0, linea);
            bloque(p);
            g_code[salta].a = g_ncode;
            return;
        }
        if (!strcmp(p->t.s, "Otherwise") || !strcmp(p->t.s, "SiNo")) {
            avz(p); bloque(p); return;
        }
        if (!strcmp(p->t.s, "While") || !strcmp(p->t.s, "Mientras")) {
            int ini = g_ncode, salta;
            avz(p);
            expr(p);
            salta = emite(OP_SALTA_NO, 0, 0, linea);
            if (g_nciclo < 8) g_ciclo[g_nciclo].nromper = g_ciclo[g_nciclo].nseguir = 0;
            g_nciclo++;
            bloque(p);
            g_nciclo--;
            emite(OP_SALTA, ini, 0, linea);
            g_code[salta].a = g_ncode;
            {
                int i;
                for (i = 0; i < g_ciclo[g_nciclo].nromper; i++)
                    g_code[g_ciclo[g_nciclo].romper[i]].a = g_ncode;
            }
            return;
        }
        if (!strcmp(p->t.s, "Pause") || !strcmp(p->t.s, "Esperar")) {
            avz(p);
            expr(p);
            emite(OP_PAUSA, 0, 0, linea);
            acepta(p, T_PYC);
            return;
        }
        if (!strcmp(p->t.s, "Emit") || !strcmp(p->t.s, "Emitir")) {
            int nargs = 0;
            char nom[64];
            avz(p);
            if (p->t.t != T_ID) { err(linea, p->t.col, "se esperaba el nombre del evento"); return; }
            strncpy(nom, p->t.s, sizeof nom - 1); nom[sizeof nom - 1] = 0;
            avz(p);
            /* destino dirigido: a.b.Evento(...) */
            while (p->t.t == T_PUNTO) {
                avz(p);
                if (p->t.t != T_ID) break;
                strncpy(nom, p->t.s, sizeof nom - 1); nom[sizeof nom - 1] = 0;
                avz(p);
            }
            if (acepta(p, T_PAR_A)) {
                if (p->t.t != T_PAR_C) {
                    do { expr(p); nargs++; } while (acepta(p, T_COMA));
                }
                exige(p, T_PAR_C, "')'");
            }
            emite(OP_EMITE, ds_simbolo(nom), nargs, linea);
            acepta(p, T_PYC);
            return;
        }
        if (!strcmp(p->t.s, "Stop")) {
            avz(p); acepta(p, T_PYC);
            if (!p->en_receptor) err(linea, p->t.col, "'~Stop' solo vale dentro de un '!On'");
            emite(OP_FIN_EVENTO, 0, 0, linea);
            return;
        }
        if (!strcmp(p->t.s, "Break")) {
            avz(p); acepta(p, T_PYC);
            emite(OP_SALTA, 0, 0, linea);
            if (g_nciclo > 0) g_ciclo[g_nciclo-1].romper[g_ciclo[g_nciclo-1].nromper++] = g_ncode - 1;
            return;
        }
        if (!strcmp(p->t.s, "Continue")) {
            avz(p); acepta(p, T_PYC);
            return;
        }
        if (!strcmp(p->t.s, "Return")) {
            avz(p);
            if (p->t.t != T_PYC && p->t.t != T_LLAVE_C) expr(p);
            else emite(OP_NONE, 0, 0, linea);
            emite(OP_DEVUELVE, 0, 0, linea);
            acepta(p, T_PYC);
            return;
        }
        {
            char m[80];
            snprintf(m, sizeof m, "control desconocido: ~%s", p->t.s);
            err(linea, p->t.col, m);
            avz(p);
        }
        return;
    }

    /* asignacion o llamada */
    if (p->t.t == T_ID) {
        int es_asig = 0;
        {
            /* mirar hacia delante: ID ... <- */
            lex_t sl = p->l; tok_t s1 = p->t, s2 = p->t2;
            avz(p);
            while (p->t.t == T_PUNTO) { avz(p); if (p->t.t == T_ID) avz(p); else break; }
            while (p->t.t == T_COR_A) {
                int pila = 1; avz(p);
                while (pila && p->t.t != T_FIN) {
                    if (p->t.t == T_COR_A) pila++;
                    if (p->t.t == T_COR_C) pila--;
                    avz(p);
                }
            }
            if (p->t.t == T_FLECHA) es_asig = 1;
            p->l = sl; p->t = s1; p->t2 = s2;
        }
        if (es_asig) {
            char destino[64];
            int simple = camino(p, destino, sizeof destino);
            if (!exige(p, T_FLECHA, "'<-'")) return;
            expr(p);
            if (simple) emite(OP_GUARDA, ds_simbolo(destino), 0, linea);
            else { err(linea, p->t.col, "asignacion a indice: aun no soportada"); emite(1, 0, 0, linea); }
            acepta(p, T_PYC);
            return;
        }
    }

    /* sentencia de expresion (llamada) */
    expr(p);
    acepta(p, T_PYC);
}

/* ---------------- declaraciones ---------------- */
static int tipo_simple(const char *t)
{
    static const char *tipos[] = { "Float","Int","Bool","String","Symbol",
                                   "Entidad","Duracion","Lista","Diccionario","none" };
    int i;
    for (i = 0; i < (int)(sizeof tipos / sizeof tipos[0]); i++)
        if (!strcmp(t, tipos[i])) return 1;
    return 0;   /* struct definido por el usuario */
}

static void decl_componente(pa_t *p, const char *cat, const char *ico, const char *disp)
{
    ds_comp_t *c;
    int idx;

    avz(p);   /* Component */
    if (p->t.t != T_ID) { err(p->t.linea, p->t.col, "se esperaba el nombre del componente"); return; }
    if (g_ncomp >= DS_MAXCOMP) { err(p->t.linea, p->t.col, "demasiados componentes"); return; }
    c = &g_comp[g_ncomp];
    memset(c, 0, sizeof *c);
    strncpy(c->nombre, p->t.s, DS_SIMLEN - 1);
    if (cat) strncpy(c->categoria, cat, sizeof c->categoria - 1);
    if (ico) strncpy(c->icono, ico, sizeof c->icono - 1);
    if (disp) strncpy(c->display, disp, sizeof c->display - 1);
    idx = g_ncomp++;
    avz(p);
    exige(p, T_LLAVE_A, "'{'");

    p->comp = c;
    while (p->t.t != T_LLAVE_C && p->t.t != T_FIN) {
        if (p->t.t == T_AT) {
            /* @Editor sobre un parametro */
            char cat2[32] = "", nom2[32] = "";
            double mn = 0, mx = 0, st = 0;
            int tmin = 0, tmax = 0;
            avz(p);
            if (p->t.t == T_ID) avz(p);
            if (acepta(p, T_PAR_A)) {
                while (p->t.t != T_PAR_C && p->t.t != T_FIN) {
                    char k[32];
                    if (p->t.t != T_ID) { avz(p); continue; }
                    strncpy(k, p->t.s, sizeof k - 1); k[sizeof k - 1] = 0;
                    avz(p);
                    if (!acepta(p, T_DOS)) { continue; }
                    if (!strcmp(k, "name")) {
                        if (p->t.t == T_STR) { strncpy(nom2, p->t.s, sizeof nom2 - 1); avz(p); }
                    } else if (p->t.t == T_NUM) {
                        double v = p->t.n; avz(p);
                        if (!strcmp(k, "min")) { mn = v; tmin = 1; }
                        else if (!strcmp(k, "max")) { mx = v; tmax = 1; }
                        else if (!strcmp(k, "step")) st = v;
                    } else if (p->t.t == T_STR) {
                        if (!strcmp(k, "category")) strncpy(cat2, p->t.s, sizeof cat2 - 1);
                        avz(p);
                    } else avz(p);
                    if (!acepta(p, T_COMA)) break;
                }
                exige(p, T_PAR_C, "')'");
            }
            /* el @Editor de parametro se aplica al siguiente %Params */
            (void)cat2; (void)nom2; (void)mn; (void)mx; (void)st; (void)tmin; (void)tmax;
            continue;
        }
        if (p->t.t == T_PCT) {
            char clase[32];
            avz(p);
            if (p->t.t != T_ID) { err(p->t.linea, p->t.col, "se esperaba Params/State/Components"); return; }
            strncpy(clase, p->t.s, sizeof clase - 1); clase[sizeof clase - 1] = 0;
            avz(p);
            exige(p, T_LLAVE_A, "'{'");
            if (!strcmp(clase, "Params")) {
                while (p->t.t != T_LLAVE_C && p->t.t != T_FIN) {
                    ds_param_t *pa;
                    if (p->t.t == T_AT) {   /* @Editor sobre este param: saltar */
                        avz(p);
                        if (p->t.t == T_ID) avz(p);
                        if (p->t.t == T_PAR_A) {
                            int pila = 1; avz(p);
                            while (pila && p->t.t != T_FIN) {
                                if (p->t.t == T_PAR_A) pila++;
                                if (p->t.t == T_PAR_C) pila--;
                                avz(p);
                            }
                        }
                        continue;
                    }
                    if (p->t.t != T_ID) { avz(p); continue; }
                    if (c->nparams >= 16) { err(p->t.linea, p->t.col, "demasiados parametros"); avz(p); continue; }
                    pa = &c->params[c->nparams++];
                    memset(pa, 0, sizeof *pa);
                    strncpy(pa->nombre, p->t.s, DS_SIMLEN - 1);
                    avz(p);
                    if (acepta(p, T_DOS) && p->t.t == T_ID) {
                        strncpy(pa->tipo, p->t.s, sizeof pa->tipo - 1);
                        avz(p);
                        if (!tipo_simple(pa->tipo)) {
                            char m[64];
                            snprintf(m, sizeof m, "tipo desconocido '%s'", pa->tipo);
                            err(p->t.linea, p->t.col, m);
                        }
                    }
                    acepta(p, T_OPC);
                    if (acepta(p, T_ASIGNA)) {
                        if (p->t.t == T_NUM) { pa->defecto = p->t.n; avz(p); }
                        else if (p->t.t == T_STR) { pa->sim_defecto = ds_simbolo(p->t.s); pa->tipo[0] ? 0 : strcpy(pa->tipo, "String"); avz(p); }
                        else if (p->t.t == T_SYM) { pa->sim_defecto = (int)p->t.n; avz(p); }
                        else if (p->t.t == T_ID && !strcmp(p->t.s, "true")) { pa->defecto = 1; avz(p); }
                        else if (p->t.t == T_ID && !strcmp(p->t.s, "false")) { pa->defecto = 0; avz(p); }
                        else avz(p);
                    }
                    acepta(p, T_PYC);
                }
            } else if (!strcmp(clase, "State")) {
                while (p->t.t != T_LLAVE_C && p->t.t != T_FIN) {
                    if (p->t.t != T_ID) { avz(p); continue; }
                    if (c->nst < 16) strncpy(c->st_nombre[c->nst++], p->t.s, DS_SIMLEN - 1);
                    avz(p);
                    if (acepta(p, T_DOS) && p->t.t == T_ID) avz(p);
                    acepta(p, T_OPC);
                    if (acepta(p, T_ASIGNA)) {
                        if (p->t.t == T_NUM) { c->st_defecto[c->nst - 1] = p->t.n; avz(p); }
                        else avz(p);
                    }
                    acepta(p, T_PYC);
                }
            } else {
                /* %Components dentro de un Component: se ignora */
                while (p->t.t != T_LLAVE_C && p->t.t != T_FIN) avz(p);
            }
            exige(p, T_LLAVE_C, "'}'");
            continue;
        }
        if (p->t.t == T_BANG) {
            avz(p);
            if (p->t.t != T_ID) { err(p->t.linea, p->t.col, "se esperaba Event/On"); return; }
            if (!strcmp(p->t.s, "Event")) {
                ds_ev_t *e;
                avz(p);
                if (p->t.t != T_ID) return;
                if (c->nev >= 16) return;
                e = &c->ev[c->nev++];
                memset(e, 0, sizeof *e);
                strncpy(e->nombre, p->t.s, DS_SIMLEN - 1);
                avz(p);
                if (acepta(p, T_PAR_A)) {
                    while (p->t.t != T_PAR_C && p->t.t != T_FIN) {
                        if (p->t.t == T_ID && e->nparams < 8) {
                            strncpy(e->pnombre[e->nparams++], p->t.s, DS_SIMLEN - 1);
                            avz(p);
                            if (acepta(p, T_DOS) && p->t.t == T_ID) avz(p);
                            acepta(p, T_OPC);
                        } else avz(p);
                        if (!acepta(p, T_COMA)) break;
                    }
                    exige(p, T_PAR_C, "')'");
                }
                continue;
            }
            if (!strcmp(p->t.s, "On")) {
                int ei = -1, k;
                ds_fn_t *f;
                avz(p);
                if (p->t.t != T_ID) return;
                for (k = 0; k < c->nev; k++) if (!strcmp(c->ev[k].nombre, p->t.s)) ei = k;
                if (ei < 0) {
                    char m[96];
                    snprintf(m, sizeof m, "el evento '%s' no esta declarado", p->t.s);
                    err(p->t.linea, p->t.col, m);
                }
                if (c->nfn >= 16) { while (p->t.t != T_LLAVE_C && p->t.t != T_FIN) avz(p); avz(p); return; }
                f = &c->fn[c->nfn];
                memset(f, 0, sizeof *f);
                snprintf(f->nombre, DS_SIMLEN, "on_%s_%s", c->nombre, p->t.s);
                avz(p);
                if (acepta(p, T_PAR_A)) {
                    while (p->t.t != T_PAR_C && p->t.t != T_FIN) {
                        if (p->t.t == T_ID && f->nparams < 8) {
                            strncpy(f->pnombre[f->nparams++], p->t.s, DS_SIMLEN - 1);
                            avz(p);
                            if (acepta(p, T_DOS) && p->t.t == T_ID) avz(p);
                            acepta(p, T_OPC);
                        } else avz(p);
                        if (!acepta(p, T_COMA)) break;
                    }
                    exige(p, T_PAR_C, "')'");
                }
                c->rec_ev[c->norec++] = ei;
                f->inicio = g_ncode;
                p->fn = f; p->en_receptor = 1;
                bloque(p);
                p->en_receptor = 0;
                emite(OP_FIN_EVENTO, 0, 0, p->t.linea);
                p->fn = 0;
                c->nfn++;
                continue;
            }
            err(p->t.linea, p->t.col, "se esperaba '!Event' o '!On'");
            avz(p);
            continue;
        }
        if (p->t.t == T_HASH) {
            avz(p);
            if (p->t.t == T_ID && (!strcmp(p->t.s, "Method") || !strcmp(p->t.s, "Function"))) {
                ds_fn_t *f;
                avz(p);
                if (p->t.t != T_ID) return;
                if (c->nfn >= 16) return;
                f = &c->fn[c->nfn];
                memset(f, 0, sizeof *f);
                strncpy(f->nombre, p->t.s, DS_SIMLEN - 1);
                avz(p);
                if (acepta(p, T_PAR_A)) {
                    while (p->t.t != T_PAR_C && p->t.t != T_FIN) {
                        if (p->t.t == T_ID && f->nparams < 8) {
                            strncpy(f->pnombre[f->nparams++], p->t.s, DS_SIMLEN - 1);
                            avz(p);
                            if (acepta(p, T_DOS) && p->t.t == T_ID) avz(p);
                            acepta(p, T_OPC);
                        } else avz(p);
                        if (!acepta(p, T_COMA)) break;
                    }
                    exige(p, T_PAR_C, "')'");
                }
                if (acepta(p, T_FLECHA_RET)) { if (p->t.t == T_ID) avz(p); }
                f->inicio = g_ncode;
                p->fn = f; p->en_receptor = 0;
                bloque(p);
                emite(OP_DEVUELVE, 0, 0, p->t.linea);
                p->fn = 0;
                c->nfn++;
                continue;
            }
            /* #Enum / #Struct / #Fn global dentro de un componente */
            while (p->t.t != T_PYC && p->t.t != T_LLAVE_C && p->t.t != T_FIN) avz(p);
            acepta(p, T_PYC);
            continue;
        }
        err(p->t.linea, p->t.col, "declaracion no valida dentro del componente");
        avz(p);
    }
    exige(p, T_LLAVE_C, "'}'");
    p->comp = 0;
    emite(OP_FIN, 0, 0, p->t.linea);
    (void)idx;
}

static void decl_object(pa_t *p)
{
    ds_obj_t *o;
    avz(p);   /* Object */
    if (p->t.t != T_ID) { err(p->t.linea, p->t.col, "se esperaba nombre de objeto"); return; }
    if (g_nobj >= DS_MAXOBJ) return;
    o = &g_obj[g_nobj++];
    memset(o, 0, sizeof *o);
    strncpy(o->nombre, p->t.s, DS_SIMLEN - 1);
    avz(p);
    if (!exige(p, T_LLAVE_A, "'{'")) return;
    while (p->t.t != T_LLAVE_C && p->t.t != T_FIN) {
        if (p->t.t == T_PCT) {
            avz(p);
            if (p->t.t == T_ID) avz(p);
            if (!exige(p, T_LLAVE_A, "'{'")) return;
            if (p->t.t == T_LLAVE_C) { avz(p); continue; }
            /* dentro pueden ir componentes con sus valores */
            while (p->t.t != T_LLAVE_C && p->t.t != T_FIN) {
                if (p->t.t != T_ID) { avz(p); continue; }
                if (o->ncomp < 16) strncpy(o->comp[o->ncomp++], p->t.s, DS_SIMLEN - 1);
                avz(p);
                if (acepta(p, T_LLAVE_A)) {
                    while (p->t.t != T_LLAVE_C && p->t.t != T_FIN) {
                        if (p->t.t == T_ID) {
                            if (o->nvalores[o->ncomp-1] < 16) o->valores[o->ncomp-1][o->nvalores[o->ncomp-1]++] = 0;
                            avz(p);
                            if (acepta(p, T_DOS)) {
                                if (p->t.t == T_NUM) avz(p);
                                else if (p->t.t == T_STR || p->t.t == T_SYM) avz(p);
                                else if (p->t.t == T_ID) avz(p);
                            }
                            acepta(p, T_PYC);
                        } else avz(p);
                    }
                    exige(p, T_LLAVE_C, "'}'");
                }
            }
            exige(p, T_LLAVE_C, "'}'");
            continue;
        }
        avz(p);
    }
    exige(p, T_LLAVE_C, "'}'");
}

int ds_compila(const char *fuente)
{
    pa_t p;
    char cat[32] = "", ico[24] = "", disp[40] = "";

    g_ncode = 0; g_ncomp = 0; g_nknum = 0; g_nobj = 0; g_errores = 0; g_nerr = 0;
    g_nsym = 0;
    memset(&p, 0, sizeof p);
    lx_ini(&p.l, fuente);
    lx_siguiente(&p.l, &p.t2);
    avz(&p);

    while (p.t.t != T_FIN && g_errores < 20) {
        if (p.t.t == T_AT) {
            /* @Editor(...) sobre el componente siguiente */
            cat[0] = ico[0] = disp[0] = 0;
            avz(&p);
            if (p.t.t == T_ID) avz(&p);
            if (acepta(&p, T_PAR_A)) {
                while (p.t.t != T_PAR_C && p.t.t != T_FIN) {
                    char k[32];
                    if (p.t.t != T_ID) { avz(&p); continue; }
                    strncpy(k, p.t.s, sizeof k - 1); k[sizeof k - 1] = 0;
                    avz(&p);
                    if (acepta(&p, T_DOS)) {
                        if (p.t.t == T_STR) {
                            if (!strcmp(k, "category")) { strncpy(cat, p.t.s, sizeof cat - 1); }
                            else if (!strcmp(k, "icon")) { strncpy(ico, p.t.s, sizeof ico - 1); }
                            else if (!strcmp(k, "display")) { strncpy(disp, p.t.s, sizeof disp - 1); }
                            avz(&p);
                        } else if (p.t.t == T_NUM) avz(&p);
                        else avz(&p);
                    }
                    acepta(&p, T_COMA);
                }
                exige(&p, T_PAR_C, "')'");
            }
            continue;
        }
        if (p.t.t == T_HASH) {
            avz(&p);
            if (p.t.t == T_ID && !strcmp(p.t.s, "Component")) { decl_componente(&p, cat, ico, disp); continue; }
            if (p.t.t == T_ID && !strcmp(p.t.s, "Object")) { decl_object(&p); continue; }
            if (p.t.t == T_ID && !strcmp(p.t.s, "Enum")) {
                while (p.t.t != T_LLAVE_C && p.t.t != T_FIN) avz(&p);
                avz(&p); continue;
            }
            if (p.t.t == T_ID && !strcmp(p.t.s, "Struct")) {
                while (p.t.t != T_LLAVE_C && p.t.t != T_FIN) avz(&p);
                avz(&p); continue;
            }
            if (p.t.t == T_ID && (!strcmp(p.t.s, "Fn") || !strcmp(p.t.s, "Function"))) {
                while (p.t.t != T_LLAVE_C && p.t.t != T_FIN) avz(&p);
                avz(&p); continue;
            }
            err(p.t.linea, p.t.col, "declaracion '#' desconocida");
            continue;
        }
        {
            char m[96];
            snprintf(m, sizeof m, "se esperaba una declaracion (#, %c o @), no '%s'", '%', p.t.s);
            err(p.t.linea, p.t.col, m);
        }
        avz(&p);
    }
    emite(OP_FIN, 0, 0, 0);
    return g_errores;
}

/* ---------------- API para la VM y el manifiesto ---------------- */
vin_t *ds_codigo(void)        { return g_code; }
int    ds_ncodigo(void)       { return g_ncode; }
int    ds_codigo_tam(void)    { return g_ncode * (int)sizeof(ins_t); }
int    ds_num_componentes(void){ return g_ncomp; }
int    ds_num_objetos(void)   { return g_nobj; }
const char *ds_componente_nombre(int i)
{ return (i >= 0 && i < g_ncomp) ? g_comp[i].nombre : ""; }
const char *ds_componente_categoria(int i)
{ return (i >= 0 && i < g_ncomp) ? g_comp[i].categoria : ""; }
int ds_componente_nparams(int i)
{ return (i >= 0 && i < g_ncomp) ? g_comp[i].nparams : 0; }
const char *ds_param_nombre(int i, int k)
{ if (i < 0 || i >= g_ncomp || k < 0 || k >= g_comp[i].nparams) return "";
  return g_comp[i].params[k].nombre; }
const char *ds_param_tipo(int i, int k)
{ if (i < 0 || i >= g_ncomp || k < 0 || k >= g_comp[i].nparams) return "";
  return g_comp[i].params[k].tipo; }
int ds_componente_neventos(int i)
{ return (i >= 0 && i < g_ncomp) ? g_comp[i].nev : 0; }
const char *ds_evento_param(int i, int k, int q)
{ if (i < 0 || i >= g_ncomp || k < 0 || k >= g_comp[i].nev || q < 0 ||
      q >= g_comp[i].ev[k].nparams) return "";
  return g_comp[i].ev[k].pnombre[q]; }
const char *ds_evento_nombre(int i, int k)
{ if (i < 0 || i >= g_ncomp || k < 0 || k >= g_comp[i].nev) return "";
  return g_comp[i].ev[k].nombre; }

/* busqueda de una funcion por nombre; devuelve su pc y el numero de params */
int ds_busca_fn(const char *nombre, int *nparams)
{
    int i, k;
    if (nparams) *nparams = 0;
    for (i = 0; i < g_ncomp; i++)
        for (k = 0; k < g_comp[i].nfn; k++)
            if (!strcmp(g_comp[i].fn[k].nombre, nombre)) {
                if (nparams) *nparams = g_comp[i].fn[k].nparams;
                return g_comp[i].fn[k].inicio;
            }
    return -1;
}
/* pc del receptor del evento k del componente i */
int ds_busca_receptor(int comp, int ev)
{
    int k;
    if (comp < 0 || comp >= g_ncomp) return -1;
    for (k = 0; k < g_comp[comp].norec; k++)
        if (g_comp[comp].rec_ev[k] == ev) return g_comp[comp].fn[k].inicio;
    return -1;
}

/* manifiesto JSON: lo que el editor usa para pintar el panel de propiedades */
int ds_manifiesto(char *dst, int tope)
{
    int i, k, n = 0;
    n += snprintf(dst + n, (size_t)(tope - n), "{\n  \"formato\": \"dek-manifiesto/1\",\n  \"componentes\": [\n");
    for (i = 0; i < g_ncomp; i++) {
        ds_comp_t *c = &g_comp[i];
        n += snprintf(dst + n, (size_t)(tope - n),
            "    {\n      \"id\": \"%s\",\n      \"editor\": { \"categoria\": \"%s\", \"icono\": \"%s\", \"nombre\": \"%s\" },\n      \"params\": [",
            c->nombre, c->categoria, c->icono, c->display);
        for (k = 0; k < c->nparams; k++) {
            ds_param_t *pp = &c->params[k];
            n += snprintf(dst + n, (size_t)(tope - n),
                "%s\n        { \"nombre\": \"%s\", \"tipo\": \"%s\", \"defecto\": %g }",
                k ? "," : "", pp->nombre, pp->tipo[0] ? pp->tipo : "Float", pp->defecto);
        }
        n += snprintf(dst + n, (size_t)(tope - n), "\n      ],\n      \"eventos\": [");
        for (k = 0; k < c->nev; k++)
            n += snprintf(dst + n, (size_t)(tope - n), "%s\n        { \"nombre\": \"%s\" }",
                          k ? "," : "", c->ev[k].nombre);
        n += snprintf(dst + n, (size_t)(tope - n), "\n      ],\n      \"estados\": [");
        for (k = 0; k < c->nst; k++)
            n += snprintf(dst + n, (size_t)(tope - n), "%s\"%s\"", k ? ", " : "", c->st_nombre[k]);
        n += snprintf(dst + n, (size_t)(tope - n), "]\n    }%s\n", (i == g_ncomp - 1) ? "" : ",");
    }
    n += snprintf(dst + n, (size_t)(tope - n), "  ],\n  \"objetos\": %d,\n  \"bytecode\": %d\n}\n", g_nobj, g_ncode);
    return n;
}

/* bytecode serializado: cabecera + instrucciones */
int ds_guarda_bytecode(const char *ruta)
{
    FILE *f = fopen(ruta, "wb");
    int i;
    if (!f) return 0;
    fwrite("DKSC", 1, 4, f);
    fwrite(&g_ncode, sizeof g_ncode, 1, f);
    for (i = 0; i < g_ncode; i++) {
        fputc(g_code[i].op, f);
        fwrite(&g_code[i].a, sizeof(int), 1, f);
        fwrite(&g_code[i].b, sizeof(int), 1, f);
        fwrite(&g_code[i].linea, sizeof(int), 1, f);
    }
    fclose(f);
    return 1;
}
int ds_carga_bytecode(const char *ruta)
{
    FILE *f = fopen(ruta, "rb");
    char cab[4];
    int i;
    if (!f) return 0;
    if (fread(cab, 1, 4, f) != 4 || memcmp(cab, "DKSC", 4)) { fclose(f); return 0; }
    if (fread(&g_ncode, sizeof g_ncode, 1, f) != 1) { fclose(f); return 0; }
    if (g_ncode > DS_MAXINS) g_ncode = DS_MAXINS;
    for (i = 0; i < g_ncode; i++) {
        g_code[i].op = (unsigned char)fgetc(f);
        if (fread(&g_code[i].a, sizeof(int), 1, f) != 1) break;
        if (fread(&g_code[i].b, sizeof(int), 1, f) != 1) break;
        if (fread(&g_code[i].linea, sizeof(int), 1, f) != 1) break;
    }
    fclose(f);
    return 1;
}
