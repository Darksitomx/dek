# DEK 8.4 — motor y juego separados, y The Backrooms

Fecha: 26 de noviembre de 2026. Commits: `714a8f6` y `58c3691` + `493868f` (8.4.1), sobre el 8.3 `cb2afd4`.
Repo: https://github.com/Darksitomx/dek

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


## 7. 8.4.1 — el fallo que solo se veía con niveles pequeños

Al probar el Studio contra el motor salió que un nivel de 24×24 se veía con
los materiales cambiados: moqueta en el techo, placas en el suelo.

**Causa**: el cargador volcaba muros, alturas y materiales **en lineal** sobre
el mapa de 48×48. Un nivel de 24 columnas metía su fila 2 dentro de la fila 1
del motor, la 3 en la 1 y media… total, cada celda acababa con el material de
otra. Con los niveles de 48×48 de Backrooms no se notaba (48 = 48, el lineal
coincide).

**Arreglo** (`src/dek_nivel.c`): prescan de `ancho`/`alto`, los muros se
colocan fila a fila con el ancho del nivel y las cinco tablas de celdas pasan
por `vuelca_filas()`.

De paso, dos cosas más que aparecieron:

- **El motor se inventaba llave y puerta**. `g_nivel_puerta_c/f` salían sin
  inicializar, así que un nivel sin puerta dejaba un disparador fantasma en la
  celda (0,0) y el objetivo del juego apuntaba a la nada. Ahora `-1` = no hay.
- **`dek_nivel_olvida()`**: tras cargar un nivel de datos, el motor no volvía
  nunca al nivel histórico de pruebas. Se notaba solo en el teléfono
  (`./out/dek-clasico --test` fallaba con «no consiguió la llave»).

**Test nuevo** `test_anchos()`: genera niveles de 24 y 32 con bandas de
material y comprueba las 1 600 celdas, una a una. Verificado que **falla**
(528 celdas mal) si se quita el arreglo.

## 8. Studio

- Exporta e importa `mat_techo` (antes el techo se perdía al guardar).
- La herramienta «techo» pinta el material del **techo**, no el de la pared.
- El mapa 2D pinta el suelo con su color real; «alturas» usa suelo y techo.
- Su RLE ya usa el separador `:` — **antes exportaba niveles que el motor
  leía mal**, porque `50`+`1` se interpretaba como 501 copias.
- Cadena verificada: exportar desde el Studio → `./out/dek --nivel-datos` →
  captura correcta.

## 9. Estado del repo

```
Darksitomx/dek  (master)
 493868f  dek_nivel_olvida(): el motor puede volver al nivel historico
 58c3691  8.4.1: los niveles de cualquier ancho se cargan en su fila
 4d0d8bb  repo limpio: fuera binarios, capturas sueltas y APKs historicas
 d3f27c4  DEK 8.4: nota de la version y capturas
 714a8f6  DEK 8.4: motor y juego separados, mapa 48x48, materiales reales...
 cb2afd4  DEK 8.3: motor con niveles desde datos, DekScript (compilador + VM)
```

El teléfono (`~/dek`) está en `origin/master` y compila los tres binarios con
`gcc` de Termux; `--test` en verde en los dos binarios con pruebas.


## 10. La interfaz ya no es del motor (8.4.2)

Tenías razón: en las capturas de The Backrooms salía la barra de estado de
Doom — salud, munición, bajas, posición, el arma en primera persona y el
panel oscuro. Eso estaba **cableado en el motor** (`draw_hud()` y
`draw_weapon()` dentro de `dek.c`), así que cualquier juego lo heredaba.

Un motor no tiene interfaz: tiene **pinceles**.

### El motor ahora ofrece

```c
void dek_rect (int x, int y, int w, int h, unsigned char color);
void dek_panel(int y0, int alto, unsigned char fondo);
void dek_barra(int x, int y, int w, int h, double frac, uchar relleno, uchar fondo);
int  dek_texto(int x, int y, const char *txt, unsigned char color, int esc);

void dek_mira(int activa);   /* solo si el juego la quiere */
int  dek_fogonazo(void);     /* frames de fogonazo del disparo */
double dek_salud(void), dek_municion(void);
int  dek_golpe(void);        /* acabas de dar a algo */
```

