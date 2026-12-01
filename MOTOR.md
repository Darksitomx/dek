# Cómo funciona DEK ahora mismo

Documento de referencia del motor tal y como está en la versión **v8.1**.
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
                     │       └─ nf_dibuja()          │  (dek_faces.c)
                     │  2. draw_parts()              │  partículas
                     │  3. draw_sprites()            │  enemigos, llave
                     │  4. draw_weapon()             │  arma
                     │  5. draw_hud()                │  barra de estado
                     └───────────────┬───────────────┘
                                     │  g_fb[400][640]  (1 byte = índice)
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
Está en `src/dek_faces.c`.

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
#define HUD_X(v) ((v) * DEK_W / 320)
#define HUD_Y(v) ((v) * DEK_H / 200)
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

**(a) Resolución interna baja.** Corregida en dos pasos: 320×200 → 640×400 →
**640×400** (la actual). En un panel de ~1080×2400 el escalado baja a ×1,7–2 por
eje, y con el filtrado suave del punto (b) ya no se ven bloques.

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
el escalado de 640×400 a la pantalla sale suave, sin bloques.

Coste: 480·300·3 = **432 KB por frame** (26 MB/s a 60 fps). Irrelevante para
una GPU móvil; lo caro era el render, no la subida.

### 6.4 Lo que esto NO arregla

El suavizado **no añade información**: el motor sigue pensando en 640×400. Se
eliminan los bloques, no la falta de detalle. Para más detalle hay que subir
`DEK_W`/`DEK_H` (se puede ya al compilar) y ahí manda el presupuesto de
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
| v6: 640×400 + texturas 128² + luz por vértice | 1,8–2,6 |
| v7: lo anterior + camino RGB | 1,9–2,6 |
| **v8: 640×400 + modelos 3D** | **3,0–3,6** |

Presupuesto a 60 fps: 16,67 ms → **margen ×4,6–5,5** a 640×400 y con modelos 3D.

Reparto aproximado del tiempo por frame (640×400):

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
| **640×400** | **2,07** |
| **640×400 (la actual)** | **3,68 – 4,7** |
| 800×500 | 6,55 |
| 960×600 | 9,35 |

Cuadruplicar píxeles sube el coste un 60 %, porque el trabajo de geometría
(recorrer 576 celdas, proyectar y recortar caras) **no** cambia con la
resolución. A 640×400 (la actual) sobran unos 12 ms; a 800×500, unos 10.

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

1. **Elegir la resolución en tiempo de ejecución** midiendo el frame anterior:
   ya está compilado a 640×400 (×5 de margen), y a 800×500 cabría también
   (6,5 ms). `DEK_W`/`DEK_H` se fijan al compilar con `-D`.
2. **Salir de la paleta de 32 tonos**: con RGB directo en el render se pueden
   hacer degradados finos y *dithering* ordenado, en vez de 32 escalones.
3. **Supersampling ligero**: renderizar a 1,5× y bajar a la resolución nativa
   con un filtro da bordes limpios sin tocar la lógica. Cuesta 2,25× píxeles.
4. **Filtrado bilineal de las texturas del propio juego** (hoy es nearest
   punto a punto dentro del rasterizador): se puede interpolar en `nf_triangulo`
   a cambio de ~15 % más de tiempo.
5. **Antialiasing de bordes de polígono** (MSAA en el rasterizador propio):
   es lo más caro y lo que menos se nota a 640×400 con escalado suave.

Mi recomendación concreta: **subir a 640×400** (margen ×4 todavía) antes que
cualquier otra cosa. Es un cambio de dos `#define` y es lo que de verdad quita
el pixelado; el resto son refinamientos.

---

## 11. Modelos 3D: sí, el motor ya los soporta

La pregunta era: *si los vértices ya existen, ¿se pueden meter modelos 3D?*
La respuesta corta es **sí, y no es un injerto: es el mismo camino de dibujo**.
Esta sección explica cómo está hecho, qué cuesta y dónde están los límites.

### 11.1 Por qué sale casi gratis

Cuando el motor dejó de lanzar rayos y pasó a proyectar **triángulos con
z-buffer**, la pregunta "¿cuántos objetos 3D aguanta?" dejó de tener una
respuesta estructural: el rasterizador no sabe si un triángulo viene de una
pared del mapa o de un modelo. Solo ve `sx, sy` y profundidad.

Lo que sí sigue siendo rígido es **el mundo recorrible** (rejilla 24×24 con
altura por celda), pero **los objetos que se dibujan encima no**.

### 11.2 API (`nano.h`)

