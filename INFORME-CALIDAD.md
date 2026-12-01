# Informe de calidad de imagen (v5 → v7)

Qué se cambió para que el juego deje de verse pixelado, con las medidas que
justifican cada decisión. Fechas: 27–28 de noviembre de 2026.

---

## El diagnóstico, en una línea

El pixelado tenía **dos causas independientes**: poca resolución interna
(320×200) y —la de fondo— un escalado que se hacía sobre **índices de paleta**,
donde el suavizado es matemáticamente imposible.

---

## Cambio 1 (v5): resolución interna 320×200 → 480×300

El framebuffer es el que manda: el teléfono estira lo que le des. A 320×200 en
un panel de 1080×2400 cada píxel del juego ocupa **3,4 píxeles reales**.

| Framebuffer | ms/frame (render) |
|---|---|
| 320×200 | 1,12 |
| 400×250 | 1,94 |
| **480×300** | **2,07** |
| 640×400 | 3,68 |

**Por qué compensa tanto**: cuadruplicar los píxeles solo sube el coste un
60 %. El trabajo no escala con los píxeles sino con **las celdas que caen en el
cono de visión**, y esas son las mismas a cualquier resolución. Con 16,67 ms de
presupuesto a 60 fps, a 480×300 sobran 14 ms.

---

## Cambio 2 (v5): texturas 64×64 → 128×128

Las texturas son **procedurales** (`tex_init()`), así que no hay ficheros que
redibujar. Los patrones usan periodos derivados del tamaño:

```c
const int T4 = NANO_TEX_W / 4;   /* 16 con 64 px, 32 con 128 px */
const int T2 = NANO_TEX_W / 2;
```

Al doblar el lado sale **detalle fino nuevo** (vetas en el ladrillo, grano extra
en la losa, remaches más pequeños, luces del techo circulares de verdad), no la
misma textura repetida más veces.

Coste: **+0,55 ms/frame** (2,07 → 2,62).

---

## Cambio 3 (v5): HUD y arma escalables

El HUD estaba en píxeles literales (panel de 16 px, fuente 3×5 de 1 px por
punto). Al subir la resolución se quedaba **diminuto** — y así salió en la
primera prueba: fuente de 3 px de alto en una pantalla de 300.

Ahora todo se diseña en una rejilla fija y se estira:

```c
#define NANO_HUD_W 320
#define NANO_HUD_H 200
#define HUD_X(v) ((v) * NANO_W / NANO_HUD_W)
#define HUD_Y(v) ((v) * NANO_H / NANO_HUD_H)
```

Cada punto de la fuente y cada píxel del arma se escriben como un bloque del
tamaño de la celda escalada (`poner_esc`). El HUD mantiene proporciones a
cualquier resolución.

---

## Cambio 4 (v6): luz por vértice

Antes el sombreado era **un tono plano por cara**: el suelo entero de una celda
tenía el mismo brillo. Ahora el factor de atenuación se calcula en cada vértice
y se interpola en el triángulo, con un foco en el jugador:

```c
d    = √(vista² + w0² + 0.35·h0²)
f_at = 1 / (1 + 0.030·d²)
luzv = luz_cara·(0.30 + 0.70·f_at) + 0.22·f_at
```

Efecto visible: el suelo se oscurece hacia el fondo, las paredes se apagan en
los extremos, las salas grandes dejan de verse planas.

Coste: 4 raíces por cara, **~0,2 ms**. Es la mejora que más se nota por ms
invertido de todas las de este informe.

---

## Cambio 5 (v7): el camino de color, de índices a RGB

**Este era el problema de fondo.** El motor pinta con índices de paleta (1 byte
por píxel, 8 rampas × 32 tonos). La capa Android subía esos bytes como textura
`GL_LUMINANCE` y el shader hacía el cambio a color:

```glsl
float i = texture2D(u_idx, v_uv).r;              // esto es un ÍNDICE
gl_FragColor = texture2D(u_pal, vec2(i, 0.5));   // índice -> color
```

- Con `GL_NEAREST` → bloques duros, sin suavizado.
- Con `GL_LINEAR` → **peor**: se interpolarían índices. El 20 y el 30 dan 25,
  que es un color de otra rampa. Saldrían tonos que no existen.

No es un descuido de configuración: **el filtrado es incompatible con el render
indexado**. Mientras el escalado se haga en espacio de índices, no hay
suavizado posible.

### Lo que se hizo

Convertir a RGB **en la CPU** y subir una textura de color real:

