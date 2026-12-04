/* SPDX-License-Identifier: Apache-2.0 */
/* DEK 9.0 — backend de render GPU (OpenGL ES 2.0)
 *
 * Sustituye el raycaster software por geometria 3D real dibujada en la GPU:
 * muros, suelo y techo como cuadrilateros con textura, luz direccional,
 * niebla por distancia y proyeccion en perspectiva. El nucleo del motor no
 * cambia: este modulo lee el nivel y la camara por la API publica y produce
 * un framebuffer RGB. Si no hay GPU/EGL disponible, dek_gpu_init() devuelve
 * -1 y el juego sigue con el rasterizador software (make test no depende de
 * esto).
 *
 * Headless: inicializa EGL por la plataforma de dispositivo
 * (EGL_EXT_platform_device), que funciona sin ventana ni servidor X — valido
 * tanto para llvmpipe (pruebas) como para la GPU real en Android.
 */
#ifndef DEK_GPU_H
#define DEK_GPU_H

/* Intenta arrancar EGL/GLES2 y crear los recursos de render a w x h.
 * Devuelve 0 si la GPU queda lista, -1 si no hay GPU (usar software). */
int  dek_gpu_init(int w, int h);

/* 1 si el backend GPU esta activo y listo para dibujar. */
int  dek_gpu_disponible(void);

/* Dibuja el nivel actual desde la camara actual (posicion del jugador +
 * yaw/pitch). Devuelve 0 si dibujo, -1 si no hay GPU. */
int  dek_gpu_render(void);

/* Puntero al ultimo frame RGB (w*h*3, fila mayor, origen arriba-izquierda).
 * Valido hasta el siguiente dek_gpu_render(). NULL si no hay GPU. */
const unsigned char *dek_gpu_rgb(void);

/* Texto corto con el renderer GL (p.ej. "llvmpipe ..." o "Adreno ..."). */
const char *dek_gpu_info(void);

/* Cuantas veces se reconstruyo la geometria del nivel (la cache debe hacer
 * que esto crezca solo cuando el nivel cambia, no en cada frame). */
int dek_gpu_reconstrucciones(void);

/* Libera contexto, shaders, texturas y buffers. */
void dek_gpu_apaga(void);

/* Engancha este backend en el motor (dek_gpu_engancha) e inicializa EGL a
 * la resolucion interna del motor. La llama la app (main.c con --gpu, o el
 * test de integracion). Si no hay GPU, el motor sigue en software. */
void dek_gpu_conecta(void);

#endif /* DEK_GPU_H */