```c
#define DEK_MODELO_MAXV 256
#define DEK_MODELO_MAXF 256

int nano_modelo_nuevo(const char *nombre);            /* crea o vacía */
int nano_modelo_vertice(int mod, float x, float y, float z);
int nano_modelo_cara(int mod, int a, int b, int c, int d,
                     int tex, int ramp, float nx, float ny, float nz);
int nano_modelo_dibuja(int mod, float x, float y, float z,
                       float yaw, float esc);          /* coloca y dibuja */
```

Un modelo es una **malla local**: vértices en coordenadas propias (x, y en
planta, z hacia arriba), caras de 3 o 4 vértices con su textura, su rampa de
paleta y su normal **local**. Al dibujarlo se aplica:

```
mundo = traslación · giro(yaw) · escala
```

y las normales se giran igual, para que el sombreado siga siendo correcto.

Igual que en la malla del nivel, `nano_modelo_vertice()` **reutiliza el vértice
si la posición coincide**: la malla del modelo también queda cosida.

### 11.3 Cómo se integra en el render

```
nf_dibuja()            mundo: caras del nivel (celda a celda)
   │
   ├── g_cam[] guarda la cámara del frame
   ▼
nano_modelo_dibuja()   por cada modelo:
   │   1. transforma sus vértices (escala, giro, traslación) → g_mv[]
   │   2. descarte rápido por cono de visión y por normal
   │   3. nf_cara_mundo() con la tabla g_mv: MISMO camino que el mundo
   ▼
z-buffer compartido     modelo tapa pared y pared tapa modelo, sin casos raros
```

Detalles que costaron encontrar:

- **Tabla de vértices aparte (`g_mv`)**. Reutilizar `g_malla.v` corrompía los
  vértices del nivel (los índices se solapan) y dejaba agujeros en el suelo.
  Se añadió un puntero `g_vtab` que apunta a la tabla del mundo o a la del
  modelo según se esté dibujando.
- **Caras a doble cara**. Una malla escrita a mano es fácil de equivocar en el
  sentido de giro, y el descarte por winding la hacía invisible. El descarte
  bueno para un objeto es por **normal**, que se hace antes.
- Centros de cara y luces se calculan en el espacio de mundo, así que un modelo
  recibe la misma niebla y el mismo foco que una pared.

### 11.4 Qué hay ahora en el juego

| Modelo | Geometría | Dónde |
|---|---|---|
| `pilar` | 12 lados: basa, fuste y capitel (50 vértices, 60 caras) | 2 en el salón: (6.5,10.5) y (6.5,14.5) |
| `totem` | 3 cajas: base, columna y cabeza (24 vértices, 18 caras) | 2 en el salón, **girando** |

El pilar demuestra lo importante: es un **cilindro de 12 caras girado
libremente**, con caras que no están alineadas con la rejilla ni son verticales
puras. El tótem gira en el tiempo, así que se ve que es volumen y no un
billboard.

### 11.5 Coste medido

| | ms/frame |
|---|---|
| Sin objetos 3D | 3,08 – 3,12 |
| Con 4 objetos (2 pilares + 2 tótems, ~200 caras) | 3,0 – 3,4 |

**Entre 0 y 0,3 ms**: menos del 10 % del frame. El trabajo por objeto es
transformar sus vértices (3 multiplicaciones y 3 sumas por vértice) y luego
rasterizar sus caras, que es lo mismo que ya hace el mundo.

### 11.6 Límites honestos, por orden de importancia

1. **No hay testing de oclusión por celda para los modelos.** Se descartan por
   cono de visión y por normal, pero un objeto detrás de una pared **se procesa
   igual** (el z-buffer lo tapa al final, así que visualmente es correcto; se
   paga el rasterizado). Con 4 objetos no se nota; con 200 sí.
2. **No hay colisión con los modelos.** El jugador los atraviesa. Añadirla es
   meter sus cajas envolventes en `blocked()`; media hora de trabajo.
3. **Sin huesos ni animación esquelética.** La animación posible hoy es
   rígida: mover, girar y escalar el modelo entero por frame.
4. **Vértices en `float` y mallas en RAM.** 256 vértices × 16 B por modelo ×8
   modelos es irrelevante, pero no hay ninguna estructura pensada para miles de
   triángulos (ni LOD, ni indexación por objeto).
5. **Un solo tipo de luz**: el foco del jugador. Sin luces por objeto ni
   sombras proyectadas.

Para lo que pide el juego —columnas, tótems, cajas, una puerta que gira— es
más que suficiente. Para un modelo de 10 000 triángulos haría falta lo del
punto 1 antes que nada.

### 11.7 Si quieres seguir por aquí

El siguiente paso con mejor relación esfuerzo/resultado es **la colisión con
objetos** (caja envolvente del modelo consultada en `blocked()`), porque
convierte los modelos en parte del nivel en vez de decorado. Después,
**testing de oclusión por celda** para poder llenar el mapa de objetos sin
pagar el rasterizado de los que no se ven.

