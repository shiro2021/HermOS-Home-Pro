/*
 * Lira's lyre as a thing of polished gold. Drawn once for each size (every point asks how far the metal
 * is, which way it faces, and what it mirrors) and kept; the strings are drawn live between its two parts.
 */
#ifndef _HERMOS_APP__LYRE_H_
#define _HERMOS_APP__LYRE_H_
#include "kit.h"

namespace App {

struct Lyre
{
	enum { STEPS = 90, HALF = 74 };                /* the picture reaches 74 units to every side */
	uint32_t *_px[2] { }; int _n = 0; size_t _cap = 0; float _k = 0, _want = 0; uint64_t _since = 0;

	struct Point { float x, y, r; };
	Point _arm[2*STEPS + 1]; bool _ready = false;
	void _shape()
	{
		if (_ready) return;
		_ready = true; float const P[7][2] = { { 9, 45 }, { 50, 32 }, { 47, 0 }, { 33, -22 }, { 24, -44 }, { 41, -64 }, { 53, -45 } }; int n = 0;
		for (int s = 0; s < 6; s += 3) for (int i = s ? 1 : 0; i <= STEPS; i++) { float const t = float(i)/STEPS, q = 1 - t, a = q*q*q, b = 3*q*q*t, d = 3*q*t*t, e = t*t*t;
			_arm[n++] = { a*P[s][0] + b*P[s + 1][0] + d*P[s + 2][0] + e*P[s + 3][0], a*P[s][1] + b*P[s + 1][1] + d*P[s + 2][1] + e*P[s + 3][1], s ? 4.0f - 2.0f*t : 5.6f - 1.6f*t }; }
	}

	/* the metal in front at one place: height, and the direction it faces */
	struct Face { float z = -1e9f, nx = 0, ny = 0, nz = 0; int kind = 0; };
	static void _ball(Face &f, float dx, float dy, float r, float z, int kind)
	{ float const d2 = dx*dx + dy*dy; if (d2 >= r*r) return; float const h = Scene::sqrtf_(r*r - d2); if (z + h > f.z) f = { z + h, dx/r, dy/r, h/r, kind }; }
	static void _tube(Face &f, float x, float y, Point a, Point b, float z, int kind)
	{ float const vx = b.x - a.x, vy = b.y - a.y, l = vx*vx + vy*vy, t = l > 0 ? Scene::clampf(((x - a.x)*vx + (y - a.y)*vy)/l, 0, 1) : 0; _ball(f, x - a.x - vx*t, y - a.y - vy*t, a.r + (b.r - a.r)*t, z, kind); }

	/* i0..i1: the pieces of the arm that can be near */
	Face _at(float x, float y, bool bowl, int i0, int i1) const
	{
		Face f;
		if (bowl) {
			float const dx = x, dy = y - 42, d = Scene::sqrtf_(dx*dx + dy*dy); if (d < 0.01f) return { 0, 0, 0, 1, 2 };
			float const e = d - 15; if (e*e < 5.4f*5.4f) { float const h = Scene::sqrtf_(5.4f*5.4f - e*e); f = { h, dx/d*e/5.4f, dy/d*e/5.4f, h/5.4f, 1 }; }
			else if (d < 15) { float const q = d/26; f = { 0, dx/d*q, dy/d*q, Scene::sqrtf_(1 - q*q), 2 }; }      /* dark glass, slightly domed */
			return f;
		}
		float const ax = x < 0 ? -x : x; Face g;
		{       /* the nearest place on the arm; its direction is taken smoothly from both neighbours, so no edges show */
			float best = 1e9f, bt = 0; int bi = -1;
			for (int i = i0; i < i1; i++) { Point const &a = _arm[i], &b = _arm[i + 1]; float const vx = b.x - a.x, vy = b.y - a.y, l = vx*vx + vy*vy, t = l > 0 ? Scene::clampf(((ax - a.x)*vx + (y - a.y)*vy)/l, 0, 1) : 0, dx = ax - a.x - vx*t, dy = y - a.y - vy*t, d = dx*dx + dy*dy; if (d < best) { best = d; bi = i; bt = t; } }
			if (bi >= 0) { Point const &a = _arm[bi], &b = _arm[bi + 1]; float const rr = a.r + (b.r - a.r)*bt; if (best < rr*rr) {
				Point const &p = _arm[bi > 1 ? bi - 2 : 0], &q = _arm[bi + 3 < 2*STEPS ? bi + 3 : 2*STEPS]; float tx = q.x - p.x, ty = q.y - p.y; float const l = Scene::sqrtf_(tx*tx + ty*ty); tx /= l; ty /= l;
				float const side = ((ax - a.x - (b.x - a.x)*bt)*ty - (y - a.y - (b.y - a.y)*bt)*tx) >= 0 ? 1.0f : -1.0f, u = Scene::sqrtf_(best)/rr*side, h = Scene::sqrtf_(1 - Scene::minf(1, u*u)); g = { h*rr, ty*u, -tx*u, h, 1 }; } } }
		_ball(g, ax - _arm[2*STEPS].x, y - _arm[2*STEPS].y, 4.1f, 1, 1);
		_tube(g, ax, y, { 0, -31, 3.0f }, { 31, -31, 3.0f }, 2.5f, 1); _ball(g, ax - 31, y + 31, 5.2f, 3, 1);
		if (x < 0) g.nx = -g.nx;
		return g;
	}

