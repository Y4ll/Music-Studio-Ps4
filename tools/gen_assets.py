# Genera la fuente de mapa de bits (DejaVu Sans Mono, Latin-1) y el icono.
from PIL import Image, ImageDraw, ImageFont
F = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"
font = ImageFont.truetype(F, 22, layout_engine=ImageFont.Layout.BASIC)
rows = []
for c in range(32, 256):
    im = Image.new("1", (14, 28), 0)
    d = ImageDraw.Draw(im); d.fontmode = "1"
    if not 127 <= c < 160: d.text((0, 2), chr(c), font=font, fill=1)
    rows.append([sum(1 << x for x in range(14) if im.getpixel((x, y))) for y in range(28)])
with open("src/font_data.h", "w") as f:
    f.write("// Generado por tools/gen_assets.py a partir de DejaVu Sans Mono (licencia libre DejaVu).\n")
    f.write("#pragma once\n#include <stdint.h>\nstatic const uint16_t kFont[224][28] = {\n")
    for r in rows: f.write("{" + ",".join(map(str, r)) + "},\n")
    f.write("};\n")
im = Image.new("RGB", (512, 512), (18, 18, 20)); d = ImageDraw.Draw(im)
for i, h in enumerate([90, 170, 260, 200, 300, 150, 100]):
    d.rounded_rectangle([70 + i*55, 230 - h//2, 110 + i*55, 230 + h//2], 14, fill=(60, 140, 255))
b = ImageFont.truetype(F.replace("Mono", "Mono-Bold"), 54)
d.text((256, 440), "MUSIC STUDIO", font=b, fill=(235, 235, 235), anchor="mm")
im.save("sce_sys/icon0.png")
