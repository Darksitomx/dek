# Backend GPU — DEK 9.0 (Fase B)

Render del mundo con **OpenGL ES 2.0** en lugar del raycaster software.
El núcleo del motor no cambia: el backend lee el nivel y la cámara por la
API pública y produce un framebuffer RGB. Si no hay GPU, el juego sigue con
el rasterizador software (por eso `make test` no depende de EGL).

## Qué dibuja (B3)

Render en **tres pasadas**: shadow map → escena → post-proceso.

- **Geometría 3D real cacheada**: cada celda libre aporta suelo y techo;
  cada muro, sus caras expuestas más la superior. El techo tiene holgura
  sobre el suelo y los muros llegan al techo (habitaciones cerradas, sin
  huecos negros). Sin *culling*: el mundo se ve por ambas caras. La
  geometría solo se reconstruye si el nivel cambia (checksum FNV-1a de
  `g_mapa`/`g_piso`/`g_techo`/materiales); si no, se reutiliza.
- **Texturas + normales**: las del motor (`dek_textura(id)`, luminancia
  128×128) se tiñen por material (`dek_ramp_material` + paleta). De cada
  heightmap se deriva un **mapa de normales** (gradiente central) y se
  ilumina por fragmento en espacio tangente (TBN): relieve real.
- **Luz**: direccional fija con **sombra** (shadow map ortográfico centrado
  en el jugador, profundidad empaquetada en RGBA) + ambiente + **linterna
  dinámica** del jugador (`dek_linterna_estado`): un foco que ilumina hacia
  donde se mira. Niebla exponencial por distancia.
- **Post-proceso**: tonemap + gamma + viñeta sobre la escena.
- **Perspectiva**: cámara en `(jugador.x, jugador.y, suelo+0.58)`, yaw/pitch
  de `dek_camara_yaw/pitch`, proyección igualada a la del raycaster para que
  los sprites software se alineen.

## Arranque EGL (headless)

`dek_gpu_init(w,h)` prueba en orden:

1. **Plataforma de dispositivo** (`EGL_EXT_platform_device`): enumera
   dispositivos EGL y crea un display desde el primero que inicializa.
   Funciona **sin ventana ni servidor X** — es la vía que sirve tanto para
   llvmpipe (pruebas) como para la GPU real en Android.
2. Surfaceless Mesa (`EGL_MESA_platform_surfaceless`).
3. Display por defecto (Android/escritorio con ventana).

Contexto GLES2, superficie *pbuffer* `w×h`, render con `glReadPixels` y
volcado a RGB invirtiendo filas (el origen GL es abajo-izquierda).

## API

```c
int  dek_gpu_init(int w, int h);   /* 0 = GPU lista, -1 = usar software */
int  dek_gpu_disponible(void);
int  dek_gpu_render(void);         /* dibuja el nivel desde la cámara actual */
const unsigned char *dek_gpu_rgb(void);  /* w*h*3, origen arriba-izquierda */
const char *dek_gpu_info(void);    /* renderer GL */
int  dek_gpu_reconstrucciones(void); /* veces que se reconstruyo la geometria */
void dek_gpu_apaga(void);
void dek_gpu_conecta(void);        /* engancha el backend en el motor */
```

## Integración en vivo (B2)

El núcleo no depende de EGL: el backend se engancha con punteros.

```c
/* dek.h */
typedef struct { int (*init)(int,int); int (*disponible)(void);
                 int (*render)(void); const unsigned char *(*rgb)(void);
                 const char *(*info)(void); } dek_gpu_t;
void dek_gpu_engancha(const dek_gpu_t *gpu);  /* NULL = software */
int  dek_gpu_activa(void);
```

`dek_gpu_conecta()` (en `dek_gpu.c`) llama a `dek_gpu_engancha` con sus
funciones e inicializa EGL a la resolución interna. Con GPU activa:

- `dek_render()` hace el pase de profundidad (los sprites lo necesitan),
  dibuja el mundo por GPU y limpia `g_fb` al centinela `255`. Encima van
  modelos, sprites y HUD software, igual que siempre.
- `dek_frame_rgb()` compone: centinela → mundo GPU, otro valor → paleta.
  El HUD/sprites quedan **idénticos** al modo software.
- La proyección GPU iguala la del raycaster (focal anamórfica) para que los
  sprites se alineen con la geometría.

Sin GPU, o con `dek_gpu_engancha(NULL)`, todo vuelve al raycaster software
sin cambios (`make test` verde, paridad exacta del modo FPS).

Los binarios de juego enlazados con `dek_gpu.c` aceptan `--gpu [salida.png]`
(p.ej. `out/dek-clasico-gpu --gpu`), que engancha el juego, activa la GPU y
captura un frame con el mundo GPU + HUD.

## Compilar y probar

Necesita headers y librerías EGL/GLES2:

- Escritorio (Debian/Ubuntu): `libegl1-mesa-dev libgles2-mesa-dev libgl1-mesa-dri`.
- Termux: `pkg install mesa libglvnd-dev`.

```sh
make gpu        # gpu_test, gpu_integracion, gpu_b3, dek-clasico-gpu, dek-backrooms-gpu
make test-gpu   # backend + integracion + B3 (cache/linterna)
```

`make test-gpu` usa llvmpipe si no hay GPU real y corre tres pruebas:

- `gpu_test`: coloca la cámara en una celda libre, gira 4 orientaciones y
  comprueba que cada frame tiene variación y que girar cambia la imagen.
- `gpu_integracion`: engancha el juego clásico (HUD + enemigos), renderiza
  con y sin GPU desde el mismo estado y comprueba que el HUD es idéntico
  (0% de píxeles distintos) y que el mundo GPU difiere del raycaster.
- `gpu_b3`: render repetido del mismo nivel → la geometría se reconstruye
  una sola vez (caché); cambiar una celda → se reconstruye; con la linterna
  encendida el frame es más brillante (haz dinámico).

Todas guardan PPM para inspección visual y marcan SKIP si no hay GPU. Los
binarios de juego aceptan `--gpu [salida.png]` (`dek-clasico-gpu`,
`dek-backrooms-gpu`).

## Validado

- Escritorio: `llvmpipe (LLVM 19.1.7)`, OpenGL ES 3.2 Mesa 25.0.7.
- Android (Termux, Huawei RBN-NX3): `zink Vulkan 1.4 (llvmpipe LLVM 21.1.8)`,
  OpenGL ES 3.2 Mesa 26.3.1.
- Frames idénticos en ambos (mismas estadísticas por cámara).

## Pendiente (siguientes pasos de Fase B)

- Mallas glTF (carga de modelos externos) y animación esquelética.
- Backend GLES3 y selección automática GPU/software por dispositivo.
- Conexión a la GPU real del APK Android (SurfaceView / contexto EGL de la
  app), en lugar del pbuffer headless.
- Sombras de la linterna (hoy solo la direccional proyecta sombra) y
  oclusión ambiental.
