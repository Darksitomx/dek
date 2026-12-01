# Qué borrar en el teléfono — informe de espacio

Escaneo de solo lectura sobre `/storage/emulated/0`. **No se ha borrado nada.**
Comando para repetirlo: `~/scan.sh` → escribe `~/espacio.txt`.

## El dato que cambia el plan

```
/dev/fuse   106G   105G   784M  100%   /storage/emulated
```

**`/data` y `/sdcard` son la misma partición.** Liberar en Descargas o en
Termux da exactamente el mismo resultado. No hay dos colinas que escalar.

Estado actual: **784 MB libres**. Los APKs de Termux necesitan ~1,9 GB
(NDK aarch64 ≈1,5 GB + herramientas + `android.jar`).

---

## Grupo 1 — BASURA (12,3 GB). Candidato seguro

Nada de esto es irrecuperable ni lo usa una app en marcha.

| Tamaño | Ruta | Qué es |
|---|---|---|
| 8681 MB | `/L4D2/Left 4 Dead 2.rar` | RAR de un juego de PC. Android no lo abre. |
| 1437 MB | `/Documents/app-debug.apk` | APK de depuración del 16-sep-2025. |
| 506 MB | `/.photoShare/thumb/.../thumbnail.db` | **Caché de miniaturas**, se regenera sola. |
| 212 MB | `/Download/cleo/app-debug.apk` | APK de depuración. |
| 172 MB | `/snaptube/.../video.tmp.download` | Descarga a medias, nombre `.tmp`. |
| 141 MB | `/Download/Naori-Best/.git/objects/...` | Repo git (comprimible a una fracción). |
| 139 MB | `/.photoShare/thumb/.../photoshare.db` | Índice de miniaturas, se regenera. |
| 134 MB | `/.File_Recycle/.../The Lolibabas...rar` | Papelera de un gestor de archivos. |
| 110 MB | `/Aliucord/Aliucord.apk` | APK dentro de su propia carpeta. |
| 86 MB | `/.$recycle_bin$/files/...` | Otra papelera. |
| 82 MB ×2 | `myhentaifantasy...apk` | APK duplicado (raíz y Download). |
| 63 MB | `/ApkEditor/tmp/gen_signed.apk` | Temporal del editor de APKs. |
| 61 MB | `/SHAREit Lite/.caches/...apk` | APK en caché de SHAREit. |
| 49 MB | `/.$recycle_bin$/files/...` | Papelera. |
| 46 + 43 MB | `/L4D2/Radmin_VPN...exe` y `.7z` | Instaladores de Windows. |

Sin contar las dos papeleras completas, que suman más de lo que muestran sus
archivos sueltos.

## Grupo 2 — REVISAR (2,7 GB). Decide tú

| Tamaño | Ruta | Por qué dudo |
|---|---|---|
| 1794 MB | `/med/obb/` | OBB de **GTA III** (2013-2014). Si no tienes el juego instalado, es peso muerto. |
| 506 MB | `/Delta/Workspace/...Simulator Chaos.rbxlx` | Proyecto de Roblox Delta. ¿Lo sigues editando? |
| 271 MB | `/ForceX/mape/` + `/Map Editor/` | Editores de mapas de 2018-2020. |
| 141 MB | `/Download/Winlator/` | Contenedor de Steam para Winlator. Solo sirve si usas Winlator. |

## Grupo 3 — COMPRIMIR, no borrar (máximo ahorro sin perder nada)

**158 fotos `IMG_20220517_*.jpg` de ~11 MB cada una.** Son ~1,4 GB en fotos
sueltas de mayo de 2022 con resolución absurda. Recomprimidas a 2048 px con
calidad 85 quedan en unos 300-400 KB cada una: **~1,2 GB recuperados sin
perder ninguna foto.** El original se guarda por si acaso.

## Grupo 4 — NO tocar sin mirar (21,5 GB, es tu contenido)

- **`/DCIM/Camera`: 18,8 GB en 103 vídeos.** Varios de 3,7 GB y 5,6 GB.
  Son tuyos. Muchos se pueden comprimir a 1080p perdiendo poco.
- **WhatsApp media: 3,3 GB.** Los `msgstore-*.db.crypt14` antiguos (2 × 67 MB)
  son copias de seguridad viejas y sí son prescindibles; el
  `msgstore.db.crypt14` actual **no**.
- **`/Download`: 4,7 GB** en APKs instalables, mangas, PDFs.

---

## Cómo ejecutarlo

Todo va a cuarentena (`/storage/emulated/0/.cuarentena/`), con registro, y se
puede deshacer. Nada se borra de verdad en este paso.

```bash
cd ~/motor 2>/dev/null || cd ~
~/limpiar.sh lista            # ver el desglose
~/limpiar.sh grupo basura     # mover 12,3 GB a cuarentena
df -h /storage/emulated/0     # comprobar
```

Si algo se rompe:

```bash
~/limpiar.sh deshacer
```

Para las fotos (comprime y manda los originales a cuarentena):

```bash
~/limpiar.sh fotos
```

Cuando estés seguro, borra la cuarentena de golpe:

```bash
rm -rf /storage/emulated/0/.cuarentena
```

## Recomendación

Con el **grupo basura + las fotos comprimidas** se recuperan ~13,5 GB y solo
hace falta un comando. Con eso sobran 13 GB para el NDK, para compilar y para
lo que venga. No hace falta tocar ni un vídeo de cámara ni nada de WhatsApp.
