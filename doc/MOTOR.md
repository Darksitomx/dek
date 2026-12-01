# Cómo funciona NANO-FPS ahora mismo

Documento de referencia del motor tal y como está en la versión **v7**.
Todo lo que sigue está medido o leído del código, no es una descripción
de intenciones.

---

## 1. Vista de pájaro

```
                     ┌──────────────────────────────┐
   entradas ────────►│  nano_tick()   lógica de juego│  90 Hz fijos
   (toques)          └──────────────┬───────────────┘
                                     │  estado del mundo
                     ┌───────────────▼───────────────┐
                     │  nano_render()                │
                     │                               │
                     │  1. nf_dibuja_malla()         │  malla por caras
                     │       └─ nf_dibuja()          │  (nano_faces.c)
                     │  2. draw_parts()              │  partículas
                     │  3. draw_sprites()            │  enemigos, llave
                     │  4. draw_weapon()             │  arma
                     │  5. draw_hud()                │  barra de estado
                     └───────────────┬───────────────┘
                                     │  g_fb[300][480]  (1 byte = índice)
                     ┌───────────────▼───────────────┐
                     │  nano_frame_rgb()             │  índice → RGB
                     │  (tabla de 256 colores)       │
                     └───────────────┬───────────────┘
                                     │  432 KB por frame
                     ┌───────────────▼───────────────┐
                     │  Android: textura GL_RGB      │  GL_LINEAR
                     │  + quad a pantalla completa   │  escalado suave
                     └───────────────────────────────┘
```

Dos frecuencias distintas: la **lógica** corre a 90 Hz fijos (con un máximo de
4 pasos por frame para no espiralizar) y el **render** va a lo que dé el
dispositivo, con un `nanosleep` que lo limita a 60 fps.

---

## 2. El mundo: rejilla de 24×24 con alturas

El mapa es una rejilla de **24×24 celdas** de 1×1 unidades. La altura no es una
propiedad del mapa, sino **dos capas por celda**:

```c
static signed char g_floor_z[24][24];   /* suelo, en medios escalones */
static signed char g_ceil_z[24][24];    /* techo, idem */
```

- `0` = suelo normal, `1` = escalón bajo, `2` = plataforma, `-1`/`-2` = foso.
- Un escalón mide **0,30** unidades (`Z_ESCALON`).
- Las paredes siguen siendo `g_map[cy][cx] != 0`; una celda sólida ocupa de su
  suelo al techo de la vecina, así que **no hay paredes de altura parcial**.

Física asociada:

| Constante | Valor | Qué hace |
|---|---|---|
| `Z_SUBIDA_MAX` | 2 medios escalones (0,60) | máximo que se sube de golpe |
| `Z_SALTO` | 0,34 | caída máxima que el cuerpo admite |
| `Z_OJO` | 0,58 | altura de la cámara sobre los pies |

La colisión es **eje por eje**, de modo que te deslizas por las paredes en vez
de atascarte.

---

## 3. La malla: vértices con conectividad (lo que pediste)

En vez de lanzar un rayo por columna, el nivel se convierte en **polígonos**.
Está en `src/nano_faces.c`.

```c
typedef struct {
    float x, y, z;              /* posición en el mundo */
    unsigned char caras[4];     /* índices de las caras que lo usan */
    unsigned char ncaras;
    unsigned char ady[6];       /* vértices con los que forma arista */
    unsigned char nady;
} nf_vert_t;

typedef struct {
    int   v[4];                 /* índices de vértice */
    int   nv;                   /* 3 o 4 */
    int   tex, ramp;
    float u[4], vv[4];          /* coordenada de textura por vértice */
    float nx, ny;               /* normal en planta (sombreado) */
    int   piso;                 /* suelo/techo: no ocluye sprites */
    int   dos_caras;
} nf_face_t;
```

**Los vértices guardan a quién conectan**, que era el requisito: cada vértice
sabe qué caras le tocan (`caras[]`) y con qué vértices comparte arista
(`ady[]`). `nf_cara()` rellena esa conectividad **en los dos sentidos** al
crear cada cara.

La malla está **cosida**: `nf_vertice()` reutiliza el vértice si la posición
coincide exactamente, así que dos celdas vecinas comparten los mismos índices
en vez de duplicar geometría. Medición sobre el nivel 1:

| Métrica | Valor |
|---|---|
| Vértices | 1117 |
| Caras | 1094 |
| Vértices compartidos por ≥2 caras | 1113 (99,6 %) |
| Vértices con exactamente 4 caras (esquina interior) | 991 |
| Vértices sueltos (esquinas del borde del mapa) | 4 |
| Presupuesto | 6000 vértices / 5000 caras |

