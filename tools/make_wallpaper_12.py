# make_wallpaper_12.py OUT.png : the wallpaper of HermOS 12, painted by this program alone (no picture of anybody is used):
# ink on dark paper at night: the zen circle, drawn with one stroke of a dry brush, as the moon; steep mountains in fog,
# mended with gold like a broken bowl (kintsugi); a boat with one lantern. Dark and quiet on purpose.
import sys, numpy as np
from PIL import Image, ImageDraw, ImageFilter
W, H, S = 1672, 941, 2; w, h = W * S, H * S; rs = np.random.RandomState(7)
yy, xx = np.mgrid[0:h, 0:w].astype(np.float32); x = np.arange(w, dtype=np.float32) / h; X, Y = xx / h, yy / h      # both in heights; X up to 1.777
def soft(ny, nx, seed, mode=Image.BICUBIC):
    r = np.random.RandomState(seed); return np.asarray(Image.fromarray(r.rand(ny, nx).astype(np.float32)).resize((w, h), mode))
def cloud(seed, ny=3, nx=5, o=5): return sum(soft(ny * 2 ** i, nx * 2 ** i, seed + i) * .5 ** i for i in range(o)) / sum(.5 ** i for i in range(o))
def line(k, seed): r = np.random.RandomState(seed); return np.interp(np.linspace(0, k, w), np.arange(k + 1), r.rand(k + 1) - .5)
C = lambda *c: np.array(c, np.float32)
fog = cloud(100); a = C(15, 18, 22) + (np.clip(Y - .1, 0, 1)[..., None] * C(20, 24, 28)) + ((fog - .5)[..., None] * C(30, 33, 36))
# the circle: one stroke, wet at the beginning, dry at the end
cx, cy, R = 1.300, .400, .262; dx, dy = X - cx, (Y - cy) * 1.03; r = np.hypot(dx, dy); an = (np.arctan2(dy, dx) - 2.05) % (2 * np.pi) / (2 * np.pi)
R_ = R + .010 * np.sin(an * 5.1 + 1) - .020 * an; wd = .030 * (1 - .60 * an ** 1.4) * (.90 + .16 * np.sin(an * 9)); q = (r - R_) / wd
hair = np.random.RandomState(3).rand(90); hair = np.interp(q * 44 + 45, np.arange(90), hair); drag = soft(60, 90, 9) * .35 + soft(400, 700, 10) * .65
body = np.clip((1 - np.abs(q)) * 7, 0, 1) * np.clip(an / .006, 0, 1) * np.clip((.955 - an - .05 * (hair - .5)) / .010, 0, 1)
dry = np.clip((hair * .75 + drag * .35 - (an * 1.02 - .16)) * 5, 0, 1); ink = body * dry * (.72 + .28 * drag)
halo = np.exp(-np.abs(r - R) / .055) * .10 + np.exp(-(r / R) ** 4) * .055
a += halo[..., None] * C(190, 140, 84); a = a * (1 - ink[..., None] * .92) + (C(196, 146, 78) * (.78 + .30 * (1 - an))[..., None]) * ink[..., None] * .92
HOR = .800; gold = Image.new('L', (w, h)); gd = ImageDraw.Draw(gold)
def range_(peaks, base, col, mist, seed, vein):
    global a
    top = np.full(w, base, np.float32)
    for px, ph, pw, sk in peaks:                                                             # steep towers of stone with round heads
        t = (x - px) / pw; t = np.where(t < 0, t * (1 + sk), t * (1 - sk)); top = np.minimum(top, base - ph * np.exp(-np.abs(t) ** 2.6))
    ph_ = np.clip((base - top) / .12, 0, 1); top = top + (line(60, seed) * .022 + line(210, seed + 1) * .010 + line(700, seed + 2) * .004) * (.3 + .7 * ph_)
    dep = Y - top[None]; m = np.clip(dep * h + .5, 0, 1) * (Y < HOR + .002)
    rock = soft(9, 260, seed + 5) * .6 + soft(26, 520, seed + 6) * .4                          # strokes running down the stone
    f = np.clip(dep / mist, 0, 1) ** .85; f = np.clip(f + (cloud(seed + 20, 4, 7, 4) - .5) * .55, 0, 1)
    c = C(*col) * (.62 + .75 * rock)[..., None]; un = a.copy(); lit = np.exp(-dep / .012) * .16; c = c + lit[..., None] * C(150, 150, 140)
    back = C(34, 39, 44) * (.9 + .5 * (fog - .5))[..., None]; c = c + (back - c) * (f * .80)[..., None]; a = un * (1 - m[..., None]) + c * m[..., None]
    a += (m * f * np.exp(-((Y - base) / .16) ** 2))[..., None] * C(17, 19, 21)
    r_ = np.random.RandomState(seed + 50)
    for px, ph, pw, sk in vein:                                                              # a crack from the head down, mended with gold
        i = int(px * h); px_, py_ = i, top[min(i, w - 1)] * h; g = r_.choice([-1, 1]); th = 5.2
        while th > .8 and py_ < (base - .05) * h:
            nx, ny = px_ + g * r_.rand() * 34 + r_.randn() * 9, py_ + 16 + r_.rand() * 34
            gd.line([(px_, py_), (nx, ny)], fill=int(225 * min(1, th / 3)), width=max(1, int(th * (.7 + .5 * r_.rand()))))
            if r_.rand() < .30:
                bx, by, bt = nx, ny, th * .55; b_ = -g
                for _ in range(r_.randint(2, 6)): ex, ey = bx + b_ * (10 + r_.rand() * 26), by + r_.rand() * 24; gd.line([(bx, by), (ex, ey)], fill=int(190 * min(1, bt / 2)), width=max(1, int(bt))); bx, by, bt = ex, ey, bt * .75
            if r_.rand() < .35: g = -g
            px_, py_, th = nx, ny, th * .935
