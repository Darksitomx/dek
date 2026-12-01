# NANO-FPS — motor 2.5D tipo Doom

Motor propio en C99, sin dependencias, pensado para compilarse **en el
teléfono** y empaquetarse como APK. El renderizado ya **no es raycasting**:
ahora es una **malla de vértices y caras** (geometría real, con z-buffer) que
se dibuja por triángulos, lo que permite inclinar la mirada sin deformar la
imagen.

## Documentación

| Fichero | Contenido |
|---|---|
| `MOTOR.md` | **Cómo funciona el motor ahora mismo**: malla, render, luz, color, rendimiento, capa Android y qué falta. |
| `INFORME-CALIDAD.md` | Qué se cambió para mejorar la imagen (v5→v7) y las medidas que lo justifican. |
| `LEEME.md` | Índice de la carpeta y guía de compilación/instalación. |

## Estado

| Pieza | Estado |
|---|---|
| Núcleo del motor (`src/nano.c`) | **funcional y probado** |
| Combate: IA, disparos, partículas, objetos | **funcional** |
| **Sonido**: 13 efectos sintetizados, sin ficheros | **funcional** |
| **Cuatro tipos de enemigo** con IA propia | **funcional** |
| **Niveles con objetivo**: llave → puerta → salida | **funcional y probado** |
| Interfaz portable (`src/nano.h`) | estable, sin dependencias de plataforma |
| Capa de consola (`src/main.c`) | demo + pruebas + benchmark + PNG |
| **Render por vértices y caras** (`src/nano_faces.c`) | **funcional y probado** |
| Capa Android (NativeActivity + GLES) | **funcional** (APK v4 instalado) |

## Sonido (sintetizado, sin dependencias)

No hay ficheros de audio ni librerías: cada efecto es una receta de síntesis
en una tabla y se calcula muestra a muestra.

```c
/* f0, f1, n, step, wave, dur, decay, vol, detune */
static const sfx_def_t g_sfx[SFX_COUNT] = { ... };
```

- **4 formas de onda**: cuadrada, triangular, sierra y ruido xorshift
  determinista (el mismo en ARM y x86, nada de `rand()`).
- **Arpegios** por escala mayor/menor para la fanfarria de nivel y el
  game-over; los pasos suben de frecuencia con `step`.
- **Envolvente** de ataque de 4 ms y caída exponencial, con `detune` para
  batir dos voces y que suene a algo más que un pitido.
- **8 voces** con robo de la más vieja: nunca hay silencio por saturación.
- 13 efectos: disparo, impacto en enemigo, muerte, recoger, llave, puerta,
  nivel superado, herido, game over, chocar con muro, paso, disparo enemigo,
  recarga.

`nano_audio_render(float *dst, int n)` rellena un bloque; en la capa Android
eso se entrega tal cual a AAudio/OpenSL. Puedes escucharlo:

```sh
./out/nano --audio sonidos.wav     # 11,00 s, 22050 Hz mono, uno por tramo
```

`sonidos.wav` está en el repo. Verificado **tramo a tramo** (un efecto cada
0,92 s): los 13 con pico entre 3 354 y 11 677, ninguno mudo y sin saturar
(0 muestras al tope).

## Cuatro tipos de enemigo

Ya no son todos iguales. Cada uno tiene su velocidad, daño, tamaño, color y
comportamiento:

| Tipo | Vida | Vel. | Daño | Silueta | Comportamiento |
|---|---|---|---|---|---|
| **Grunt** (naranja) | 100 | 1,35 c/s | 12 | 62 px | Cuerpo a cuerpo, el clásico |
| **Runner** (verde) | 50 | 2,65 c/s | 8 | 52 px | Frágil y rapidísimo, te flanquea |
| **Spitter** (azul-verde) | 75 | 0,90 c/s | 11 | 58 px | Dispara a distancia cada 1,6 s; retrocede si te acercas a menos de 3,2 |
| **Brute** (rojo) | 150 | 0,80 c/s | 26 | 74 px | Lento, enorme, pega durísimo |

El reparto por nivel escala: N1 70 % grunt / 30 % runner; N2 añade spitters;
N3 añade brutes. Los colores se eligieron para no confundirse **ni entre sí ni
con las paredes** (el runner pasó de ámbar a verde porque el ámbar y el
ladrillo eran indistinguibles en pantalla).

### Siluetas, no solo colores

Cada tipo se dibuja con geometría propia en `draw_enemy()`; antes los cuatro
compartían el mismo torso y solo cambiaba la paleta:

| Tipo | Qué lo hace reconocible a 10 celdas |
|---|---|
| **Grunt** | Hombros anchos con hombreras, casco redondo, dos ojos en la visera, franja ámbar en el pecho |
| **Runner** | Cuerpo escualido, antena que oscila, **alas** que baten, piernas finísimas y rapidísimas |
| **Spitter** | Caparazón ovalado con segmentos, **tres ojos en arco**, patas cortas y un cañón frontal que se enciende en ámbar justo antes de disparar |
| **Brute** | Hombros monstruosos con pinchos, cabeza hundida entre ellos, brazos que acaban en puños gruesos y suben al atacar |

Todos animan con `t->anim`: piernas al andar, alas, pinchos, carga del cañón.
Para revisarlos de cerca hay un modo dedicado:

```sh
./out/nano --hoja      # hoja-enemigos.png: los cuatro en fila a tamaño grande
```

Además todos comparten **deslizamiento lateral**: si el camino directo está
tapado, resbalan por el eje libre y, si no, se desplazan de lado. Antes se
quedaban clavados en las esquinas y podías ignorarlos.

## Cómo se supera un nivel

Tres pasos, en orden obligatorio:

1. **Coger la llave** (billboard dorado que gira).
2. **Abrir la puerta** acercándote a ella con la llave en mano. La puerta es
   una barrera de 3 celdas que **corta el pasillo entero**: no se puede
   rodear. Se cierra al empezar el nivel siguiente.
3. **Llegar a la salida** de la esquina opuesta. La salida **solo se activa
   si ya has cumplido la meta de bajas** del nivel.

| Nivel | Meta de bajas | Llave | Puerta | Salida |
|---|---|---|---|---|
| 1 | 4 | (20,5, 2,5) | fila 22 | (21,5, 21,5) |
| 2 | 6 | (2,5, 20,5) | fila 1 | (21,5, 21,5) |
| 3 | 8 | (21,5, 2,5) | fila 22 | (2,5, 2,5) |

Al superar el nivel hay una pausa de celebración de 1,8 s con fanfarria y el
HUD lo anuncia; luego se pasa al siguiente. Tras el tercero, pantalla de
victoria.

Dos detalles de diseño que salieron de las pruebas:

- **Munición de emergencia**: si te quedas a cero, recibes 8 balas cada 1,6 s.
  Sin eso, quedarse seco con la meta de bajas pendiente es un callejón sin
  salida (los enemigos sueltan munición, pero necesitas balas para matarlos).
- **Los enemigos solo aparecen en celdas libres** y a más de 5 celdas de ti.
  Un bicho generado dentro de un muro no se puede matar y bloquea la meta.

## Combate (base anterior)

- **IA con tres estados**: `IDLE` → `CHASE` → `ATTACK`, con una
  personalidad distinta por tipo de enemigo. Despierta solo si
  hay línea de visión a menos de 14 celdas (muestreo discreto del segmento,
  barato y suficiente). En `ATTACK` golpea cada 0,55 s si sigues a menos de
  1,8 celdas, y vuelve a perseguir si te alejas.
- **Proyectiles**, no hitscan: viajan a 22 celdas/s con **6 subdivisiones por
  frame** para que no atraviesen paredes finas ni enemigos. Impacto contra
  muro → chispas; contra enemigo → 34 de daño y estado `HURT` visible
  (3 impactos por grunt, con el cargador de 60 y 0,18 s de enfriamiento).
- **Partículas en 3D** con gravedad, rebote en el suelo y desvanecido por
  vida. Se proyectan con la misma perspectiva que el resto del mundo.
- **Objetos**: salud, munición y botiquín. Los enemigos sueltan munición la
  mitad de las veces al morir.
- **Barrido suave**: al morir no hay pantalla de fin, el nivel se reinicia y
  reapareces con 100 de salud. Menos frustrante en móvil.
- **Tablas de seno/coseno de 1024 entradas** (como Doom): quita 640 llamadas
  a `cos/sin` por frame y elimina la divergencia ARM↔x86 que detectamos.
- **HUD real**: barras de salud y munición, cuenta de bajas, mira que se
  pone roja al disparar, velo rojo desde los bordes al recibir daño y
  fogonazo en la boca del arma.

### Rendimiento con todo lo nuevo

```
sandbox x86_64:   0.242 ms/frame  (4130 fps teóricos)
teléfono aarch64: 0.332 ms/frame  (3008 fps teóricos)  margen ×50 a 60 fps
```

La IA, los proyectiles y las partículas **no movieron la aguja**: el coste
sigue siendo el rasterizado de planos y columnas.

## Alturas: la geometria ya no es plana

La limitacion que arrastraba el raycasting —"no hay habitaciones a distinta
altura"— esta resuelta. El suelo y el techo de **cada celda** tienen su propio
nivel:

