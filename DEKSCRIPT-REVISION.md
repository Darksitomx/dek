# DekScript v3.1 → DekScript v1 — Revisión y fusión con el motor DEK

**Veredicto:** la propuesta se acepta como base. El sistema de sigilos (`# % ! ~ @ []`)
es bueno, original y consistente: cada símbolo tiene un trabajo y se ve de un
vistazo qué es cada línea. Diez de sus doce decisiones se quedan tal cual.
Dos hay que cambiar porque rompen el propio sistema, y hay cuatro huecos de
semántica que, si no se cierran ahora, se convierten en bugs imposibles de
depurar después.

El editor externo queda **aceptado**: es una app web aparte y el lenguaje le
da su interfaz (§D), no al revés.

---

## A. Lo que se acepta sin tocar

| Decisión | Por qué está bien |
|---|---|
| Sigilos por categoría (`#` declara, `%` datos, `!` eventos, `~` control, `@` metadatos) | Se lee la forma de un archivo sin leerlo. Es la mejor idea de la propuesta. |
| `%Params` separado de `%State` | No es cosmético: los params **se guardan en el nivel**, el estado **no**. Esa frontera es la que permite que el editor muestre un panel de propiedades sin entender el código. |
| `!Event` declarado aparte de `!On` | El evento es la interfaz pública del componente; el receptor es la implementación. Permite que el editor liste los eventos sin ejecutar nada. |
| `~When` / `~Otherwise` en vez de `if/else` | Coherente con el sigilo `~` y se lee como prosa. |
| `<-` para mutar, `=` para declarar | Ver §B.4: se queda, pero con la regla hecha cumplir por el compilador. |
| `:` para literales de símbolo (`:sin_llave`) | Barato de implementar (se internan en una tabla) y comparar símbolos es comparar enteros. |
| `::` para módulos (`audio::play`) | Sin conflicto con `:` porque es un token distinto en el lexer. |
| `?` para tipo opcional y `none` como valor | Mejor que `null`: obliga a escribir `!= none` y eso documenta el caso. |
| `@Editor(...)` sobre componentes y params | **Es el puente con el editor externo.** El `.dks` describe su propio panel de propiedades (§D). |
| `#Enum` / `#Struct` | Valen su coste. Los enums se compilan a enteros y los structs a bloques contiguos: cero coste en ejecución. |
| Unidades en literales (`0.8s`, `1.5s`) | El lexer las resuelve a número + unidad; evita el clásico "¿esto son segundos o milisegundos?". |

---

## B. Los doce cambios que propongo (y por qué)

### B.1 `[Emit: X()]` → `~Emit X()`

Es el único cambio que considero obligatorio.

1. **Rompe el sistema de sigilos.** `[]` está asignado a "colecciones" en §2.
   Si además significa "instrucción especial", el parser no puede decidir al
   ver un `[` al principio de una sentencia si empieza una colección o una
   emisión. Se resuelve con un hack (mirar la palabra siguiente) y los hacks
   del lexer son los que luego producen mensajes de error absurdos.
2. **La emisión de eventos es control de flujo**, no datos: es exactamente lo
   que el sigilo `~` ya significa en la propuesta (`~Pause`, `~Stop`,
   `~Return`). `~Emit` cae en la misma familia y se aprende una regla en vez
   de dos.
3. **Se escribe.** `[Emit: Abierta(actor)]` son 12 pulsaciones y dos viajes al
   teclado de símbolos en un móvil; `~Emit Abierta(actor)` son 8 y un solo
   sigilo, ya conocido.
4. `~Emit` es **una palabra**, así que el error del compilador puede ser
   concreto ("se esperaba `~Emit` o una asignación") en vez de "se esperaba
   `]`".

```dek
~Emit Bloqueada(actor, :sin_llave);
~Emit puerta_roja.Puerta.Abierta(actor);
~Emit Global.JugadorMurio(actor);
```

Los tres destinos (contexto, componente, global) se quedan igual: solo cambia
el prefijo.

### B.2 `#Function` dentro de `#Component` → `#Method` (o `#Fn` global)

En los ejemplos, `#Function` aparece **dentro** de un componente (§9, §10.2) y
también fuera (§5). Un mismo sigilo con dos ámbitos distintos obliga a
explicar "depende de dónde esté" — y en §10.2 hay un caso que no compila tal
cual: `verificar_completado()` y `completar()` se llaman sin prefijo desde
otra función del mismo componente, mientras que el resto de accesos usan
`self.` / `params.` / `state.`. Hay que decidir.