	static float _pow(float v, int n) { float r = 1; while (n--) r *= v; return r; }      /* small whole powers */
	static Rgba _light(Face const &f, float y)
	{
		float const rx = 2*f.nz*f.nx, ry = 2*f.nz*f.ny, rz = 2*f.nz*f.nz - 1;
		/* what stands around it: a bright sky above, a dark edge at the horizon, a warm floor */
		float const h = -ry; float sky = h > 0.12f ? 0.50f + 0.75f*Scene::clampf((h - 0.12f)/0.7f, 0, 1) : h > -0.10f ? 0.10f + 0.40f*Scene::clampf((h + 0.10f)/0.22f, 0, 1) : 0.10f + 0.46f*Scene::clampf((-0.10f - h)/0.8f, 0, 1);
		auto lamp = [&] (float x, float yy, float z, int n) { float const d = rx*x + ry*yy + rz*z; return d > 0 ? _pow(d*d, n) : 0; };
		float const key = lamp(-0.46f, -0.70f, 0.55f, 11), wide = lamp(-0.46f, -0.70f, 0.55f, 3), side = lamp(0.86f, 0.10f, 0.50f, 9);
		if (f.kind == 2) { float const g = 0.16f*wide + 0.10f*Scene::clampf(h, 0, 1); return { 6 + 120*g + 190*key, 12 + 165*g + 200*key, 34 + 235*g + 215*key, 1 }; }      /* the night sky behind the star */
		float const edge = 1 - f.nz, fr = edge*edge*edge, tone = Scene::clampf((y + 60)/125, 0, 1);      /* above lighter gold, below copper */
		float const gr = 1.0f, gg = 0.70f - 0.20f*tone, gb = 0.34f - 0.20f*tone;
		float const b = sky + 0.42f*wide + 0.12f; float const hot = 1.05f*key + 0.16f*fr;
		return { Scene::clampf(255*(gr*b + hot + 0.34f*side*1.0f), 0, 255), Scene::clampf(255*(gg*b + hot*0.95f + 0.34f*side*0.62f), 0, 255), Scene::clampf(255*(gb*b + hot*0.82f + 0.34f*side*0.42f), 0, 255), 1 };
	}

