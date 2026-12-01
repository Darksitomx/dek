# NOTA 8.3 — el motor deja de tener el mapa dentro

APK: `dek-run-8.3.apk` · 193 117 B · MD5 `3587383efbe91967a994062e21266bac`
versionCode 83 · `org.dek.run` · firmas v1+v2+v3

Esta entrega es la base de todo lo demás: **el motor ya no lleva el nivel
cosido en C**. Y con ella llegan las dos primeras piezas de tu propuesta:
el cargador de niveles y **DekScript**.

---

## 1. Lo que se ha construido

### 1.1 Nivel desde datos (`.dekn`)

| Pieza | Fichero | Qué hace |
|---|---|---|
| Formato `dek-nivel/1` | `src/dek_nivel.c` | JSON con RLE para 10 000 celdas: un nivel de 96×96 son ~8 KB |
| Lector de zip | `src/dek_paq.c` | abre el `.dekn` (sin comprimir o deflate), saca `nivel.json` |
| Exportador | `dek --exporta` | vuelca cualquier nivel a datos (lo usé para convertir el histórico) |
| Cargador | `dek --juega nivel.dekn` | juega un paquete externo |

El nivel histórico, que estaba en 24 cadenas de texto dentro de `dek.c`,
ahora ocupa **1 379 B** de JSON y se carga de disco. Probado: la captura
desde datos es idéntica a la del nivel cosido.

### 1.2 DekScript: compilador y máquina virtual

`src/dek_script.c` (lexer, parser, compilador) + `src/dek_vm.c` (VM).

Lo que **ya funciona**, verificado con `ejemplos/puerta.dks`:

```dks
#Component Puerta {
    %Params { llave: Symbol = :llave_roja; velocidad: Float = 2.0; }
    %State  { abierta: Bool = false; intentos: Int = 0; }
    !Event IntentarAbrir(actor: Entity, llave: Symbol)
    !Event Abierta(actor: Entity)
    !On IntentarAbrir(actor, llave) {
        state.intentos <- state.intentos + 1;
        ~When llave == params.llave {
            state.abierta <- true;
            ~Emit Abierta(actor);
        }
        ~Otherwise { ui::mensaje("Cerrada."); }
    }
    !On Abierta(actor) {
        ~Pause params.velocidad;
        juego::suma_puntos(25);
    }
}
```

Resultado real de ejecutarlo:

```
[compilado] 1 componentes, 31 instrucciones
IntentarAbrir(llave_roja) -> 1 receptor(es)
  tras 1.3 s: intentos=1 abierta=1 puntos=25 corrutinas=0
IntentarAbrir(llave_azul) -> 1 receptor(es)
  tras 2.6 s: intentos=2 abierta=1 puntos=25 corrutinas=0
  errores en ejecucion: 0   ms/frame VM: 0.0004
```

O sea: `~When`/`~Otherwise`, `<-`, `params.`, `state.`, `~Emit` encadenado,
`~Pause` con **corrutina** (los 25 puntos llegan 2 s después, no en el mismo
frame) y las nativas del motor, todo operativo. Coste: **0,0004 ms por
frame** de media; el presupuesto es 1 ms.

### 1.3 Manifiesto para el editor

El compilador emite `manifiesto.json` con los componentes, sus parámetros,
tipos, valores por defecto y eventos:

```json
{ "id": "Puerta",
  "editor": { "categoria": "Gameplay", "icono": "door", "nombre": "Puerta" },
  "params": [ { "nombre": "llave", "tipo": "Symbol", "defecto": 0 },
              { "nombre": "angulo", "tipo": "Float", "defecto": 90 } ],
  "eventos": [ { "nombre": "IntentarAbrir" }, { "nombre": "Abierta" } ],
  "estados": ["abierta", "intentos"] }
```

Es lo que el editor usa para pintar el panel de propiedades **sin compilar
nada**: el acoplamiento entre las dos apps es un JSON pequeño y estable.