Propuesta: **dos declaraciones, cero ambigüedad**.

```dek
#Fn calcular_danio(base: Float, mult: Float) -> Float {   // global, sin estado
    ~Return base * mult;
}

#Component Salud {
    %State { vida: Float = 100.0; }
    #Method danio_recibido(cantidad: Float) -> Float {     // dentro del componente
        ~Return calcular_danio(cantidad, 1.5);
    }
}
```

Regla: dentro de un componente, `mifuncion()` resuelve a `#Method` del propio
componente y, si no existe, a `#Fn` global. Nunca hay que escribir
`self.` para llamar a un método propio. Y `self.` solo aparece cuando hay que
pasar el componente entero como valor.

### B.3 Cerrar `~Return` y `~Stop` (huecos de §12.7)

Hoy la propuesta permite `#Function iniciar(...)` **sin** tipo de retorno y a
la vez `~Return;` dentro de una función con `-> Float`. Eso es una bomba.
Reglas:

- `-> Tipo` es obligatorio si la función tiene algún `~Return valor`. Sin
  tipo de retorno solo se admite `~Return;`.
- `~Return` sin valor en una función con tipo es **error de compilación**
  (no un valor por defecto silencioso).
- `~Stop` es **solo válido dentro de un `!On`** (detiene el manejador
  actual). Dentro de un `#Method`/`#Fn` es error: se usa `~Return`.
- `~Break` y `~Continue` solo dentro de un bucle. Sin excepciones.

### B.4 `=` como sentencia es error (no `<-`)

La propuesta acierta separando declaración (`=`) de mutación (`<-`), pero si
el compilador acepta `vida = 0` como sentencia, nadie aprende la diferencia y
el primer bug es una variable que no cambia. Decisión: **`=` fuera de una
declaración es error de compilación**, con este mensaje:

```
error: nivel_1.dek:42:5  '=' solo declara. Para cambiar 'vida' usa '<-'
       vida = 0;
       ^
```

Es un `if` de 3 líneas en el parser y evita la clase de error más común en
lenguajes con dos operadores parecidos.

### B.5 Semántica de eventos: determinista o no existe (§4.4)

La propuesta deja esto "a la implementación". No puede: es lo que decide si
la puerta suena antes o después de abrirse, y es la diferencia entre un bug
reproducible y uno fantasma. Reglas cerradas:

1. **Emisión síncrona y en profundidad.** `~Emit X()` ejecuta **todos** los
   `!On X` antes de volver a la línea siguiente. Nada de colas diferidas: así
   el orden que lees es el orden que pasa.
2. **Orden de receptores = orden de declaración** en el archivo (y, si hay
   varios archivos, orden de importación). Determinista y explicable.
3. **Re-entrada acotada.** Si un manejador emite el mismo evento que lo
   disparó, se encola (FIFO) para después de terminar el actual, con un tope
   de 64 niveles; al pasarse: `error en ejecución: Emit anidado demasiado
   profundo (¿un evento que se emite a sí mismo?)` y el juego continúa, no se
   cuelga.
4. **Evento sin receptores = no pasa nada** (no es error).
5. **Un `!On` que lanza error** se detiene solo él, escribe una línea en el
   registro con el componente y el evento, y el frame continúa. El juego
   nunca muere por un script.

### B.6 `~Pause` y el planificador (el punto caro de §12.2)

`~Pause 0.8s` es la función más costosa de toda la propuesta: obliga a que
cada manejador de evento viva en **su propia pila suspendible** (corrutina).

Se acepta, pero con números y límites desde el principio:

- Hilos lógicos, **un solo hilo real**. `~Pause` suspende la corrutina y la
  apunta en una lista de "despertar en t+0.8"; no bloquea nada.
- Pila por corrutina: **64 valores** × 64 corrutinas = 16 KB. Si se agota:
  error claro, no corrupción.
- `~Pause` **no** se permite dentro de `%Params` (obvio) ni dentro de
  `~For`/`~While`: dentro de un bucle se usa un temporizador explícito
  (`~After 0.8s { ... }`), porque reanudar un bucle a medias es una fuente
  infinita de estados raros.
- Presupuesto: **1 ms por frame** para toda la VM. El motor ya usa 4,45 ms de
  render a 640×400; hay margen. Si un frame se pasa de 1 ms, el juego avisa
  en el HUD una vez y sigue (no se congela).
- Determinismo: `dt` fijo de simulación (90 Hz, como ahora), no el tiempo
  real. Y `random()` con semilla fija por nivel.

### B.7 `~For ... in` y mutación: hay que decir si es referencia