range_([(.10, .30, .09, .1), (.32, .38, .075, -.1), (.50, .25, .08, .2), (.86, .27, .09, 0), (1.02, .33, .070, .15), (1.40, .30, .085, -.1), (1.62, .38, .080, .1), (1.76, .28, .07, 0)], .78, (50, 57, 63), .30, 200, [])
range_([(-.01, .40, .10, 0), (.21, .33, .070, .15), (.42, .20, .09, 0), (.71, .17, .08, .1), (1.16, .23, .075, -.1), (1.30, .15, .07, 0), (1.52, .27, .075, .1), (1.71, .47, .095, .1)], .79, (30, 35, 40), .30, 300, [(1.725, 0, 0, 0), (.215, 0, 0, 0)])
range_([(.045, .27, .085, .1), (.135, .16, .06, 0), (.33, .09, .08, 0), (1.42, .10, .08, 0), (1.60, .21, .060, 0), (1.77, .24, .08, 0)], .797, (14, 17, 21), .32, 400, [(.050, 0, 0, 0), (1.605, 0, 0, 0)])
G = np.asarray(gold, np.float32) / 255; gl = np.asarray(gold.filter(ImageFilter.GaussianBlur(9)), np.float32) / 255; tone = (.75 + .5 * soft(60, 110, 77))[..., None]
a = a * (1 - G[..., None] * .95) + C(214, 158, 78) * tone * G[..., None] * .95 + gl[..., None] * C(120, 74, 26)
# water: what stands above, upside down, soft and dark
hy = int(HOR * h); n = h - hy; f = np.arange(n) / n; mir = a[:hy].copy(); hot = np.clip((mir[..., 0] - mir[..., 2] - 24) / 60, 0, 1)[..., None]; mir = mir * (1 - hot * .88) + C(30, 28, 27) * hot * .88; src = np.asarray(Image.fromarray(np.clip(mir, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(3)), np.float32)[::-1]
wv = np.sin(np.arange(n) / (1.6 + 6 * f)) * (1 + 11 * f); ry = np.clip((np.arange(n) * 2.6).astype(int), 0, hy - 1)
sx = np.clip((xx[:n] + wv[:, None] + 14 * f[:, None] * (soft(60, 14, 61)[:n] - .5)).astype(int), 0, w - 1); a[hy:] = src[ry[:, None], sx] * (.62 - .34 * f)[:, None, None] + C(5, 7, 9)
a += (np.exp(-((Y - HOR) / .020) ** 2) * (.55 + .9 * (cloud(500, 3, 9) - .5)))[..., None] * C(30, 33, 35)
# the boat
im = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)); bx, by, s = .800 * h, .868 * h, .030 * h; dr = ImageDraw.Draw(im); I = (7, 8, 10); P = lambda p: [(bx + u * s, by - v_ * s) for u, v_ in p]
dr.polygon(P([(-2.3, .34), (-1.6, .06), (-.8, -.10), (.9, -.10), (1.7, .06), (2.4, .42), (1.7, .24), (.8, .14), (-.8, .14), (-1.6, .22)]), fill=I)
dr.pieslice([bx - 1.0 * s, by - .85 * s, bx + .55 * s, by + .55 * s], 180, 360, fill=(12, 13, 16)); dr.line(P([(1.45, .15), (1.42, 1.62)]), fill=I, width=5)
dr.polygon(P([(1.42, 1.30), (1.18, .20), (1.72, .20)]), fill=I); dr.ellipse([bx + 1.30 * s, by - 1.52 * s, bx + 1.56 * s, by - 1.24 * s], fill=I); dr.polygon(P([(1.12, 1.40), (1.43, 1.68), (1.76, 1.40)]), fill=I); dr.line(P([(1.62, 1.0), (2.35, -.25)]), fill=I, width=4)
dr.line(P([(-1.75, .10), (-1.85, 1.02), (-2.0, 1.0)]), fill=I, width=4); a = np.asarray(im, np.float32).copy(); lx, ly = (bx - 2.02 * s) / h, (by - .78 * s) / h
d = np.hypot((X - lx), (Y - ly) * .82); a += (np.exp(-(d / .0065) ** 2) * 1.0)[..., None] * C(250, 176, 92) + (np.exp(-d / .022) * .42)[..., None] * C(200, 112, 40) + (np.exp(-d / .11) * .11)[..., None] * C(200, 112, 40)
t = np.clip((Y - by / h - .004) / .10, 0, 1); a += (np.exp(-((X - lx + np.sin(Y * 1500 / (1 + t * 3)) * .0035 * (1 + 3 * t)) / (.004 + .010 * t)) ** 2) * (Y > by / h + .004) * (1 - t) ** 1.5 * .60)[..., None] * C(214, 126, 50)
# into the size of the screen, with the grain of paper
im = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)); im = im.resize((W, H), Image.LANCZOS); a = np.asarray(im, np.float32)
a = a + rs.randn(H, W).astype(np.float32)[..., None] * 1.1
Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).save(sys.argv[1], optimize=True); print('mean brightness', a.mean().round(1))
