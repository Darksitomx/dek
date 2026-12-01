#!/usr/bin/env python3
"""
Genera un nivel de THE BACKROOMS en formato dek-nivel/1.

El mapa se construye por BLOQUES de 8x8 celdas:
  - pasillo horizontal de 2 de ancho arriba del bloque
  - pasillo vertical de 2 de ancho a la izquierda del bloque
  - una sala de 4x4 en el resto del bloque, cerrada por paredes y con UN
    solo hueco a un pasillo (o ninguno, y entonces es una sala ciega)
Los pasillos se cruzan entre bloques, asi que salen bucles por construccion.
No hay camino "correcto": se puede salir por muchos sitios y perderse por
muchos mas. Eso es el juego.

Al final se comprueba con un recorrido en anchura que la salida es
alcanzable desde el spawn; si no lo fuera, el script falla en vez de
escribir un nivel imposible.

Uso:  python3 herramientas/gen-backrooms.py games/backrooms/nivel-1.json [semilla]
"""
import json
import random
import sys
from collections import deque

W = H = 48
BLOQUE = 8


def genera(semilla):
    rnd = random.Random(semilla)
    m = [[1] * W for _ in range(H)]          # 1 = pared, 0 = libre

    def abre(x, y):
        if 0 <= x < W and 0 <= y < H:
            m[y][x] = 0

    # --- pasillos: dos celdas de ancho en cada borde de bloque
    for by in range(0, H, BLOQUE):
        for dy in range(2):
            for x in range(0, W):
                abre(x, by + dy)
    for bx in range(0, W, BLOQUE):
        for dx in range(2):
            for y in range(0, H):
                abre(bx + dx, y)

    # --- salas 4x4 dentro de cada bloque, con pared alrededor
    for by in range(0, H - BLOQUE + 1, BLOQUE):
        for bx in range(0, W - BLOQUE + 1, BLOQUE):
            x0, y0 = bx + 3, by + 3
            for y in range(y0, y0 + 4):
                for x in range(x0, x0 + 4):
                    abre(x, y)
            # un solo acceso: a veces al pasillo de arriba, a veces al de
            # la izquierda, a veces a ninguno (sala ciega, y a rezar)
            # el hueco va a una pared que da a un pasillo: arriba (y0-1) o
            # izquierda (x0-1). Los otros dos lados dan a otra sala o al
            # hueco no da a ningun sitio.
            dado = rnd.randint(0, 9)
            if dado < 5:
                abre(x0 + rnd.randint(0, 3), y0 - 1)      # arriba, al pasillo
            elif dado < 9:
                abre(x0 - 1, y0 + rnd.randint(0, 3))      # izquierda, al pasillo
            # dado == 9: sala ciega, y a rezar

    # --- borde exterior cerrado
    for x in range(W):
        m[0][x] = 1
        m[H - 1][x] = 1
    for y in range(H):
        m[y][0] = 1
        m[y][W - 1] = 1

    return m


def alcanzable(m, sx, sy, gx, gy):
    if m[sy][sx] or m[gy][gx]:
        return False
    visto = [[False] * W for _ in range(H)]
    cola = deque([(sx, sy)])
    visto[sy][sx] = True
    while cola:
        x, y = cola.popleft()
        if (x, y) == (gx, gy):
            return True
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, ny = x + dx, y + dy
            if 0 <= nx < W and 0 <= ny < H and not visto[ny][nx] and not m[ny][nx]:
                visto[ny][nx] = True
                cola.append((nx, ny))
    return False


def rle(cadena):
    """RLE que entiende el motor: numero ':' caracter (el separador es
    obligatorio porque los materiales son digitos: '50' + '1' = 501)."""
    salida, i = [], 0
    while i < len(cadena):
        c = cadena[i]
        n = 1
        while i + n < len(cadena) and cadena[i + n] == c:
            n += 1
        salida.append("%d:%s" % (n, c))
        i += n
    return "".join(salida)


def main():
    destino = sys.argv[1] if len(sys.argv) > 1 else "games/backrooms/nivel-1.json"
    semilla = int(sys.argv[2]) if len(sys.argv) > 2 else 11
    fase = int(sys.argv[3]) if len(sys.argv) > 3 else 1

    m = genera(semilla)

    # spawn y salida en pasillos, en esquinas opuestas
    # spawn en el pasillo horizontal de arriba (fila 1, ancho completo) y
    # salida en el pasillo vertical de la derecha (columna W-1). Antes el
    # spawn caia en la fila 2, que esta cerrada por las salas: el jugador
    # nacia dentro de una pared.
    sx, sy = 2, 1
    gx, gy = W - 2, H - 3
    m[sy][sx] = 0
    m[gy][gx] = 0

    if not alcanzable(m, sx, sy, gx, gy):
        sys.exit("ERROR: la salida no es alcanzable; cambia la semilla")

    muros = "".join("1" if m[y][x] else "0" for y in range(H) for x in range(W))
    total = W * H
    libres = muros.count("0")

    nivel = {
        "formato": "dek-nivel/1",
        "nombre": "the-backrooms-n%d" % fase,
        "ancho": W, "alto": H, "celda": 1.0,
        "cielo": "amarillo",
        "muros": muros,
        "piso": rle("2" * total),
        "techo": rle("3" * total),
        "mat_piso": rle("2" * total),      # moqueta humeda
        "mat_pared": rle(muros),           # pared amarilla de oficina
        "mat_techo": rle("3" * total),     # placas de techo
        "spawn": [sx + 0.5, sy + 0.5, 0.0],   # CENTRO de la celda, no su esquina
        "meta": 0,
        "salida": [gx + 0.5, gy + 0.5],
        "llave": [-1, -1],
        "puerta": [-1, -1],
        "enemigos": [],
        "objetos": [],
    }
    with open(destino, "w") as f:
        json.dump(nivel, f)
    print("%s: %dx%d, %d libres, %d muro, salida alcanzable"
          % (destino, W, H, libres, total - libres))


main()
