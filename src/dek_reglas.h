/* SPDX-License-Identifier: Apache-2.0 */
/* ============================================================
   DEK — REGLAS DE JUEGO (interfaz entre motor y juego)
   ------------------------------------------------------------
   El motor NO sabe qué es una llave, una puerta ni una meta. Sabe pintar,
   mover, colisionar, emitir eventos y ejecutar scripts. Todo lo que es
   "juego" vive en un módulo de reglas que se engancha aquí.

   Si no se engancha ninguno, el motor funciona igual: puedes pasear por
   el nivel, disparar y los scripts responden. Eso es lo correcto: un
   motor no debe morir porque no haya juego.

   Para hacer un juego: implementa estas funciones y llama a
   dek_reglas_engancha() en dek_init() (o desde tu main).
   ============================================================ */
#ifndef DEK_REGLAS_H
#define DEK_REGLAS_H

typedef struct {
    const char *nombre;

    /* se llama al entrar en un nivel (0..n) */
    void (*nivel_inicia)(int nivel);

    /* cada tick de simulación, después de mover al jugador */
    void (*tick)(double dt);

    /* eventos del motor que el juego puede querer */
    void (*al_recoger)(int tipo_pickup, double x, double y);
    void (*al_matar_enemigo)(int tipo, double x, double y);
    void (*al_disparar)(void);
    void (*al_morir_jugador)(void);
    void (*al_tocar_pared)(double x, double y);

    /* disparadores de puerta y salida: el juego decide si se abre y si se
       pasa de nivel. Devolver 0 en puede_abrir = la puerta no cede. */
    int  (*puede_abrir)(int id_disparador);
    void (*al_abrir)(int id_disparador);
    void (*al_llegar_salida)(int nivel);

    /* textos del HUD: el juego decide qué significan las cifras */
    const char *etiqueta_objetivo;   /* "llave", "meta", "" ... */
    int  (*objetivo_hecho)(void);    /* 1 = nivel completado */
    void (*dibuja_hud)(void);        /* capa propia encima del HUD del motor */

    /* --- dirección de aparición (v9): el motor NO sabe de cuotas ni de
       puntos de spawn. El juego decide cuándo y dónde aparecen entidades.
       meta_bajas devuelve la cuota del nivel (0 = sin cuota). dirige_spawn
       se llama cada tick, después de la IA, y usa la API pública de
       creación de entidades. NULL = no aparece nada (caja de arena). --- */
    int  (*meta_bajas)(void);
    void (*dirige_spawn)(double dt);
} dek_reglas_t;

/* el juego engancha sus reglas; pasar NULL para desenganchar */
void               dek_reglas_engancha(const dek_reglas_t *r);
const dek_reglas_t *dek_reglas(void);

/* atajos para el motor: llaman a las reglas si hay juego enganchado */
int  dek_reglas_puede_abrir(int id_disparador);
int  dek_reglas_meta(void);            /* cuota de bajas del juego (0 si no hay) */
void dek_avisa_spawn(double dt);       /* el juego dirige las apariciones */

/* avisos del motor hacia el juego (los llama el motor) */
void dek_avisa_nivel(int nivel);
void dek_avisa_abrir(int id_disparador);
void dek_avisa_salida(int nivel);
void dek_avisa_tick(double dt);
void dek_avisa_pickup(int tipo, double x, double y);
void dek_avisa_muerte_enemigo(int tipo, double x, double y);
void dek_avisa_disparo(void);
void dek_avisa_muerte_jugador(void);

#endif
