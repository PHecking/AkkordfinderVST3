// Prueft den Pinch-Zoom: Zeigerposition bleibt stehen, Grenzen, Zuruecksetzen. Schreibt Kontrollbilder.
#define main render_main
#include "render_ui.cpp"
#undef main
#include <cstdio>
struct Probe : CC { double bar9 = -1; void text (const std::string& t, double x, double y, double z, bool b, uint32_t v) override { if (t == "9" && z == 10) bar9 = x - 5; CC::text (t, x, y, z, b, v); } };
int main ()
{
	Model m; Ui u (m); Song s; std::vector<OutNote> o; int r[4][3] = {{60,64,67},{57,60,64},{59,62,67},{58,62,65}};
	for (int b = 0; b < 32; ++b) for (int p : r[b % 4]) o.push_back ({b * 4., b * 4 + 3.9, p, 90});
	s.normalize (); Bytes b = writeMidi (s, o, {}, "x", true); m.load (b.data (), b.size (), "Lang");
	int bad = 0; auto ck = [&] (const char* n, bool ok) { bad += !ok; printf ("%s %s\n", ok ? "ok  " : "FAIL", n); };
	auto shot = [&] (const char* f) { Probe c; u.draw (c); cairo_surface_write_to_png (c.s, f); return c.bar9; };
	shot ("/tmp/z0.png"); u.wheel (0, -500); double x0 = shot ("/tmp/z0.png");
	for (int i = 0; i < 10; ++i) u.magnify (x0, 150, .06);
	double x1 = shot ("/tmp/z1.png"); ck ("Takt unter dem Zeiger bleibt stehen", std::fabs (x1 - x0) < .01);
	for (int i = 0; i < 200; ++i) u.magnify (x0, 150, .1);
	ck ("Obergrenze", !u.magnify (x0, 150, .1));
	for (int i = 0; i < 200; ++i) u.magnify (x0, 150, -.1);
	ck ("Untergrenze", !u.magnify (x0, 150, -.1)); double xf = shot ("/tmp/z2.png"); ck ("ganzes Stueck sichtbar", std::fabs (xf - (24 + 792 * 8 / 32.)) < .01);
	ck ("ausserhalb wirkungslos", !u.magnify (300, 400, .2)); ck ("Zuruecksetzen", u.resetZoom (300, 150) && !u.resetZoom (300, 150));
	// Playhead: Stueck beginnt im Projekt bei Viertel 64
	m.hostValid = true; m.hostPos = 64; auto cl = [&] (double x, double y) { u.mouseDown (x, y); return u.mouseUp (x, y); };
	ck ("Beginn = Cursor", cl (766, 440) == Action::Changed && m.song ().origin == 64); u.tick (); shot ("/tmp/p0.png");
	{ int v = m.settings ().midiOut; cl (640, 440); ck ("MIDI-Out umschaltbar", m.settings ().midiOut != v); cl (640, 440); ck ("Timeline oben rechts ohne Schaltflaeche", cl (760, 71) == Action::None && m.settings ().midiOut == v); }
	m.hostPlaying = true; int frames = 0; bool lost = false; double lastX = -1; int pages = 0;
	struct Head : CC { double x = -1; void line (double a, double b, double cx, double d, uint32_t v, double w) override { if (w == 1.5 && a == cx) x = a; CC::line (a, b, cx, d, v, w); } };
	for (double q = 0; q < 127.9; q += .0667 * 1.2) { m.hostPos = 64 + q; if (u.tick ()) ++frames; if (std::fmod (q, 4) < .08) { Head c; u.draw (c); if (c.x < 24 || c.x > 816) lost = true; if (c.x < lastX) ++pages; lastX = c.x; if (q > 36 && q < 40) cairo_surface_write_to_png (c.s, "/tmp/p1.png"); } }
	ck ("Playhead bleibt im Bild, blaettert um", !lost && pages >= 3 && pages <= 8 && frames > 500);
	m.hostPos = 64 + 8; u.tick (); u.wheel (0, -2000); for (double q = 8; q < 16; q += .1) { m.hostPos = 64 + q; u.tick (); } { Head c; u.draw (c); ck ("Weggescrollt: springt nicht zurueck", c.x > 816 || c.x < 24); }
	m.hostPos = 64 + 4; u.tick (); { Head c; u.draw (c); ck ("Sprung holt Playhead zurueck", c.x >= 24 && c.x <= 816); }
	m.hostPos = 10; u.tick (); { Head c; u.draw (c); ck ("ausserhalb des Stuecks unsichtbar", c.x < 0); } ck ("Ruhe ohne Bewegung", !u.tick ());
	return bad;
}
