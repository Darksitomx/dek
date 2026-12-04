/* SPDX-License-Identifier: Apache-2.0 */
/* ============================================================
   DEK — capa Android.
   android_native_app_glue + EGL + GLES2 + AAudio.
   El motor pinta con indices de paleta (1 byte por pixel). Aqui se convierten
   a RGB en la CPU (dek_frame_rgb, una tabla de 256 colores) y se sube una
   textura GL_RGB que el movil escala con GL_LINEAR.

   Por que no se filtra en indices: si la textura fuera de indices y se
   muestreara con LINEAR, se interpolarian INDICES, no colores. El indice 20 y
   el 30 dan 25, que es un color de otra rampa: saldrian tonos inventados. En
   RGB, en cambio, interpolar es exactamente lo correcto y el escalado a la
   pantalla sale suave. Coste: 480x300x3 = 432 KB por frame (26 MB/s a 60 fps),
   nada para una GPU movil.

   Los toques llegan por AInputEvent (el glue ya los engancha).
   ============================================================ */
#include <android_native_app_glue.h>
#include <android/log.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <aaudio/AAudio.h>
#include <dlfcn.h>
#include <time.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <pthread.h>

#include "dek.h"
#include "dek_audio.h"

/* pantallas de la aplicacion (android/ui_dek.c) */
void ui_pulsa(int mx, int my, int tipo);
void ui_hover(int mx, int my);
void ui_avanza(double dt);
int  ui_pantalla(void);
int  ui_juego_activo(void);
int  ui_quiere_salir(void);

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  "DEK", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "DEK", __VA_ARGS__)

/* ---------------- GL ---------------- */
static EGLDisplay g_dpy = EGL_NO_DISPLAY;
static EGLSurface g_sur = EGL_NO_SURFACE;
static EGLContext g_ctx = EGL_NO_CONTEXT;
static ANativeWindow *g_win;
static int g_ancho, g_alto;
static int g_escala;          /* lado corto del viewport ya alineado */
static GLint g_u_tam, g_u_texel, g_u_modo;
/* 1 = escalado entero con vecino mas cercano: la imagen del motor se
   amplia 2x o 3x EXACTA, sin mezclar, y se ve nitida pero con el grano de
   640x400 (es lo que hacia un CRT/monitor de la epoca). 0 = LINEAR, suave
   pero con halos. Se conmuta con dos dedos una vez en el area central. */
static int   g_modo_escala = 1;
static GLuint g_tex_rgb, g_prog, g_vbo;
static GLint  g_a_pos, g_a_uv, g_u_tex;

/* ---------------- entrada ---------------- */
typedef struct {
    float x, y;
    int   activo;
    float ox, oy;          /* origen: donde empezo el toque */
} dedo_t;

static dedo_t g_dedos[10];
static dek_input_t g_in;
static int g_disparo_pedido;
static double g_ultimo_disparo;