En §10.2:

```dek
~For objetivo in params.objetivos {
    objetivo.progreso <- objetivo.progreso + cantidad;
```

¿`objetivo` es el elemento del array (y el cambio se guarda) o una copia (y el
progreso no se guarda nunca)? **Este es el bug clásico de las misiones.**
Decisión: los **structs se iteran por referencia**; los números, textos y
bool por valor. Se documenta en una línea y el compilador **prohíbe** asignar
a la variable de bucle (`objetivo <- ...` es error; se mutan sus campos).

Además, `objetivo.index` no existe en `#Struct ObjetivoMision` (§10.1): el
compilador debe rechazar el campo desconocido y decir cuáles existen. Ese
mensaje es gratis si se hace bien el resolvedor, y ahorra horas.

### B.8 Genéricos: fuera en v1

`Dictionary<String, Entity>`, `ObjetivoMision[]`, `Item?`... Los genéricos
encarecen el compilador (inferencia + instanciación) y el motor no los
necesita para nada de lo que quieres hacer. v1 lleva **dos contenedores
concretos**:

```dek
%State {
    misiones: Lista;
    por_nombre: Diccionario;   // clave siempre texto
}
```

`Lista` = array dinámico de valores; `Diccionario` = tabla hash texto→valor.
Por dentro son 200 líneas en C. Los genéricos se añaden en v2 si de verdad
hacen falta, y para entonces el formato ya estará estable.

### B.9 3D: decir la verdad

El motor es **2.5D**: rejilla con niveles de suelo y techo (0..7), altura en
escalones de 0,30, y geometría por caras encima. No hay mallas arbitrarias ni
rotación libre. Por tanto:

| Propuesta | Realidad v10 | Cómo se escribe |
|---|---|---|
| `Transform.position: [x,y,z]` | x, y en el plano + altura en escalones | `pos <- [23.5, 10.5, 1.2]` (z en unidades, no escalones) |
| `Transform.rotation: [x,y,z]` | solo giro en el plano | `giro <- 1.57` |
| `Transform.scale` | los modelos ya aceptan escala uniforme | `escala <- 2.0` |
| `Physics.mass`, `apply_force` | no hay física de cuerpos | **fuera de v1** |
| `Physics.raycast` | no existe, pero es un DDA de ~25 líneas | `motor::rayo(x, y, dir, largo) -> Entidad?` |

Nada de esto impide lo que quieres: el 90 % de la lógica de un juego como
este (puertas, llaves, misiones, NPC, recompensas, disparos, zonas) no
necesita física de cuerpos.

### B.10 `%Params` debe ser serializable, y eso se comprueba

Regla dura: **todo tipo usado en `%Params` debe poder guardarse en el nivel**
(número, texto, bool, símbolo, struct de esos, lista de esos). Un param de
tipo `Entidad` o `Lista` de entidades es **error de compilación**: no se puede
guardar en un archivo ni el editor puede mostrarlo.

### B.11 `@Editor` gana dos campos y pierde el resto

Se acepta `category`, `display`, `icon`, `name`, `min`, `max`, `step`.
Se **rechazan en v1**: `visibility`, `control` y agrupación, porque el editor
externo puede deducirlos del tipo (un `Bool` es una casilla, un `Float` con
`min/max` es un deslizador). Menos campos = menos que mantener sincronizado.

### B.12 Nombres: DekScript sí, pero decidir el del motor

El lenguaje se llama **DekScript** (extensión `.dks`, compilado `.dksc`).
**Resuelto**: el motor se llama **DEK** y el lenguaje **DekScript** (extensión
`.dks`, compilado `.dksc`, paquete `.dekn`). Nombres y decisión cerrados.

---

## C. Gramática fusionada (resumen ejecutable)