---

## 12. Ronda v8.1: los huecos del mapa y el pixelado

### 12.1 Qué estaba roto de verdad (y qué no)

El usuario reportó «no todas las caras se renderizan, partes del mapa
bugeadas, los objetos desaparecen». Se instrumentó el rasterizador para
medirlo en vez de discutirlo: `nf_marca_huecos()` pinta en magenta todo
píxel que ninguna cara tocó (`g_zbuf` intacto) y cuenta el total. Con eso
y un barrido de **9408 frames** (todas las celdas libres × 8 direcciones ×
3 inclinaciones de mirada) salieron tres causas distintas, en este orden:

| # | Causa | Síntoma | Arreglo |
|---|-------|---------|---------|
| 1 | `nano_set_player()` no fijaba la altura de los pies (`g_pz` se quedaba en 0) | Todas las capturas y pruebas se hacían con la cámara **1,20 m por debajo del suelo**; media pantalla negra, y el barrido culpaba al motor | `nano_set_player` fija `g_pz = piso_celda(x,y) * Z_ESCALON` |
| 2 | `nf_abierta()` no generaba contrahuellas de **techo** y `nf_muro()` usaba solo el techo de su propia celda | Franjas negras enormes al mirar arriba en zonas con techos a distinta altura | Geometría simétrica: contrahuella de suelo (vecino más bajo) **y** de techo (vecino más alto); el muro sube hasta el techo máximo de las dos celdas |
| 3 | Celdas con el suelo más alto que el techo (p. ej. suelo 3 / techo 0 → 0,65 m libres, cámara 1,48 m) | El jugador se metía «dentro» de la losa: se veía el borde del polígono y el mapa parecía desaparecer | `nano_altura_libre()` + `ALTO_MINIMO 1.10` en `puede_pisar()`: esas celdas dejan de ser transitables |

Resultado medido del barrido, antes y después:

| Medición | Antes | Después |
|---|---|---|
| Media de píxeles sin pintar | 1627 px (0,64 %) | **1 px** |
| Peor frame | 144 138 px (56 %) | **47 px** |
| Frames con más de 2000 px negros | 216 | **0** |

Nota: el clamp de precisión `GUARDA 16384` que se añadió durante el
diagnóstico se probó con y sin él: el barrido da **exactamente lo mismo**
(media 1 px, peor 47). No era la causa; se queda como defensa barata.

`g_caras_perdidas = 0` en todos los casos: el índice de caras por celda
nunca fue el problema (1104 caras / 1114 vértices).

Herramientas que quedan en el repositorio para volver a medirlo:

```
./out/nano --huecos  x y dir              → huecos.png + % sin pintar
./out/nano --huecos2 x y dir mirada       → idem con la mirada inclinada
```

### 12.2 Texturas: ¿matemáticas o imagen?

Las dos son lo mismo por dentro: una tabla de bytes de intensidad que el
rasterizador convierte en índice de rampa (`idx = texel * luz * 0,124`).
La diferencia es de dónde salen los bytes.

| | Matemáticas (procedurales, lo que usa el motor hoy) | Imagen (PNG/JPEG empaquetado) |
|---|---|---|
| Tamaño en el APK | **0 bytes**: 9 texturas de 128×128 se generan al arrancar en ~3 ms | 9 × 16 KB en PNG = **~150 KB** (o ~600 KB en bruto) |
| Tiempo de arranque | ~3 ms una vez | ~2-5 ms de decodificar y copiar |
| Coste por frame | **0**: la textura ya está en RAM, igual que una de imagen | 0 (idéntico) |
| Variedad | La que sepas programar; cambiar el dibujo = cambiar código | Ilimitada: se pinta en cualquier editor o se fotografía |
| Nitidez | Depende de la fórmula; aquí se pasó de hash cruzado (moiré) a **ruido de valor fBm de 3 octavas** | La que tenga el fichero |
| “Se nota que es de ordenador” | Sí, si la fórmula es pobre | No |

**Conclusión medida**: para el rendimiento **da exactamente igual**, porque
ambas acaban en la misma tabla de bytes y el bucle de píxeles es idéntico
(la única diferencia sería una caché peor con texturas más grandes: a
128×128 cada textura ocupa 16 KB y cabe de sobra en la caché L1 de un
Helio G88). Lo que cambia es el coste de **autoría**: una imagen de verdad
(256×256, 8 texturas ≈ 500 KB de PNG) se ve mejor y se hace en diez
minutos en un editor; las matemáticas no necesitan ni un byte de espacio
y permiten cosas que una imagen no puede (que el dibujo cambie con el
tiempo, que la textura sea infinita sin costuras, que una losa tenga
variación distinta en cada celda usando las coordenadas del mundo como
semilla).

