#!/usr/bin/env python3
"""make-app-icons.py: dist/brand/icons/*.svg -> desktop_builder/assets/app_icons.png (96x96 icons; second row: the
simpler drawings for small sizes). The order is Scene::Pic. Needs cairosvg and Pillow."""
import io, pathlib, cairosvg
from PIL import Image, ImageFilter
R = pathlib.Path(__file__).resolve().parents[3]; N = 96
names = ['files', 'terminal', 'iris-logo', 'web-reader', 'install', 'hermes-agent', 'system', 'network', 'devices', 'settings',
         'storage', 'users', 'security', 'updates', 'sound', 'help', 'cells',
         'notes', 'calendar', 'clock', 'calculator', 'lyra', 'mykee', 'local-ai']
out = Image.new('RGBA', (N*len(names), 2*N))
for i, n in enumerate(names*2):
    row, i = divmod(i, len(names))
    big = Image.open(io.BytesIO(cairosvg.svg2png(url=str(R/f'dist/brand/icons/{n}{"-small"*row}.svg'), output_width=N*4, output_height=N*4))).convert('RGBa')
    out.paste(big.resize((N, N), Image.BOX).convert('RGBA'), (i*N, row*N))
# colour under transparent pixels: the desktop averages straight RGBA, black there would give dark fringes
px = out.load()
for y in range(out.height):
    for x in range(out.width):
        r, g, b, a = px[x, y]
        if a < 40: px[x, y] = (200, 104, 34, a)
out.save(R/'repos/hermos/src/app/desktop_builder/assets/app_icons.png')
