# DEK — plan maestro

Documento único de continuidad. Sustituye a `PLAN-V10.md`, `NOMBRE-DEL-MOTOR.md`
y `DRK-SCRIPT-REVISION.md` como referencia (esos quedan como histórico).

- **Motor:** DEK
- **Lenguaje:** DekScript (`.dks` fuente · `.dksc` bytecode)
- **Juego:** DEK Run — `org.dek.run`
- **Editor:** DEK Studio (web + APK envoltorio, `org.dek.studio`)
- **Paquete de nivel:** `.dekn` (zip)
- **Versión actual:** **8.2** (renombrado; continúa la línea 8.x, no hubo v9/v10)

---

## 0. Estado real de la v8.2 (lo que ya está hecho y medido)

| Cosa | Estado |
|---|---|
| Renombrado `nano_*` → `dek_*`, `NANO_*` → `DEK_*`, `nf_*` → `dek_*` (unificado) | hecho, 1024 ocurrencias, 0 colisiones |
| Ficheros `nano.c/.h` → `dek.c/.h`, `nano_faces.c` → `dek_faces.c`, `nano_audio.*` → `dek_audio.*` | hecho |
| `libnano.so` → `libdek.so`, `package org.nano.fps` → `org.dek.run`, cert `CN=DEK` | hecho |
| `--test` completo (incluida partida del bot con llave, puerta y salida) | **TODO OK** |
| APK `dek-run-8.2.apk` | 131 677 B · MD5 `88199393e8934c5e66b99258aed7c612` · versionCode 82 · firmas v1+v2+v3 · arm64-v8a + armeabi-v7a |
| Huecos de malla | 1 px de media, peor 47, 0 frames malos (barrido de 9360) |
| Render 640×400 con bilineal + mipmaps | 4,45 ms/frame (225 fps teóricos, ×3,7 de margen) |
| **Nivel desde datos** (`dek_nivel.c`, `dek_paq.c`) | hecho: el nivel histórico son 1 379 B de JSON y se carga de disco |
| **DekScript** (compilador + VM, `dek_script.c` + `dek_vm.c`) | hecho: `puerta.dks` compila a 31 instrucciones y ejecuta con estado correcto |
| **DEK Studio** (`studio/dek-studio.html`) | hecho: dos modos, exporta `.dekn` (zip real) |
| APK `dek-run-8.3.apk` | 193 117 B · MD5 `3587383efbe91967a994062e21266bac` · versionCode 83 |

---

## 1. Las tres piezas y cómo encajan

```
┌────────────────────────────────────────────────────────────────────┐
│  DEK STUDIO (web; APK envoltorio después)                          │
│                                                                    │
│   pestaña Mapa          pestaña Código         preview 3D          │
│   (los 2 modos)         (DekScript)            (motor real en WASM)│
│        │                      │                      ▲             │
│        └──── nivel.json ──────┴── manifiesto.json ───┘             │
└────────────────────────┬───────────────────────────────────────────┘
                         │  exporta  .dekn  (zip)
                         ▼
┌────────────────────────────────────────────────────────────────────┐
│  DEK RUN (APK)                                                     │
│   carga .dekn → malla por sectores → VM ejecuta bytecode → pinta   │
└────────────────────────────────────────────────────────────────────┘
```

Regla de oro del conjunto: **el editor no depende del lenguaje** (habla con
`manifiesto.json`) y **el motor no depende del editor** (solo abre `.dekn`).
Cualquier pieza se puede reescribir sin tocar las otras dos.

---

## 2. DEK STUDIO — los dos modos de creación de niveles

Un editor, **dos pestañas**, mismo archivo. No son dos apps: interior y
exterior son el mismo dato (alturas + materiales + objetos) y una cueva en una
ladera es las dos cosas a la vez.

### 2.1 Modo arquitectónico (interiores)

| Elemento | Qué hace |
|---|---|
| Rejilla de celdas | pintar suelo / techo / pared; niveles 0..7 en escalones de 0,30 |
| Subir / bajar | dos dedos o rueda: +1 escalón, mantenido: 8 a la vez |
| Piezas | escalera, columna, puerta, ventana, foso, rampa, agua — colocación **libre** (no solo celda a celda; el motor ya dibuja geometría no alineada: los pilares de 12 lados) |
| Texturas | paleta compartida con el modo cartográfico; por celda o por pieza |
| Eventos | «al usar», «al entrar», «al disparar», «al morir» → enlazan a manejadores DekScript |
| Inspector | panel autogenerado desde `%Params` + `@Editor` del componente |

### 2.2 Modo cartográfico (exteriores)

| Elemento | Qué hace |
|---|---|
| Mapa de alturas | 96×96 u 192×192 para la forma del terreno |
| Pinceles | elevar, bajar, alisar, plano, **ruido fBm** (el mismo del motor), pintar material |
| Materiales | tierra, arena, roca, hierba, agua, nieve; personalizables |
| Objetos dispersos | árboles, rocas, hierba, ruinas — a mano o por **dispersión automática** con reglas («entre altura 2 y 6», «solo sobre tierra») |
| Sol / cielo / niebla | parámetros del nivel |

