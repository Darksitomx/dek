# DEK — Análisis del proyecto y propuesta de modernización

**Fecha:** 2026-12-03 · **Base analizada:** `master` @ `c929406` (v8.4/8.5)
**Objetivo:** dejar de ser "un clon de Doom/Wolfenstein 3D" y convertirse en un **motor de videojuegos libre y de propósito general**.

---

## 0. Resumen ejecutivo

DEK tiene **cimientos buenos y poco comunes**: C99 sin dependencias, se compila en el teléfono, niveles desde datos (`.dekn`), un lenguaje propio (DekScript) con compilador y VM, un editor web (DEK Studio), pruebas automáticas y una cultura de medir el rendimiento. Eso vale mucho y hay que conservarlo.

Pero hoy el motor **se ve y se juega como 1993** por dos razones concretas y localizables:

1. **El render es retro por diseño:** framebuffer de 640×400 con **paleta indexada de 256 colores**, texturas procedurales, luz por vértice, enemigos como *billboards* 2D y un mundo de rejilla con paredes alineadas a ejes. En Android, la GPU **no dibuja el 3D**: solo escala una imagen que ya pintó la CPU.
2. **El núcleo todavía contiene lógica de FPS:** vida, munición, disparo, 4 tipos de enemigo con IA, contador de bajas, *respawn* por cuota de muertes y puntos de aparición cableados. La separación motor/juego que empezó la v8.4 **está a medias**.

La propuesta no es "tirar y rehacer", sino **terminar la separación** y **modernizar el render y los sistemas** por fases, manteniendo siempre un APK instalable y las pruebas verdes.

---

## 1. Lo que está bien (no tocar, es la ventaja)

| Pieza | Por qué vale |
|---|---|
| C99 sin dependencias, compila en Termux | Portabilidad real, APK diminuto (~200 KB), arranque instantáneo |
| Núcleo independiente de plataforma (`dek_frame*`) | Se puede enchufar otro backend de render sin tocar la lógica |
| Niveles desde datos (`.dekn` = zip + JSON/RLE) | El motor ya no lleva el mapa cosido; editor y motor desacoplados |
| DekScript (compilador + VM, eventos, corrutinas) | Un lenguaje propio es un diferenciador enorme para un motor libre |
| Interfaz de reglas (`dek_reglas_t`) + símbolo débil | La idea correcta: el motor avisa, el juego decide |
| DEK Studio web + validación de niveles | Herramienta de creación integrada, pensada para móvil |
| `--test`, `--bench`, bot que juega, capturas | Cultura de verificación poco habitual; hay que extenderla, no perderla |
| Documentación honesta (`MOTOR.md`, `NOTA-8.x`) | Explica límites reales; buena base para docs de un motor libre |

---

## 2. Diagnóstico visual: por qué parece Doom / Wolfenstein 3D

Cada punto es una causa directa del "look noventero", con su evidencia en el código:

| # | Causa | Evidencia | Efecto visual |
|---|---|---|---|
| 1 | **Paleta de 256 colores** (8 rampas × 32 tonos) | `dek.h` `DEK_NTEX`, `dek.c` `g_pal[256][3]`, `g_fb[H][W]` de `unsigned char` | Bandas de color, iluminación cuantizada, sin degradados suaves |
| 2 | **Resolución interna fija 640×400** escalada | `dek.h` `DEK_W/DEK_H`; Android sube la textura y la estira | Píxeles gruesos en pantallas de 1080p+ |
| 3 | **La GPU no renderiza el 3D** | `android/dek_android.c`: `glTexSubImage2D(... dek_frame_rgb())` sobre un quad | Todo el 3D lo hace la CPU; la GPU del móvil está desaprovechada |
| 4 | **Luz por vértice + foco fijo + niebla a negro** | `dek_faces.c`: `luz = 0.62 + 0.38*fabs(nx*lx+ny*ly)`, `luzv` interpolada | Sombreado plano, sin sombras proyectadas, sin especular |
| 5 | **9 texturas procedurales de 128×128** | `dek.c` `tex_init()` (losas, ladrillo, paneles…) | Estética Wolf3D; no se pueden cargar texturas de imagen |
| 6 | **Mundo de rejilla 48×48, paredes alineadas, alturas en escalones de 0.30** | `g_mapa`, `g_piso`, `g_techo`; `Z_ESCALON 0.30` | Pasillos ortogonales, sin pendientes ni geometría libre |
| 7 | **Enemigos = billboards 2D dibujados por código** | `dek.c` `draw_enemy()`, `billboard_t`, `draw_sprites()` | Sprites planos que siempre miran a cámara, como Doom |
| 8 | **Modelos 3D limitados: 256 vértices / 256 caras, solo yaw, escala uniforme** | `dek.h` `DEK_MODELO_MAXV/MAXF`, `dek_modelo_dibuja(... yaw, esc)` | No hay personajes articulados ni mallas complejas |
| 9 | **HUD de FPS: barra de vida/munición + arma 2D al pie** | `games/reglas-clasico.c` `dibuja_arma()` con `dek_rect` | La interfaz grita "Doom" aunque el juego sea otro |
| 10 | **Sin skybox, sin post-proceso, FOV fijo 60°, pitch autocompensado** | `dek.c` `FOV`, `g_vista_pitch *= (1-0.9*dt)` | Cielo plano, cámara rígida, sensación de shooter antiguo |

