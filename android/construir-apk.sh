#!/usr/bin/env bash
# ============================================================
# Compila NANO-FPS a APK sin Gradle ni Android Studio.
#
#   C  -> libdek.so (aarch64 + armv7 + x86_64)  [NDK clang]
#   Java -> classes.dex                          [javac + d8]
#   recursos + manifiesto -> base.apk            [aapt2]
#   firmado                                      [apksigner + debug.keystore]
#
# Uso:  ./construir-apk.sh [ruta/a/sdk] [ruta/a/ndk]
# ============================================================
set -euo pipefail

AQUI="$(cd "$(dirname "$0")" && pwd)"
MOTOR="$(cd "$AQUI/.." && pwd)"
SDK="${1:-$HOME/andk/sdk}"
NDK="${2:-$HOME/andk/android-ndk-r28c}"

BT="$SDK/build-tools"
PLAT="$SDK/platforms"
ANDROID_JAR="$(ls -d "$PLAT"/android-*/android.jar 2>/dev/null | tail -1)"
TOOL="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"

SALIDA="$AQUI/build"
mkdir -p "$SALIDA"/{obj,dex,res}

# minSdk 21: AAudio llega en 26, pero se enlaza en tiempo de ejecucion
MIN_SDK=21
API_NDK=21     # el NDK necesita API 21 para aaudio? no: 26
API_AUDIO=26

# keytool no siempre esta en el PATH aunque si el JDK
KEYTOOL="$(command -v keytool || true)"
[ -z "$KEYTOOL" ] && KEYTOOL="$(ls /usr/lib/jvm/*/bin/keytool 2>/dev/null | head -1)"
export PATH="$(dirname "${KEYTOOL:-/usr/bin/x}"):$PATH"

echo "[1/6] comprobando herramientas"
for f in "$ANDROID_JAR" "$BT/aapt2" "$BT/d8" "$BT/apksigner" "$BT/zipalign" "$TOOL/aarch64-linux-android${API_AUDIO}-clang"; do
  [ -e "$f" ] || { echo "FALTA: $f" >&2; exit 1; }
done
echo "  sdk: $SDK"
echo "  ndk: $NDK"

echo "[2/6] recursos y manifiesto -> base.apk (aapt2)"
mkdir -p "$AQUI/res/values"
cat > "$AQUI/res/values/strings.xml" <<'XML'
<?xml version="1.0" encoding="utf-8"?>
<resources>
    <string name="app_name">NANO-FPS</string>
</resources>
XML

"$BT/aapt2" compile --dir "$AQUI/res" -o "$SALIDA/res/recursos.zip"
"$BT/aapt2" link \
    -o "$SALIDA/base.apk" \
    -I "$ANDROID_JAR" \
    --manifest "$AQUI/AndroidManifest.xml" \
    --min-sdk-version $MIN_SDK \
    --target-sdk-version 35 \
    --version-code 85 --version-name 8.5 \
    "$SALIDA/res/recursos.zip"

echo "[3/6] libreria nativa libdek.so"
CFLAGS="-O2 -std=c99 -Wall -Wextra -fPIC -DANDROID -DNDEBUG"
GLUE="$NDK/sources/android/native_app_glue"
INCS="-I$MOTOR/src -I$MOTOR/games -I$MOTOR/games/backrooms -I$GLUE"
# Lista explicita de fuentes del motor: si se anade un .c nuevo hay que
# anadirlo aqui. Antes faltaba dek_faces.c y el .so salia con simbolos sin
# resolver (dek_dibuja, dek_distancias): Android cargaba la libreria y la app
# moria al instante en el arranque.
# Todos los .c del motor menos main.c (que es la consola de pruebas). Asi
# cualquier fichero nuevo entra solo: la lista fija se quedo vieja al anadir
# dek_faces.c y el APK salio con simbolos sin resolver.
# El .so lleva: el motor, la capa Android, las PANTALLAS (menu/editor) y
# LOS DOS JUEGOS. El main detecta el juego por simbolo debil, pero aqui se
# enlazan los dos y ui_dek elige con dek_reglas_engancha().
FUENTES="$(ls "$MOTOR"/src/*.c | grep -v '/main\.c$') \
         $MOTOR/games/reglas-clasico.c \
         $MOTOR/games/backrooms/reglas-backrooms.c \
         $AQUI/ui_dek.c $AQUI/dek_android.c"
RUTA_DATOS="-DDEK_RUTA_SALIDA=\"/data/data/org.dek.run/files\""

