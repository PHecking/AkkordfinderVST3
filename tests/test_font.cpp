// Gibt Laufweiten und Umrisse der eingebetteten Schrift aus, zum Vergleich mit einem anderen Leseprogramm.
#include "../src/ui.h"
#include <cstdio>
using namespace akf;
struct C : Canvas {
	void fill (Rect, uint32_t, double) override {} void stroke (Rect, uint32_t, double, double, bool) override {} void line (double, double, double, double, uint32_t, double) override {}
	void circle (double, double, double, uint32_t) override {} void gradient (Rect, uint32_t, uint32_t, double) override {} void pushClip (Rect) override {} void popClip () override {}
	void text (const std::string&, double, double, double, bool, uint32_t) override {} double textWidth (const std::string&, double, bool) override { return 0; }
	void fillOutline (const Outline& o, uint32_t) override { double a = 1e9, b = 1e9, c = -1e9, d = -1e9; for (auto& p : o.pts) { a = std::min (a, p.first); c = std::max (c, p.first); b = std::min (b, p.second); d = std::max (d, p.second); } printf ("%zu %zu %.2f %.2f %.2f %.2f\n", o.ops.size (), o.pts.size (), a, b, c, d); }
};
int main (int n, char** v) { C c; for (int i = 1; i < n; ++i) { printf ("%.3f ", Canvas::titleWidth (v[i], 1000)); c.title (v[i], 0, 0, 1000, 255); } }