static double ahora(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

/* ---------------- audio ---------------- */
static AAudioStream *g_stream;
static int g_audio_ok;
static volatile int g_pausado;

/* AAudio solo existe en Android 8+. Se carga con dlopen para que el APK
   arranque tambien en Android 5-7 (alli simplemente no habra sonido, en
   vez de que el enlazador no encuentre libaaudio.so y mate la app). */
/* punteros a las funciones de AAudio: se resuelven con dlsym, asi que el
   .so no depende de libaaudio.so y arranca en cualquier Android */
static struct {
    aaudio_result_t (*crear)(AAudioStreamBuilder **);
    aaudio_result_t (*set_formato)(AAudioStreamBuilder *, aaudio_format_t);
    aaudio_result_t (*set_canales)(AAudioStreamBuilder *, int32_t);
    aaudio_result_t (*set_rate)(AAudioStreamBuilder *, int32_t);
    aaudio_result_t (*set_modo)(AAudioStreamBuilder *, aaudio_performance_mode_t);
    aaudio_result_t (*set_cb)(AAudioStreamBuilder *, aaudio_data_callback_result_t (*)(AAudioStream *, void *, void *, int32_t), void *);
    aaudio_result_t (*set_capacidad)(AAudioStreamBuilder *, int32_t);
    aaudio_result_t (*abrir)(AAudioStreamBuilder *, AAudioStream **);
    aaudio_result_t (*borrar_builder)(AAudioStreamBuilder *);
    aaudio_result_t (*arrancar)(AAudioStream *);
    aaudio_result_t (*parar)(AAudioStream *);
    aaudio_result_t (*cerrar)(AAudioStream *);
} aa;
static void *p_aaudio;

static aaudio_data_callback_result_t cb_audio(AAudioStream *s, void *u, void *datos, int32_t frames)
{
    (void)s; (void)u;
    if (g_pausado) memset(datos, 0, (size_t)frames * sizeof(short));
    else dek_audio_render((short *)datos, frames);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

static void audio_inicia(void)
{
    AAudioStreamBuilder *b = NULL;

    if (!p_aaudio) {
        p_aaudio = dlopen("libaaudio.so", RTLD_NOW | RTLD_LOCAL);
        if (!p_aaudio) { LOGI("audio: sin AAudio (Android 7 o anterior)"); return; }
#define SIM(n, f)  *(void **)(&aa.n) = dlsym(p_aaudio, f)
        SIM(crear,        "AAudio_createStreamBuilder");
        SIM(set_formato,  "AAudioStreamBuilder_setFormat");
        SIM(set_canales,  "AAudioStreamBuilder_setChannelCount");
        SIM(set_rate,     "AAudioStreamBuilder_setSampleRate");
        SIM(set_modo,     "AAudioStreamBuilder_setPerformanceMode");
        SIM(set_cb,       "AAudioStreamBuilder_setDataCallback");
        SIM(set_capacidad,"AAudioStreamBuilder_setBufferCapacityInFrames");
        SIM(abrir,        "AAudioStreamBuilder_openStream");
        SIM(borrar_builder,"AAudioStreamBuilder_delete");
        SIM(arrancar,     "AAudioStream_requestStart");
        SIM(parar,        "AAudioStream_requestStop");
        SIM(cerrar,       "AAudioStream_close");
#undef SIM
        if (!aa.crear || !aa.abrir) { LOGI("audio: AAudio incompleto"); return; }
    }
    if (aa.crear(&b) != AAUDIO_OK) { LOGE("AAudio: sin builder"); return; }
    aa.set_formato(b, AAUDIO_FORMAT_PCM_I16);
    aa.set_canales(b, 1);
    aa.set_rate(b, NA_RATE);
    aa.set_modo(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    aa.set_cb(b, cb_audio, NULL);
    aa.set_capacidad(b, 1024);
    if (aa.abrir(b, &g_stream) == AAUDIO_OK) {
        aa.arrancar(g_stream);
        g_audio_ok = 1;
        LOGI("audio AAudio %d Hz mono", NA_RATE);
    } else {
        LOGE("audio: no se pudo abrir AAudio (el juego sigue sin sonido)");
    }
    aa.borrar_builder(b);
}

/* ---------------- shaders ---------------- */
static const char *VS =
    "attribute vec2 a_pos;\n"
    "attribute vec2 a_uv;\n"
    "varying vec2 v_uv;\n"
    "void main(){ v_uv = a_uv; gl_Position = vec4(a_pos, 0.0, 1.0); }\n";

/* El muestreo lo hace la GPU con GL_LINEAR sobre la textura RGB: interpola
   colores de verdad, asi que el escalado de 480x300 a la pantalla del movil
   sale suave en vez de a bloques. */
static const char *FS =
    "precision mediump float;\n"
    "uniform sampler2D u_tex;\n"
    "uniform vec2 u_tam;\n"
    "uniform vec2 u_texel;\n"
    "uniform float u_modo;\n"
    "varying vec2 v_uv;\n"
    "void main(){\n"
    "  if (u_modo > 0.5) {\n"
    "    vec2 t = u_texel * 0.5;\n"
    "    vec2 q = floor(v_uv * u_tam + t) / u_tam;\n"
    "    gl_FragColor = texture2D(u_tex, q);\n"
    "  } else {\n"
    "    gl_FragColor = texture2D(u_tex, v_uv);\n"
    "  }\n"
    "}\n";

static GLuint compila(GLenum tipo, const char *src)
{
    GLuint s = glCreateShader(tipo);
    GLint ok = 0;
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        LOGE("shader: %s", log);
        return 0;
    }
    return s;
}

static int gl_inicia(void)
{
    static const float quad[] = {
        -1.f, -1.f, 0.f, 1.f,
         1.f, -1.f, 1.f, 1.f,
        -1.f,  1.f, 0.f, 0.f,
         1.f,  1.f, 1.f, 0.f
    };
    GLuint vs = compila(GL_VERTEX_SHADER, VS);
    GLuint fs = compila(GL_FRAGMENT_SHADER, FS);

    if (!vs || !fs) return 0;
    g_prog = glCreateProgram();
    glAttachShader(g_prog, vs);
    glAttachShader(g_prog, fs);
    glLinkProgram(g_prog);
    g_a_pos = glGetAttribLocation(g_prog, "a_pos");
    g_a_uv  = glGetAttribLocation(g_prog, "a_uv");
    g_u_tex = glGetUniformLocation(g_prog, "u_tex");
    g_u_tam = glGetUniformLocation(g_prog, "u_tam");
    g_u_texel = glGetUniformLocation(g_prog, "u_texel");
    g_u_modo = glGetUniformLocation(g_prog, "u_modo");

    glGenBuffers(1, &g_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);

    glGenTextures(1, &g_tex_rgb);
    glBindTexture(GL_TEXTURE_2D, g_tex_rgb);
    /* GL_LINEAR: aqui SI se puede suavizar, porque son colores reales */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, DEK_W, DEK_H, 0,
                 GL_RGB, GL_UNSIGNED_BYTE, dek_frame_rgb());
    return 1;
}

static void gl_dibuja(void)
{
    /* indices -> RGB (432 KB a 480x300) y a la GPU. La tabla de paleta ya la
       aplica dek_frame_rgb; aqui no hace falta ninguna LUT. */
    glBindTexture(GL_TEXTURE_2D, g_tex_rgb);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, DEK_W, DEK_H,
                    GL_RGB, GL_UNSIGNED_BYTE, dek_frame_rgb());

    /* Escalado con proporcion: se centra un rectangulo del mismo 8:5 que el
       framebuffer del motor (640x400). Sin esto, en un movil 20:9 el QUAD se
       estiraba a pantalla completa y las cosas salian alargadas y con
       dientes que no eran del motor. */
    {
        int vw, vh;
        if ((long)g_ancho * DEK_H <= (long)g_alto * DEK_W) {
            vw = g_ancho; vh = g_ancho * DEK_H / DEK_W;
        } else {
            vh = g_alto;  vw = g_alto * DEK_W / DEK_H;
        }
        glViewport((g_ancho - vw) / 2, (g_alto - vh) / 2, vw, vh);
        if (vw < 1) vw = 1;
        g_escala = vw / DEK_W;
        if (g_escala < 1) g_escala = 1;
    }
    glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(g_prog);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_tex_rgb);
    glUniform1i(g_u_tex, 0);
    glUniform2f(g_u_tam, (float)DEK_W, (float)DEK_H);
    glUniform2f(g_u_texel, 1.0f / (float)DEK_W, 1.0f / (float)DEK_H);
    glUniform1f(g_u_modo, g_modo_escala ? 1.0f : 0.0f);

    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glEnableVertexAttribArray((GLuint)g_a_pos);
    glEnableVertexAttribArray((GLuint)g_a_uv);
    glVertexAttribPointer((GLuint)g_a_pos, 2, GL_FLOAT, GL_FALSE, 16, (void *)0);
    glVertexAttribPointer((GLuint)g_a_uv,  2, GL_FLOAT, GL_FALSE, 16, (void *)8);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    eglSwapBuffers(g_dpy, g_sur);
}

