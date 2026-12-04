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

### Cambiado
- **Fase A (desacople):** la lógica de FPS (cuota de bajas, puntos de
  aparición, tabla de enemigos y director de respawn) sale del núcleo
  (`src/dek.c`) hacia el kit `games/fps-kit/`. El motor expone un gancho
  genérico `dirige_spawn` en `dek_reglas_t`.
- **Fase A (cámara):** el giro/cabeceo de la vista sale de `dek_tick`
  hacia el módulo de cámara. El modo FPS conserva el comportamiento
  histórico (el bot del clásico reproduce los mismos frames).

### Planificado (siguientes entregas 9.x)
- Render GPU (GLES2/3): RGBA32, materiales con normales, luces y sombras,
  mallas glTF, post-proceso. Fallback software para tests.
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