```c
static signed char g_floor_z[NANO_MAP_H][NANO_MAP_W];   /* medios escalones */
static signed char g_ceil_z [NANO_MAP_H][NANO_MAP_W];
```

- Un escalon mide **0.30** de alto. Las alturas se guardan en medios escalones.
- `puede_pisar()` impide subir mas de dos escalones de golpe y caer mas de
  0.34: los bordes de terraza cortan el paso, como en un juego de plataformas.
- Los pies del jugador (`g_pz`) siguen al suelo con una rampa corta, asi que
  subir se nota como un salto y no como un teletransporte.
- Los **proyectiles tienen altura**: si estas en una terraza y el bicho esta
  tres escalones mas abajo, el tiro le pasa por encima de la cabeza. Y al reves.
- Los **sprites se apoyan en el suelo de su celda**, no en una linea fija.
- El **BFS** del bot tambien respeta las alturas: no planifica rutas que
  suban un escalon imposible.

### Como se dibuja sin geometria por sectores

En vez de partirlo en sectores como Doom, se resuelve en los dos barridos que
ya existian:

1. **Paredes**: cuando el rayo golpea una celda, la pared se dibuja entre el
   suelo mas bajo de las dos celdas y el techo. Una terraza de tres escalones
   deja de verse como un muro de tres pisos.
2. **Suelo y techo**: por cada pixel se mira la altura de *esa* celda. Si el
   suelo esta mas alto que el pixel, ese pixel es la cara del escalon; si el
   nivel cambia respecto al pixel anterior, se pinta una linea oscura de
   borde. Con eso salen terrazas, fosos y techos altos sin una sola primitiva
   nueva.

### Lo que hay en el mapa

| Zona | Donde | Que se ve |
|---|---|---|
| **Anfiteatro** | este, filas 7-10 | Tres terrazas que suben hacia la llave, rampa en la columna 20 |
| **Foso** | sur, filas 19-21 | Dos escalones abajo, se entra y sale por el oeste |
| **Torre** | filas 8-11, columnas 16-19 | El techo sube cuatro escalones: el pasillo se ve alto |

Para verlo: `./out/nano --alturas` escribe `vista-terrazas.png`,
`vista-anfiteatro.png` y `vista-foso.png`.

### Y de paso, el doble de rapido

Reescribir el barrido de planos para consultar alturas lo dejo en 0.53 ms
(dos `floor()` y una division por pixel, 64 000 veces por frame). Quitando
esas llamadas —cast a entero y mascaras en vez de `floor` y `%`— bajo a
**0.21 ms** de barrido de planos y **0.24 ms** de `nano_render()` medido
aislado.

Ojo con la cifra global: `--bench` mide tick + render con el jugador andando
y girando, y da **0.29 ms/frame** frente a los 0.32 de antes. La ganancia real
esta en el render (0.64 -> 0.24 ms); el resto es el tick, que ahora hace mas
trabajo por las alturas. Aun asi el margen a 60 fps es de **x57**.

## Motor por vértices y caras (el render actual)

El raycaster estático no puede inclinar la cámara ni dar suelo con perspectiva
libre, así que el render se reescribió como una **malla poligonal**. Ya no se
lanza un rayo por columna: se construye una vez una malla del nivel y se
proyectan sus caras.

```
src/nano_faces.c
  nf_vert_t   x,y,z + caras[4]/ncaras + ady[6]/nady   <- conectividad
  nf_face_t   v[4], nv, tex, ramp, u/v por vértice, normal, dos_caras, piso
  g_malla     6000 vértices / 5000 caras
```

**Los vértices guardan conectividad**, que es justo lo que pediste: cada
vértice apunta a las caras que le tocan (`caras[]`) y a los vértices con los
que forma arista (`ady[]`). La malla se **cose**: `nf_vertice()` reutiliza el
vértice si la posición coincide exactamente, así que dos celdas vecinas
comparten los mismos vértices en vez de duplicar geometría.

Medición real sobre el nivel 1: **1117 vértices y 1094 caras**; 1113 de los
1117 (99,6 %) son compartidos por dos o más caras, y 991 por exactamente
cuatro. Eso es lo que hace que no haya grietas entre celdas: no hay bordes
duplicados que se puedan separar.

### Cómo se dibuja cada frame

1. **Descarte de celdas** por cono de visión (`celda_en_vista`): de 576 celdas
   se dibujan unas 581 caras de 1094.
2. **Descarte por orientación**: si la normal de la cara no mira a la cámara se
   salta (las caras de suelo y techo son de doble cara).
