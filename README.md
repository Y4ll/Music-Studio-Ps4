# Music Studio PS4

Estudio musical homebrew para PS4 (OpenOrbis). En desarrollo por fases; estamos en la **Fase 9** (ritmos, melodías, playlist, mixer, grabación y afinador).

## Compilar
Cada push a `main` genera el PKG en **Actions > Compilar PKG**.
Para publicar un Release: **Run workflow** e indica la versión.

`make test` ejecuta las pruebas en PC (no necesita el SDK).

## Controles
| Acción | Mando | Teclado | Ratón |
|---|---|---|---|
| Elegir / volver | X / Círculo | Enter / Esc | clic |
| Borrar (contextual) | Cuadrado | Supr | clic derecho |
| Cambiar pestaña | L1 / R1 | RePág / AvPág | clic |
| Ajustar valor | izq/der, L2 / R2 | flechas, - / = | rueda, clic |
| Metrónomo | R3 | Espacio | botón |
| Guardar | mantener OPTIONS | Ctrl+S | botón |
| Deshacer / rehacer | — (asignable) | Ctrl+Z / Ctrl+Y | — |
| Menú | OPTIONS | M | — |

### Beat Maker
X / Enter / clic alterna golpe, acento y vacío. Cuadrado / Supr / clic derecho borra (sobre el nombre de una pista, la silencia).
L1/R1 cambian de página de pasos. Triángulo / T abre los pads: cruceta y botones (o A S D F J K L Ñ, o 1-8) tocan;
R1 / R graba, R3 / Espacio reproduce, L1 / Esc sale. L2/R2 (G/H) tocan crash y platillo.

### Piano Roll
X / Enter pone una nota; sobre una nota, la toma para moverla. Cuadrado / Supr borra, L2/R2 cambia el largo,
L1/R1 sube o baja una octava, Triángulo / T cambia la fuerza, Círculo / Esc pasa a la barra superior.
Con ratón: clic añade, arrastrar alarga o mueve, clic derecho borra, la rueda desplaza.
4 pistas de instrumento por patrón, 128 notas por pista. Los 14 timbres son sintetizados.

### Playlist, Mixer y voz
Playlist: X / Enter / clic añade el patrón o toma elegido en "Añadir"; sobre un clip lo mueve. L2/R2 cambia el largo,
Triángulo / T corta. 8 carriles, marcadores, bucle y automatización de volumen por compás.
Mixer: 9 canales y master, 4 efectos por canal, envíos de reverb y delay. El nombre del canal abre sus efectos.
Vocal Studio: "Desde" elige el compás, GRABAR arranca la canción cuando el micrófono está listo.
Si la voz queda atrasada o adelantada, ajusta "Latencia". Usa audífonos con el monitor.

### Afinador
En Vocal Studio, elige una toma y abre AFINADOR. Elige modo (Natural o Hard), tonalidad y escala y pulsa AFINAR TOMA.
Se crea una toma nueva y la original se conserva. Funciona sobre grabaciones, no en directo.

## Datos
Todo se guarda en `/data/musicstudio/`. Cada proyecto es `projects/<nombre>.msproj/project.json`
(formato `musicstudio-project`, versión 4). Las voces son WAV en `takes/` y la mezcla guardada es `mix.json`.

`sce_module/` y `sce_sys/about/right.sprx` vienen de los ejemplos de OpenOrbis (GPL-3.0).
