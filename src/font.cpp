// Schriftzug im Plugin-Kopf: Academico Bold (Steinberg, SIL Open Font License 1.1, siehe schrift/OFL.txt).
// Die unveraenderte OTF-Datei steckt im Plugin. Hier werden daraus Umrisse, Laufweiten und Unterschneidung
// gelesen und als Pfad gezeichnet, damit auf keinem System eine Schrift installiert werden muss.
#include "ui.h"
#include <algorithm>
#include <cmath>
#include <map>

#ifdef __APPLE__
#define AKF_SYM(n) "_" #n
#define AKF_SEC ".section __TEXT,__const\n"
#define AKF_END ".text\n"
#elif defined(_WIN32)
#define AKF_SYM(n) #n
#define AKF_SEC ".section .rdata,\"dr\"\n"
#define AKF_END ".text\n"
#else
#define AKF_SYM(n) #n
#define AKF_SEC ".pushsection .rodata\n"
#define AKF_END ".popsection\n"
#endif
#if defined(__APPLE__)
#define AKF_HIDE(n) ".private_extern " AKF_SYM (n) "\n"
#elif defined(_WIN32)
#define AKF_HIDE(n) ""
#else
#define AKF_HIDE(n) ".hidden " AKF_SYM (n) "\n"
#endif
#define AKF_BIN(n, file) __asm__ (AKF_SEC ".globl " AKF_SYM (n) "\n" AKF_HIDE (n) \
	".balign 16\n" AKF_SYM (n) ":\n.incbin \"" file "\"\n.balign 16\n" AKF_END)
AKF_BIN (akf_font_bold, "schrift/Academico-Bold.otf");
extern "C" {
extern const uint8_t akf_font_bold[];
}

namespace akf {
namespace {
struct Font {
	struct Index { size_t count = 0, offs = 0, data = 0, end = 0; int sz = 1; };
	struct Glyph { double adv = 0; Outline o; };
	const uint8_t* d; size_t n;
	size_t gpos = 0;
	std::vector<Glyph> glyphs;
	std::map<uint32_t, int> chars;
	Index cs, gs, ls;

	// Lesen ausserhalb der Datei ergibt 0
	uint32_t u (size_t p, int k) const { uint32_t v = 0; for (int i = 0; i < k; ++i) v = v << 8 | (p + (size_t)i < n ? d[p + (size_t)i] : 0); return v; }
	uint32_t u16 (size_t p) const { return u (p, 2); }
	int s16 (size_t p) const { return (int16_t)u (p, 2); }
	size_t table (const char* tag) const
	{
		for (uint32_t i = 0; i < u16 (4); ++i) { const size_t e = 12 + 16 * i; if (e + 16 <= n && std::string ((const char*)d + e, 4) == tag) return u (e + 8, 4); }
		return 0;
	}
	Index index (size_t p) const
	{
		Index x; x.count = u16 (p); x.end = p + 2;
		if (!x.count) return x;
		x.sz = (int)u (p + 2, 1); x.offs = p + 3; x.data = x.offs + (x.count + 1) * (size_t)x.sz - 1;
		x.end = x.data + u (x.offs + x.count * (size_t)x.sz, x.sz);
		return x;
	}
	std::pair<size_t, size_t> item (const Index& x, size_t i) const
	{
		if (i >= x.count) return {0, 0};
		return {x.data + u (x.offs + i * (size_t)x.sz, x.sz), x.data + u (x.offs + (i + 1) * (size_t)x.sz, x.sz)};
	}
	std::map<int, std::vector<double>> dict (size_t p, size_t e) const
	{
		std::map<int, std::vector<double>> m; std::vector<double> st;
		while (p < e) {
			const int b = (int)u (p++, 1);
			if (b <= 21) { int op = b; if (b == 12) op = 1200 + (int)u (p++, 1); m[op] = st; st.clear (); }
			else if (b == 28) { st.push_back (s16 (p)); p += 2; }
			else if (b == 29) { st.push_back ((int32_t)u (p, 4)); p += 4; }
			else if (b == 30) { while (p < e) { const uint32_t v = u (p++, 1); if ((v & 15) == 15 || v >> 4 == 15) break; } st.push_back (0); } // Kommazahl, hier nie gebraucht
			else if (b <= 246) st.push_back (b - 139);
			else if (b <= 250) st.push_back ((b - 247) * 256 + (int)u (p++, 1) + 108);
			else if (b <= 254) st.push_back (-(b - 251) * 256 - (int)u (p++, 1) - 108);
		}
		return m;
	}