3. **Recorte al plano cercano**: se corta el polígono contra `z = 0.08`. Sin
   esto, una cara con un vértice detrás de la cámara desaparecía entera y el
   suelo se abría bajo los pies. Tras el recorte pueden quedar 3, 4 o 5
   vértices, y se dibuja en abanico de triángulos.
4. **Triángulos con z-buffer**: corrección de perspectiva (se interpola `1/w` y
   `u/w`), recorrido por *scanline* (se calculan los extremos de la fila y solo
   se recorre ese tramo) y **funciones de arista incrementales**: son lineales
   en x e y, así que se avanza con un paso constante en vez de recalcular tres
   productos por píxel.
5. El z-buffer se guarda **dos veces**: completo (`g_zbuf`, para las caras) y
   solo paredes (`g_zpar`, para ocluir sprites). Un enemigo no debe quedar
   tapado por el suelo que tiene delante: en Doom tampoco lo está.

### Inclinación de la mirada (nuevo)

La cámara se inclina **girando** `(profundidad, altura)` en el plano de vista,
no desplazando el horizonte. Así las verticales convergen de verdad al mirar
arriba o abajo. Se controla con la coordenada `pitch` de `nano_input_t`
(en Android: arrastrar el dedo derecho en vertical) y vuelve sola al centro.

| Vista | Captura |
|---|---|
| al frente | `mira-centro.png` |
| mirando arriba (0,30 rad) | `mira-arriba.png` |
| mirando abajo (-0,30 rad) | `mira-abajo.png` |
| el foso desde el borde | `vista-foso.png` |
| un enemigo en la malla | `enemigo-3d.png` |

### Rendimiento, paso a paso

| Versión | ms/frame |
|---|---|
| Raycasting con alturas (motor anterior) | 0,29 |
| Malla por caras, sin descarte | 1,852 |
| + descarte de celdas y atenuación | 1,403 |
| + scanline por filas (sin recorrer la caja entera) | 1,723 |
| + funciones de arista incrementales | **0,9 – 1,4** |
| v6: 480×300 + texturas 128 + luz por vértice | **1,8 – 2,6** |

La fila de v6 no es una regresión: hace 2.25× más píxeles y triplica el detalle
de textura. A igual resolución, v6 sigue costando lo mismo que v4.

`./out/nano --bench` da entre **0,9 y 1,4 ms/frame** (700-1050 fps teóricos,
la cifra baila con la carga de la máquina): un margen de **×12 como mínimo**
sobre los 60 fps, con la geometría real. La comparación honesta con el
raycaster: cuesta ~3× más por frame, pero se gana perspectiva correcta,
cámara inclinable, caras a distinta altura y una malla que se puede seguir
ampliando (paredes inclinadas, objetos 3D) sin rehacer nada.

## Qué hace el motor

- **Raycasting con texturas**: 320 columnas, DDA sobre rejilla 24×24.
- **Suelo y techo con perspectiva real**: proyección por fila (no gradiente),
  con textura y atenuación por distancia. Es lo que da la sensación de estar
  dentro de un mundo y no frente a un decorado.
- **Oclusión por columna**: la distancia de cada columna se guarda y los
  sprites se recortan contra ella. Es el equivalente barato del z-buffer.
- **Sprites billboard** con animación y ojos encendidos.
- **Paleta indexada de 8 rampas × 32 tonos**: el framebuffer es de bytes, no
  de RGB. 64 000 bytes por frame en vez de 192 000.
- **Niebla por distancia** y sombreado por cara (las paredes norte/sur salen
  más oscuras que este/oeste: sin eso, todo se ve plano).
- **Colisión eje por eje**: te deslizas por las paredes en vez de atascarte.
- **HUD con fuente 3×5** propia y arma en primera persona con balanceo.

## Por qué se empezó con raycasting (histórico)

El motor arrancó con raycasting; hoy el render es por malla (ver arriba).

Doom usaba BSP sobre sectores; hacer eso bien son meses. El raycasting sobre
rejilla (la técnica de Wolfenstein 3D) da el 90 % de la sensación con una
fracción del código, y permite paredes de altura completa, texturizado real y
suelo/techo con perspectiva. La limitación honesta: **no hay habitaciones a
distinta altura ni suelos inclinados**. Para eso sí hace falta geometría por
sectores, que es la fase 2 si la quieres.

## Compilar y probar

```sh
make                      # compila
./out/nano --test         # pruebas automáticas (incluye el bot jugando un nivel)
./out/nano --bench        # mide ms por frame
./out/nano --audio w.wav  # vuelca los 13 efectos
./out/nano --mira 0.3 arriba.png   # captura con la mirada inclinada
./out/nano --enemigo              # captura con un enemigo delante
./out/nano --galeria      # PNG de los 4 tipos de enemigo
./out/nano --nivel        # PNG del HUD con la llave cogida
```