Sin esa costura aparecerían grietas entre celdas: los bordes duplicados se
pueden separar al proyectar.

### Construcción (`nf_malla_construye`)

Se recorre una sola vez el mapa:

- celda sólida → `nf_muro()`: por cada vecino **abierto** se emite una cara
  vertical (las caras entre dos sólidos no se emiten nunca: no se ven).
- celda abierta → `nf_abierta()`: suelo, techo y, por cada vecino más bajo,
  la **contrahuella** del escalón.

Cada cara se apunta además en un índice por celda:

```c
static short g_cel_cara[576][6];
static unsigned char g_cel_num[576];
```

Así el render no recorre las 1094 caras, solo las de las celdas visibles.

---

## 4. Render por frame, paso a paso

### 4.1 Descarte de celdas

De las 576 celdas se descartan las que quedan fuera del cono de visión:

```c
adelante = (centro_celda - jugador) · dirección
lado     = |(centro_celda - jugador) · derecha|
visible  = adelante > -2,6  ∧  adelante < 26  ∧  lado ≤ adelante·tan_h + 2,2
```

Los márgenes (+2,2 y −2,6) son a propósito: una celda pegada al jugador tiene su
centro *detrás* y aun así se ve; sin margen desaparecía el triángulo del suelo
bajo los pies.

Resultado: de 1094 caras se dibujan unas **581**.

### 4.2 Descarte por orientación

Si la normal de la cara no mira a la cámara (`(centro−cámara)·n ≥ 0`), se salta.
Las caras de suelo y techo son de doble cara (`dos_caras = 1`).

### 4.3 Proyección

```c
vista = (p − jugador) · derecha      /* x de cámara */
w0    = (p − jugador) · dirección    /* y de cámara */
h0    = p.z − cámara.z               /* z de cámara */
```

Y después **la inclinación de la cámara se aplica como rotación**, no como
desplazamiento del horizonte:

```c
y =  w0·cos(pitch) − h0·sin(pitch)   /* profundidad */
z =  w0·sin(pitch) + h0·cos(pitch)   /* altura en vista */

sx = W/2 + (H/2)·(vista / y)·fov
sy = H/2 − (H/2)·(z / y)·fov
```

Eso es lo que hace que las verticales **converjan** al mirar arriba o abajo.
Un simple `+pitch` en `sy` (lo que había antes) desplaza la imagen pero no
cambia la perspectiva, y se nota muchísimo.

### 4.4 Recorte al plano cercano

Una cara con un vértice detrás de la cámara **no se puede descartar entera**: el
suelo que tienes a los pies tiene vértices a tu espalda. Se recorta el polígono
contra `y = 0,08` (algoritmo de Sutherland-Hodgman de un solo plano). Tras el
recorte pueden quedar 3, 4 o 5 vértices, y se dibuja en **abanico** de
triángulos.

Sin este paso, mirar abajo abría un agujero triangular bajo los pies.

### 4.5 Rasterizado del triángulo

Por cada triángulo:

1. **Caja envolvente** recortada a la pantalla.
2. **Scanline**: para cada fila se calculan los dos extremos del triángulo y se
   recorre **solo ese tramo** (antes se probaba el rectángulo entero y se
   descartaba la mitad de los píxeles).
3. **Funciones de arista incrementales**: los pesos baricéntricos son lineales
   en x e y, así que se avanza con un paso constante:
   ```c
   f0 += dx0;  f1 += dx1;      /* por píxel */
   ```
   Es exacto y ahorra tres productos y tres restas por píxel.
4. **Corrección de perspectiva**: se interpola `1/w` y `u/w`, y se recupera
   `u = (Σ u/w) · w`. Sin esto las texturas "nadarían" en los suelos.
5. **Z-buffer** de `float` con fondo `1e30`.
6. **Luz interpolada** (ver §5).

### 4.6 Dos z-buffers

| Buffer | Qué guarda | Para qué |
|---|---|---|
| `g_zbuf` | profundidad de **todo** | oclusión entre caras |
| `g_zpar` | solo de **paredes** | oclusión de sprites |

Un enemigo **no** debe quedar tapado por el trozo de suelo que tiene delante:
en Doom tampoco lo está. Con un solo z-buffer todos los sprites desaparecían.

Los sprites se ocluyen con la distancia de pared medida en una **banda de la
altura de los ojos** (`H/2−24 … H/2+30`), no con el mínimo de la columna
entera.

### 4.7 Sprites

