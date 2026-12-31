# make_wallpaper_12.py OUT.png : the wallpaper of HermOS 12, painted by this program alone (no picture of anybody is used):
# a Japanese evening: red sun, mountains in mist, a gate in the water, a cherry branch
import sys, numpy as np
from PIL import Image, ImageDraw, ImageFilter
W, H, S = 1672, 941, 2; w, h = W * S, H * S; rs = np.random.RandomState(12)
yy, xx = np.mgrid[0:h, 0:w].astype(np.float32); u, v = xx / w, yy / h
def noise1(n, octs, seed):
    r = np.random.RandomState(seed); x = np.linspace(0, 1, n); y = np.zeros(n)
    for o in range(octs): k = 4 * 2 ** o + 1; y += np.interp(x, np.linspace(0, 1, k), r.rand(k) - .5) * .55 ** o
    return y
def lerp(a, b, t): return np.array(a, np.float32) + (np.array(b, np.float32) - np.array(a, np.float32)) * np.clip(t, 0, 1)[..., None]
HOR = .70
a = lerp((22, 26, 58), (96, 58, 92), v / .42); a = np.where((v > .42)[..., None], lerp((96, 58, 92), (226, 128, 96), (v - .42) / .26), a)
sx, sy, sr = .655, .43, .118; d = np.sqrt(((u - sx) * W / H) ** 2 + (v - sy) ** 2)      # the sun and its light
a += np.exp(-(d / .30) ** 2)[..., None] * np.array([58, 18, 6], np.float32)
m = np.clip((sr - d) * H * .9 + .5, 0, 1)[..., None]; sun = lerp((222, 44, 40), (246, 104, 66), (v - sy + sr) / (2 * sr)); a = a * (1 - m) + sun * m
for i, (y0, col, amp) in enumerate(((.30, (214, 120, 104), .018), (.485, (240, 150, 116), .012), (.56, (236, 158, 128), .014))):   # bands of cloud
    c = y0 + np.interp(u[0], np.linspace(0, 1, w), noise1(w, 4, 40 + i)) * amp; t = np.exp(-((v - c[None]) / (.006 + .004 * i)) ** 2) * (.30 + .3 * np.sin(u * 7 + i * 2) ** 2) 
    a = a * (1 - t[..., None]) + np.array(col, np.float32) * t[..., None]
def ridge(top, col, foot, mist):
    global a
    m = np.clip((v - top[None]) * h + .5, 0, 1) * (v < HOR); t = np.clip((v - top[None]) / mist, 0, 1) ** 1.3
    a = a * (1 - m[..., None]) + lerp(col, foot, t) * m[..., None]
x = np.linspace(0, 1, w)
cone = .335 + .33 * (1 - np.exp(-np.abs(x - .30) * 3.6)) * 1.15 + noise1(w, 9, 3) * .010 * (np.abs(x - .30) > .012); cone = np.maximum(cone, .352 + noise1(w, 9, 5) * .008)
ridge(cone, (58, 54, 98), (206, 124, 112), .36)
snow = .425 + noise1(w, 11, 8) * .075; ms = (np.clip((v - cone[None]) * h + .5, 0, 1) * np.clip((snow[None] - v) * h / 3, 0, 1)); shade = np.where(u > .30, .80, 1.0)[..., None]
a = a * (1 - .92 * ms[..., None]) + np.array([236, 214, 220], np.float32) * shade * .92 * ms[..., None]
ridge(.575 + noise1(w, 8, 21) * .10, (74, 54, 92), (216, 134, 116), .14)
ridge(.625 + noise1(w, 8, 22) * .085 - .05 * np.exp(-((x - .95) / .16) ** 2), (48, 40, 74), (190, 114, 110), .11)
def pines(x0, x1, base, size, seed):                                                         # a wooded shore
    r = np.random.RandomState(seed); im = Image.new('L', (w, h)); dr = ImageDraw.Draw(im)
    for px in np.arange(x0, x1, .0052): 
        s = size * (.55 + r.rand() * .6); cx = (px + r.rand() * .004) * w; by = base * h
        for k in range(6): t = k / 6; hw = s * h * .20 * (1 - t) + 1; ty = by - s * h * t; dr.polygon([(cx - hw, ty), (cx + hw, ty), (cx, ty - s * h * .34)], fill=255)
    dr.rectangle([x0 * w, base * h - 3, x1 * w, HOR * h], fill=255); return np.asarray(im, np.float32) / 255
