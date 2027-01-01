// Zeichnet die Oberflaeche mit Cairo in PNG-Dateien (nur zur Kontrolle des Layouts).
#include "../src/ui.h"
#include <cairo/cairo.h>
#include <algorithm>
#include <cmath>
using namespace akf;
int gW = Ui::kW, gH = Ui::kH; double gS = 1;
struct CC : Canvas {
	cairo_surface_t* s = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, gW * 2, gH * 2); cairo_t* c = cairo_create (s);
	CC () { cairo_scale (c, 2 * gS, 2 * gS); }
	void col (uint32_t v) { cairo_set_source_rgba (c, (v >> 24) / 255., (v >> 16 & 255) / 255., (v >> 8 & 255) / 255., (v & 255) / 255.); }
	void path (Rect r, double q) { q = std::min ({q, r.w / 2, r.h / 2}); cairo_new_path (c); if (q <= 0) { cairo_rectangle (c, r.x, r.y, r.w, r.h); return; } cairo_arc (c, r.x + r.w - q, r.y + q, q, -M_PI / 2, 0); cairo_arc (c, r.x + r.w - q, r.y + r.h - q, q, 0, M_PI / 2); cairo_arc (c, r.x + q, r.y + r.h - q, q, M_PI / 2, M_PI); cairo_arc (c, r.x + q, r.y + q, q, M_PI, 1.5 * M_PI); cairo_close_path (c); }
	void fill (Rect r, uint32_t v, double q) override { col (v); path (r, q); cairo_fill (c); }
	void stroke (Rect r, uint32_t v, double q, double w, bool d) override { col (v); path (r, q); cairo_set_line_width (c, w); double ds[] = {6, 5}; cairo_set_dash (c, ds, d ? 2 : 0, 0); cairo_stroke (c); }
	void line (double a, double b, double x, double y, uint32_t v, double w) override { col (v); cairo_set_dash (c, nullptr, 0, 0); cairo_set_line_width (c, w); cairo_move_to (c, a, b); cairo_line_to (c, x, y); cairo_stroke (c); }
	void circle (double x, double y, double r, uint32_t v) override { col (v); cairo_new_path (c); cairo_arc (c, x, y, r, 0, 7); cairo_fill (c); }
	void font (double z, bool b) { cairo_select_font_face (c, "Helvetica", CAIRO_FONT_SLANT_NORMAL, b ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL); cairo_set_font_size (c, z); }
	void text (const std::string& t, double x, double y, double z, bool b, uint32_t v) override { font (z, b); col (v); cairo_move_to (c, x, y + z * .95); cairo_show_text (c, t.c_str ()); }
	double textWidth (const std::string& t, double z, bool b) override { font (z, b); cairo_text_extents_t e; cairo_text_extents (c, t.c_str (), &e); return e.x_advance; }
	void fillOutline (const Outline& o, uint32_t v) override
	{
		col (v); cairo_new_path (c);
		auto p = o.pts.begin ();
		for (char k : o.ops) {
			if (k == 'M') { cairo_move_to (c, p->first, p->second); ++p; }
			else if (k == 'L') { cairo_line_to (c, p->first, p->second); ++p; }
			else if (k == 'C') { cairo_curve_to (c, p[0].first, p[0].second, p[1].first, p[1].second, p[2].first, p[2].second); p += 3; }
			else cairo_close_path (c);
		}
		cairo_fill (c);
	}
	void gradient (Rect r, uint32_t a, uint32_t b, double q) override
	{
		if (r.w <= 0 || r.h <= 0) return;
		// Ecke zu Ecke; die Farblinien stehen senkrecht auf der Diagonalen wie bei Core Graphics
		cairo_pattern_t* g = cairo_pattern_create_linear (r.x, r.y, r.x + r.w, r.y + r.h);
		for (int i = 0; i < 2; ++i) { const uint32_t v = i ? b : a; cairo_pattern_add_color_stop_rgba (g, i, (v >> 24) / 255., (v >> 16 & 255) / 255., (v >> 8 & 255) / 255., (v & 255) / 255.); }
		cairo_set_source (c, g); path (r, q); cairo_fill (c);
		cairo_pattern_destroy (g);
	}
	void pushClip (Rect r) override { cairo_save (c); cairo_rectangle (c, r.x, r.y, r.w, r.h); cairo_clip (c); }
	void popClip () override { cairo_restore (c); }
};
int main ()
{
	Model m; Ui u (m);
	{ CC c; u.draw (c); cairo_surface_write_to_png (c.s, "/tmp/ui1.png"); }
	Song s; int ch[8][5] = {{38,53,57,60,64},{43,53,57,59,64},{36,52,55,59,62},{45,55,60,64,67},{38,53,57,60,64},{43,53,57,59,64},{47,57,59,62,65},{46,57,58,62,65}};
	std::vector<OutNote> o; for (int b = 0; b < 8; ++b) { for (int k = 0; k < 5; ++k) o.push_back ({b * 4., b * 4. + 3.8, ch[b][k], 90}); for (int k = 0; k < 8; ++k) o.push_back ({b * 4 + k * .5, b * 4 + k * .5 + .4, 72 + ch[b][1 + k * 3 % 4] % 12, 90}); }
	s.normalize (); Bytes b = writeMidi (s, o, {}, "x", true); m.load (b.data (), b.size (), "Strophe");
	{ CC c; u.draw (c); u.mouseDown (500, 320); u.draw (c); cairo_surface_write_to_png (c.s, "/tmp/ui2.png"); }
	auto click = [&] (double x, double y) { u.mouseDown (x, y); u.mouseUp (x, y); };
	for (int i = 0; i < 8; ++i) { Settings q = m.settings (); q.theme = i; m.setSettings (q); if (i % 2) click (500, 28); CC c; u.draw (c); if (i % 2) click (500, 28); cairo_surface_write_to_png (c.s, ("/tmp/th" + std::to_string (i) + ".png").c_str ()); }
	{ Settings q; q.depth = 2; m.setSettings (q); }
	int sz[3][2] = {{1500, 520}, {630, 353}, {900, 760}};
	for (int i = 0; i < 3; ++i) { gW = sz[i][0]; gH = sz[i][1]; u.setSize (gW, gH); gS = u.scale (); CC c; u.draw (c); cairo_surface_write_to_png (c.s, ("/tmp/sz" + std::to_string (i) + ".png").c_str ()); }
	gW = Ui::kW; gH = Ui::kH; u.setSize (gW, gH); gS = 1;
	click (740 - 60, 28); if (m.song ().notes.size ()) return 1; { CC c; u.draw (c); cairo_surface_write_to_png (c.s, "/tmp/ui3.png"); }
	return 0;
}