**Conclusión visual:** el problema no es "el motor es viejo" sino que **el pipeline de render es deliberadamente retro** y **la GPU no se usa para gráficos**. Cambiar eso es el mayor salto de calidad posible.

---

## 3. Diagnóstico de lógica: por qué se siente como un FPS antiguo

La v8.4 separó llave/puerta/meta hacia `games/`, pero **el núcleo sigue siendo un shooter**:

| # | Problema | Evidencia | Por qué ata a un FPS |
|---|---|---|---|
| 1 | **Cuota de bajas dentro del motor** | `dek.c:833` `g_meta[NIVELES]={4,6,8}` | El motor decide cuántos enemigos hay que matar: eso es juego |
| 2 | **IA y respawn de enemigos en el motor** | `dek.c` `update_ai()`, `g_enemy[4]`, `g_spawn[10]` | 4 tipos cableados, aparición por cuota y azar; no es genérico |
| 3 | **Jugador con vida/munición/disparo en el núcleo** | `dek_player_t{health,ammo,cool}`, `dek_tick()` dispara y recarga | Un platformer o un puzzle no tienen munición |
| 4 | **Munición que se regenera sola** | `dek_tick()`: si `ammo<=0` durante 1.6 s → `ammo=8` | Mecánica de shooter metida en el motor |
| 5 | **API pública con forma de FPS** | `dek.h`: `dek_bajas()`, `dek_meta()`, `dek_tiene_llave()`, `EK_GRUNT…`, `dek_dibuja_enemigo()`, `dek_salud()`, `dek_municion()`, `dek_fogonazo()` | El contrato del motor expone conceptos de un juego concreto |
| 6 | **Sin física real** | No hay gravedad/salto para el jugador; solo partículas con `vz` | No se puede hacer un plataformas, un coche, un físico |
| 7 | **Cámara única de FPS, pitch autocompensado** | `dek_tick()` clamp ±0.42 y recentrado | No hay cámara orbital, tercera persona, fija o 2D |
| 8 | **IA sin pathfinding** | `update_ai()` usa `mover_hacia()` (línea recta + deslizamiento); el BFS `dek_ruta()` solo lo usa el bot de `main.c` | Los enemigos se atascan en paredes; lógica de movimiento pobre |
| 9 | **Sin sistema de entidades/componentes en C** | `dek_thing_t` es "enemigo"; no hay transform genérico | DekScript tiene componentes, pero el núcleo no los expone |
| 10 | **Sin entrada abstracta ni guardado** | `dek_input_t{move,strafe,turn,fire}`; no hay save/load | Cada juego debe reinventar entrada y persistencia |
| 11 | **Audio solo SFX sintetizados** | `dek_audio.h` 13 `SFX_*`; sin música ni ficheros | Sin banda sonora ni audio posicional 3D |
| 12 | **Sin carga de assets externos** | Texturas procedurales; no PNG/OBJ/glTF/OGG | No se pueden usar assets de la comunidad |

**Conclusión de lógica:** el motor **todavía "sabe" demasiado de un shooter**. Para ser de propósito general, el núcleo debe quedarse en: entidades + transforms, render, colisión/física, entrada abstracta, cámara, audio, scripting, eventos y carga de datos. Todo lo demás (vida, enemigos, llaves, cuotas) debe vivir en **kits de juego** o en DekScript.

---

## 4. Problemas transversales de un "motor libre"

1. **No hay LICENCIA.** No existe `LICENSE` ni cabeceras SPDX. Sin licencia, el código **no es legalmente libre**: nadie puede usarlo, modificarlo ni redistribuirlo con seguridad. Es el bloqueo nº 1 para un motor libre.
2. **Sin `CONTRIBUTING`, código de conducta ni plantillas de issues.** Una comunidad no puede entrar.
3. **Sin CI.** Las pruebas existen (`make test`) pero no corren solas en cada push.
4. **Sin pipeline de assets.** No se pueden importar texturas/modelos/audios estándar.
5. **Sin versionado semántico ni changelog.** Las "NOTA-8.x" son buenas, pero falta un `CHANGELOG` y tags.
6. **Formatos propios sin especificación formal.** `.dekn` y DekScript necesitan un spec versionado para que terceros escriban herramientas.

