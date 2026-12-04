# Backend GPU — DEK 9.0 (Fase B)

Render del mundo con **OpenGL ES 2.0** en lugar del raycaster software.
El núcleo del motor no cambia: el backend lee el nivel y la cámara por la
API pública y produce un framebuffer RGB. Si no hay GPU, el juego sigue con
el rasterizador software (por eso `make test` no depende de EGL).

## Qué dibuja

- **Geometría 3D real**: cada celda libre aporta un cuadrilátero de suelo y
  otro de techo a su altura (`g_piso`/`g_techo` × 0.30); cada muro aporta
  las caras expuestas hacia celdas libres, de `z=0` a `z=1.55`.
- **Texturas**: las del motor (`dek_textura(id)`, luminancia 128×128) se
  suben a la GPU y se tiñen por el color del material (`dek_ramp_material`
  + paleta). Suelo→tex 0, techo→tex 1, muros→tex 2.
- **Luz y niebla**: luz direccional fija + ambiente en el fragment shader,
  y niebla exponencial por distancia de cámara.
- **Perspectiva**: cámara en `(jugador.x, jugador.y, suelo+0.58)`, yaw/pitch
  de `dek_camara_yaw/pitch`, FOV horizontal ~80°.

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
void dek_gpu_apaga(void);
```

## Compilar y probar

Necesita headers y librerías EGL/GLES2:

- Escritorio (Debian/Ubuntu): `libegl1-mesa-dev libgles2-mesa-dev libgl1-mesa-dri`.
- Termux: `pkg install mesa libglvnd-dev`.

```sh
make gpu        # compila out/gpu_test
make test-gpu   # render headless + comprobaciones + out/gpu_cam*.ppm
```

`make test-gpu` usa llvmpipe si no hay GPU real. La prueba coloca la cámara
en una celda libre, gira 4 orientaciones y comprueba que cada frame tiene
variación (no es plano) y que girar cambia la imagen. Guarda PPM para
inspección visual. Si no hay GPU, marca SKIP y no falla.

## Validado

- Escritorio: `llvmpipe (LLVM 19.1.7)`, OpenGL ES 3.2 Mesa 25.0.7.
- Android (Termux, Huawei RBN-NX3): `zink Vulkan 1.4 (llvmpipe LLVM 21.1.8)`,
  OpenGL ES 3.2 Mesa 26.3.1.
- Frames idénticos en ambos (mismas estadísticas por cámara).

## Pendiente (siguientes pasos de Fase B)

- Integrar el backend en el camino de frame en vivo (`dek_frame_rgb`) con
  composición del HUD/sprites encima del mundo GPU.
- Materiales con mapas de normales, sombras, mallas glTF, post-proceso.
- Backend GLES3 y selección automática GPU/software por dispositivo.