```
programa     := (import | decl)*
decl         := component | object | fn | enum | struct | evento_global

component    := '@Editor' '(' args ')'? '#' 'Component' ID '{' cuerpo_comp '}'
cuerpo_comp  := ('%' 'Params' '{' campos '}')?
                ('%' 'State'  '{' campos '}')?
                ('%' 'Components' '{' instancias '}')?
                (evento | receptor | metodo)*
metodo       := '#' 'Method' ID '(' params? ')' ('->' tipo)? bloque
fn           := '#' 'Fn' ID '(' params? ')' ('->' tipo)? bloque
evento       := '!' 'Event' ID '(' params? ')'
receptor     := '!' 'On' ID '(' nombres? ')' bloque
object       := '#' 'Object' ID '{' ('%' 'Transform' '{' campos '}')? ('%' 'Components' '{' instancias '}')? '}'
enum         := '#' 'Enum' ID '{' ID (',' ID)* '}'
struct       := '#' 'Struct' ID '{' (ID ':' tipo ';')+ '}'

sentencia    := asignacion | '~' 'Emit' destino | '~' 'When' expr bloque
              | '~' 'Otherwise' bloque | '~' 'For' ID 'in' expr bloque
              | '~' 'While' expr bloque | '~' 'Pause' duracion
              | '~' 'After' duracion bloque | '~' 'Stop' | '~' 'Break'
              | '~' 'Continue' | '~' 'Return' expr? | llamada | bloque

asignacion   := camino '<-' expr ';'
tipo         := ('Float'|'Int'|'Bool'|'String'|'Symbol'|'Entidad'|ID) '?'?
                | ID ('[' ']')?
duracion     := NUM ('s'|'ms')
```

Palabras clave: **22**. Aceptan alias en español (`~Cuando`, `~SiNo`,
`~Mientras`, `~Para`, `~Emitir`, `~Esperar`) porque el lexer es una tabla y
duplicar entradas cuesta 22 líneas. En v1 el idioma por defecto es el inglés
de la propuesta, para no reescribir tus ejemplos.

---

## D. El contrato con el editor externo (la parte que une las dos piezas)

Ya está decidido y no hace falta inventar nada: **`%Params` + `@Editor` son la
interfaz del editor**. El compilador genera, además del bytecode, un
**manifiesto** que el editor consume sin necesitar el compilador:

```json
{
  "dek": "3.2",
  "componentes": [
    {
      "id": "Puerta",
      "editor": { "categoria": "Gameplay", "icono": "door", "nombre": "Puerta" },
      "params": [
        { "nombre": "llave",    "tipo": "Symbol", "defecto": "llave_roja" },
        { "nombre": "angulo",   "tipo": "Float",  "defecto": 90.0,
          "editor": { "nombre": "Ángulo", "min": 0, "max": 180, "step": 1 } },
        { "nombre": "velocidad","tipo": "Duracion","defecto": 0.8 }
      ],
      "eventos": [
        { "nombre": "IntentarAbrir", "params": ["Entidad", "Item?"] },
        { "nombre": "Abierta",       "params": ["Entidad"] }
      ],
      "estados": ["abierta"]
    }
  ]
}
```

Con eso el editor, sin compilar nada:

1. Pinta el **panel de propiedades** de cada componente, agrupado por
   `categoria`, con deslizadores donde hay `min/max` y casillas donde hay
   `Bool`.