/* ---------------- traduccion de toques ---------------- */
static void tactil(void)
{
    int i, izq = -1, der = -1;
    float mitad = (float)g_ancho * 0.5f;

    for (i = 0; i < 10; i++) {
        if (!g_dedos[i].activo) continue;
        if (g_dedos[i].ox < mitad) { if (izq < 0) izq = i; }
        else if (der < 0) der = i;
    }

    memset(&g_in, 0, sizeof g_in);

    /* Si la pantalla activa es menu o editor, los dedos son de la UI: se
       pasan a coordenadas de la rejilla 320x200 y ui_dek decide. */
    if (ui_pantalla() != 1) {
        int i;
        double vw, vh, esc;
        if ((double)g_ancho * DEK_H <= (double)g_alto * DEK_W) {
            vw = g_ancho; vh = (double)g_ancho * DEK_H / DEK_W;
        } else {
            vh = g_alto; vw = (double)g_alto * DEK_W / DEK_H;
        }
        esc = vw / DEK_HUD_W;
        if (esc <= 0) esc = 1;
        for (i = 0; i < 10; i++) {
            int mx, my;
            if (!g_dedos[i].activo) continue;
            mx = (int)(((double)g_dedos[i].x - (g_ancho - vw) / 2.0) / esc);
            my = (int)(((double)g_dedos[i].y - (g_alto - vh) / 2.0) / esc);
            if (mx < 0 || my < 0 || mx >= DEK_HUD_W || my >= DEK_HUD_H) {
                /* fuera del lienzo: un toque en el borde superior izquierdo
                   durante un segundo vuelve al menu (gesto de salida) */
                if (g_dedos[i].y < 8 && g_dedos[i].x < 8) ui_pulsa(0, 0, 3);
                continue;
            }
            ui_pulsa(mx, my, 0);
        }
        return;
    }

    /* izquierda: el punto donde apoyas es el centro del joystick */
    if (izq >= 0) {
        float dx = g_dedos[izq].x - g_dedos[izq].ox;
        float dy = g_dedos[izq].y - g_dedos[izq].oy;
        float u = (float)g_ancho * 0.045f;
        g_in.move   = (dy < -u) ?  1.0 : (dy > u ? -1.0 : 0.0);
        g_in.strafe = (dx >  u) ?  1.0 : (dx < -u ? -1.0 : 0.0);
    }
    /* derecha: arrastrar gira (horizontal) e inclina la mirada (vertical);
       dejar el dedo quieto dispara */
    if (der >= 0) {
        float dx = g_dedos[der].x - g_dedos[der].ox;
        float dy = g_dedos[der].y - g_dedos[der].oy;
        float u = (float)g_ancho * 0.03f;
        float uv = (float)g_alto * 0.06f;
        g_in.turn  = (dx > u) ? 1.0 : (dx < -u ? -1.0 : 0.0);
        /* arrastrar hacia arriba mira hacia arriba */
        g_in.pitch = (dy < -uv) ? 1.0 : (dy > uv ? -1.0 : 0.0);
        if (fabsf(dx) <= u && fabsf(dy) <= uv && ahora() - g_ultimo_disparo > 0.001) g_disparo_pedido = 1;
    }
    /* boton de disparo: mantener pulsado dispara en automatico */
    for (i = 0; i < 10; i++) {
        if (!g_dedos[i].activo) continue;
        if (g_dedos[i].x > (float)g_ancho * 0.88f && g_dedos[i].y > (float)g_alto * 0.82f) {
            g_disparo_pedido = 1;
            break;
        }
    }
    if (g_disparo_pedido) {
        g_in.fire = 1;
        g_ultimo_disparo = ahora();
        g_disparo_pedido = 0;
    }
}