Las coordenadas van en la **rejilla de diseño 320×200** (`DEK_HUD_W/H`) y el
motor las escala a la resolución real: el juego escribe en unidades fijas y
no le importa si el teléfono es de 640×400 o 1280×800.

El motor solo se queda con lo que es suyo: **sus mensajes** (errores y
avisos, arriba y centrado), el destello de daño y el velo de fin de partida.
`out/dek` — el motor sin juego — sale **sin una sola marca de interfaz**.

### Y lo que el motor ya NO tiene

- `draw_hud()` con salud, munición, bajas, posición y fps → al juego.
- `draw_weapon()` (65 líneas de arma en primera persona) → `games/reglas-clasico.c`.
- `dek_hud_barra()` y `dek_hud_texto()`: eran atajos que ya solo usaban los
  juegos; ahora usan los pinceles, que es lo que hacían falta de verdad.

### La fuente

Solo existían los 10 dígitos, así que `dek_rotulo("CORDURA")` **no dibujaba
nada**: los rótulos de los juegos salían en blanco desde el principio. Ahora
la fuente tiene 50 glifos (A-Z, 0-9, `. , : - / ! ? + % ( ) ' #`), en 15 bits
cada uno, con la misma estructura de antes.

### Pruebas

`test_nivel()` y `test_juego()` son del juego **clásico** (llave, puerta,
meta): ahora solo se ejecutan en `out/dek-clasico`. Para The Backrooms hay
`test_backrooms()`: carga su nivel, suelta al bot y comprueba que **recorre
el nivel y pasa al siguiente** en 27 s. Además, `test_anchos()` se aísla del
juego enganchado (`dek_reglas_engancha(NULL)`), porque `dek_init()` avisa al
juego y The Backrooms recarga su nivel en ese aviso.

```
out/dek             --test  → TODO OK     (motor: colisión, imagen, anchos)
out/dek-clasico     --test  → TODO OK     (clásico: llave, puerta, nivel)
out/dek-backrooms   --test  → TODO OK     (Backrooms: recorrido hasta la salida)
```


## 11. La APK 8.5: programar, ver el mapa y compilar en el teléfono

`android/dek-run-8.5.apk` — 213 597 B, firmada, arm64-v8a + armeabi-v7a.

Al abrirla sale un **MENU** con seis botones:

```
JUGAR CLASICO      |  NIVEL BACKROOMS
JUGAR BACKROOMS    |  COMPILAR NIVEL
EDITOR DE NIVELES  |  SALIR
```

### El editor

El mundo se ve **en 3D** (es el motor, así que ya se ve cómo queda) y abajo
hay dos filas de botones:

```
PARED BORRA SUELO TECHO MAT P MAT T SPAWN SALIDA OBJ COMP
[1][2][3][4][5][6][7][8][9]   <- paleta: el color REAL de cada material
```

- Se pinta **lo que miras**: `dek_celda_mirada()` lanza el rayo de la vista
  y devuelve la celda de la pared. Giras con el dedo y tocas.
- Cada celda guarda **su** material de pared, suelo y techo por separado.
- SPAWN y SALIDA se ponen donde miras.
- **COMP** (compilar) escribe `nivel-editado.json` en el directorio privado
  de la app, con el mismo formato que come el motor.

### Lo que hubo que añadir al motor (y por qué es del motor)

```c
int  dek_mapa_ancho(void);  int dek_mapa_alto(void);
void dek_material_pared_pon(int cx, int cy, int m);   /* y piso/techo */
void dek_altura_suelo_pon(int cx, int cy, int z);     /* y techo */
void dek_spawn_pon(x, y, dir);   void dek_salida_pon(x, y);
int  dek_celda_mirada(int *cx, int *cy);   /* que celda apuntas */
int  dek_nivel_exporta(const char *ruta);  /* compilar */
void dek_capa_ui(void);   /* capa superior; la define la app, no el motor */
```