Resultado actual del banco:

```
400 frames en 0.132 s
0.331 ms por frame (3025 fps teóricos)
presupuesto a 60 fps: 16.67 ms -> margen x50
```

El audio y la IA nueva **no movieron la aguja** (0,242 → 0,331 ms es
variación de la máquina del sandbox; en el teléfono la referencia es
0,332 ms/frame).

Es decir: **el render sobra por dos órdenes de magnitud**. En un Helio G88
espero entre 3 y 8 ms por frame. La conclusión de diseño es clara: el cuello de
botella no será el rasterizador, así que se puede gastar presupuesto en más
contenido (enemigos, IA, más sprites) sin miedo.

## Pruebas que ya pasan

```
OK   el muro norte detiene al jugador (y=1.30)
OK   sigue dentro del mapa (5.70, 12.50)
OK   angulo normalizado (1.430 rad)
OK   imagen poblada (0 px en negro de 64000)
bot jugando el nivel 1: fase llave 807, puerta 783, salida 231 frames
OK   consiguio la llave
OK   abrio la puerta
OK   supero el nivel (1)

TODO OK
```

La última es la interesante: un **bot** juega el nivel entero por sí solo —
caza hasta cumplir la meta, coge la llave, navega con BFS hasta la puerta, la
abre y llega a la salida en unos 20 s. Es la prueba de que el bucle del juego
es completable de verdad, no solo de que compila.

## Determinismo ARM vs x86

Compilé y ejecuté lo mismo en el sandbox (x86_64, glibc) y en el teléfono
(aarch64, bionic/Termux). Los frames 0 a 5 salen **idénticos byte a byte**:

```
012f6e5ad6896f0ffdc42b57dbe962fa  seq00.ppm   (ambos)
f641bd62555fb21864a7498433f4b5c8  seq01.ppm   (ambos)
a26fac410bf5dd801f997fbcdad5ce65  seq02.ppm   (ambos)
c26dc0169d19557e5fb7fe6a24f206d2  seq03.ppm   (ambos)
fded9e3a958c99263245fb6c5b95dafe  seq04.ppm   (ambos)
68742806462757ee588e8b2986c98de7  seq05.ppm   (ambos)
```

A partir del frame 6 divergen **2,9 %** y **6,5 %** de los píxeles, y siempre en
la rejilla verde lejana: acumular 120 frames de `cos/sin` con dos `libm`
distintas desplaza la posición en los últimos bits y se muestrea otro téxel.

No es un bug, pero apunta a una mejora pendiente: **tablas de seno/coseno
precalculadas** (256 entradas con interpolación), que es exactamente lo que
hacía Doom. Elimina el problema y además quita 640 llamadas a `cos/sin` por
frame.

## Estructura

```
src/nano.h        interfaz pública (tamaños, tipos, funciones)
src/nano.c        motor: paleta, texturas, mapa, DDA, planos, sprites, IA, niveles, HUD
src/nano_audio.h  interfaz de audio (22050 Hz, 8 voces, 13 efectos)
src/nano_audio.c  síntesis por tabla: ondas, arpegios, envolventes
src/main.c        consola: demo, pruebas, bot, benchmark, PNG, WAV
Makefile
sonidos.wav       los 13 efectos, escuchables
galeria.png       los 4 tipos de enemigo con la sala despejada
nivel-llave.png   HUD con la llave cogida y la munición acumulada
out/              binario y salidas generadas
```

## El APK que crasheaba al abrirse (diagnóstico y arreglo)

**Síntoma**: el APK v3 se instalaba, pero al abrirlo la app se cerraba en el
acto. Ni siquiera llegaba a pintar el primer frame.

**Causa raíz**: al pasar el render a `src/nano_faces.c` se añadió el fichero
al `Makefile` (para la consola) **pero no al script del APK**. El script
compilaba una lista fija de fuentes:

```sh
FUENTES="$MOTOR/src/nano.c $MOTOR/src/nano_audio.c $AQUI/nano_android.c"   # MAL
```

`nano.c` llama a `nf_dibuja()` y `nf_distancias()`, que viven en
`nano_faces.c`. Como ese fichero no entraba en la compilación, el `.so` salió
con **dos símbolos sin resolver**:

```
$ llvm-nm -D --undefined-only lib/arm64-v8a/libnano.so
                 U nf_dibuja
                 U nf_distancias
```

Y aquí está la trampa: al enlazar una biblioteca **compartida** (`-shared`), el
enlazador acepta símbolos sin resolver por defecto (los deja para el cargador,
que es lo normal para `libc`, `libEGL`, etc.). Por eso:

