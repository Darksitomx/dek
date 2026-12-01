# Motor NANO-FPS — documentación

Todo sobre el motor, desde cómo se dibuja un píxel hasta cómo se instala el
APK. Esta carpeta es una copia autónoma de lo que necesitas para entenderlo,
compilarlo y seguir con él.

**Versión actual: v7** (`versionCode 7`, `versionName 1.7`) · MD5 del APK
`8c582eed3f658c81a55d05dd5f3f9262` (123 489 B)

---

## Lee esto primero (2 minutos)

El motor **ya no es un raycaster**. Dibuja una **malla de polígonos** cuyos
vértices guardan conectividad: cada vértice sabe a qué caras pertenece y con
qué vértices comparte arista.

```
     mapa 24×24 con alturas
             │
             ▼
     malla: 1117 vértices / 1094 caras   ← cosida: los vecinos comparten vértices
             │
             ▼
     descarte por cono de visión  →  ~581 caras por frame
             │
             ▼
     proyección + recorte al plano cercano + triángulos con z-buffer
             │
             ▼
     framebuffer 480×300 de índices de paleta (1 byte por píxel)
             │
             ▼
     índice → RGB en la CPU  →  textura GL_RGB  →  escalado suave en la GPU
```

Y la respuesta corta a *"se sigue viendo pixelado"*: quedaban **dos** causas y
la importante era la segunda.

1. Resolución interna de 320×200 → **ya subida a 480×300**.
2. El escalado a la pantalla se hacía sobre **índices de paleta**, donde
   interpolar es imposible (índice 20 y 30 darían 25, que es otro color).
   **Ya corregido en v7**: ahora se convierte a RGB en la CPU y la GPU
   interpola colores de verdad.

Para quitar el pixelado del todo hay que **subir la resolución** (a 640×400 el
margen sigue siendo ×4). Eso son dos `#define` y está explicado en
`MOTOR.md` §10.

---

## Ficheros de esta carpeta

| Fichero | Qué es |
|---|---|
| `MOTOR.md` | **El documento bueno.** Cómo funciona todo, medido: malla, render, luz, color, rendimiento, capa Android, controles y qué falta. |
| `README.md` | El README del proyecto: historia de las versiones, el fallo del APK que crasheaba, cómo compilar, pruebas. |
| `INFORME-CALIDAD.md` | Qué se cambió en v5/v6/v7 para mejorar imagen, con las tablas de rendimiento medidas. |
| `img/` | Capturas a 480×300 (enemigo, galería de los 4 tipos, anfiteatro, terrazas, foso, miradas). |
| `img/comparacion-suavizado.png` | La misma escena escalada a 1440×900 con **NEAREST** (bloques) frente al nuevo **LINEAR** (suave). |
| `fuente/` | Código completo: `src/`, `android/` y el `Makefile`. |
| `nano-fps-v7.apk` | El APK firmado, listo para instalar. |
| `nano-kit.tgz` | Todo lo anterior empaquetado (código + APK + docs). |

---

## Cómo compilar

En el ordenador (o en Termux con `clang` y `make`):

```sh
cd fuente
make                        # -> out/nano
./out/nano --test           # pruebas automáticas (el bot juega un nivel)
./out/nano --bench          # ms por frame
./out/nano --mira 0.3 x.png # captura con la mirada inclinada
./out/nano --enemigo        # captura con un enemigo delante
```

Para cambiar la resolución, sin tocar código:

```sh
make clean
make CFLAGS_EXTRA="-DNANO_W=640 -DNANO_H=400"
```

El APK:

```sh
cd fuente/android
ABIS="arm64-v8a armeabi-v7a" ./construir-apk.sh
```

El script verifica tres cosas antes de firmar (estructura, símbolos sin
resolver y dependencias). Si algo falla, **aborta**: no vuelve a salir un APK
roto.

---

## Cómo instalar el APK

1. Copia `nano-fps-v7.apk` al teléfono (por cable, por Descargas o como
   prefieras).
2. Ábrelo desde el gestor de archivos y acepta el diálogo de instalación.
   Si Android avisa de "origen desconocido", permite esa instalación.
3. Al abrirlo, el juego arranca en horizontal a pantalla completa.

Si al abrirlo se cerrara, el problema está en la carga de la librería nativa
y no en el código: mira `README.md` → *"El APK que crasheaba al abrirse"*,
donde está el diagnóstico completo y la lista de comprobación.

---

## Los tres números que resumen el estado

| | |
|---|---|
| **1,9–2,6 ms** por frame a 480×300 | margen ×6–8 sobre los 60 fps |
| **1117 vértices / 1094 caras**, 99,6 % compartidos | la malla está cosida, sin grietas |
| **581 caras** dibujadas de 1094 | el descarte por cono hace la mitad del trabajo |

---

## Historial corto

| Versión | Qué trae |
|---|---|
| v1 | motor base, 4 enemigos, audio, niveles con llave |
| v2 | alturas: terrazas, foso, anfiteatro, rampas |
| v3 | render por vértices y caras · **crasheaba al abrir** (falta un `.c` en el APK) |
| v4 | el empaquetado arreglado, con verificación automática |
| v5 | resolución 480×300, texturas 128×128, HUD escalable |
| v6 | luz por vértice con foco en el jugador |
| **v7** | **camino RGB**: el escalado a pantalla ya suaviza de verdad |