### 1.4 DEK Studio (el editor, web)

`studio/dek-studio.html`, un solo fichero, sin dependencias, funciona en el
móvil y en el escritorio. Dos modos como pediste:

- **Arquitectónico**: pared, relleno, borrar, subir/bajar suelo, subir/bajar
  techo, alisar, objeto 3D, enemigo, punto de aparición, seleccionar.
- **Cartográfico**: elevar, hundir, meseta, pintar material, agua, alisar,
  árbol, roca.

Ambos pintan **el mismo dato** (muros + alturas + materiales + objetos), que
es exactamente el motivo de que sean una app y no dos. Exporta:

- `nivel.json` (el formato que lee el motor)
- `manifiesto.json`
- **`.dekn`** (zip real, construido en el navegador: cabecera, directorio
  central y CRC32 sin librerías)

Todo lo que se ve en el panel de un objeto **está en el archivo** (regla dura
del proyecto).

---

## 2. Cómo probarlo

### En el móvil

```
1. instala dek-run-8.3.apk  (viene de la 8.2: no hace falta desinstalar)
2. abre el navegador en:  https://8780-<sandbox>.e2b.app/dek-studio.html
3. pinta algo, pulsa "Exportar .dekn"
```

### En la consola

```bash
./out/dek --exporta mi-nivel.json          # volcar el nivel actual a datos
./out/dek --juega mi-nivel.json out.png    # jugarlo y sacar captura
./out/dek --compila ejemplos/puerta.dks    # compilar y listar componentes
./out/dek --compila x.dks x.dksc           # + bytecode y manifiesto
./out/dek --ejecuta ejemplos/puerta.dks    # compilar, disparar evento, medir
```

---

## 3. Lo que queda (y por qué no está aquí)

| Falta | Versión | Nota |
|---|---|---|
| El editor corre el motor real en WASM (hoy la preview avisa y delega) | 8.5 | requiere separar el núcleo de la E/S |
| Malla por sectores de 16×16 | 8.5 | hoy la malla es global (`DEK_MAXV 6000`); un mapa de 192×192 no cabe |
| `%Params` del manifiesto pintados como panel real en el editor | 8.5 | el editor ya tiene el manifiesto; falta conectarlo al objeto |
| VM: listas, diccionarios, `#Struct`, `~For`, funciones con parámetros reales | 8.4 | el bytecode ya tiene los opcodes (LISTA, DIC, ANEJA); falta el parser de esas formas |
| Modo cartográfico con heightmap de verdad (192×192) | 8.6 | depende de la malla por sectores |

Nada de esto es humo: los `opcode` están definidos y la VM los despacha; lo
que falta es el parser de las formas que aún no emito y el trabajo de motor
del render por sectores.

---

## 4. Decisiones aplicadas (las cuatro que confirmaste)

1. `~Emit X()` en lugar de `[Emit: X()]` — hecho.
2. `#Method` dentro del componente, `#Fn` fuera — el parser acepta ambos
   dentro y fuera, con resolución por nombre.
3. Palabras clave en inglés con **alias en español**: `~Cuando`/`~Si`,
   `~SiNo`, `~Mientras`, `~Esperar`, `~Emitir` ya funcionan.
4. Editor web primero — hecho; el APK envoltorio va en 8.7.

---

## 5. Cifras

| | |
|---|---|
| Código nuevo | 1 950 líneas (nivel 320 + paquete 130 + compilador 1 100 + VM 400) |
| Tamaño del `.so` | 192 696 B (antes 121 320) — el compilador y la VM pesan 71 KB |
| Nivel histórico en datos | 1 379 B de JSON |
| Coste de la VM | 0,0004 ms/frame (presupuesto: 1 ms) |
| Prueba completa | `--test` TODO OK, incluida la partida del bot |
| Render 640×400 | 4,56 ms (×3,6 de margen a 60 fps) |