	void _make(Host &h, float k)
	{
		_shape(); int const n = int(2*HALF*k) + 2; size_t const need = size_t(n)*size_t(n)*4;
		if (need > _cap) { for (auto &p : _px) p = (uint32_t *)h.alloc(need); _cap = need; }
		_k = k; _n = n; if (!_px[0] || !_px[1]) return;
		for (int part = 0; part < 2; part++) for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
			float r = 0, g = 0, b = 0; int in = 0; enum { S = 3 }; float const fx = float(x)/k - HALF, fy = float(y)/k - HALF;
			uint32_t &to = _px[part][size_t(y)*size_t(n) + size_t(x)]; to = 0; if (part ? fy < 20 || fx < -23 || fx > 23 : fy > 53) continue;
			int i0 = 0, i1 = 0;
			if (!part) {      /* most places are far from all metal */
				float const ax = fx < 0 ? -fx : fx; bool const bar = fy > -37 && fy < -24 && ax < 37; float best = 1e9f; for (int i = 0; i <= 2*STEPS; i += 3) { float const dx = ax - _arm[i].x, dy = fy - _arm[i].y, d = dx*dx + dy*dy; if (d < best) { best = d; i0 = i; } } if (best > 80 && !bar) continue; i1 = i0 + 8 < 2*STEPS ? i0 + 8 : 2*STEPS; i0 = i0 > 8 ? i0 - 8 : 0; }
			for (int j = 0; j < S; j++) for (int i = 0; i < S; i++) { float const px = (float(x) + (float(i) + 0.5f)/S)/k - HALF, py = (float(y) + (float(j) + 0.5f)/S)/k - HALF; Face const f = _at(px, py, part, i0, i1); if (!f.kind) continue; Rgba const c = _light(f, py); r += c.r; g += c.g; b += c.b; in++; }
			if (in) to = uint32_t(in*255/(S*S)) << 24 | uint32_t(r/float(in)) << 16 | uint32_t(g/float(in)) << 8 | uint32_t(b/float(in));
		}
	}

	/*
	 * The strings: round gold wires, evenly spread, the low ones thicker. One that sounds swings so fast that
	 * the eye sees a soft spindle of light around it; it never leaves its own place, so they cannot touch
	 */
	static void strings(Canvas &c, float cx, float cy, float k, float const *amp, int count, float turn)
	{
		float const top = -29, end = 38; int const y0 = int(cy + top*k), y1 = int(cy + end*k); float const mid = float(count - 1)*0.5f;
		for (int Y = y0 < c.top(0) ? c.top(0) : y0; Y < y1 && Y < c.bottom(c.h); Y++) {
			float const t = (float(Y) + 0.5f - cy - top*k)/((end - top)*k), swing = Scene::sinf_(3.14159265f*Scene::clampf(t*1.25f, 0, 1));      /* at rest where the bowl begins */
			for (int b = 0; b < count; b++) {
				float const o = float(b) - mid, a = Scene::clampf(amp[b], 0, 1), x = cx + o*(7.2f + (4.4f - 7.2f)*t)*k, half = Scene::maxf((0.72f - 0.055f*float(b))*k, 0.55f);
				float const wide = half + 1.75f*a*swing*k, at = x + 0.55f*a*swing*k*Scene::sinf_(turn*(23 + 4*float(b)) + float(b)), sh = 0.9f*k;
				int const from = int(x - wide - 2), to_ = int(x + wide + sh + half + 2);
				for (int X = from < 0 ? 0 : from; X <= to_ && X < c.w; X++) {
					uint32_t &to = c.px[long(Y)*c.w + X]; float r = float(to >> 16 & 255), g = float(to >> 8 & 255), bl = float(to & 255), const_x = float(X) + 0.5f;
					auto mix = [&] (float R, float G, float B, float q) { r += (R - r)*q; g += (G - g)*q; bl += (B - bl)*q; };
					auto cover = [] (float d, float h) { return Scene::clampf(h + 0.5f - (d < 0 ? -d : d), 0, 1); };
					mix(12, 7, 4, 0.42f*cover(const_x - x - sh, half));                                       /* shadow */
					if (a > 0.02f) { float const d = (const_x - x)/wide, q = 1 - d*d; if (q > 0) mix(255, 190, 105, (0.20f + 0.30f*a)*q); }      /* the spindle */
					float const w = cover(const_x - at, half);
					if (w > 0) {
						float const n = Scene::clampf((const_x - at)/half, -1, 1), l = 1 - (n + 0.35f)*(n + 0.35f)*0.72f, hot = Scene::clampf(1 - (n + 0.35f)*(n + 0.35f)*9, 0, 1)*0.8f, br = Scene::clampf(l + 0.25f*a, 0.30f, 1.15f);
						mix(Scene::minf(255, 246*br + 60*hot), Scene::minf(255, (178 + 30*a)*br + 80*hot), Scene::minf(255, (84 + 40*a)*br + 130*hot), w);
					}
					to = uint32_t(Scene::clampf(r, 0, 255)) << 16 | uint32_t(Scene::clampf(g, 0, 255)) << 8 | uint32_t(Scene::clampf(bl, 0, 255));
				}
			}
		}
		/* each is wound around a small gold peg on the bar */
		for (int b = 0; b < count; b++) {
			float const px = cx + (float(b) - mid)*7.2f*k, py = cy - 30.2f*k, q = 1.9f*k;
			for (int Y = int(py - q - 1); Y <= int(py + q + 1.3f*k); Y++) for (int X = int(px - q - 1); X <= int(px + q + 1.3f*k); X++) {
				if (Y < c.top(0) || Y >= c.bottom(c.h) || X < 0 || X >= c.w) continue;
				uint32_t &to = c.px[long(Y)*c.w + X]; float const dx = float(X) + 0.5f - px, dy = float(Y) + 0.5f - py, d = Scene::sqrtf_(dx*dx + dy*dy), sx = dx - 0.6f*k, sy = dy - 0.8f*k;
				float const sh = 0.45f*Scene::clampf(q + 0.5f - Scene::sqrtf_(sx*sx + sy*sy), 0, 1), w = Scene::clampf(q + 0.5f - d, 0, 1);
				Rgba o { float(to >> 16 & 255)*(1 - sh), float(to >> 8 & 255)*(1 - sh), float(to & 255)*(1 - sh), 1 };
				if (w > 0) { float const nx = Scene::clampf(dx/q, -1, 1), ny = Scene::clampf(dy/q, -1, 1), n2 = nx*nx + ny*ny; Face f; f.nx = nx; f.ny = ny; f.nz = n2 < 1 ? Scene::sqrtf_(1 - n2) : 0; f.kind = 1; Rgba const m = _light(f, -58); o.r += (m.r - o.r)*w; o.g += (m.g - o.g)*w; o.b += (m.b - o.b)*w; }
				to = uint32_t(o.r) << 16 | uint32_t(o.g) << 8 | uint32_t(o.b);
			}
		}
	}

