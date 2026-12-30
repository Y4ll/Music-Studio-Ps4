# Music Studio PS4 — Fase 2: diagnóstico

Aplicación para comprobar en tu consola (PS4 Slim, firmware 13.52) el audio, el micrófono,
el mando, el ratón y el teclado antes de construir el estudio.

## Compilar en GitHub
1. Crea un repositorio y sube **todo el contenido** de esta carpeta, incluida `.github`.
   Si la web no sube `.github`, usa "Add file > Create new file", escribe
   `.github/workflows/build.yml` como nombre y pega su contenido.
2. Abre la pestaña **Actions** y espera a "Compilar PKG".
3. Descarga el artefacto **MusicStudioPS4-pkg** y descomprímelo.

## Instalar
Activa GoldHEN, copia el `.pkg` a una USB (exFAT) e instálalo desde
Debug Settings > Game > Package Installer.

## Probar (en este orden)
| Paso | Pulsa | Se espera |
|---|---|---|
| 1 | abrir la app | pantalla de diagnóstico y un cuadro azul parpadeando |
| 2 | X | tono continuo; X de nuevo lo apaga |
| 3 | Cuadrado | graba 10 s; la barra verde se mueve al hablar |
| 4 | Círculo | se oye tu grabación |
| 5 | Triángulo, luego Círculo | igual, a 48 kHz |
| 6 | L1 y mover el ratón | un punto azul sigue al ratón |
| 7 | R1 y teclear | aparecen códigos de tecla |
| 8 | sticks, gatillos, panel táctil | cambian los valores |
| 9 | OPTIONS | anota el estado |

Envíame `/data/musicstudio/diagnostico.txt` (por FTP de GoldHEN) o una foto de la pantalla.
Si la app se cierra, la última línea del informe indica en qué prueba fue.
Los dos WAV quedan en la misma carpeta. Para salir, pulsa el botón PS y cierra la aplicación.

## Estado
- Probado en PC: `make test` (tono, remuestreo, saturación, cabecera WAV).
- Ejecutado en simulador de PC (`tests/host_sim.cpp`): recorrido de botones y pantalla.
- **No probado:** enlazado con el SDK, generación del PKG y todo lo que depende de la PS4.
- Sin verificar en hardware: firmas de micrófono y ratón (`src/ps4_extra.h`).

`sce_module/` y `sce_sys/about/right.sprx` vienen de los ejemplos de OpenOrbis (GPL-3.0).
`src/font_data.h` se genera desde la fuente DejaVu con `tools/gen_assets.py`.