```c
/* nano.c */
const unsigned char *nano_frame_rgb(void)   /* tabla de 256 colores */
```

```c
/* android: una sola textura, GL_RGB, GL_LINEAR */
glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, NANO_W, NANO_H,
                GL_RGB, GL_UNSIGNED_BYTE, nano_frame_rgb());
```

```glsl
gl_FragColor = texture2D(u_tex, v_uv);   // colores reales: LINEAR es correcto
```

**Coste**: 480×300×3 = 432 KB por frame → 26 MB/s a 60 fps. Irrelevante para una
GPU móvil, y se ahorra una textura y una búsqueda en el shader (de dos
`texture2D` por píxel a una).

**Ganancia**: la GPU interpola colores al escalar de 480×300 a la pantalla. Los
bloques desaparecen; quedan bordes suaves.

### Lo que este cambio NO hace

No añade información. El motor sigue pensando en 480×300: se eliminan los
bloques, no la falta de detalle. Para detalle de verdad hay que subir
`NANO_W`/`NANO_H`.

---

## Cambio 6 (v8): resolución 640×400 y modelos 3D

**Resolución**: 480×300 → **640×400**. El render pasa de 2,1 a 3,7–4,7 ms y el
margen sigue siendo ×4,6 sobre 60 fps. A 800×500 serían 6,5 ms (×2,5 de
margen); se puede subir con `-DNANO_W=800 -DNANO_H=500`.

**Modelos 3D**: el rasterizador ya no distingue entre una pared del mapa y un
triángulo de un objeto. Se añadió una API de mallas sueltas
(`nano_modelo_nuevo/vertice/cara/dibuja`) y dos modelos en juego: un **pilar de
12 caras** (50 vértices, 60 caras) y un **tótem que gira** (24 vértices, 18
caras). Comparten z-buffer, luz y niebla con el mundo.

Coste medido de los 4 objetos (unos 200 triángulos): **0,0–0,3 ms**, menos del
10 % del frame. El detalle completo está en `MOTOR.md` §11.

## Rendimiento acumulado

| Versión | ms/frame | Notas |
|---|---|---|
| v4 (320×200, tex 64, luz por cara) | 0,95–1,40 | referencia |
| v5 (480×300, tex 128) | 2,07–2,62 | 2,25× píxeles, 4× texels |
| v6 (+ luz por vértice) | 1,8–2,6 | según la escena |
| v7 (+ camino RGB) | 1,9–2,6 | igual, con una textura menos |
| **v8 (640×400 + modelos 3D)** | **3,0–3,6** | 1,8× píxeles más y objetos 3D |

Margen a 60 fps con 640×400 y objetos 3D: **×4,6–5,5**.

---

## Reparto del tiempo por frame (480×300)

| Etapa | ms aprox. |
|---|---|
| Recorrer celdas, proyectar y recortar caras | 0,5 |
| Rellenar triángulos (scanline + z-buffer + textura) | 1,2 |
| Sprites, arma y HUD | 0,15 |
| Índice → RGB | 0,15 |

El relleno manda: **el coste va con los píxeles cubiertos**. Por eso subir la
resolución es la palanca cara, y bajar el número de caras dibujadas (descarte)
es la barata.

---

## Lo que queda por hacer, por orden de impacto

1. ~~Subir la resolución interna~~ **Hecho: 640×400.** El siguiente escalón,
   800×500, cuesta 6,5 ms y aún deja margen ×2,5.
2. **Salir de la paleta de 32 tonos**: con RGB directo en el render se pueden
   hacer degradados finos y *dithering* ordenado en vez de 32 escalones.
3. **Supersampling 1,5×** y bajar a la resolución nativa: bordes limpios sin
   tocar la lógica. Cuesta 2,25× píxeles.
4. **Filtrado bilineal de las texturas dentro del rasterizador** (hoy es punto
   a punto): ~15 % más de tiempo, quita el "aliasing" de las texturas en el
   suelo a lo lejos.
5. **Antialiasing de bordes de polígono** (MSAA propio): lo más caro y lo que
   menos se nota ya con el escalado suave.

---

## Cómo verificar todo esto tú mismo

```sh
cd fuente
make
./out/nano --bench                       # ms/frame
./out/nano --enemigo                     # captura con enemigo
./out/nano --mira 0.35 arriba.png        # mirada inclinada
./out/nano --test                        # que la lógica siga bien
```

Para comparar resoluciones:

```sh
make clean && make CFLAGS_EXTRA="-DNANO_W=640 -DNANO_H=400"
./out/nano --bench
```
