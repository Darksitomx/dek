# Contribuir a DEK

¡Gracias por querer mejorar DEK! Este motor es libre (Apache-2.0) y se
construye entre todos. Esta guía explica cómo entrar.

## Antes de empezar

- Lee `README.md` y `doc/MOTOR.md` para entender el estado actual.
- La hoja de ruta de la nueva era está en `doc/PLAN-9.md`.
- El núcleo (`src/`) **no debe conocer ningún género de juego**. Vida,
  enemigos, llaves y cuotas viven en `games/` (kits) o en DekScript.

## Reglas de oro

1. **El motor no sabe de juego.** Si tu cambio mete "enemigo", "munición"
   o "bajas" en `src/`, probablemente va en `games/`.
2. **Cada entrega deja `make test` en verde** y, si toca Android, un APK
   instalable.
3. **Sin dependencias nuevas en el núcleo.** C99 puro. Si hace falta una
   librería, se vendoriza (dominio público / compatible con Apache-2.0)
   y se justifica.
4. **Mide, no supongas.** Los cambios de render van con `--bench` y, si
   cambian la imagen, con capturas de comparación.
5. **Mensajes de commit claros**, en el idioma del proyecto (español).

## Flujo

```bash
git clone git@github.com:Darksitomx/dek.git
cd dek
make test          # debe pasar antes de tocar nada
# ... cambios ...
make test          # y después
git commit -am "area: qué y por qué"
```

- Rama por cambio: `feat/...`, `fix/...`, `doc/...`.
- Abre un Pull Request contra `master` describiendo qué y por qué.
- El CI (`.github/workflows/ci.yml`) corre `make test` en cada push/PR.

## Estilo

- C99, `-Wall -Wextra -pedantic` sin warnings nuevos.
- Nombres del motor en español (`dek_`), como el resto del código.
- Comentarios que expliquen el **por qué**, no el **qué**.
- SPDX en cabecera de cada fichero nuevo: `/* SPDX-License-Identifier: Apache-2.0 */`

## Reportar bugs

Usa las plantillas de issues. Incluye: versión/commit, plataforma
(Termux/Android/desktop), pasos para reproducir y, si es visual, una
captura (`--partida` o `--nivel-datos` generan PNG).

## Licencia

Al contribuir, aceptas que tu aportación se distribuya bajo Apache-2.0
(ver `LICENSE`). Añade tu nombre a `NOTICE` si lo deseas.