Las pantallas (menú y editor) viven en `android/ui_dek.c` y están dibujadas
con los pinceles del motor: `dek_rect`, `dek_texto`, `dek_panel` y
`dek_color(rampa, tono)`. **El motor no sabe que existe un menú.**

### El exportador estaba roto

`dek_nivel_exporta()` no escribía `mat_piso`, `mat_pared` ni `mat_techo`, y
su RLE iba **sin el separador `:`** (el fallo del 8.4.1 otra vez, pero al
escribir). Compilar un nivel habría producido un fichero que el motor lee
mal. Ahora escribe los materiales, los objetos y los enemigos reales, y hay
un test de **ida y vuelta**: cargar → exportar → cargar sin perder una celda
de las 2 304.

### El juego clásico ya no rompe niveles ajenos

`reglas-clasico.c` ponía su puerta y su llave en celdas fijas (13,22 y
20.5,2.5) **aunque el nivel viniera de datos**: un mapa hecho en el editor
acababa con una pared de puerta en mitad del salón. Ahora solo lo hace si
`dek_nivel_es_historico()` — el nivel cosido en el motor.

### Prueba de extremo a extremo

```
pintar un cuarto de 8x8 con pared roja, moqueta, placas y un escalon
compilar      -> nivel-editado.json
cargarlo      -> materiales 8/2/3 y el escalon, en su celda
darle al juego-> el jugador nace en el spawn del editor
OK   editor -> compilar -> cargar
```

### Cómo instalarla

Copia `android/dek-run-8.5.apk` al teléfono y tócalo (o `adb install -r`).
Desde Termux no se puede: SELinux no deja que `pm install` lea ficheros del
almacenamiento de la app (`avc: denied`). El APK ya está también en
`~/dek-run-8.5.apk` y en `~/Download/` del teléfono.

## 12. El Studio en la web (8.6)

El editor de niveles ya no vive solo en el teléfono: `studio/dek-studio.html` es
el mismo editor, en un solo fichero, sin build y sin servidor. Se pinta el mapa
con los **colores reales del motor** (la paleta de 8 rampas × 32 tonos sale de
`dek_palette()`, no de una inventada), se elevan suelos, se colocan objetos y
enemigos, y al compilar sale el `.json` `dek-nivel/1` que come `dek --juega`.

Antes de publicarlo se cerró el viaje completo de ida y vuelta: Studio → `.json`
→ `dek_nivel_carga()` → `dek_nivel_exporta()` y comparación celda a celda. Salió
que el cargador tenía dos agujeros que llevaban ahí desde el principio:

- un array vacío (`"enemigos": []`) **abortaba la lectura** y se perdía el resto
  del nivel en silencio, objetos incluidos;
- el exportador escribía siempre 48×48 aunque el nivel fuera de 32×28, así que
  el nivel volvía convertido en otro distinto.

Los dos están arreglados: `g_nivel_ancho`/`g_nivel_alto` guardan las medidas
reales, `dek_mapa_ancho()`/`dek_mapa_alto()` las devuelven, la exportación
recorta fila a fila y lo que queda fuera del nivel declarado es roca.

Desplegado en Vercel como proyecto `dek-studio` (root `studio/`, sin build),
conectado al repo: cada push a `master` publica.

## 13. Acceso de otros agentes al repo

El repo admite **deploy keys** de escritura para que otro agente de IA (o una
máquina sin cuenta de GitHub) pueda clonar y subir sin usar la cuenta de nadie.
Una deploy key es una llave SSH del repo, no de la persona: se revoca sola, no
da acceso a ningún otro proyecto y no caduca.

Cómo se usa desde fuera:

    git clone git@github.com:Darksitomx/dek.git
    # con la llave privada que se entrega aparte, nunca en este repo

    GIT_SSH_COMMAND="ssh -i ~/.ssh/id_ed25519 -o IdentitiesOnly=yes" \
      git clone git@github.com:Darksitomx/dek.git

Para revocarla: **Settings → Deploy keys → Delete**. Al instante, sin afectar a
los demás accesos.

Lo que **no** va aquí: tokens, llaves privadas ni contraseñas. Este repo es
público; lo que se comparte de acceso va por canal privado y se revoca cuando
termine el trabajo.
