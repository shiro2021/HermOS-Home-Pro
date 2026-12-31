#!/usr/bin/env python3
"""make.py OUT : the greetings of preview.html as pictures for the desktop (greetings.bin). Needs playwright and Pillow.

File: "HGR1"; 34 times (first frame, number of frames): Monsieur 0..9, Madame 10..19, Shiro 20..29, speech
bubbles 30..33; then per frame: offset, size, x, y (place in the full picture of 336 x 394), start in ms; then the
PNGs. Coming, leaving and the bubble's fading are done by the desktop, so only the figure's own moves are here."""
import io, os, struct, sys
from PIL import Image, ImageChops
from playwright.sync_api import sync_playwright
W, H, FPS = 336, 394, 12
here = os.path.dirname(os.path.abspath(__file__)); font = os.path.join(here, '../../../../src/app/desktop_builder/assets/Inter-Medium.ttf')
BUBBLES = [('Merci, mon', 'American Ami!'), ('Enfin!', 'Vive la France!'), ('こんにちは', 'Konnichiwa!'), ('Merci, mon', 'Chinese Ami!')]
def small(im):                       # 200 colours are enough for a drawing, a fifth of the size
    q = im.quantize(200, method=Image.Quantize.FASTOCTREE); b = io.BytesIO(); q.save(b, 'PNG', optimize=True); return b.getvalue()
def png(page): return Image.open(io.BytesIO(page.screenshot(omit_background=True, clip=dict(x=0, y=0, width=W, height=H)))).convert('RGBA')
groups, frames = [], []
def put(im, ms):
    box = im.getchannel('A').point(lambda a: 255 if a > 8 else 0).getbbox(); frames.append((small(im.crop(box)), box[0], box[1], ms))
with sync_playwright() as p:
    b = p.chromium.launch(); g = b.new_page(viewport=dict(width=W, height=H)); g.goto('file://' + here + '/preview.html')
    g.add_style_tag(content="@font-face{font-family:I;src:url('file://%s')}body,main{background:transparent!important;margin:0!important;padding:0!important;max-width:none!important}.g,.r{display:none!important}"
        "#fr{width:%dpx!important;height:%dpx!important}#fr .all{animation:none!important;opacity:1!important;transform:none!important}#fr .bub{animation:none!important}text{font-family:I,'Noto Sans CJK JP',sans-serif}" % (os.path.abspath(font), W, H))
    for who, length in (('Monsieur', 5200), ('Madame', 4400), ('Shiro', 4000)):
        for n in range(10):
            g.evaluate("([w,n])=>{cur=w;at[w]=n;play();document.querySelectorAll('.bub').forEach(b=>b.style.opacity=0)}", [who, n]); first = len(frames); old = None
            for i in range(length * FPS // 1000 + 1):
                ms = i * 1000 // FPS
                g.evaluate("t=>document.getAnimations().forEach(a=>{a.pause();a.currentTime=t})", ms); im = png(g)
                if old is None or ImageChops.difference(im, old).getbbox(alpha_only=False): put(im, ms); old = im
            groups.append((first, len(frames) - first)); print(who, n, len(frames) - first, flush=True)
    for one, two in BUBBLES:
        g.evaluate("([a,b])=>{$('who').innerHTML='';$('l1').textContent=a;$('l2').textContent=b;document.querySelectorAll('.bub').forEach(x=>x.style.opacity=1)}", [one, two]); g.wait_for_timeout(200)
        groups.append((len(frames), 1)); put(png(g), 0)
    b.close()
out = b'HGR1' + b''.join(struct.pack('<II', *x) for x in groups); at = len(out) + 20 * len(frames); index = body = b''
for data, x, y, ms in frames: index += struct.pack('<IIIII', at + len(body), len(data), x, y, ms); body += data
open(sys.argv[1], 'wb').write(out + index + body); print(len(frames), 'pictures,', len(out + index + body), 'bytes')
