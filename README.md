# Music Studio PS4

Estudio musical homebrew para PS4 (OpenOrbis). En desarrollo por fases; estamos en la **Fase 6** (Beat Maker, Piano Roll e instrumentos).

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

## Datos
Todo se guarda en `/data/musicstudio/`. Cada proyecto es `projects/<nombre>.msproj/project.json`
(formato `musicstudio-project`, versión 1).

`sce_module/` y `sce_sys/about/right.sprx` vienen de los ejemplos de OpenOrbis (GPL-3.0).