	// Umriss eines Zeichens (Type-2-Charstring) in Geviert-Einheiten, y nach unten
	struct Run { std::vector<double> st; double x = 0, y = 0; int hints = 0; bool open = false, done = false; int steps = 0; };
	void run (Run& r, Outline& o, size_t p, size_t e, int depth) const
	{
		auto& s = r.st;
		auto pt = [&] (double dx, double dy) { r.x += dx; r.y += dy; o.pts.push_back ({r.x / 1000, -r.y / 1000}); };
		auto line = [&] (double dx, double dy) { o.ops += 'L'; pt (dx, dy); };
		auto curve = [&] (double a, double b, double c, double f, double g, double h) { o.ops += 'C'; pt (a, b); pt (c, f); pt (g, h); };
		auto move = [&] (double dx, double dy) { if (r.open) o.ops += 'Z'; r.open = true; o.ops += 'M'; pt (dx, dy); };
		while (p < e && !r.done && ++r.steps < 100000) {
			const int b = (int)u (p++, 1);
			if (b >= 32 || b == 28) {
				if (b == 28) { s.push_back (s16 (p)); p += 2; }
				else if (b <= 246) s.push_back (b - 139);
				else if (b <= 250) s.push_back ((b - 247) * 256 + (int)u (p++, 1) + 108);
				else if (b <= 254) s.push_back (-(b - 251) * 256 - (int)u (p++, 1) - 108);
				else { s.push_back ((int32_t)u (p, 4) / 65536.); p += 4; }
				continue;
			}
			const size_t k = s.size (); size_t i = 0;
			auto at = [&] (size_t q) { return q < k ? s[q] : 0.; };
			switch (b) {
				case 1: case 3: case 18: case 23: r.hints += (int)(k / 2); break;
				case 19: case 20: r.hints += (int)(k / 2); p += (size_t)(r.hints + 7) / 8; break;
				case 21: if (k >= 2) move (s[k - 2], s[k - 1]); break;
				case 22: if (k) move (s[k - 1], 0); break;
				case 4: if (k) move (0, s[k - 1]); break;
				case 5: for (; i + 2 <= k; i += 2) line (s[i], s[i + 1]); break;
				case 6: case 7: for (bool h = b == 6; i < k; ++i, h = !h) h ? line (s[i], 0) : line (0, s[i]); break;
				case 8: case 24: for (; i + 6 <= k; i += 6) curve (s[i], s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5]); if (b == 24) line (at (i), at (i + 1)); break;
				case 25: for (; i + 8 <= k; i += 2) line (s[i], s[i + 1]); curve (at (i), at (i + 1), at (i + 2), at (i + 3), at (i + 4), at (i + 5)); break;
				case 26: { double d1 = k & 1 ? s[i++] : 0; for (; i + 4 <= k; i += 4) { curve (d1, s[i], s[i + 1], s[i + 2], 0, s[i + 3]); d1 = 0; } break; }
				case 27: { double d1 = k & 1 ? s[i++] : 0; for (; i + 4 <= k; i += 4) { curve (s[i], d1, s[i + 1], s[i + 2], s[i + 3], 0); d1 = 0; } break; }
				case 30: case 31:
					for (bool h = b == 31; i + 4 <= k; i += 4, h = !h) {
						const double last = k - i == 5 ? s[i + 4] : 0;
						h ? curve (s[i], 0, s[i + 1], s[i + 2], last, s[i + 3]) : curve (0, s[i], s[i + 1], s[i + 2], s[i + 3], last);
					}
					break;
				case 10: case 29: {
					if (!k || depth > 9) { r.done = true; break; }
					const Index& x = b == 10 ? ls : gs;
					const int q = (int)s.back () + (x.count < 1240 ? 107 : x.count < 33900 ? 1131 : 32768);
					s.pop_back ();
					const auto it = item (x, q < 0 ? x.count : (size_t)q);
					run (r, o, it.first, it.second, depth + 1);
					continue; // Stapel bleibt erhalten
				}
				case 11: return;
				case 14: r.done = true; break;
				default: break;
			}
			s.clear ();
		}
		if (depth == 0 && r.open) o.ops += 'Z';
	}

	explicit Font (const uint8_t* data) : d (data), n (12)
	{
		n = 12 + 16 * u16 (4);
		size_t size = 0; // Dateilaenge steht im Tabellenverzeichnis
		for (size_t e = 12; e < n; e += 16) size = std::max<size_t> (size, u (e + 8, 4) + u (e + 12, 4));
		n = size;
		const size_t cff = table ("CFF "), cmap = table ("cmap"), hmtx = table ("hmtx"), hhea = table ("hhea");
		const Index top = index (index (cff + u (cff + 2, 1)).end), str = index (top.end);
		gs = index (str.end);
		const auto td = item (top, 0);
		auto D = dict (td.first, td.second);
		if (D[17].empty () || D[18].size () < 2) return;
		cs = index (cff + (size_t)D[17][0]);
		const size_t priv = cff + (size_t)D[18][1];
		auto P = dict (priv, priv + (size_t)D[18][0]);
		if (!P[19].empty ()) ls = index (priv + (size_t)P[19][0]);
		const size_t hm = std::max<size_t> (1, u16 (hhea + 34));
		glyphs.resize (cs.count);
		for (size_t g = 0; g < cs.count; ++g) {
			glyphs[g].adv = u16 (hmtx + 4 * std::min (g, hm - 1)) / 1000.;
			Run r; const auto it = item (cs, g); run (r, glyphs[g].o, it.first, it.second, 0);
		}
		for (uint32_t t = 0; t < u16 (cmap + 2); ++t) {
			const size_t s = cmap + u (cmap + 4 + 8 * t + 4, 4);
			if (u16 (cmap + 4 + 8 * t) != 3 || u16 (s) != 4) continue;
			const size_t sc = u16 (s + 6) / 2, en = s + 14, st = en + 2 * sc + 2, de = st + 2 * sc, ra = de + 2 * sc;
			for (size_t i = 0; i < sc; ++i)
				for (uint32_t c = u16 (st + 2 * i); c <= u16 (en + 2 * i) && c < 0xffff; ++c) {
					const uint32_t ro = u16 (ra + 2 * i);
					uint32_t g = ro ? u16 (ra + 2 * i + ro + 2 * (c - u16 (st + 2 * i))) : c;
					if (g || !ro) g = (g + u16 (de + 2 * i)) & 0xffff;
					if (g && g < glyphs.size ()) chars[c] = (int)g;
				}
		}
		gpos = table ("GPOS");
	}

