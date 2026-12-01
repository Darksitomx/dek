# NANO-FPS v8.1 — huecos del mapa y pixelado

APK: `nano-fps-8.1.apk` (131 681 B, MD5 f7bf82fb51990f87697430258a4ba21c),
versionCode 9 / versionName 1.9, firmas v1+v2+v3 verificadas, arm64-v8a +
armeabi-v7a.

## 1. Los tres bugs que causaban lo que reportaste

**(a) La cámara iba 1,20 m por debajo del suelo.** `nano_set_player()` ponía
x, y, dirección, pero NO la altura: se quedaba en 0. En una terraza con tres
escalones el suelo está a 0,90 y los ojos a 1,48, así que media pantalla
salía negra y el mapa parecía roto o incompleto. Arreglado: la altura sale
del suelo de la celda.

**(b) Faltaba geometría en las contrahuellas de TECHO.** `nf_abierta()` solo
cerraba el escalón de suelo. En una zona con techos a distinta altura
(foso con techo alto, columnas) quedaban franjas negras grandes al mirar
arriba. Ahora se emiten las dos: contrahuella de suelo (vecino más bajo) y
de techo (vecino más alto), y el muro sube hasta el techo máximo de las dos
celdas.

**(c) Celdas donde el jugador no cabe.** Suelo nivel 3 (0,90) con techo
nivel 0 (1,55) deja 0,65 m libres y la cámara mide 1,48. La malla era
correcta (solo hay suelo y techo), así que se veía el borde del polígono y
"desaparecía" parte del mapa. Ahora esas celdas son intransitables
(`nano_altura_libre() < 1,10`).

## 2. Cómo se midió (no es opinión)

`nf_marca_huecos()` pinta en magenta todo pixel que ninguna cara tocó.
Barrido de 9408 frames (todas las celdas libres × 8 direcciones × 3
inclinaciones):

| | antes | después |
|---|---|---|
| media de píxeles sin pintar | 1627 px | **1 px** |
| peor frame | 144 138 px (56 %) | **47 px** |
| frames con >2000 px negros | 216 | **0** |

Puedes repetirlo: `./out/nano --huecos2 x y dir mirada` escribe `huecos.png`.

## 3. Texturas: ¿matemáticas o imagen?

Por dentro son lo mismo: bytes de intensidad que se convierten en índice de
rampa. Diferencia real:

- **Coste por frame: idéntico.** El bucle de píxeles no cambia.
- **Espacio en el APK:** matemáticas 0 B; 9 imágenes PNG de 128×128 ≈ 150 KB.
- **Autoría:** una imagen se pinta en un editor; una fórmula se escribe.

Recomendación: **híbrido**. Ladrillo, metal, rejilla y emblema → imagen.
Piedra, óxido y variación por celda → matemáticas (así ninguna pared se
repite y no ocupan un byte). El motor ya admite las dos vías: `nf_textura()`
devuelve un puntero a bytes, da igual quién los generó.

De paso: dos texturas procedurales eran basura de interferencias (la
"piedra" y el suelo, con hash cruzado). Reescritas con ruido de valor fBm
de 3 octavas. Ver `hoja-texturas.png`.

## 4. El pixelado: qué hacían los juegos antiguos

- Doom/Quake por software: un texel por píxel, sin filtro. El difuminado lo
  ponía el **monitor CRT**, no el motor.
- 1996-97 (VQuake, GLQuake): **filtrado bilineal + mipmaps** en el
  acelerador. Era gratis en el silicio de las tarjetas fijas.
- N64: bilineal de 3 muestras + mipmapping (de ahí "borroso"). PS1: sin
  filtro y sin división por Z (de ahí el *wobble*).

Implementado en v8.1:

1. **Bilineal** (`nf_texel_bilin`, enteros de 8 bits): +1,34 ms/frame.
2. **Mipmaps de 8 niveles** (43 KB, elegidos por triángulo según cuánto se
   encoge la textura): +0,16 ms. Quita los puntitos y las líneas cortadas
   del suelo en fuga.
3. **Escalado entero ×2/×3 exacto** en la capa GL, con proporción 8:5
   centrada (antes el quad se estiraba a 20:9 y deformaba). Tres dedos
   conmutan a suave.

Medido a 640×400: 2,75 ms sin filtro → **4,45 ms con todo** (225 fps
teóricos, ×3,7 de margen a 60 fps). 960×600 aún cabría (8,96 ms);
1280×800 se pasa (17,2 ms).

## 5. Lo que queda para que no se vea pixelado (por impacto)

1. **Más tonos por rampa**: hoy 32 escalones por material; a 640×400 es lo
   más visible que queda (bandas en paredes). Subir a 64 cuesta 1 byte por
   píxel.
2. **Dithering ordenado** al pasar de intensidad a índice: rompe las bandas
   sin gastar colores.
3. **Supersampling 1,5×** y bajar a 640×400: bordes limpios, 2,25× píxeles
   (~10 ms, aún cabe).
4. **MSAA en el rasterizador propio**: lo más caro y lo último que se nota.

Detalle completo, tablas y código: `MOTOR.md` §12.