	/*
	 * The star in the bowl: Vega, the bright blue one of the constellation Lyra. Light is added to what is
	 * there, so it also shines on the gold around it. power: 1 quiet, more with the music; turn: seconds
	 */
	static void star(Canvas &c, float cx, float cy, float k, float power, float turn)
	{
		float const R = 40*k, flick = 1 + 0.05f*Scene::sinf_(turn*2.1f) + 0.03f*Scene::sinf_(turn*5.3f), P = power*flick, L = (20 + 9*P)*k, D = L*0.48f, mark = k < 1 ? 2.2f : 1;      /* small in a headline: thicker */
		int const x0 = int(cx - R), x1 = int(cx + R) + 1, y0 = int(cy - R), y1 = int(cy + R) + 1;
		for (int Y = y0 < c.top(0) ? c.top(0) : y0; Y < y1 && Y < c.bottom(c.h); Y++) for (int X = x0 < 0 ? 0 : x0; X < x1 && X < c.w; X++) {
			float const x = float(X) + 0.5f - cx, y = float(Y) + 0.5f - cy, d2 = x*x + y*y; if (d2 >= R*R) continue;
			float const e = 1 - d2/(R*R), fade = e*e, kk = k*k, ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
			auto ray = [&] (float along, float off, float len, float w) { float const q = 1 - along/len; if (q <= 0) return 0.0f; w *= 0.22f + 0.78f*q; float const o = off/w; return q*q/(1 + o*o*o*o + o*o*0.6f); };
			float const u = (ax + ay)*0.70711f, v = (ax > ay ? ax - ay : ay - ax)*0.70711f;      /* turned by half a right angle */
			float const core = 1/(1 + d2/(kk*3.4f*mark)), ball = core*core*2.3f, near_ = 1/(1 + d2/(kk*38)), wide = fade*near_;
			float const r1 = ray(ax, ay, L, 0.95f*k*mark) + ray(ay, ax, L*1.12f, 0.95f*k*mark), r2 = ray(u, v, D, 0.75f*k*mark)*0.75f;
			/* a thin ring of colour, like in the glass of a lens */
			float const ring = (d2 - kk*150)/(kk*62), rg = ring*ring < 1 ? (1 - ring*ring)*(1 - ring*ring) : 0, out = ring > 0 ? ring : 0, in = ring < 0 ? -ring : 0;
			float const far_ = (ax + ay)/L;      /* the rays turn from white to blue to violet */
			float const r = P*(ball + r1*Scene::clampf(1.15f - 0.55f*far_, 0.35f, 1.1f) + 0.55f*r2 + 0.20f*wide + rg*(0.05f + 0.16f*out)),
			            g = P*(ball + r1*Scene::clampf(1.20f - 0.60f*far_, 0.30f, 1.1f) + 0.85f*r2 + 0.52f*wide + rg*0.07f),
			            b = P*(ball*1.1f + r1*1.25f + 1.20f*r2 + 1.15f*wide + rg*(0.08f + 0.18f*in));
			/* light never clips hard: the more there is, the closer to white */
			uint32_t &to = c.px[long(Y)*c.w + X]; auto add = [] (uint32_t o, float l) { float const q = float(o)/255; return uint32_t(255*(1 - (1 - q)/(1 + l + l*l*0.9f))); };
			if (r + g + b < 0.004f) continue;
			to = add(to >> 16 & 255, r*fade) << 16 | add(to >> 8 & 255, g*fade) << 8 | add(to & 255, b*fade);
		}
	}

