# Instalar DEK 8.2 — y arreglar el enlace del teléfono

## 1. Por qué hay que desinstalar primero

Cambió el `package`: `org.nano.fps` → **`org.dek.run`**. Android lo trata como
una app distinta, así que la 8.2 convive con la vieja en vez de actualizarla
(y el lanzador mostraría dos iconos «NANO-FPS/DEK»).

No se pierde nada: no hay partidas guardadas.

## 2. Pasos (en el teléfono, Termux)

```bash
# 1) quitar la version vieja
pm uninstall org.nano.fps

# 2) instalar la 8.2
termux-open ~/storage/downloads/Motor/dek-run-8.2.apk
```

Si prefieres borrar también los archivos viejos de la carpeta Motor:

```bash
cd ~/storage/downloads/Motor
rm -f nano-fps-8.1.apk nano-fps-v8.apk
```

## 3. Verificar que es la buena

```bash
cd ~/storage/downloads/Motor
md5sum dek-run-8.2.apk
# tiene que dar: 88199393e8934c5e66b99258aed7c612
stat -c%s dek-run-8.2.apk
# 131677
```

Dentro del juego, la etiqueta de la app es **DEK** y el paquete es
`org.dek.run`. En `logcat` (si lo tienes) las líneas salen con la etiqueta
`DEK`.

---

# 4. El enlace SSH está caído (diagnóstico)

Síntoma medido desde aquí: el puerto del túnel **acepta TCP** pero el SSH no
contesta al saludo (`Connection timed out during banner exchange`). Y ntfy
lleva una hora anunciando `UP`/`DOWN` cada pocos segundos. Traducción:
**el túnel `bore` está vivo, el `sshd` de Termux no**.

Esto es lo que hay que ejecutar en el teléfono (Termux) para levantarlo:

```bash
# 1) ver si sshd corre
pgrep -a sshd || echo "sshd NO esta corriendo"

# 2) relanzarlo (Termux no tiene systemd: se arranca a mano)
sshd
pgrep -a sshd

# 3) el keepalive/tunel: reiniciar el script que anuncia por ntfy
#    (es el que publica "UP ... bore.pub <puerto>")
pkill -f bore
# relanza el mismo comando que usas habitualmente, por ejemplo:
#   bore local 8022 --to bore.pub
# y el script que publica en ntfy el nuevo puerto

# 4) comprobar que el puerto local responde
(command -v nc >/dev/null && nc -z 127.0.0.1 8022 && echo "8022 OK") || echo "8022 cerrado"
```

Y una mejora que evitará que esto se repita (Termux suspende procesos cuando
el teléfono duerme):

```bash
# mantener Termux despierto mientras el enlace importe
termux-wake-lock
```

Si prefieres no depender del túnel, la alternativa es simple: **abre la
carpeta `Motor` y dime qué ves**. Yo genero los archivos, tú los copias por
cable o por la nube, y el túnel se queda solo para emergencias. Eso es lo que
recomiendo a partir de ahora, porque hoy nos ha costado una hora de esperas.

---

## 5. Qué queda pendiente del lado mío (nada)

- `dek-run-8.2.apk` — compilado, firmado (v1+v2+v3), verificado, MD5 arriba.
- `PLAN-MAESTRO.md` — todo el plan: los dos modos del editor, DekScript, el
  compilador y la hoja de ruta 8.3 → 8.8.
- `DEKSCRIPT-REVISION.md` — la revisión del lenguaje con los 7 cambios.
- `MOTOR.md` — el motor actualizado a DEK, §12 con los bugs de la 8.1.

En cuanto confirmes las 4 decisiones abiertas (están al final de
`PLAN-MAESTRO.md`), arranco la **8.3**: quitarle el mapa de dentro al motor.