Son **billboards**: se proyectan con la misma transformación que las caras
(incluida la inclinación de cámara) y se ordenan de lejos a cerca por
distancia al cuadrado. Se apoyan en el suelo de su celda (`piso_en(x,y)`), así
que suben y bajan con las terrazas.

### 4.8 Arma y HUD

Ambos se dibujan en una **rejilla de diseño fija de 320×200** y se estiran a la
resolución real:

```c
#define HUD_X(v) ((v) * NANO_W / 320)
#define HUD_Y(v) ((v) * NANO_H / 200)
```

Cada punto de la fuente 3×5 y cada píxel del arma se escriben como un bloque del
tamaño de la celda escalada (`poner_esc`). Sin esto el HUD se quedaba diminuto
al subir la resolución.

---

## 5. Iluminación: luz por vértice con foco en el jugador

No hay luces ni sombras: hay **un foco en la cámara**.

Por cara se calcula una luz base con la normal (las paredes norte/sur salen más
oscuras que este/oeste, si no todo se ve plano):

```c
luz = 0.62 + 0.38·|n · luz_dir|
```

Y después, **por vértice**, la atenuación por distancia:

```c
d    = √(vista² + w0² + 0.35·h0²)        /* la altura pesa menos */
f_at = 1 / (1 + 0.030·d²)                /* foco cuadrático */
luzv = luz·(0.30 + 0.70·f_at) + 0.22·f_at
```

`luzv` se interpola en el triángulo igual que la coordenada de textura. El
resultado: el suelo se oscurece al fondo y las paredes se apagan en los
extremos. Cuesta 4 raíces por cara (~0,2 ms) y se nota **mucho más que subir
la resolución**.

---

## 6. Color: índices de paleta y por qué el pixelado

### 6.1 Cómo se pinta

El framebuffer es **un byte por píxel**, y ese byte es un **índice** en una
paleta de 256 colores:

```
paleta = 8 rampas × 32 tonos
rampa 0  GREY    (160,160,160)
rampa 1  BRICK   (160, 88, 48)
rampa 2  TECH    ( 48,160, 64)
...
índice = rampa·32 + tono        tono ∈ 0..31  (sombreado)
```

Es el diseño clásico de Doom: se guarda un índice y se gana memoria, pero el
sombreado queda **cuantizado a 32 niveles por color** y el suavizado es
imposible mientras no se salga del espacio de índices.

### 6.2 Las dos causas del pixelado

