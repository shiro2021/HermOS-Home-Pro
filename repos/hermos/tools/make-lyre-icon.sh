#!/bin/sh -e
# Draws Lyra's gold lyre (src/app/hermos_app/lyre.h) into her place of the desktop's icon strip
cd "$(dirname "$0")/.."; W=$(mktemp -d); A=src/app/desktop_builder/assets
cat > "$W/i.cc" <<'C'
#define HERMOS_HOST 1
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include "player.h"
using namespace App;
struct H : Host { Time now() override { return {}; } uint64_t ms() override { return 0; } bool read(char const *, char *, size_t, size_t &) override { return false; } bool write(char const *, char const *, size_t) override { return true; } bool rename(char const *, char const *) override { return true; } unsigned list(char const *, Name *, unsigned) override { return 0; } bool persistent() override { return true; } void *alloc(size_t n) override { return calloc(1, n); } void log(char const *) override { } };
int main(int, char **a)
{
	H h; enum { N = 768 }; float const k = N/141.0f, c = N/2.0f, y = c + 1.5f*k; float amp[7] { };
	for (int w = 0; w < 2; w++) { static uint32_t px[N*N]; for (auto &p : px) p = w ? 0xffffff : 0; Canvas cv { px, N, N }; Lyre l; l.draw(cv, h, c, y, k, false); Lyre::strings(cv, c, y, k, amp, 7, 0); l.draw(cv, h, c, y, k, true); Lyre::star(cv, c, y + 42*k, k, 1.1f, 0); FILE *f = fopen(a[1 + w], "wb"); fprintf(f, "P6 %d %d 255\n", N, N); for (uint32_t p : px) { putc(p >> 16, f); putc(p >> 8, f); putc(p, f); } fclose(f); }
}
C
g++ -std=gnu++20 -O2 -w -Iinclude -Isrc/app/hermos_app -Isrc/app/desktop_builder -Isrc/app/desktop_builder/vendor/stb "$W/i.cc" -o "$W/i"; "$W/i" "$W/b.ppm" "$W/w.ppm"
python3 - "$W" "$A/app_icons.png" <<'P'
import sys, numpy as np
from PIL import Image
w, f = sys.argv[1:]; b, h = (np.asarray(Image.open(f'{w}/{n}.ppm')).astype(float) for n in 'bw')
al = np.clip(255 - (h - b).mean(2), 0, 255); rgb = np.where(al[..., None] > 0, b*255/np.maximum(al[..., None], 1), 0).clip(0, 255)
pre = Image.fromarray(np.dstack([rgb*al[..., None]/255, al]).round().astype('uint8'), 'RGBA'); s = Image.open(f).convert('RGBA'); n = s.height//2
x = np.asarray(pre.resize((n, n), Image.LANCZOS)).astype(float); a = x[..., 3:]; x[..., :3] = np.where(a > 0, x[..., :3]*255/np.maximum(a, 1), 0).clip(0, 255)
i = Image.fromarray(x.round().astype('uint8'), 'RGBA')
for r in (0, n): s.paste(i, (21*n, r))
s.save(f, optimize=True)
P
rm -r "$W"