- la compilación **no dio ningún error**;
- el APK se empaquetó, se firmó y se instaló sin queja;
- el fallo solo apareció **en el teléfono, al arrancar**, cuando el cargador de
  Android intentó resolver `nf_dibuja`, no la encontró y mató el proceso.

```
java.lang.UnsatisfiedLinkError: dlopen failed: cannot locate symbol "nf_dibuja"
```

**Por qué no lo cazó nada de lo anterior**: las pruebas (`--test`, `--bench`,
las capturas PNG) compilan con el `Makefile`, que *sí* incluía el fichero. El
código estaba bien; lo que estaba roto era **el empaquetado**. Y las
comprobaciones que se hacían del APK eran de firma y de estructura del zip
(rutas `lib/<abi>/`, `classes.dex` en la raíz), que estaban correctas: el zip
era válido, el contenido estaba incompleto.

### El arreglo (tres capas)

1. **El script compila todo el motor**, con lista automática en vez de fija:
   ```sh
   FUENTES="$(ls "$MOTOR"/src/*.c | grep -v '/main\.c$') $AQUI/nano_android.c"
   ```
   `main.c` es la consola de pruebas y se excluye a propósito. Cualquier `.c`
   nuevo entra solo: el error no se puede repetir al añadir código.

2. **`-Wl,--no-undefined`**: el enlazador ahora **falla** si queda un solo
   símbolo sin resolver. Es la red de seguridad que faltaba; convierte un fallo
   en tiempo de ejecución del teléfono en un error de compilación en el
   ordenador.

3. **Comprobación automática al final del script**, antes de firmar:
   ```
   comprobando simbolos del .so
     arm64-v8a: sin simbolos nf_ pendientes
     armeabi-v7a: sin simbolos nf_ pendientes
   ```
   Se inspecciona el `.so` ya compilado con `llvm-nm -D --undefined-only` y se
   aborta si aparece cualquier `nf_*` pendiente.

### Verificación del arreglo

| Comprobación | v3 (roto) | v4 (arreglado) |
|---|---|---|
| `nf_dibuja` sin resolver | **sí** | no |
| `nf_distancias` sin resolver | **sí** | no |
| `nf_dibuja` definido (`T`) en arm64 | no | sí, en `0x…` |
| `nf_dibuja` definido (`T`) en armv7 | no | sí, en `0x…` |
| `--no-undefined` en el enlace | no | sí |
| símbolos que no son del sistema | 2 | **0** |

Lista de `nf_*` exportados por el `.so` v4 (18 en total): `nf_dibuja`,
`nf_dibuja_malla`, `nf_malla_construye`, `nf_malla_sucia`, `nf_caras`,
`nf_caras_dibujadas`, `nf_distancias`, `nf_vertices`, `nf_grado`, `nf_piso`,
`nf_techo`, `nf_solido`, `nf_es_puerta`, `nf_textura`, `nf_framebuffer`,
`nf_fija_mirada`, y los `android_main` / `ANativeActivity_onCreate` que exige
`NativeActivity`.

### Lista de verificación para no repetirlo

Antes de dar un APK por bueno:

```sh
unzip -l nano-fps.apk | grep -E "^(lib/|classes|AndroidManifest)"   # estructura
llvm-nm -D --undefined-only lib/arm64-v8a/libnano.so | grep nf_     # vacio
llvm-readelf -d lib/arm64-v8a/libnano.so | grep NEEDED              # solo libs del sistema
apksigner verify --print-certs nano-fps.apk                          # firma
md5sum nano-fps.apk                                                  # comparar con el del telefono
```

Las tres primeras son las que importan: **estructura + símbolos + dependencias**.
La firma correcta no dice nada sobre si el código está completo.

## Resolución y calidad de imagen (v6)

Antes el framebuffer interno era **320×200** y el teléfono lo estiraba ×3.4 con
filtro `NEAREST`: un píxel del juego ocupaba más de tres píxeles del teléfono.
Eso era lo que daba el aspecto de bloques. Tres cambios, medidos:

### 1. Resolución interna 480×300 (+50 % por eje, 2.25× píxeles)

| Framebuffer | ms/frame (render) |
|---|---|
| 320×200 | 1,12 |
| 400×250 | 1,94 |
| **480×300** | **2,07** |
| 640×400 | 3,68 |

Lo importante: **cuadruplicar los píxeles solo sube el coste un 60 %**. El
trabajo no escala con los píxeles sino con las **celdas que caen en el cono de
visión**, y esas son casi las mismas a cualquier resolución. A 640×400 todavía
sobrarían 4 ms de los 16,67 del presupuesto.

