#!/usr/bin/env python3
"""make-app-icons.py: dist/brand/icons/*.svg -> desktop_builder/assets/app_icons.png (one row of 96x96 icons).
Order = Scene::Assets::app_icons: Files, Terminal, Iris, Web reader. Needs cairosvg and Pillow."""
import io, pathlib, cairosvg
from PIL import Image, ImageFilter
R = pathlib.Path(__file__).resolve().parents[3]; N = 96
names = ['files', 'terminal', 'iris-logo', 'web-reader']
out = Image.new('RGBA', (N*len(names), N))
for i, n in enumerate(names):
    big = Image.open(io.BytesIO(cairosvg.svg2png(url=str(R/f'dist/brand/icons/{n}.svg'), output_width=N*4, output_height=N*4))).convert('RGBa')
    out.paste(big.resize((N, N), Image.BOX).convert('RGBA'), (i*N, 0))
# colour under transparent pixels: the desktop averages straight RGBA, black there would give dark fringes
px = out.load()
for y in range(out.height):
    for x in range(out.width):
        r, g, b, a = px[x, y]
        if a < 40: px[x, y] = (200, 104, 34, a)
out.save(R/'repos/hermos/src/app/desktop_builder/assets/app_icons.png')
