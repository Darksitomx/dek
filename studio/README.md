# DEK Studio (web)

Editor de niveles de **DEK**, el motor 3D por raycasting que corre en Android/Termux.
Es un solo fichero HTML: no compila, no tiene dependencias y no llama a ningún servidor.

    studio/
      dek-studio.html   el editor entero (HTML + CSS + JS en línea)
      vercel.json       configuración del despliegue estático

## Qué hace

- Pinta **paredes** con su material, **suelos** y **techos**, y eleva o hunde la altura del suelo celda a celda.
- Coloca **objetos** y **enemigos**, mueve el **spawn** y la **salida**.
- **Valida** el nivel antes de compilar: avisa si el spawn o la salida caen en una pared o si no hay camino entre ellos (el nivel sería imposible).
- **Compila** el `.json` con formato `dek-nivel/1`, que es exactamente lo que come el motor:

      ./out/dek --juega nivel.json

## Los colores no son inventados

La paleta del editor sale de `dek_palette()` del motor: 8 rampas × 32 tonos, los mismos
256 colores del juego. El color de cada material es el que verás en el teléfono.

## Formato

Los materiales son un dígito por celda y van comprimidos con RLE separado por `:` —
`896:1` son 896 celdas de material 1. El separador no es decorativo: sin él, `50:2`
se leería como `502`.

## En el teléfono

El editor está pensado también para Android en el navegador:

- La página mide su alto con `100dvh`, así que la barra de direcciones no deja
  el pie fuera de pantalla ni el mapa recortado.
- **Fila 1** marca y nombre del nivel; **fila 2** acciones con iconos, para que
  nada se salga del ancho de un móvil de 320 px.
- El panel de abajo trae las 12 herramientas en rejilla de 6 y la paleta de
  materiales en una tira que se desliza. Toca la pestaña activa y el panel se
  pliega: el mapa pasa a ocupar el 82 % de la pantalla.
- Un dedo pinta, dos dedos hacen **pinza** (zoom) y mueven la vista. Al girar
  el teléfono, la vista se recoloca sola.
- En apaisado el panel se va al lado derecho, que es lo que deja sitio al mapa.

## Atajos

| tecla | hace |
|---|---|
| `1`–`9` | elige material |
| `B` | borrar |
| `G` | rejilla |
| `A` | ver alturas de suelo |
| `Ctrl`+`S` | compilar el JSON |
| rueda / pinza | zoom |
| botón derecho / dos dedos | mover la vista |

## Desplegar

Cualquier servidor estático sirve. En Vercel, `studio/` como *root directory*
y sin paso de build.
