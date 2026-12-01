#!/data/data/com.termux/files/usr/bin/bash
# =============================================================
#  LIMPIEZA DE ESPACIO — motor-doom
#  NO BORRA NADA. Solo mueve a cuarentena con registro.
#  Uso:
#     ./limpiar.sh lista          -> muestra que se moveria
#     ./limpiar.sh grupo basura    -> mueve los grupos marcados
#     ./limpiar.sh deshacer        -> devuelve TODO lo de la cuarentena
# =============================================================
set -uo pipefail

S=/storage/emulated/0
Q=$S/.cuarentena
REG=$Q/registro.txt
IMG=$S/Download/imagenes-purgadas

grupo_de() {
  # devuelve el nombre del grupo (basura / revisar / datos) para una ruta
  p="$1"
  case "$p" in
    /storage/emulated/0/L4D2/*)                         echo basura ;;
    /storage/emulated/0/Documents/app-debug.apk)         echo basura ;;
    /storage/emulated/0/Download/cleo/*)                 echo basura ;;
    /storage/emulated/0/ApkEditor/*)                     echo basura ;;
    /storage/emulated/0/SHAREit*|\
    /storage/emulated/0/Aliucord/*)                      echo basura ;;
    */.photoShare/*)                                     echo basura ;;
    */snaptube/*)                                        echo basura ;;
    *'/.$recycle_bin$/'*|*/.File_Recycle/*)              echo basura ;;
    */Download/Naori-Best/*)                             echo basura ;;
    /storage/emulated/0/*myhentaifantasy*)               echo basura ;;
    /storage/emulated/0/Download/*myhentaifantasy*)      echo basura ;;
    /storage/emulated/0/med/obb/*)                       echo revisar ;;
    /storage/emulated/0/ForceX/*|\
    /storage/emulated/0/Map' 'Editor/*)                  echo revisar ;;
    /storage/emulated/0/Download/Winlator/*)             echo revisar ;;
    /storage/emulated/0/Delta/*)                         echo revisar ;;
    *)                                                   echo datos ;;
  esac
}

if [ "${1:-}" = "lista" ] || [ "${1:-}" = "grupo" ]; then
  python3 - "$S" "$@" <<'PY'
import re, sys, os, subprocess
S = sys.argv[1]
modo = sys.argv[2]
grupos = set(sys.argv[3:]) if modo == 'grupo' else None

def grupo_de(p):
    if p.startswith(S + '/L4D2/'): return 'basura'
    if p == S + '/Documents/app-debug.apk': return 'basura'
    for pre in ('/Download/cleo/', '/ApkEditor/', '/SHAREit', '/Aliucord/', '/snaptube/',
                '/Download/Naori-Best/', '/med/obb/'):
        if pre in p: return 'basura' if 'med/obb' not in pre else 'revisar'
    if '/.photoShare/' in p: return 'basura'
    if '/.$recycle_bin$/' in p or '/.File_Recycle/' in p: return 'basura'
    if 'myhentaifantasy' in p: return 'basura'
    if '/ForceX/' in p or '/Map Editor/' in p: return 'revisar'
    if '/Download/Winlator/' in p: return 'revisar'
    if '/Delta/' in p: return 'revisar'
    return 'datos'

txt = open(os.path.expanduser('~/espacio.txt')).read().splitlines()
files = []
for l in txt:
    m = re.match(r'\s*(\d+) MB\s+(\S+)\s+(/.*)', l)
    if m: files.append((int(m.group(1)), m.group(3)))

tot = {'basura': 0, 'revisar': 0, 'datos': 0}
cnt = {'basura': 0, 'revisar': 0, 'datos': 0}
for mb, p in files:
    g = grupo_de(p)
    tot[g] += mb; cnt[g] += 1

if modo == 'lista':
    for g in ('basura', 'revisar', 'datos'):
        print(f"{g:8s} {tot[g]:7d} MB  ({cnt[g]} archivos >15 MB)")
    print()
    print("### GRUPO basura (seguro moverlo):")
    for mb, p in sorted(files, key=lambda x: -x[0]):
        if grupo_de(p) == 'basura':
            print(f"  {mb:5d} MB  {p.replace(S, '')}")
else:
    for g in ('basura', 'revisar', 'datos'):
        if g in grupos:
            print(f"  {g:8s} {tot[g]:7d} MB  ({cnt[g]} archivos)")
    print("_total", sum(tot[g] for g in grupos))
PY
  exit 0
fi

case "${1:-}" in
  grupo)
    shift
    ;;
esac

# ---------- mover a cuarentena ----------
mover() {
  src="$1"; grupo="$2"
  [ -e "$src" ] || return 0
  rel="${src#$S/}"
  dst="$Q/$grupo/$rel"
  mkdir -p "$(dirname "$dst")"
  sz=$(stat -c%s "$src" 2>/dev/null || echo 0)
  if mv "$src" "$dst" 2>/dev/null; then
    printf "%s\t%s\t%s\n" "$(date +%s)" "$sz" "$src" >> "$REG"
    echo "  movido  $((sz/1048576)) MB  $rel"
  else
    echo "  FALLO   $rel"
  fi
}

if [ "${1:-}" = "deshacer" ]; then
  [ -f "$REG" ] || { echo "no hay registro"; exit 1; }
  tac "$REG" | while IFS=$'\t' read -r ts sz src; do
    rel="${src#$S/}"
    # buscar en cualquier subcarpeta de la cuarentena
    f=$(find "$Q" -path "*/$rel" -type f 2>/dev/null | head -1)
    if [ -n "${f:-}" ]; then
      mkdir -p "$(dirname "$src")"
      mv "$f" "$src" && echo "  devuelto  $rel"
    fi
  done
  : > "$REG"
  echo "cuarentena vaciada de registro"
  exit 0
fi

if [ "${1:-}" = "grupo" ]; then
  shift
  mkdir -p "$Q"; touch "$REG"
  echo "=== moviendo a cuarentena: $* ==="
  # ---- basura ----
  case " $* " in *" basura "*)
    for d in "$S/L4D2" "$S/ApkEditor" "$S/Aliucord" "$S/snaptube" "$S/.photoShare" "$S/.\$recycle_bin\$" "$S/.File_Recycle" "$S/Download/cleo" "$S/Download/Naori-Best"; do
      [ -e "$d" ] && mover "$d" basura
    done
    for f in "$S/Documents/app-debug.apk" "$S/com.myhentaifantasy.program-0.13.5.1-1765044258-release.apk" "$S/Download/com.myhentaifantasy.program-0.13.5.1-1765044258-release.apk"; do
      [ -e "$f" ] && mover "$f" basura
    done
    for f in "$S"/SHAREit*/.caches; do [ -e "$f" ] && mover "$f" basura; done
  ;; esac
  # ---- revisar ----
  case " $* " in *" revisar "*)
    for d in "$S/med/obb" "$S/ForceX" "$S/Map Editor" "$S/Download/Winlator" "$S/Delta"; do
      [ -e "$d" ] && mover "$d" revisar
    done
  ;; esac
  # ---- datos (APKs sueltos de Download, ya instalados) ----
  case " $* " in *" datos "*)
    mkdir -p "$Q/datos/Download"
    for f in "$S"/Download/*.apk "$S/Download/Telegram/"*.apk; do
      [ -e "$f" ] && mover "$f" datos
    done
  ;; esac
  echo "=== hecho. deshacer con: ./limpiar.sh deshacer ==="
fi

# ---- comprimir las fotos del 17/05/2022 (11 MB cada una) ----
if [ "${1:-}" = "fotos" ]; then
  mkdir -p "$IMG"
  n=0; antes=0; despues=0
  for f in "$S"/IMG_20220517_*.jpg; do
    [ -e "$f" ] || continue
    b=$(stat -c%s "$f")
    python3 - "$f" "$IMG/$(basename "$f")" <<'PY'
import sys
from PIL import Image
src, dst = sys.argv[1], sys.argv[2]
im = Image.open(src); exif = im.info.get('exif')
im.thumbnail((2048, 2048), Image.LANCZOS)
im.save(dst, 'JPEG', quality=85, optimize=True, exif=exif)
PY
    a=$(stat -c%s "$IMG/$(basename "$f")" 2>/dev/null || echo 0)
    if [ "$a" -gt 0 ] && [ "$a" -lt "$b" ]; then
      mover "$f" basura >/dev/null
      antes=$((antes+b)); despues=$((despues+a)); n=$((n+1))
    fi
  done
  echo "  comprimidas $n fotos: $((antes/1048576)) MB -> $((despues/1048576)) MB"
  echo "  originales en cuarentena, nuevas en $IMG"
fi