for args, col in (((-.01, .24, .698, .060, 5), (30, 27, 52)), ((.84, 1.01, .698, .075, 6), (30, 27, 52))): t = pines(*args)[..., None]; a = a * (1 - t) + np.array(col, np.float32) * t
hy = int(HOR * h); n = h - hy                                                                # water: the picture above, upside down, broken by waves
src = a[:hy][::-1]; rows = np.arange(n); f = rows / n
wy = np.clip((rows[:, None] * 1.45 + np.sin(xx[:n] / (26 + 50 * f[:, None]) + rows[:, None] / (2.2 + 9 * f[:, None])) * (1 + 13 * f[:, None])).astype(int), 0, hy - 1)
wx = np.clip((xx[:n] + np.sin(rows[:, None] / (1.8 + 7 * f[:, None])) * (2 + 16 * f[:, None])).astype(int), 0, w - 1)
water = src[wy, wx] * .66 * (1 - .52 * f[:, None, None]) + np.array([10, 13, 30], np.float32)
glint = np.exp(-((u[:n] - sx) / (.035 + .10 * f[:, None])) ** 2) * (np.sin(rows[:, None] / (1.7 + 6 * f[:, None]) + np.sin(xx[:n] / 90) * 1.5) > .35) * (.55 - .30 * f[:, None])
a[hy:] = water * (1 - glint[..., None]) + np.array([255, 128, 84], np.float32) * glint[..., None]
t = np.exp(-((v - HOR) / .016) ** 2)[..., None] * .55; a = a * (1 - t) + np.array([232, 160, 138], np.float32) * t
im = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)); dr = ImageDraw.Draw(im)
def gate(cx, foot, s, col, dark, up=True):                                                   # torii
    k = s * h; X = cx * w; Y = foot * h; g = 1 if up else -1; P = lambda p: [(X + a_ * k, Y - b_ * k * g) for a_, b_ in p]
    for sgn in (-1, 1): dr.polygon(P([(sgn * .345 - .030, 0), (sgn * .345 + .030, 0), (sgn * .300 + .025, .80), (sgn * .300 - .025, .80)]), fill=col); dr.polygon(P([(sgn * .345 - .036, 0), (sgn * .345 + .036, 0), (sgn * .341 + .034, .06), (sgn * .341 - .034, .06)]), fill=dark)
    dr.polygon(P([(-.43, .60), (.43, .60), (.43, .655), (-.43, .655)]), fill=col); dr.polygon(P([(-.03, .655), (.03, .655), (.03, .80), (-.03, .80)]), fill=col)
    q = np.linspace(-1, 1, 41); lo = [(.50 * z, .80 + .035 * z * z) for z in q]; mi = [(.53 * z, .855 + .045 * z * z) for z in q]; hi = [(.565 * z, .905 + .065 * z * z) for z in q]
    dr.polygon(P(lo + mi[::-1]), fill=col); dr.polygon(P(mi + hi[::-1]), fill=dark)
ref = im.copy(); keep = dr; dr = ImageDraw.Draw(ref); gate(.655, .775, .235, (112, 30, 40), (30, 16, 34), up=False)
ra, ba = np.asarray(ref, np.float32), np.asarray(im, np.float32); y0 = int(.775 * h); r2 = np.arange(h - y0); sh = (np.sin(r2 / 7.0) * (2 + r2 * .035)).astype(int); out = ba.copy()
for i in r2: out[y0 + i] = ba[y0 + i] * .45 + np.roll(ra[y0 + i], sh[i], 0) * .55 if i < .235 * h * 1.02 else ba[y0 + i]
im = Image.fromarray(out.astype(np.uint8)); dr = ImageDraw.Draw(im); gate(.655, .775, .235, (196, 46, 40), (38, 20, 38))
def branch(x, y, ang, ln, th, depth):                                                        # cherry branch from the upper right, away from the name
    for i in range(int(ln)):
        ang += rs.randn() * .035; nx, ny = x + np.cos(ang) * 6, y + np.sin(ang) * 6; dr.line([(w - x, y), (w - nx, ny)], fill=(30, 18, 30), width=max(2, int(th * (1 - .7 * i / ln)))); x, y = nx, ny; tips.append((x, y, depth))
        if depth < 3 and rs.rand() < (.050 if depth else .070): branch(x, y, ang + rs.choice([-1, 1]) * (.45 + rs.rand() * .5), ln * (.34 + rs.rand() * .25), th * .5, depth + 1)
tips = []; branch(-20, .17 * h, -.10, 165, 34, 0); branch(-20, .30 * h, -.30, 80, 20, 1)
def blossom(x, y, r):
    a0 = rs.rand() * 6.28; c = [(250, 196, 208), (244, 170, 190), (255, 222, 228)][rs.randint(3)]
    for k in range(5): q = a0 + k * 1.2566; px, py = x + np.cos(q) * r * .62, y + np.sin(q) * r * .62; dr.ellipse([px - r * .52, py - r * .52, px + r * .52, py + r * .52], fill=c)
    dr.ellipse([x - r * .24, y - r * .24, x + r * .24, y + r * .24], fill=(196, 60, 92))
for x_, y_, dp in tips:
    if dp and rs.rand() < .20: blossom(w - x_ + rs.randn() * 14, y_ + rs.randn() * 14, 9 + rs.rand() * 10)
for _ in range(46): x_, y_ = (.25 + rs.rand() * .75) * w, (.12 + rs.rand() * .8) * h; r = 4 + rs.rand() * 5; dr.ellipse([x_ - r, y_ - r * .6, x_ + r, y_ + r * .6], fill=(246, 186, 200))      # petals in the wind
for bx, by, s in ((.50, .235, 1.0), (.535, .215, .8), (.565, .245, .7), (.475, .262, .65), (.60, .222, .55)):                                                                       # cranes far away
    for g in (-1, 1): dr.line([(bx * w, by * h), (bx * w + g * 20 * s, by * h - 13 * s), (bx * w + g * 44 * s, by * h - 4 * s)], fill=(34, 26, 52), width=int(5 * s) + 1, joint='curve')
a = np.asarray(im.resize((W, H), Image.LANCZOS), np.float32); g = rs.randn(H // 2, W // 2) * 1.0       # a breath of paper
a += np.asarray(Image.fromarray(g.astype(np.float32)).resize((W, H), Image.BICUBIC))[..., None] * 1.6
Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).save(sys.argv[1], optimize=True)