static int32_t maneja_entrada(struct android_app *app, AInputEvent *ev)
{
    (void)app;
    if (AInputEvent_getType(ev) == AINPUT_EVENT_TYPE_MOTION) {
        int32_t accion = AMotionEvent_getAction(ev);
        int32_t que = (accion & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
                      AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
        int32_t tipo = accion & AMOTION_EVENT_ACTION_MASK;
        size_t n = AMotionEvent_getPointerCount(ev);
        size_t i;

        for (i = 0; i < n && i < 10; i++) {
            int32_t id = AMotionEvent_getPointerId(ev, i);
            float x = AMotionEvent_getX(ev, i), y = AMotionEvent_getY(ev, i);
            if (id < 0 || id >= 10) continue;
            g_dedos[id].x = x; g_dedos[id].y = y;
            if (tipo == AMOTION_EVENT_ACTION_DOWN || tipo == AMOTION_EVENT_ACTION_POINTER_DOWN) {
                if ((int32_t)i == que || tipo == AMOTION_EVENT_ACTION_DOWN) {
                    g_dedos[id].activo = 1;
                    g_dedos[id].ox = x; g_dedos[id].oy = y;
                }
            } else if (tipo == AMOTION_EVENT_ACTION_UP || tipo == AMOTION_EVENT_ACTION_POINTER_UP) {
                if ((int32_t)i == que || tipo == AMOTION_EVENT_ACTION_UP) g_dedos[id].activo = 0;
            } else if (tipo == AMOTION_EVENT_ACTION_MOVE) {
                g_dedos[id].activo = 1;
            }
        }
        /* tres dedos a la vez: conmuta nitido (escalado entero) <-> suave.
           Se hace en la capa GL, sin tocar el motor. */
        if (n >= 3 && tipo == AMOTION_EVENT_ACTION_POINTER_DOWN) {
            g_modo_escala = !g_modo_escala;
            LOGI("escalado %s (escala x%d)", g_modo_escala ? "nitido" : "suave", g_escala);
        }
        tactil();
        return 1;
    }
    return 0;
}

/* ---------------- EGL ---------------- */
static int egl_inicia(void)
{
    const EGLint attrs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    const EGLint cattrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    EGLConfig cfg;
    EGLint num;

    g_dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (g_dpy == EGL_NO_DISPLAY) { LOGE("sin display EGL"); return 0; }
    if (!eglInitialize(g_dpy, NULL, NULL)) { LOGE("eglInitialize"); return 0; }
    if (!eglChooseConfig(g_dpy, attrs, &cfg, 1, &num) || num < 1) { LOGE("eglChooseConfig"); return 0; }
    g_sur = eglCreateWindowSurface(g_dpy, cfg, g_win, NULL);
    if (g_sur == EGL_NO_SURFACE) { LOGE("eglCreateWindowSurface"); return 0; }
    g_ctx = eglCreateContext(g_dpy, cfg, EGL_NO_CONTEXT, cattrs);
    if (g_ctx == EGL_NO_CONTEXT) { LOGE("eglCreateContext"); return 0; }
    if (!eglMakeCurrent(g_dpy, g_sur, g_sur, g_ctx)) { LOGE("eglMakeCurrent"); return 0; }
    return 1;
}

static void egl_cierra(void)
{
    if (g_dpy != EGL_NO_DISPLAY) {
        eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (g_ctx != EGL_NO_CONTEXT) eglDestroyContext(g_dpy, g_ctx);
        if (g_sur != EGL_NO_SURFACE) eglDestroySurface(g_dpy, g_sur);
        eglTerminate(g_dpy);
    }
    g_dpy = EGL_NO_DISPLAY; g_ctx = EGL_NO_CONTEXT; g_sur = EGL_NO_SURFACE;
}

/* ---------------- hilo del juego ---------------- */
static struct android_app *g_app;      /* para cerrar la actividad al SALIR */
static pthread_t g_hilo;
static volatile int g_hilo_listo;

static void *hilo_juego(void *arg)
{
    double t_logica, t_ahora;
    (void)arg;

    if (!egl_inicia()) { LOGE("no hay EGL"); return NULL; }
    if (!gl_inicia()) { LOGE("no hay GL"); return NULL; }

    /* Se arranca en el MENU: el motor ya no trae juego dentro, asi que
       dek_init() aqui deja una caja de arena y la pantalla la pone ui_dek.c */
    dek_init();
    dek_audio_init();
    audio_inicia();
    g_hilo_listo = 1;
    LOGI("listo: %dx%d, motor %dx%d", g_ancho, g_alto, DEK_W, DEK_H);

    t_logica = ahora();
    while (g_win && !g_pausado) {
        int pasos = 0;
        t_ahora = ahora();
        while (t_ahora - t_logica >= 1.0 / 90.0 && pasos < 4) {
            double dt = 1.0 / 90.0;
            if (ui_juego_activo()) dek_tick(dt, &g_in);   /* en el menu no se juega */
            ui_avanza(dt);
            t_logica += dt;
            pasos++;
        }
        if (pasos == 4) t_logica = t_ahora;      /* no espiralizar */

        dek_render();
        gl_dibuja();
        if (ui_quiere_salir()) break;      /* SALIR del menu: cierre limpio */

        {
            double sobra = (1.0 / 60.0) - (ahora() - t_ahora);
            if (sobra > 0.001) {
                struct timespec ts;
                ts.tv_sec = (time_t)sobra;
                ts.tv_nsec = (long)((sobra - (double)ts.tv_sec) * 1e9);
                nanosleep(&ts, NULL);
            }
        }
    }
    if (g_stream) { aa.parar(g_stream); aa.cerrar(g_stream); g_stream = NULL; }
    egl_cierra();
    ANativeActivity_finish(g_app);         /* vuelve al lanzador, no mata el proceso */
    LOGE("hilo del juego terminado");
    return NULL;
}

static void app_cmd(struct android_app *app, int32_t cmd)
{
    switch (cmd) {
    case APP_CMD_INIT_WINDOW:
        if (app->window) {
            g_win = app->window;
            g_ancho = ANativeWindow_getWidth(g_win);
            g_alto  = ANativeWindow_getHeight(g_win);
            if (!g_hilo_listo) pthread_create(&g_hilo, NULL, hilo_juego, NULL);
            g_pausado = 0;
        }
        break;
    case APP_CMD_TERM_WINDOW:
        g_win = NULL;
        break;
    case APP_CMD_GAINED_FOCUS:
        g_pausado = 0;
        break;
    case APP_CMD_LOST_FOCUS:
        g_pausado = 1;
        break;
    default:
        break;
    }
}

__attribute__((visibility("default")))
void android_main(struct android_app *app)
{
    g_app = app;
    app->onAppCmd = app_cmd;
    app->onInputEvent = maneja_entrada;

    for (;;) {
        int eventos;
        struct android_poll_source *src;
        /* si no hay ventana, dormir esperando; si la hay, no bloquear */
        int timeout = g_win ? 0 : -1;
        while (ALooper_pollOnce(timeout, NULL, &eventos, (void **)&src) >= 0) {
            if (src) src->process(app, src);
            if (app->destroyRequested) {
                g_win = NULL;
                g_pausado = 1;
                if (g_hilo_listo) pthread_join(g_hilo, NULL);
                return;
            }
            timeout = g_win ? 0 : -1;
        }
    }
}