2. Valida al vuelo que un objeto no tenga parámetros que no existen.
3. Ofrece **autocompletado de eventos** al enlazar objetos ("este objeto
   emite `Abierta`").
4. Sabe qué componentes se pueden poner en un objeto y con qué valores por
   defecto.

Y el editor **nunca escribe bytecode**: escribe `nivel.json` +
`objetos` con sus `%Components`. El compilador, en el móvil o en la web, une
`nivel.json` + `.dks` + `.dksc` en el paquete `.dekn` (zip), que es lo que el
juego abre.

```
   %Params + @Editor  ──(compilador)──►  manifiesto.json  ──►  PANEL DEL EDITOR
        ▲                                                             │
        │                                                     nivel.json (%Components
        └──────────── objeto configurado ◄────────────────────  con valores de params)
```

Esto es lo que hace que las dos apps encajen sin acoplarse: el editor depende
de un JSON pequeño y estable, no del lenguaje.

---

## E. Correspondencia con el motor de hoy (v8.1) — qué existe y qué cuesta

| DekScript | En el motor hoy | Trabajo |
|---|---|---|
| `Entidad` (handle) | `g_things[MAX_THINGS]` con `alive` | Añadir **generación** al índice → `Entidad` = `(idx<<8)\|gen`. Sin esto, un handle muerto "revive" al reutilizarse la ranura. ~30 líneas. |
| `%Transform` | `thing.x, y` + `piso_celda` | Envolver. Trivial. |
| `Renderer` | `nano_modelo_*` (pilar, tótem) | Exponer `motor::modelo("pilar")`. Ya existe. |
| `Physics.raycast` | no hay | DDA sobre la rejilla + prueba contra sprites. ~25 líneas. |
| `Engine.Input.was_pressed(:E)` | `nano_input_t` con `fire` | Añadir flanco (pressed/held). ~15 líneas. |
| `audio::play` | `nano_audio_play(SFX_*)`, 11 sonidos | Tabla nombre→id. Trivial. |
| `UI.Dialogue.open` / `ui::show_notification` | HUD de texto existe | Cola de mensajes con tiempo. ~60 líneas. |
| `Inventory.add_item` | llave + munición | Generalizar a `Lista` de símbolos. ~40 líneas. |
| `Stats.add_experience` | no hay | Contador + nivel. Trivial. |
| `Engine.Time.delta` | `dt` en `nano_tick` | Exponer. Trivial. |
| `Global.*` (eventos globales) | no hay | Espacio de nombres aparte. ~50 líneas. |
| Zonas (`JugadorEntrar`) | no hay | `!On ZonaEntrar` con rejilla de zonas. ~60 líneas. |
| `~Pause` | no hay planificador | Corrutinas + lista de despertares. **~350 líneas.** |
| `Entidad.Interactuar()` dirigido | no hay | Buscar componente en el destino y emitir. ~40 líneas. |

Total de motor nuevo para sostener el lenguaje: **~700 líneas de C**, más el
compilador y la VM (~2500 líneas). Es el orden de magnitud del motor entero
actual, así que va por fases (§F).

---

## F. Alcance: v1 del lenguaje (lo que se puede entregar de verdad)

**Dentro de v1** (lo que hace falta para el ejemplo de la puerta y el de
misiones, sin trampas):

`%Params` · `%State` · `#Component` · `#Object` · `!Event` · `!On` ·
`~Emit` (contexto y dirigido a componente) · `~When/~Otherwise` ·
`~For/~While` · `~Pause` · `~Stop/~Return/~Break/~Continue` · `#Method` ·
`#Fn` · `#Enum` · `#Struct` · `Lista` · `Diccionario` · `@Editor` (6 campos) ·
módulos `::` con 8 funciones del motor.

**Fuera de v1, con fecha (v2):**

`Global.*` · `~After` · escenas múltiples · guardado de partida ·
genéricos · herencia de componentes · red/multijugador (§12.8: **fuera del
alcance del motor**, no del lenguaje) · `#Function` como valor (funciones de
primera clase) · depurador paso a paso (v2, pero el bytecode se diseña para
permitirlo desde el día uno: mapa de líneas incluido).

---

## G. Lo que necesito que decidas (5)

1. **`~Emit` en lugar de `[Emit: ...]`** — ¿aceptas el cambio? (B.1, es el
   único que considero obligatorio).
2. **`#Method` dentro del componente y `#Fn` fuera** — ¿o prefieres que
   `#Function` sirva para ambos y el ámbito se deduzca? (B.2).
3. ~~Nombre del motor~~ — **cerrado por el usuario: DEK** + **DekScript**.
4. **Idioma de las palabras clave en v1**: inglés como en tu propuesta con
   alias en español, o español primero. (Recomiendo inglés + alias: tus
   ejemplos no se tocan.)
5. **Editor**: web primero (mi recomendación, y lo que dijiste) y el APK
   «DEK Studio» como envoltorio de la misma web después. ¿Confirmas?

## H. Siguiente entrega (si dices adelante)

**v10.0 — «el motor deja de tener el mapa dentro»**: núcleo separado de E/S,
nivel y texturas cargados de datos, malla por sectores de 16×16, `.dekn`
(zip con `nivel.json` + manifiesto) y el nivel actual reescrito como datos.
Es la base sin la cual ni el editor ni el lenguaje sirven, y se entrega como
APK como siempre. Después, en orden: compilador+VM (v10.1), editor con
preview WASM (v10.2), modo cartográfico (v10.3).

---

### Anexo — errores de la propuesta que conviene corregir en el texto

| Sitio | Problema | Corrección |
|---|---|---|
| §10.2 | `objetivo.index` no existe en `ObjetivoMision` | añadir `indice: Int` al struct o iterar con `~For i, objetivo in ...` |
| §10.2 | `#Function iniciar(...)` con `~Return;` sin tipo | declarar `-> Bool` o quitar el `~Return` |
| §9 | `resultado.entity` sin definir el tipo de retorno del raycast | `#Struct Impacto { hit: Bool; entidad: Entidad?; distancia: Float; }` |
| §5 | `calcular_danio` llamada sin `self.` desde un componente | cerrado por B.2 |
| §3.1 | `audio::play` y `self.Transform` mezclan módulo y referencia | correcto, pero hay que listar qué es módulo y qué es referencia en la API (§C del plan) |
| §4.4 | orden de receptores sin definir | cerrado por B.5 |
| §12.2 | `~Pause` sin planificador definido | cerrado por B.6 |