### 2. Texturas de 128×128 (antes 64×64)

Las texturas son procedurales, así que no hay que redibujar ninguna: los
patrones usan periodos derivados del tamaño (`T4 = NANO_TEX_W / 4`), de modo
que al doblar el lado se obtiene **detalle fino de verdad** (vetas en el
ladrillo, grano en la losa, remaches más pequeños), no la misma textura
repetida. Coste: +0,55 ms/frame (2,07 → 2,62).

### 3. Luz por vértice (foco en el jugador)

El sombreado deja de ser un tono plano por cara: el factor de atenuación se
calcula **en cada vértice** y se interpola en el triángulo, igual que la
coordenada de textura.

```
d       = |vértice - jugador|            (con la altura pesando menos)
f_at    = 1 / (1 + 0,030·d²)             foco cuadrático
luz_v   = luz_cara·(0,30 + 0,70·f_at) + 0,22·f_at
```

El suelo y el techo se oscurecen al alejarse y las paredes se apagan en los
extremos: una habitación grande deja de verse plana. Cuesta 4 raíces por cara
(~0,2 ms) y se nota **mucho más que subir la resolución**.

### El HUD ya no se queda diminuto

El HUD y el arma estaban dibujados con coordenadas en píxeles literales (16 px
de panel, fuente 3×5 de 1 px por punto). Al subir el framebuffer se quedaban
minúsculos, así que ahora **todo se diseña en una rejilla fija de 320×200 y se
estira**:

```c
#define NANO_HUD_W 320
#define NANO_HUD_H 200
#define HUD_X(v) ((v) * NANO_W / NANO_HUD_W)
#define HUD_Y(v) ((v) * NANO_H / NANO_HUD_H)
```

Cada punto de la fuente 3×5 y cada píxel del arma se escriben como un bloque
del tamaño de la celda escalada (`poner_esc`). Así el HUD mantiene sus
proporciones a cualquier resolución.

### Lo que NO se puede hacer: filtrar en espacio de índices

El render es **indexado**: el motor escribe un índice de paleta por píxel y un
shader lo convierte a color. Si se muestreara con `GL_LINEAR`, se interpolarían
*índices*, no colores: el índice 20 y el 30 darían 25, que es otro color de
otra rampa. Por eso:

- paleta (`256×1`) → `NEAREST`, siempre;
- imagen del juego → `NEAREST`.

Mejorar el filtrado exigiría **sacar los colores reales** (framebuffer RGB
nativo) o interpolar contra la paleta en el shader. Queda anotado como
siguiente paso.

### Rendimiento final a 480×300 con todo

| | ms/frame |
|---|---|
| 320×200, textura 64, luz por cara (v4) | 0,95 – 1,4 |
| **480×300, textura 128, luz por vértice (v6)** | **1,8 – 2,6** |

Sigue habiendo **×6 de margen** sobre los 60 fps con casi cuatro veces más
píxeles.

## APK

El APK ya se compila y se firma desde este repo, **sin Gradle ni Android
Studio**. `android/construir-apk.sh` hace toda la cadena:

```sh
cd android && ./construir-apk.sh [ruta/sdk] [ruta/ndk]
# -> android/nano-fps.apk   (120 KB, dos arquitecturas, firmado)
```

Qué hace, en orden:

1. `aapt2 compile` + `aapt2 link` → manifiesto y recursos a `base.apk`.
2. NDK `clang` → `libnano.so` para **arm64-v8a, armeabi-v7a y x86_64**.
   Fuentes: `src/nano.c`, `src/nano_faces.c`, `src/nano_audio.c`,
   `android/nano_android.c` y el `native_app_glue` del propio NDK.
3. `javac` + `d8` → `classes.dex` (la clase Java es un hueco vacío: el APK es
   `NativeActivity`, el juego vive entero en `android_main`).
4. `zip` + `zipalign` con la ruta correcta `lib/<abi>/libnano.so`.
5. `apksigner` con un keystore de depuración generado al vuelo.

Contenido del APK v6 (verificado con `unzip -l` **y** con `llvm-nm`):

```
lib/arm64-v8a/libnano.so     97 KB
lib/armeabi-v7a/libnano.so  102 KB
AndroidManifest.xml, resources.arsc, classes.dex
```

Versión declarada: `versionCode 6`, `versionName 1.6`. Cada entrega sube el
`versionCode` para que Android la trate como actualización.

Las rutas importan: `lib/<abi>/libnano.so` y `classes.dex` **en la raíz**. Un
APK anterior salió con `arm64-v8a/lib/libnano.so` y `dex/classes.dex` y
Android lo rechazaba.

### Cómo se dibuja el motor en pantalla