**(a) Resolución interna baja.** Ya corregida: 320×200 → **480×300**.
Aun así, en un panel de 720×1600 físico (el Honor X8a es 6,7" a ~1080×2400), el
escalado sigue siendo ×2,25–3 por eje: cada píxel del juego ocupa un bloque de
2–3 píxeles reales.

**(b) El filtrado se hacía en espacio de índices.** Esta era la causa de fondo
y la que quedaba. La capa Android subía el framebuffer como textura
`GL_LUMINANCE` de **índices** y el shader hacía:

```glsl
float i = texture2D(u_idx, v_uv).r;      // índice
gl_FragColor = texture2D(u_pal, vec2(i, 0.5));   // índice → color
```

Con `GL_NEAREST` no hay suavizado (bloques duros). Con `GL_LINEAR` sería
**peor**: se interpolarían *índices*, no colores. El índice 20 y el 30 darían
25, que es otro color de otra rampa. El suavizado es **matemáticamente
incompatible** con el render indexado.

### 6.3 El arreglo de v7: RGB real

Ahora la conversión índice→color se hace en la **CPU** con la tabla de paleta
(`nano_frame_rgb()`, 256 comparaciones por frame) y se sube una textura
`GL_RGB`:

```glsl
gl_FragColor = texture2D(u_tex, v_uv);   // colores reales
```

Con `GL_LINEAR` la GPU interpola **colores**, que es exactamente lo correcto:
el escalado de 480×300 a la pantalla sale suave, sin bloques.

Coste: 480·300·3 = **432 KB por frame** (26 MB/s a 60 fps). Irrelevante para
una GPU móvil; lo caro era el render, no la subida.

### 6.4 Lo que esto NO arregla

El suavizado **no añade información**: el motor sigue pensando en 480×300. Se
eliminan los bloques, no la falta de detalle. Para más detalle hay que subir
`NANO_W`/`NANO_H` (se puede ya al compilar) y ahí manda el presupuesto de
píxeles, no el de geometría.

---

## 7. Rendimiento real

Medido con `./out/nano --bench` (400 frames, este contenedor x86; el teléfono
tiene otra CPU, pero las proporciones se mantienen).

| Versión del motor | ms/frame |
|---|---|
| Raycasting con alturas (motor antiguo) | 0,29 |
| Malla por caras, sin descarte | 1,85 |
| + descarte de celdas | 1,40 |
| + scanline por filas | 1,72 |
| + funciones de arista incrementales | 0,92–1,40 |
| v6: 480×300 + texturas 128² + luz por vértice | 1,8–2,6 |
| **v7: lo anterior + camino RGB** | **1,9–2,6** |

Presupuesto a 60 fps: 16,67 ms → **margen ×6–8**.

Reparto aproximado del tiempo por frame (480×300):

| Etapa | ms |
|---|---|
| Celdas + proyección + recorte de caras | 0,5 |
| Rasterizado de triángulos (relleno) | 1,2 |
| Sprites, arma, HUD | 0,15 |
| Conversión índice→RGB | 0,15 |

El rasterizado de relleno es el rey: **el coste va con los píxeles cubiertos**.
Escala de resolución medida:

| Framebuffer | ms (render) |
|---|---|
| 320×200 | 1,12 |
| 400×250 | 1,94 |
| **480×300** | **2,07** |
| 640×400 | 3,68 |

Cuadruplicar píxeles sube el coste un 60 %, porque el trabajo de geometría
(recorrer 576 celdas, proyectar y recortar caras) **no** cambia con la
resolución. A 640×400 aún sobrarían 4 ms del presupuesto.

---

## 8. Capa Android

```
android_main()                      android/nano_android.c
  ├─ android_native_app_glue        ciclo de vida de NativeActivity
  ├─ hilo_juego (pthread)           bucle a 60 fps
  │    ├─ nano_tick()   90 Hz fijos
  │    ├─ nano_render()
  │    ├─ gl_dibuja()   sube textura y dibuja el quad
  │    └─ nanosleep()   limita a 60 fps
  ├─ AAudio por dlopen              (si falla, el juego sigue sin sonido)
  └─ AInputEvent                    toques → nano_input_t
```

Detalles que evitan fallos en el dispositivo:

- **AAudio por `dlopen`/`dlsym`**: enlazar `-laaudio` deja `NEEDED
  libaaudio.so` y en Android 5–7 la app **no arranca**. Resolviéndolo en
  tiempo de ejecución, en Android viejo simplemente no hay sonido.
- **`lib/<abi>/libnano.so` y `classes.dex` en la raíz**: con
  `arm64-v8a/lib/...` o `dex/classes.dex` el instalador dice "paquete
  inválido".
- **`-Wl,--no-undefined`** en el enlace del `.so`: sin esto, un símbolo sin
  resolver **no rompe la compilación** y la app muere al abrirse. Fue el fallo
  de la v3.
- **`GL_NEAREST` en la paleta** (mientras existió): interpolar la paleta mezcla
  colores de índices distintos.

---

## 9. Controles

| Zona | Gesto | Acción |
|---|---|---|
| Mitad izquierda | apoyar y arrastrar | joystick virtual: arriba/abajo anda, lados se lateraliza |
| Mitad derecha | arrastrar horizontal | girar |
| Mitad derecha | arrastrar vertical | mirar arriba/abajo |
| Mitad derecha | dedo quieto | disparar |
| Esquina inferior derecha | pulsar | disparo continuo |

La mirada vertical vuelve sola al centro: en pantalla táctil es incómodo
dejarla torcida.

---

## 10. Qué falta para que no se vea pixelado nunca

Por orden de impacto real:

1. **Subir la resolución interna a lo que aguante el dispositivo**
   (640×400 → ×3,68 ms; 960×600 → ~8 ms). `NANO_W`/`NANO_H` ya se pueden fijar
   al compilar con `-D`. Lo ideal: elegirla en tiempo de ejecución midiendo el
   frame anterior.
2. **Salir de la paleta de 32 tonos**: con RGB directo en el render se pueden
   hacer degradados finos y *dithering* ordenado, en vez de 32 escalones.
3. **Supersampling ligero**: renderizar a 1,5× y bajar a la resolución nativa
   con un filtro da bordes limpios sin tocar la lógica. Cuesta 2,25× píxeles.
4. **Filtrado bilineal de las texturas del propio juego** (hoy es nearest
   punto a punto dentro del rasterizador): se puede interpolar en `nf_triangulo`
   a cambio de ~15 % más de tiempo.
5. **Antialiasing de bordes de polígono** (MSAA en el rasterizador propio):
   es lo más caro y lo que menos se nota a 480×300 con escalado suave.

Mi recomendación concreta: **subir a 640×400** (margen ×4 todavía) antes que
cualquier otra cosa. Es un cambio de dos `#define` y es lo que de verdad quita
el pixelado; el resto son refinamientos.