---

## 5. Arquitectura objetivo

```
┌──────────────────────────────────────────────────────────────────┐
│  JUEGOS / KITS (games/)                                           │
│   fps-kit · platformer-kit · topdown-kit · puzzle-kit · …         │
│   (vida, enemigos, llaves, cuotas, HUD de cada género)            │
├──────────────────────────────────────────────────────────────────┤
│  DEKSCRIPT (lenguaje de gameplay)                                 │
│   componentes, eventos, corrutinas → habla con la API del núcleo  │
├──────────────────────────────────────────────────────────────────┤
│  NÚCLEO (src/) — genérico, sin género                             │
│   entidades+ECS · transform · física · cámara · entrada abstracta │
│   audio (SFX+música+3D) · eventos · save/load · carga de assets   │
├──────────────────────────────────────────────────────────────────┤
│  RENDER (backend intercambiable)                                  │
│   GLES2/3 (Android) · WebGL (Studio) · software (test/headless)   │
│   mallas+Materiales(PBR-lite) · luces+sombras · skybox · post     │
├──────────────────────────────────────────────────────────────────┤
│  PLATAFORMA (android/ · wasm/ · desktop/)                         │
│   ventana, EGL/GLES, AAudio, entrada táctil/mando/teclado         │
└──────────────────────────────────────────────────────────────────┘
```

Regla de oro: **el núcleo no conoce ningún género**. Un FPS es un kit encima, igual que un plataformas.

---

## 6. Hoja de ruta por fases

Cada fase deja un APK instalable y `make test` en verde. Ordenadas por impacto/esfuerzo.

### Fase A — Terminar la separación motor/juego (prioridad alta, esfuerzo medio)
*Objetivo: que el núcleo no sepa qué es un enemigo, una llave o una baja.*
- Mover `g_meta`, `g_spawn`, `g_enemy`, `update_ai`, respawn, vida/munición/disparo y flashes a `games/fps-kit/`.
- Reducir `dek.h` a una API genérica; quitar `EK_*`, `dek_bajas/meta/salud/municion/fogonazo/dibuja_enemigo`.
- Introducir **entidades genéricas** (ECS-lite en C): `transform{pos3,rot3,scale3}`, `renderable`, `collider`, `script`, `audio`, `light`.
- **Entrada abstracta por acciones** (`move`, `look`, `use`, `jump`, `fire`…) mapeables a táctil/teclado/mando.
- **Cámara como componente** (FPS, orbital, tercera persona, fija, 2D).
- Usar **BFS/A\*** (`dek_ruta`) en la IA del kit, no en el núcleo.
- Criterio de hecho: `out/dek` (motor puro) no referencia vida/munición/enemigos; el FPS sigue funcionando como kit.

### Fase B — Render moderno en GPU (prioridad alta, esfuerzo alto)
*Objetivo: que la GPU del móvil dibuje el 3D de verdad.*
- **Backend GLES2/3** en Android: VBOs de malla, shaders Blinn-Phong → PBR-lite, luces dinámicas, **shadow mapping** del sol, skybox, niebla de altura, partículas GPU.
- **Framebuffer RGBA32** (adiós paleta de 256) y resolución interna adaptable (p. ej. 960×600 o nativa con dynamic resolution).
- **Materiales con texturas de imagen**: albedo + normal + roughness/metallic, mipmaps y filtrado anisotrópico.
- **Mallas arbitrarias**: importar OBJ/glTF; transformar en 3 ejes; animación esquelética o por keyframes.
- **Post-proceso**: tonemapping, bloom, FXAA, viñeta.
- Mantener el **rasterizador software como backend de test/headless** (para `--test` y CI sin GPU).
- Backend **WebGL** para la preview del Studio (mismo código de shader vía WASM).
- Criterio de hecho: una escena con mallas, normales y sombras se ve "2020s", no "1993", a 60 fps en el teléfono.

