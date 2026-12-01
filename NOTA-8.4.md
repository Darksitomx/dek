# DEK 8.4 — motor y juego separados, y The Backrooms

Fecha: 26 de noviembre de 2026. Commit: `714a8f6` (sobre el 8.3 `cb2afd4`).

## Lo que pediste, y lo que hay

«Separemos el juego, el motor es otra cosa y el juego es solo una prueba de
la funcionalidad del motor» → hecho: el motor ya no sabe qué es una llave.

«Crea el juego de The Backrooms por cada cosa que haga falta o limitaciones,
lo resolverás y añadirás más funciones» → hecho: tres niveles jugables de
48×48, y para llegar ahí hubo que arreglar seis cosas del motor.

## 1. Separación motor ⇄ juego

El motor (`src/`) pinta, mueve, colisiona, ejecuta DekScript y **avisa**.
El juego (`games/`) decide qué significa cada aviso.

| Antes (en el motor)              | Ahora                                      |
|----------------------------------|--------------------------------------------|
| `g_tiene_llave`, `g_puerta_abierta` | disparadores genéricos del nivel        |
| «N bajas para abrir la puerta»    | `reglas->puede_abrir()` / `al_abrir()`     |
| «llegar a la salida pasa de nivel»| `reglas->al_llegar_salida()` → `dek_avanza_nivel()` |
| `GS_LEVELDONE` / `GS_WIN`         | el juego pide `dek_avanza_nivel()` o `dek_reinicia()` |
| icono de llave en el HUD          | `reglas->dibuja_hud()`                     |

Interfaz: `src/dek_reglas.h` (`dek_reglas_t`, `dek_reglas_engancha`,
`dek_avisa_nivel/tick/pickup/abrir/salida/...`).

Dos binarios, dos papeles:

```
make            → out/dek          motor puro: caja de arena (sin juego)
make juego      → out/dek-clasico  el juego de siempre, como prueba del motor
make backrooms  → out/dek-backrooms The Backrooms
make test       → pruebas del motor y del juego clásico
```

El enganche es por símbolo **débil**: si enlazas sin juego, el motor corre
igual y sus pruebas avisan «sin juego enlazado: caja de arena».

## 2. The Backrooms

`games/backrooms/reglas-backrooms.c` + `nivel-1..3.json` (48×48 cada uno).

- **Cordura**: baja sola, baja más al disparar y al andar; a cero, reinicio.
- **Pasos**: suenan cada 0,55 s al moverse (el motor solo dice «te mueves»).
- **Zumbido** de fluorescente al pegarse a una pared (`dek_pared_cerca`).
- **Linterna**: haz de niebla que se apaga a tirones cuando la cordura baja.
- **Salida**: no hay llave ni puerta; hay que encontrar la escalera.
  La salida se avisa **cada vez** que se entra, así que se puede reintentar.
- **Generador** `herramientas/gen-backrooms.py`: bloques de 8×8 (pasillo de 2,
  sala de 4×4 con un solo hueco o ninguno), bucles por construcción y
  **comprobación BFS** de que la salida es alcanzable. Si no lo es, el script
  falla en vez de escribir un nivel imposible.

Partida automática (bot que va al objetivo con BFS):

```
games/backrooms/nivel-1.json: 48x48, 1498 libres, 806 muro, salida alcanzable
bot: 27.0 s, pos (2.5,1.5), nivel 1
OK   encontro la salida y paso de nivel
```

## 3. Limitaciones del motor que hubo que resolver

1. **Mapa 24×24 → 48×48**. Al agrandarlo, `map_init` leía 48 filas de un
   array de 24: desbordamiento real (lo cazó AddressSanitizer). Ahora el
   nivel histórico ocupa la esquina y el resto es roca.
2. **Material por celda que se ignoraba**. `mat_pared`/`mat_piso` se
   cargaban y no se usaban al pintar: toda pared salía igual. Ahora cada
   celda tiene SU material y su rampa (`dek_ramp_material`), y el material
   del techo también existe (`mat_techo`).
3. **RLE ambiguo**. Los materiales son dígitos, así que `50` + `1` se leía
   como «501 copias de 1». Se admite separador: `50:1` (y sin él sigue
   funcionando el formato viejo).
4. **Suelo y techo negros**. El rasterizador descartaba toda cara con normal
   horizontal nula — que son justo suelo y techo. Además el techo se pintaba
   antes que las paredes y las tapaba. Nuevo orden: profundidad por columna
   → planos (suelo/techo) → paredes → modelos 3D.
5. **La salida solo se avisaba una vez**: si el juego decía «aún no», no
   había forma de reintentar. Ahora se rearma al alejarse.
6. **Objetos 3D invisibles**: el pilar y el tótem del nivel de pruebas
   estaban dentro de habitaciones cerradas. Movidos a pasillo.

## 4. Funciones nuevas del motor

```c
/* disparadores (lo que un juego monta) */
dek_pon_disparador / dek_disparador_mueve / dek_disparador_quita
dek_disparador_puerta / dek_disparador_tomado / dek_celda_pon

/* el juego manda */
dek_avanza_nivel / dek_reinicia / dek_hud_barra / dek_hud_texto

/* lo que el juego puede preguntar */
dek_velocidad_jugador / dek_pared_cerca / dek_cerca_salida
dek_luz_en / dek_mat_pared / dek_mat_piso / dek_mat_techo

/* linterna: niebla convertida en haz */
dek_linterna(1, 9.0);

/* reglas en DekScript, no solo en C */
ds_evento("AlRecoger", id);   /* el motor emite el evento del mundo */
```

## 5. Rendimiento

```
1.373 ms por frame (728 fps)   a 640x400, mapa 48x48, 256 000 px
presupuesto a 60 fps: 16.67 ms -> margen x12
```

Antes (24×24): 4,5 ms. Ahora menos porque el suelo/techo lo pinta una pasada
por filas en vez de triangulitos, y las paredes van por columna.

## 6. Qué falta (siguiente)

- **DEK Studio**: que exporte `mat_pared`/`mat_techo` y `spawn` como centro de
  celda; probar el `.dekn` en el teléfono.
- **Repo en GitHub**: el repo local está listo y con dos commits, pero el
  teléfono no tiene ni token ni clave SSH. Falta que pegues un PAT (scope
  `repo`) o generes `ssh-keygen` y subas la pública.
- Backrooms: un "algo" que te siga (el miedo necesita una presencia).
- 8.5: preview WASM del Studio.
