# Seguridad

## Versiones soportadas

| Versión | Soporte |
|---|---|
| 9.x | ✅ activa |
| 8.x | solo correcciones críticas |
| < 8 | sin soporte |

## Reportar una vulnerabilidad

Si encuentras un problema de seguridad (p. ej. desbordamiento al cargar
un `.dekn` malicioso, ejecución de código vía DekScript, o un fallo en la
carga de assets), **no abras un issue público**.

Contacta de forma privada a los mantenedores a través de GitHub
(Security → "Report a vulnerability") o al correo del propietario del
repositorio. Incluye pasos para reproducir y, si es posible, un fichero
`.dekn` o `.dks` que dispare el fallo.

Responderemos en un plazo razonable y coordinaremos la divulgación.

## Alcance

- El núcleo (`src/`), el cargador de niveles/paquetes y la VM de DekScript.
- La capa Android (`android/`) en lo que toque permisos y carga de datos.
- Quedan fuera: contenido de juegos de terceros y assets del usuario.