### Fase C — Sistemas de motor de propósito general (prioridad media, esfuerzo alto)
- **Física**: gravedad, salto, pendientes, colisión cápsula/AABB, cuerpos rígidos simples, raycast, triggers. (Propio y mínimo, o vendorizar una lib tiny.)
- **Audio**: música + SFX desde fichero (WAV/OGG), audio posicional 3D, buses, mezcla. Conservar la síntesis como opción.
- **Animación**: esquelética (glTF) y de sprites; blend trees básicos.
- **UI**: sistema de layout + fuentes TTF, no solo `rect/bar/text`.
- **Escenas/prefabs** y **save/load** (serializar entidades + estado).
- **Assets**: `.dekn` v2 con mallas, texturas, audio y scripts; versionado y migración.

### Fase D — Tooling y comunidad "libre" (prioridad alta, esfuerzo bajo)
- **LICENCIA** (ver decisión abajo) + cabeceras SPDX + `CONTRIBUTING` + código de conducta + plantillas.
- **CI** (GitHub Actions): `make test`, build WASM, lint.
- **Spec formal** de `.dekn` y DekScript; `CHANGELOG` + tags semánticos.
- **Studio**: preview 3D real (WASM), inspector de entidades/componentes, play-in-editor.
- **Docs**: referencia de API, tutoriales, guía de migración 8.x→9.0.

### Fase E — Demostrar que es de propósito general (prioridad media)
- Crear **3 demos de géneros distintos** sobre el mismo núcleo: un **plataformas 2D/3D**, un **top-down** tipo Zelda y un **FPS** (el kit actual). Si los tres salen del mismo motor sin hacks, la tesis queda probada.

---

## 7. Quick wins (se pueden hacer ya, bajo riesgo)

1. **Añadir `LICENSE` + `CONTRIBUTING`.** Desbloquea lo "libre" de inmediato.
2. **Framebuffer RGBA32 opcional** (sin paleta) aunque siga en software: mejora el color al instante.
3. **Cargar texturas PNG** (vendorizar `stb_image`, dominio público) y dejar las procedurales como fallback.
4. **Importar mallas OBJ/glTF** con transform completo; subir el límite de 256 vértices.
5. **Usar `dek_ruta` (BFS) en la IA** para que los enemigos no se atasquen.
6. **Sacar `g_meta`/`g_spawn`/`g_enemy` del núcleo** hacia el kit FPS (paso 1 de la Fase A).
7. **CI básico** con `make test` en cada push.

---

## 8. Decisiones que necesito del propietario

1. **Licencia:** ¿**MIT/Apache-2.0** (máxima adopción, permisiva) o **GPLv3** (copyleft: los derivados siguen libres)? Para un motor libre que quiere comunidad, recomiendo **Apache-2.0** (permisiva + protección de patentes); si la prioridad es que todo derivado siga siendo libre, **GPLv3**.
2. **Prioridad de render:** ¿**GPU primero** (Fase B, salto visual grande) o **software true-color primero** (menos riesgo, salto menor)? Recomiendo **GPU primero** con fallback software para tests.
3. **¿Empezar por la Fase A (desacoplar) o por los quick wins visuales?** Recomiendo **A + quick wins en paralelo**: A quita el "olor a Doom" de la lógica; los quick wins quitan el de los gráficos.
4. **Nombre/versión:** ¿llamamos a esto **DEK 9.0** (cambio de era) y mantenamos `org.dek.run`?

---

## 9. Riesgos y mitigaciones

| Riesgo | Mitigación |
|---|---|
| Reescritura del render rompe el APK | Backend intercambiable + software fallback + pruebas de imagen (golden images) |
| GPU no disponible en algunos móviles | Detección de capacidades GLES2/3 y degradación a software |
| Scope creep (física, animación, red…) | Fases cerradas; cada una con criterio de hecho y APK |
| Rendimiento en gama baja | Dynamic resolution, LOD, culling por sectores, presupuestos medidos con `--bench` |
| Romper niveles `.dekn` existentes | Formato versionado + migración automática 1→2 |
| Comunidad sin licencia | Fase D primero: licencia y contributing antes que nada |

---

## 10. Veredicto

DEK **no es un motor viejo: es un motor joven con un pipeline de render retro y un núcleo que aún cree que es un FPS.** La base (C99, datos, DekScript, editor, tests) es exactamente la de un motor libre serio. El camino es:

1. **Terminar de sacar el juego del motor** (Fase A).
2. **Poner la GPU a dibujar** con materiales, luces y sombras (Fase B).
3. **Añadir los sistemas genéricos** (física, audio, animación, UI, guardado) (Fase C).
4. **Hacerlo legalmente libre y colaborativo** (Fase D).
5. **Probarlo con juegos que no sean shooters** (Fase E).

Con eso, "DEK" deja de ser "el que parece Doom" y pasa a ser **un motor libre que lo mismo hace un FPS que un plataformas o un Zelda**, compilable en un teléfono.
