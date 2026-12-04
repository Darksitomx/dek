# Changelog — DEK

Formato basado en [Keep a Changelog](https://keepachangelog.com/es-ES/1.1.0/).
Versionado: [SemVer](https://semver.org/lang/es/).

## [9.0.0] — En desarrollo (nueva era: motor de propósito general)

### Añadido
- **Licencia Apache-2.0** (`LICENSE`, `NOTICE`): el motor es ahora legalmente libre.
- `CONTRIBUTING.md`, `CODE_OF_CONDUCT.md`, `SECURITY.md`.
- **CI** (GitHub Actions): compila el motor y los juegos, pasa `make test`
  y valida la sintaxis del Studio en cada push y PR. **Activo y en verde.**
- Cabeceras **SPDX** en los ficheros fuente.
- `doc/PLAN-9.md`: análisis y hoja de ruta de la modernización.
- **Cámara genérica por modos** (`src/dek_camara.c`): `DEK_CAM_FPS`
  (reproduce lo de siempre), `DEK_CAM_LIBRE` (sin recentrado) y
  `DEK_CAM_FIJA` (el juego manda). API `dek_camara_modo/pitch/yaw`.
- **Backend GPU (OpenGL ES 2.0)** (`src/dek_gpu.c`): geometría 3D real del
  nivel (muros, suelo y techo como cuadriláteros) con textura, luz
  direccional, niebla por distancia y proyección en perspectiva. Arranque
  EGL *headless* por plataforma de dispositivo (`EGL_EXT_platform_device`),
  válido para llvmpipe (pruebas) y para la GPU real en Android. Produce un
  framebuffer RGB. API `dek_gpu_init/render/rgb/info/apaga`. Prueba headless
  `make test-gpu` (no forma parte de `make test`, que sigue software puro).
- **Integración GPU en el camino de frame en vivo** (Fase B2): `dek_gpu_t`
  (hooks) + `dek_gpu_engancha`/`dek_gpu_activa` en el núcleo; con GPU activa,
  `dek_render` dibuja el mundo por GPU y compone encima modelos, sprites y
  HUD software (`dek_frame_rgb`). El HUD se conserva idéntico al software.
  Flag `--gpu` en los binarios de juego (`out/dek-clasico-gpu`) y prueba
  `out/gpu_integracion` (HUD idéntico, mundo GPU distinto del raycaster).
- **Materiales y luz avanzados (Fase B3)** en el backend GPU:
  - **Mapas de normales** derivados de los heightmaps del motor, con
    iluminación por fragmento en espacio tangente (TBN): los ladrillos y
    baldosas tienen relieve real.
  - **Linterna dinámica**: el haz del jugador (`dek_linterna`) es un foco
    en la GPU que ilumina hacia donde se mira (clave en The Backrooms).
  - **Sombra direccional** con *shadow map* (profundidad empaquetada en
    RGBA, portable GLES2).
  - **Post-proceso**: tonemap + gamma + viñeta en una pasada final.
  - **Caché de geometría**: el mundo solo se reconstruye cuando el nivel
    cambia (checksum FNV-1a), no en cada frame.
  - Habitaciones cerradas (techo con holgura sobre el suelo, muros que
    llegan al techo, sin *culling*) para que no haya huecos negros.
  - Prueba `out/gpu_b3` (caché + linterna) y `out/dek-backrooms-gpu --gpu`.

### Cambiado
- **Fase A (desacople):** la lógica de FPS (cuota de bajas, puntos de
  aparición, tabla de enemigos y director de respawn) sale del núcleo
  (`src/dek.c`) hacia el kit `games/fps-kit/`. El motor expone un gancho
  genérico `dirige_spawn` en `dek_reglas_t`.
- **Fase A (cámara):** el giro/cabeceo de la vista sale de `dek_tick`
  hacia el módulo de cámara. El modo FPS conserva el comportamiento
  histórico (el bot del clásico reproduce los mismos frames).
- **Fase B (render GPU):** el mundo 3D deja de depender del raycaster
  software cuando hay GPU: `dek_gpu.c` dibuja la geometría real con GLES2 y
  se integra en `dek_render`/`dek_frame_rgb` con el HUD/sprites software
  encima. El rasterizador software queda como *fallback* intacto
  (`make test` verde sin GPU, paridad exacta del modo FPS). Validado headless
  con llvmpipe en escritorio y en Android (Termux, zink/Vulkan sobre
  llvmpipe): backend y integración con frames idénticos en ambos.

### Planificado (siguientes entregas 9.x)
- Render GPU (siguientes pasos): mallas glTF, backend GLES3, conexión a la
  GPU real del APK Android (SurfaceView) y selección automática por
  dispositivo.
- Física, audio con música, animación, UI, guardado.
- Studio con preview 3D real (WASM) e inspector de componentes.
- Demos de géneros no-shooter (plataformas, top-down).

## [8.5] — 2026-12
- Modelos 3D (pilar, tótem), acceso de agentes con deploy keys, mejoras de malla.

## [8.4] — 2026-11-26
- Separación motor/juego (`dek_reglas_t`), The Backrooms, mapa 48×48,
  material por celda, linterna, generador de niveles con validación BFS.

## [8.3] — 2026-11
- Niveles desde datos (`.dekn`), DekScript (compilador + VM), DEK Studio web.

## [8.2] — 2026-11
- Renombrado `nano_*` → `dek_*`, `libdek.so`, `org.dek.run`.