Mi recomendación: **híbrido**, que es lo que hace todo el mundo desde
1993. Ladrillo, metal, rejilla y emblema son dibujos: mejor como imagen.
Piedra, óxido, suciedad y variación por celda son matemáticas: mejor
procedurales, y así ninguna pared se repite. El motor ya soporta las dos
vías: `nf_textura()` devuelve un puntero a bytes y da igual si esos bytes
los generó `tex_init()` o los descomprimió un PNG.

### 12.3 El pixelado: qué hacían los juegos antiguos

Investigado en fuentes de la época y de preservación:

- **1993-1996, render por software (Doom, Quake)**: un texel por píxel, sin
  filtro. El «pixelado» no se combatía en el motor sino en el **monitor**:
  se renderizaba a 320×200 y el CRT lo mostraba a 15 kHz, y el haz
  redondeado del tubo difuminaba la rejilla. Lo que hoy se ve duro es la
  misma imagen sin ese cristal de por medio.
- **1996, VQuake / 1997, GLQuake**: los primeros aceleradores 3D aportaron
  **filtrado bilineal** (promedio de 4 texeles) y **mipmaps** (la textura
  pre-promediada en mitades, para que lo lejano no parpadee). Carmack lo
  describió como la mejora visual más grande de GLQuake, y era gratis en
  las tarjetas fijas de entonces porque el *lerp* estaba en el silicio.
- **Nintendo 64**: bilineal de **tres** muestras en vez de cuatro (por
  TMEM de 4 KB) y mipmapping; de ahí su fama de «borroso» frente al
  «chispeante» de PS1, que no filtraba y además no corregía la
  perspectiva.
- **PS1**: sin filtro y sin división por Z (afín), de ahí el *wobble*.
  Ninguna técnica barata lo arregla; hace falta la división por Z, que este
  motor ya hace bien desde v3.

Lo que se ha implementado en v8.1, en ese orden de impacto:

1. **Filtrado bilineal** en `nf_triangulo` (`nf_texel_bilin`, enteros de 8
   bits). Coste medido: **+1,34 ms/frame** a 640×400 (2,75 → 4,28 ms).
2. **Mipmaps de 8 niveles** (`nf_mipmaps_construye`, 43 KB en total),
   nivel elegido por triángulo con la razón área-en-texeles / área-en-píxeles.
   Coste: **+0,16 ms** (4,28 → 4,45 ms). Quita los puntitos y las líneas
   cortadas del suelo en fuga.
3. **Escalado entero con vecino más cercano** en la capa GL
   (`g_modo_escala`), con proporción 8:5 centrada: la imagen de 640×400 se
   amplía ×2 o ×3 **exacta**, sin mezclar. Tres dedos conmutan a suave.
4. **Texturas sin moiré**: el hash cruzado de la «piedra» y del suelo
   generaba ondas de interferencia; ahora es ruido de valor con
   interpolación coseno y 3 octavas.

Coste total de la cadena (medido, media de 300 frames jugando):

| Resolución | Sin filtro | Bilineal | Bilineal + mipmaps |
|---|---|---|---|
| 640×400 | — | — | 2,48 ms (404 fps) |
| **640×400** | 2,75 ms | 4,28 ms | **4,45 ms (225 fps)** |
| 800×500 | — | — | 6,93 ms (144 fps) |
| 960×600 | — | — | 8,96 ms (112 fps) |
| 1280×800 | — | — | 17,17 ms (58 fps) |

A 60 fps hay 16,67 ms por frame: **640×400 con filtrado y mipmaps deja ×3,7
de margen**. 960×600 aún cabría (×1,86), pero 1280×800 se pasa y el movil
no es este equipo.

### 12.4 Lo que sigue faltando para que no se vea pixelado

Por orden de impacto / coste:

1. **Más tonos por rampa**: hoy son 32 escalones de color por material.
   A 640×400 con bilineal y mipmaps, el escalón de color es el defecto más
   visible que queda (bandas en las paredes). Subir la paleta a 64 tonos
   cuesta 1 byte por píxel en el framebuffer (nada) y hay que rehacer
   `g_pal` y los desplazamientos de rampa (`RAMP_x` son múltiplos de 32).
2. **Dithering ordenado** al pasar de intensidad a índice: rompe las bandas
   sin gastar más colores, con una tabla de 4×4 y una suma por píxel.
3. **Supersampling 1,5×** con bajada a 640×400: bordes limpios; cuesta
   2,25× píxeles, o sea pasarse a ~10 ms (aún cabe).
4. **Antialiasing de bordes de polígono** (MSAA en el rasterizador propio):
   lo más caro y lo último que se nota.

---