### 2.3 Lo que comparten (y por eso van juntos)

Paleta de texturas · sistema de eventos · inspector de propiedades ·
**preview 3D con el motor real** · el mismo `.dekn` de salida.

### 2.4 La preview (decisión técnica ya verificada)

`clang --target=wasm32` + `wasm-ld` **compilan en este entorno**. Por tanto la
preview del editor **no es una aproximación: es el motor real** (misma malla,
mismo rasterizador, mismas texturas, misma luz) copiando el framebuffer a un
`<canvas>` WebGL. Lo que ves en el editor es lo que verás en el móvil, y no
hay «un render para la web y otro para el APK».

---

## 3. DekScript — el lenguaje

Base: la propuesta **DRK Script v3.1** del usuario, aceptada con una revisión
(los cambios están justificados en `DRK-SCRIPT-REVISION.md`).

### 3.1 Identidad: los sigilos (se conservan todos)

| Símbolo | Categoría |
|---|---|
| `#` | declaraciones (`#Component`, `#Object`, `#Method`, `#Fn`, `#Enum`, `#Struct`) |
| `%` | bloques de datos (`%Params`, `%State`, `%Components`, `%Transform`) |
| `!` | eventos (`!Event`, `!On`) |
| `~` | control de flujo (`~When`, `~Otherwise`, `~For`, `~While`, `~Pause`, `~Emit`, `~Stop`, `~Return`, `~Break`, `~Continue`) |
| `@` | metadatos (`@Editor`) |
| `[]` | colecciones (y **solo** colecciones) |

### 3.2 Los siete cambios que se aplican sobre v3.1

1. **`[Emit: X()]` → `~Emit X()`.** `[]` ya significa colección; emitir es
   control de flujo, como `~Pause` y `~Return`; y se escribe con menos
   pulsaciones en un móvil.
2. **`#Method` dentro del componente, `#Fn` fuera.** `#Function` con dos
   ámbitos distintos obligaba a explicar «depende de dónde esté».
3. **`~Return` con valor exige `-> Tipo`**; `~Stop` solo dentro de `!On`;
   `~Break`/`~Continue` solo dentro de un bucle.
4. **`=` como sentencia es error** (mensaje que sugiere `<-`).
5. **Eventos deterministas**: síncronos, en profundidad, receptores en orden de
   declaración, re-entrada acotada a 64 niveles, un manejador que falla no
   tumba el frame.
6. **`~Pause` = corrutina**, no hilo: 64 corrutinas × 64 valores de pila
   (16 KB), `dt` fijo de simulación, `random()` con semilla por nivel,
   presupuesto de **1 ms por frame** con aviso en el HUD si se pasa.
7. **Sin genéricos en v1**: solo `Lista` y `Diccionario` (clave texto). Los
   structs se iteran **por referencia**, los escalares por valor, y asignar a
   la variable de bucle es error.

Además: `%Params` solo admite tipos serializables (número, texto, bool,
símbolo, struct de esos, lista de esos) — si no, el editor no puede mostrarlo.

### 3.3 Ejemplo mínimo (el que se compilará primero)

```dks
@Editor(category: "Gameplay", icon: "door")
#Component Puerta {
    %Params {
        llave: Symbol = :llave_roja;
        angulo: Float = 90.0;
        velocidad: Float = 0.8s;
    }
    %State { abierta: Bool = false; }

    !Event IntentarAbrir(actor: Entidad, llave: Entidad?)
    !Event Abierta(actor: Entidad)

    !On IntentarAbrir(actor, llave) {
        ~When llave == none {
            ~Emit Bloqueada(actor, :sin_llave);
            ~Stop;
        }
        ~When llave.id == params.llave {
            state.abierta <- true;
            ~Emit Abierta(actor);
        }
        ~Otherwise {
            ~Emit Bloqueada(actor, :incorrecta);
        }
    }

    !On Abierta(actor) {
        audio::play("puerta_abriendose");
        ~Pause params.velocidad;
        self.giro <- params.angulo;
    }
}
```

### 3.4 API del motor que el lenguaje puede tocar (lo que existe de verdad)

| Módulo | Funciones v1 |
|---|---|
| `motor::` | `rayo(x,y,dir,largo) -> Entidad?`, `distancia(a,b)`, `altura(x,y)`, `es_solido(x,y)`, `modelo(nombre)` |
| `audio::` | `play(nombre)` (11 sonidos sintetizados) |
| `ui::` | `mensaje(texto)`, `notificar(texto)`, `barra(0..1)` |
| `entidad::` | `crear(tipo,x,y)`, `matar(e)`, `mover(e,dx,dy)`, `vida(e)`, `pon_vida(e,n)`, `pos(e)` |
| `entrada::` | `pulsado(:E)`, `mantenido(:E)` |
| `juego::` | `tiempo()`, `puntos()`, `suma_puntos(n)`, `nivel()`, `cambiar_nivel(n)` |

