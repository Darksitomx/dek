/* SPDX-License-Identifier: Apache-2.0 */
/* DEK — DekScript: interfaz publica del compilador y la VM */
#ifndef DEK_SCRIPT_H
#define DEK_SCRIPT_H

#define DS_MAXSIM   512
#define DS_SIMLEN   40
#define DS_MAXCOMP  32
#define DS_MAXOBJ   32
#define DS_MAXNOM   32

typedef enum { VT_NONE = 0, VT_NUM, VT_BOOL, VT_SYM, VT_STR } vt_t;

typedef struct {
    vt_t   t;
    double n;
    char  *s;
} val_t;

/* compila un fuente a bytecode; devuelve el numero de errores */
int  ds_compila(const char *fuente);
/* vuelca los errores (con linea:columna) a dst; devuelve cuantos hay */
int  ds_errores(char *dst, int tope);
/* bytes de bytecode generados (para el manifiesto y las pruebas) */
int  ds_codigo_tam(void);
/* cuantos componentes y objetos se declararon */
int  ds_num_componentes(void);
int  ds_num_objetos(void);
const char *ds_componente_nombre(int i);
const char *ds_componente_categoria(int i);
int  ds_componente_nparams(int i);
const char *ds_param_nombre(int i, int k);
const char *ds_param_tipo(int i, int k);
int  ds_componente_neventos(int i);
const char *ds_evento_nombre(int i, int k);
const char *ds_evento_param(int i, int k, int q);
/* manifiesto JSON para el editor (lo que pinta el panel de propiedades) */
int  ds_manifiesto(char *dst, int tope);
/* fuente .dksc (bytecode serializado) */
int  ds_guarda_bytecode(const char *ruta);
int  ds_carga_bytecode(const char *ruta);
typedef struct { unsigned char op; int a, b, linea; } vin_t;
vin_t *ds_codigo(void);
int    ds_ncodigo(void);
int    ds_busca_fn(const char *nombre, int *nparams);
int    ds_busca_receptor(int comp, int ev);
int    ds_simbolo(const char *s);
const char *ds_simbolo_nombre(int id);

/* --- ejecucion --- */
void ds_ini(void);
void ds_frame(double dt);
/* dispara un evento por nombre sobre el componente del jugador */
int  ds_emite(const char *evento, int nargs, const val_t *args);
/* estadisticas */
int  ds_corrutinas(void);
double ds_ms_ultimo_frame(void);
int  ds_errores_runtime(void);
const char *ds_error_runtime(void);

#endif
