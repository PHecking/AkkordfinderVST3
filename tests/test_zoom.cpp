// Prueft den Pinch-Zoom: Zeigerposition bleibt stehen, Grenzen, Zuruecksetzen. Schreibt Kontrollbilder.
#define main render_main
#include "render_ui.cpp"
#undef main
#include <cstdio>
struct Probe : CC { double bar9 = -1; const char* want = "9"; void text (const std::string& t, double x, double y, double z, bool b, uint32_t v) override { if (t == want && z == 10) bar9 = x - 5; CC::text (t, x, y, z, b, v); } };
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
	ck ("Untergrenze", !u.magnify (x0, 150, -.1)); double xf = shot ("/tmp/z2.png"); ck ("ganzes Stueck sichtbar", std::fabs (xf - (70 + 746 * 8 / 32.)) < .01);
	ck ("ausserhalb wirkungslos", !u.magnify (300, 400, .2)); ck ("Zuruecksetzen", u.resetZoom (300, 150) && !u.resetZoom (300, 150));
	// Playhead: Stueck beginnt im Projekt bei Viertel 64
	m.hostValid = true; m.hostPos = 64; auto cl = [&] (double x, double y) { u.mouseDown (x, y); return u.mouseUp (x, y); };
	double tt = 50; u.clock = [&] { return tt; }; u.tick ();
	ck ("Part ab Takt: plus", cl (850 - 40, 440) == Action::None && Model::startBar (m.song ()) == 2); cl (720, 440); cl (720, 440); ck ("nicht vor Takt 1", m.song ().origin == 0);
	u.mouseDown (810, 440); for (int i = 0; i < 60 * 3; ++i) { tt += 1 / 60.; u.tick (); } u.mouseUp (810, 440); int held = Model::startBar (m.song ()); ck ("Halten zaehlt weiter", held > 20 && held < 45); for (int i = 0; i < 60; ++i) { tt += 1 / 60.; u.tick (); } ck ("Loslassen stoppt", Model::startBar (m.song ()) == held);
	m.setStartBar (17); ck ("Takt 17", m.song ().origin == 64); { CC c; u.draw (c); } m.hostPos = 64; u.tick (); shot ("/tmp/p2.png");
	{ Model g; Ui v (g); std::vector<OutNote> w; for (auto& n : o) w.push_back ({n.on + 32, n.off + 32, n.pitch, 90}); Bytes z = writeMidi (Song {}, w, {}, "x", true); g.load (b.data (), b.size (), "A"); g.setStartBar (5); g.load (b.data (), b.size (), "A"); ck ("gleicher Part behaelt Takt", Model::startBar (g.song ()) == 5); g.load (z.data (), z.size (), "A"); ck ("Datei mit Leertakten: Position stimmt", g.song ().origin == 0); g.setStartBar (5); g.load (b.data (), b.size (), "B"); ck ("anderer Part: Takt 1", Model::startBar (g.song ()) == 1); g.load (z.data (), z.size (), "C"); CC c; v.draw (c); cairo_surface_write_to_png (c.s, "/tmp/p3.png"); }
	{ int v = m.settings ().midiOut; cl (640, 440); ck ("MIDI-Out umschaltbar", m.settings ().midiOut != v); cl (640, 440); ck ("Timeline oben rechts ohne Schaltflaeche", cl (760, 71) == Action::None && m.settings ().midiOut == v); }
	struct Head : CC { double x = -1; void line (double a, double b, double cx, double d, uint32_t v, double w) override { if (w == 1.5 && a == cx && d - b > 100) x = a; CC::line (a, b, cx, d, v, w); } };
	auto hx = [&] { Head c; u.draw (c); return c.x; };
	auto bar = [&] (int q) { Probe c; c.want = "25"; u.draw (c); (void)q; return c.bar9; };
	// Wiedergabe mit simulierter Uhr: DAW meldet nur alle 46 ms (2048 Samples), Anzeige laeuft mit 60 Hz
	double t = 100, rawT = 0; u.clock = [&] { return t; }; m.hostTempo = 120; double q0 = 64, t0 = t;
	auto start = [&] (double q) { m.hostPlaying = false; m.hostPos = q; t += .02; u.tick (); m.hostPlaying = true; q0 = q; t0 = t; };
	auto step = [&] { t += 1 / 60.; rawT = std::floor ((t - t0) / .0464) * .0464; m.hostPos = q0 + rawT * 2; return u.tick (); };
	const double mid = 70 + 373; auto near = [] (double a, double b, double e) { return std::fabs (a - b) < e; };
	u.wheel (0, 9999); start (64); double last = 0, maxStep = 0, minStep = 9; bool mono = true, still = true; int n = 0;
	for (; n < 60 * 6; ++n) { step (); double x = hx (); if (n > 5) { maxStep = std::max (maxStep, x - last); minStep = std::min (minStep, x - last); } mono = mono && x >= last - .01; last = x; }
	ck ("laeuft gleichmaessig bis zur Mitte", mono && near (last, 70 + 12 * 26, 4) && maxStep < 1.5 && minStep > .3);
	for (; n < 60 * 9; ++n) step ();
	double b0 = bar (0), bl = b0; maxStep = 0; minStep = 9; shot ("/tmp/p0.png");
	for (int i = 0; i < 60 * 4; ++i) { step (); still = still && near (hx (), mid, .6); double b = bar (0); if (b > 30 && bl > 30) { maxStep = std::max (maxStep, bl - b); minStep = std::min (minStep, bl - b); } bl = b; }
	shot ("/tmp/p1.png"); ck ("steht in der Mitte", still); ck ("Inhalt scrollt gleichmaessig", maxStep < 1.5 && minStep > .3); printf ("     Schrittweite %.2f bis %.2f Punkte je Bild\n", minStep, maxStep);
	start (64 + 120); for (int i = 0; i < 30; ++i) step (); ck ("am Ende laeuft er weiter bis zum Rand", hx () > mid + 100); for (int i = 0; i < 160; ++i) step (); ck ("letzter Takt sichtbar", hx () > 740 && hx () <= 817);
	start (64 + 40); step (); { double x = hx (); ck ("Sprung ausserhalb des Bildes: Mitte", near (x, mid, 3)); }
	for (int i = 0; i < 30; ++i) step (); u.wheel (0, 200); double s1 = hx (); for (int i = 0; i < 60; ++i) step (); ck ("von Hand gescrollt: kein Zurueckspringen", hx () > s1 + 30); for (int i = 0; i < 60 * 6; ++i) step (); ck ("spaeter wieder in der Mitte", near (hx (), mid, 1));
	u.wheel (0, 3000); for (int i = 0; i < 60; ++i) step (); { double x = hx (); ck ("weit weggescrollt: bleibt dort", x > 816 || x < 70); }
	start (64 + 60); for (int i = 0; i < 20; ++i) step (); u.magnify (300, 150, .5); ck ("Zoom bei Wiedergabe um den Playhead", near (hx (), mid, 1)); for (int i = 0; i < 90; ++i) step (); ck ("bleibt danach in der Mitte", near (hx (), mid, 1));
	u.resetZoom (300, 150); start (64 + 8); for (int i = 0; i < 60; ++i) step (); q0 = 64 + 8; t0 = t; step (); step (); ck ("Loop: springt sofort zurueck", hx () > 70 && hx () < 70 + 11 * 26);
	{ start (64 + 60); for (int i = 0; i < 40; ++i) step (); u.mouseDown (400, 265); u.mouseUp (400, 265); double e = bar (0), x = hx (); for (int i = 0; i < 60; ++i) { step (); }
		ck ("Editor offen: Inhalt steht", u.editing () && near (bar (0), e, .01) && hx () > x + 20); u.mouseDown (400, 265); u.mouseUp (400, 265); }
	m.hostPlaying = false; t += 1; u.tick (); m.hostPos = 10; u.tick (); ck ("ausserhalb des Stuecks unsichtbar", hx () < 0); ck ("Ruhe ohne Bewegung", !u.tick ());
	return bad;
}