Lo que **no** habrá en v1 y hay que decirlo claro: `Physics.apply_force`,
rotación en 3 ejes, mallas arbitrarias, multijugador. El motor es 2.5D con
altura por escalones.

---

## 4. El compilador

| Fase | Qué hace | Salida |
|---|---|---|
| 1. Lexer | sigilos, unidades (`0.8s`), literales de símbolo (`:sin_llave`) | tokens |
| 2. Parser | gramática de §C de la revisión; errores con línea y columna y **sugerencia** | AST |
| 3. Resolvedor | tipos, ámbitos (`params`/`state`/`self`), campos inexistentes, `%Params` serializable | AST tipado |
| 4. Generador | pila + saltos; mapa de líneas para el depurador | bytecode `.dksc` |
| 5. Manifiesto | componentes, params, eventos, `@Editor` | `manifiesto.json` |

Presupuesto: **1 ms/frame** para la VM, medido con `--bench` como todo lo
demás. Mensajes de error en el idioma del proyecto.

---

## 5. El formato `.dekn` (zip)

```
nivel.json        rejilla, alturas (RLE), materiales, objetos, enemigos
manifiesto.json   componentes + params + @Editor (lo que lee el editor)
programa.dks      fuente (se guarda para no perderlo nunca)
programa.dksc     bytecode (lo único que ejecuta el juego)
texturas/*.bin    opcional: texturas de imagen del usuario
```

`nivel.json` es texto con RLE: un nivel de 96×96 ocupa ~8 KB y se puede mirar
y arreglar a mano. Regla dura: **si el editor puede mostrar un valor, el
archivo lo guarda**.

---

## 6. Hoja de ruta (cada entrega = APK instalable)

| Versión | Qué entra | Se puede probar |
|---|---|---|
| **8.2** ✅ | renombrado DEK/DekScript, `libdek.so`, `org.dek.run`, v8.1 completa dentro | ya está en el teléfono |
| **8.3** ✅ | **el motor deja de tener el mapa dentro** (`.dekn` + `dek_nivel.c` + `dek_paq.c`), **compilador y VM de DekScript** (`dek_script.c` + `dek_vm.c`) y **DEK Studio** web con los dos modos | nivel desde datos, `puerta.dks` ejecutándose, editor exportando `.dekn` |
| **8.4** | malla por **sectores de 16×16** (mapas de 192×192), VM completa (`~For`, listas, diccionarios, `#Struct`), panel de `%Params` real en el editor | recorrer un mapa grande |
| **8.5** | preview con el motor real en WASM (separar núcleo de E/S) | ver el nivel en 3D dentro del editor |
| **8.6** | modo cartográfico completo: heightmap 192×192, dispersión automática | crear un exterior |
| **8.7** | DEK Studio APK (misma web en WebView) + DEK Run con selector de niveles | tus propios mapas en tu propio APK |
| **8.8** | bloques visuales ⇄ texto; depurador paso a paso con variables en pantalla | enseñar a programar con esto |

La 8.3 (hecha) quitó el mapa de dentro del motor y puso en pie el lenguaje y
el editor. Lo que queda por delante es **escala**: la malla sigue siendo
global (`DEK_MAXV 6000`, `DEK_MAXF 5000`), así que un mapa de 192×192 con 8
caras por celda (~300 000) no cabe hasta que se pase a sectores de 16×16.
Eso es la 8.4, y junto con la VM completa es lo que desbloquea el modo
cartográfico de verdad.

---

## 7. Riesgos abiertos

1. **VM lenta en el móvil** → bytecode de pila, sin `malloc` en el bucle,
   presupuesto medido.
2. **Formato que cambia** → campo `formato` versionado y migración automática.
3. **Techo de la malla** → sectores de 16×16 con culling (va en 8.3).
4. **Scope creep del editor** (deshacer, capas, simetría…) → la lista de cada
   versión es cerrada; lo demás es backlog.
5. **El `package` cambió** → Android ve `org.dek.run` como otra app: hay que
   desinstalar la `org.nano.fps` una vez (sin partidas guardadas, coste cero).

---

## 8. Decisiones todavía abiertas (4)

1. **`~Emit`** en lugar de `[Emit: ...]` — ¿confirmas?
2. **`#Method` / `#Fn`** en lugar de un `#Function` con dos ámbitos — ¿confirmas?
3. **Idioma de las palabras clave**: ¿inglés como en tu v3.1 con alias en
   español (`~Cuando`, `~SiNo`), o español primero? (recomiendo inglés + alias:
   tus ejemplos no se tocan).
4. **Editor**: ¿confirmas web primero y el APK como envoltorio después?

Con esas cuatro respuestas arranco la **8.3** (quitarle el mapa de dentro al
motor), que es el siguiente paso real.