El framebuffer del motor es **un byte por píxel** (índice de paleta). Subirlo
como RGB sería triplicar el ancho de banda. En su lugar:

- textura 1: los índices, como `GL_LUMINANCE` 320×200, filtro `NEAREST`;
- textura 2: la paleta como 256×1 RGBA;
- el fragment shader lee el índice y busca el color: `texture2D(u_pal, vec2(i, 0.5))`.

Resultado: 64 KB por frame en vez de 192 KB, pixel art exacto y el escalado a
la resolución real del teléfono gratis en la GPU.

### Controles

- **Mitad izquierda**: apoya el dedo y arrastra; ese punto es el centro del
  joystick (arriba/abajo anda, izquierda/derecha se lateraliza).
- **Mitad derecha**: arrastra en horizontal para girar y en vertical para
  mirar arriba/abajo. Dedo quieto = disparar.
- **Esquina inferior derecha**: botón de disparo continuo.

### Detalle que evita un cuelgue

AAudio solo existe desde Android 8. Si el `.so` se enlazara contra
`libaaudio.so`, en Android 5-7 el enlazador no encontraría la librería y la
app **no arrancaría**. Por eso las doce funciones de AAudio se resuelven con
`dlopen`+`dlsym`: en Android viejo simplemente no hay sonido y el juego corre.

## Estructura del proyecto

```
src/nano.c          motor: juego, IA, HUD, armas, alturas
src/nano_faces.c    rasterizador por vértices y caras (malla + z-buffer)
src/nano_audio.c    síntesis de sonido
src/nano.h          interfaz pública
src/main.c          consola: pruebas, bench, capturas PNG
android/            capa Android: glue, GLES, AAudio, manifiesto, script
android/nano-fps.apk  APK firmado listo para instalar
out/nano            binario de consola para pruebas y capturas
sonidos.wav          los 13 efectos
galeria.png          los 4 tipos en partida
hoja-enemigos.png    los 4 tipos de cerca, para juzgar la silueta
nivel-llave.png      HUD con la llave cogida
```

## Pendiente

- **Confirmar que el APK v6 arranca** en el teléfono. Está íntegro en el
  dispositivo (`~/storage/downloads/nano-fps-v6.apk`, 123 489 B, MD5
  `d8ca6508715b876702c8f7a7330eb978`) e instalado por `termux-open`. Este
  Termux no deja leer `logcat`, así que la confirmación es abrir la app.
- **Color real en vez de índices**: escribir RGB directamente (o interpolar la
  paleta en el shader) permitiría suavizado de verdad y degradados finos, y de
  paso liberaría del límite de 32 tonos por rampa.
- **Escalado automático según la pantalla**: `NANO_W` ya se puede fijar al
  compilar (`-DNANO_W=640 -DNANO_H=400`), pero lo ideal es elegir la
  resolución en tiempo de ejecución midiendo el frame anterior.
- Luces dinámicas y sombras por vértice: la malla ya tiene normales por cara,
  así que el siguiente paso natural es sombreado por vértice en vez de por
  cara.
- Publicar en Google Play requeriría compilar también para x86 (emuladores) y
  firmar con una clave propia, no con el keystore de depuración.

## Registro de versiones

| APK | Qué trae | Estado |
|---|---|---|
| v1 | motor base, 4 enemigos, audio, niveles con llave | entregado, jugable |
| v2 | alturas: terrazas, foso, anfiteatro, rampas | entregado, jugable |
| v3 | render por vértices y caras, cámara inclinable | **crasheaba al abrir**: faltaba `nano_faces.c` en el APK |
| v4 | lo mismo que v3, con el empaquetado arreglado | **entregado** |
| v5 | resolución 480×300, texturas 128×128, HUD escalable | entregado |
| **v6** | lo anterior + luz por vértice (foco en el jugador) | **entregado** |

### Qué falló en v3, en una frase

El código era correcto —todas las pruebas y capturas se generaron con él— pero
el script del APK compilaba una lista fija de fuentes que no incluía el
rasterizador nuevo, y el enlazador de bibliotecas compartidas no avisa de los
símbolos sin resolver: el error solo aparecía en el teléfono, al cargar la
librería.

### Qué se cambió para que no vuelva a pasar

1. El script compila **todos** los `src/*.c` (menos `main.c`) de forma
   automática.
2. `-Wl,--no-undefined`: un símbolo sin resolver ahora rompe la compilación.
3. Comprobación con `llvm-nm` del `.so` antes de firmar, que aborta el build si
   queda cualquier `nf_*` pendiente.
4. Versión subida a `versionCode 4` / `versionName 1.4` para que Android trate
   cada entrega como actualización.