	/* k: points of the screen per unit; bowl: the round part that lies over the strings */
	void draw(Canvas &c, Host &h, float cx, float cy, float k, bool bowl)
	{
		if (k > 9) k = 9;
		/* while the window changes its size, the old one is stretched; a new one when it has come to rest */
		if (_want < k*0.995f || _want > k*1.005f) { _want = k; _since = h.ms(); }
		if ((_k < k*0.995f || _k > k*1.005f) && (_k == 0 || h.ms() - _since > 180)) _make(h, k);
		uint32_t const *p = _px[bowl]; if (!p) return;
		int const x0 = int(cx - HALF*k), y0 = int(cy - HALF*k);
		/* a shadow first, it stands in front of something; then the metal */
		int const sx = k > 1 ? int(2.4f*k) : 0, sy = k > 1 ? int(3.2f*k) : 0; long const n = _n; int const m = _k == k ? _n : int(2*HALF*k) + 2; bool const same = m == _n; auto at = [&] (int x, int y) -> uint32_t { if (!same) { x = int(float(x)*_k/k); y = int(float(y)*_k/k); } return x < _n && y < _n ? p[long(y)*n + x] : 0; };
		for (int y = 0; y < m + sy; y++) {
			int const Y = y0 + y; if (Y < c.top(0) || Y >= c.bottom(c.h)) continue;
			for (int x = 0; x < m + sx; x++) {
				int const X = x0 + x; if (X < 0 || X >= c.w) continue;
				uint32_t const v = at(x, y), a = v >> 24; uint32_t &to = c.px[long(Y)*c.w + X];
				if (a == 255) { to = v & 0xffffff; continue; }
				if (sx && y >= sy && x >= sx) { uint32_t const d = at(x - sx, y - sy) >> 24; if (d) { uint32_t const q = 256 - d*62/255; to = ((to & 0xff00ff)*q >> 8 & 0xff00ff) | ((to & 0xff00)*q >> 8 & 0xff00); } }
				if (a) { uint32_t const q = a + (a >> 7); to = (((v & 0xff00ff)*q + (to & 0xff00ff)*(256 - q)) >> 8 & 0xff00ff) | (((v & 0xff00)*q + (to & 0xff00)*(256 - q)) >> 8 & 0xff00); }
			}
		}
	}
};

} /* namespace App */
#endif