	int coverage (size_t p, int g) const
	{
		const uint32_t c = u16 (p + 2);
		for (uint32_t i = 0; i < c; ++i) {
			if (u16 (p) == 1) { if ((int)u16 (p + 4 + 2 * i) == g) return (int)i; }
			else { const size_t r = p + 4 + 6 * i; if (g >= (int)u16 (r) && g <= (int)u16 (r + 2)) return (int)u16 (r + 4) + g - (int)u16 (r); }
		}
		return -1;
	}
	int cls (size_t p, int g) const
	{
		if (u16 (p) == 1) { const int i = g - (int)u16 (p + 2); return i >= 0 && i < (int)u16 (p + 4) ? (int)u16 (p + 6 + 2 * (size_t)i) : 0; }
		for (uint32_t i = 0; i < u16 (p + 2); ++i) { const size_t r = p + 4 + 6 * i; if (g >= (int)u16 (r) && g <= (int)u16 (r + 2)) return (int)u16 (r + 4); }
		return 0;
	}
	// Unterschneidung: einziger Lookup der Schrift, Paarpositionierung mit reiner Laufweitenaenderung
	double kern (int a, int b) const
	{
		if (!gpos) return 0;
		const size_t ll = gpos + u16 (gpos + 8), lk = ll + u16 (ll + 2);
		if (!u16 (ll) || u16 (lk) != 2) return 0;
		for (uint32_t i = 0; i < u16 (lk + 4); ++i) {
			const size_t s = lk + u16 (lk + 6 + 2 * i);
			if (u16 (s + 4) != 4 || u16 (s + 6) != 0) continue;
			const int c = coverage (s + u16 (s + 2), a);
			if (c < 0) continue;
			if (u16 (s) == 1) {
				const size_t ps = s + u16 (s + 10 + 2 * (size_t)c);
				for (uint32_t k = 0; k < u16 (ps); ++k) if ((int)u16 (ps + 2 + 4 * k) == b) return s16 (ps + 4 + 4 * k) / 1000.;
			} else if (u16 (s) == 2) {
				const size_t c1 = (size_t)cls (s + u16 (s + 8), a), c2 = (size_t)cls (s + u16 (s + 10), b);
				return s16 (s + 16 + 2 * (c1 * u16 (s + 14) + c2)) / 1000.;
			}
		}
		return 0;
	}
};

const Font& font ()
{
	static const Font f (akf_font_bold);
	return f;
}

// Ruft fn (Zeichennummer, x) fuer jedes Zeichen auf und gibt die Gesamtbreite zurueck, alles in Geviert
template <class F> double layout (const Font& f, const std::string& s, F fn)
{
	double x = 0; int prev = -1;
	for (size_t i = 0; i < s.size ();) {
		const uint8_t c = (uint8_t)s[i];
		const int k = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
		uint32_t v = k == 1 ? c : c & (0xffu >> (k + 1));
		for (int j = 1; j < k; ++j) v = v << 6 | (i + (size_t)j < s.size () ? (uint8_t)s[i + (size_t)j] & 63u : 0u);
		i += (size_t)k;
		auto it = f.chars.find (v);
		if (it == f.chars.end ()) it = f.chars.find ('?');
		if (it == f.chars.end ()) continue;
		if (prev >= 0) x += f.kern (prev, it->second);
		prev = it->second;
		fn (prev, x);
		x += f.glyphs[(size_t)prev].adv;
	}
	return x;
}
}

double Canvas::titleWidth (const std::string& s, double size) { return layout (font (), s, [] (int, double) {}) * size; }

void Canvas::title (const std::string& s, double x, double y, double size, uint32_t rgba)
{
	const Font& f = font ();
	// Grundlinie auf ganze Bildpunkte, sonst werden die Serifen unscharf
	const double base = std::round ((y + size * .95) * pixel) / pixel;
	Outline o;
	layout (f, s, [&] (int g, double gx) {
		const Outline& q = f.glyphs[(size_t)g].o;
		o.ops += q.ops;
		for (auto& p : q.pts) o.pts.push_back ({x + (gx + p.first) * size, base + p.second * size});
	});
	if (!o.ops.empty ()) fillOutline (o, rgba);
}

} // namespace akf