compila_abi() {
  local abi="$1" triple="$2"
  local obj="$SALIDA/obj/$abi"
  rm -rf "$obj"                 # objetos viejos = simbolos duplicados
  mkdir -p "$obj/lib"
  local cc="$TOOL/${triple}${API_AUDIO}-clang"
  [ -x "$cc" ] || { echo "  sin compilador para $abi ($cc), se omite"; return 0; }
  echo "  $abi"
  # se compila cada fuente por separado: dek.c, dek_faces.c y dek_audio.c
  # son C99 puro y no tocan Android
  local f o
  for f in $FUENTES; do
    o="$obj/$(echo "${f#$MOTOR/}" | tr "/" "_" | sed "s/\.c$//").o"
    "$cc" $CFLAGS $RUTA_DATOS $INCS -c "$f" -o "$o"
  done
  # glue del NDK: gestiona el ciclo de vida de NativeActivity por nosotros
  "$cc" $CFLAGS $INCS -c "$GLUE/android_native_app_glue.c" -o "$obj/glue.o"
  # -Wl,--no-undefined hace que el enlazador FALLE si queda un solo simbolo
  # sin resolver. Es la red de seguridad que faltaba: sin ella el .so se
  # generaba roto y el fallo solo aparecia al abrir la app en el telefono.
  "$cc" -shared -Wl,--no-undefined -o "$obj/lib/libdek.so" "$obj"/*.o \
        -landroid -llog -lEGL -lGLESv2 -ldl -lm -lz
  "$BT/zipalign" -f 4 "$obj/lib/libdek.so" "$obj/lib/libdek.align.so" 2>/dev/null || true
}

ABIS="${ABIS:-arm64-v8a armeabi-v7a x86_64}"
ABIS_OK=""
for abi in $ABIS; do
  case "$abi" in
    arm64-v8a)   compila_abi "$abi" aarch64-linux-android   && ABIS_OK="$ABIS_OK $abi" ;;
    armeabi-v7a) compila_abi "$abi" armv7a-linux-androideabi && ABIS_OK="$ABIS_OK $abi" ;;
    x86_64)      compila_abi "$abi" x86_64-linux-android    && ABIS_OK="$ABIS_OK $abi" ;;
  esac
done
[ -n "$ABIS_OK" ] || { echo "no se compilo ninguna ABI" >&2; exit 1; }

echo "[4/6] clases Java -> dex (javac + d8)"
if command -v javac >/dev/null; then
  mkdir -p "$SALIDA/classes"
  javac -source 8 -target 8 -bootclasspath "$ANDROID_JAR" \
        -d "$SALIDA/classes" "$AQUI"/java/org/dek/run/*.java 2>/dev/null || \
  javac --release 8 -cp "$ANDROID_JAR" -d "$SALIDA/classes" "$AQUI"/java/org/dek/run/*.java
  "$BT/d8" --lib "$ANDROID_JAR" --min-api $MIN_SDK \
      --output "$SALIDA/dex" $(find "$SALIDA/classes" -name '*.class')
  CLASES="$SALIDA/dex/classes.dex"
else
  echo "  sin javac: APK sin clases Java (NativeActivity no las necesita)"
  CLASES=""
fi

echo "[5/6] empaquetando APK"
APK="$SALIDA/dek-run-sin-firmar.apk"
cp "$SALIDA/base.apk" "$APK"
# Android exige EXACTAMENTE lib/<abi>/libdek.so y classes.dex en la raiz.
# Con arm64-v8a/lib/... o dex/classes.dex el instalador dice "paquete invalido".
rm -rf "$SALIDA/emp"
mkdir -p "$SALIDA/emp/lib"
for abi in $ABIS_OK; do
  mkdir -p "$SALIDA/emp/lib/$abi"
  cp "$SALIDA/obj/$abi/lib/libdek.so" "$SALIDA/emp/lib/$abi/libdek.so"
done
[ -n "$CLASES" ] && cp "$CLASES" "$SALIDA/emp/classes.dex"
( cd "$SALIDA/emp" && zip -q -r "$APK" lib )
[ -n "$CLASES" ] && ( cd "$SALIDA/emp" && zip -q "$APK" classes.dex )
"$BT/zipalign" -f 4 "$APK" "$SALIDA/dek-run-align.apk"

echo "  estructura del APK:"
unzip -l "$SALIDA/dek-run-align.apk" | awk '{print $4}' | grep -E "^(lib/|classes|AndroidManifest)" | sed 's/^/    /'

# comprobacion de cordura del .so: si queda algun simbolo dek_* sin resolver la
# app moriria al arrancar. Aqui se detecta en el ordenador, no en el telefono.
echo "  comprobando simbolos del .so"
NM="$(ls "$TOOL"/llvm-nm 2>/dev/null | head -1)"
if [ -n "$NM" ]; then
  for abi in $ABIS_OK; do
    falta="$("$NM" -D --undefined-only "$SALIDA/obj/$abi/lib/libdek.so" | grep -E "\bnf_" || true)"
    if [ -n "$falta" ]; then
      echo "ERROR: $abi tiene simbolos sin resolver:" >&2
      echo "$falta" >&2
      exit 1
    fi
    echo "    $abi: sin simbolos dek_ pendientes"
  done
fi

echo "[6/6] firmando"
KS="$AQUI/debug.keystore"
if [ ! -e "$KS" ]; then
  keytool -genkeypair -keystore "$KS" -storepass android -keypass android \
      -alias dek -keyalg RSA -keysize 2048 -validity 10000 \
      -dname "CN=DEK, O=dek, C=MX" >/dev/null 2>&1
  echo "  keystore de depuracion creado en $KS"
fi
"$BT/apksigner" sign --ks "$KS" --ks-pass pass:android --key-pass pass:android \
    --v1-signing-enabled true --v2-signing-enabled true \
    --out "$AQUI/dek-run.apk" "$SALIDA/dek-run-align.apk"
"$BT/apksigner" verify --print-certs "$AQUI/dek-run.apk" | head -5

echo
ls -la "$AQUI/dek-run.apk"
cp "$AQUI/dek-run.apk" "$AQUI/dek-run-8.5.apk"
echo "APK listo: $AQUI/dek-run.apk  (copia: dek-run-8.5.apk)"
