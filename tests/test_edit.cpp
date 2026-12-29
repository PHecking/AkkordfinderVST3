// Bedient den Akkord-Editor ueber die Oberflaeche und prueft Akkorde, MIDI-Noten und Grenzen.
#define main render_main
#include "render_ui.cpp"
#undef main
#include <cstdio>
struct Pos : CC { // merkt sich, wo Beschriftungen gezeichnet werden
	std::vector<std::pair<std::string, std::pair<double, double>>> t;
	void text (const std::string& s, double x, double y, double z, bool b, uint32_t v) override { t.push_back ({s, {x + 3, y + 5}}); CC::text (s, x, y, z, b, v); }
};
int main ()
{
	Model m; Ui u (m); Song s; std::vector<OutNote> o; int r[4][3] = {{60,64,67},{57,60,64},{53,57,60},{55,59,62}};
	for (int b = 0; b < 8; ++b) for (int p : r[b % 4]) o.push_back ({b * 4., b * 4 + 3.9, p, 90});
	s.normalize (); Bytes b = writeMidi (s, o, {}, "x", true); m.load (b.data (), b.size (), "Test");
	int bad = 0; auto names = [&] { std::string x; for (auto& c : m.analysis ().chords) { char t[64]; snprintf (t, 64, "%s%s@%g-%g", x.empty () ? "" : " ", c.name.c_str (), c.on, c.off); x += t; if (c.on >= 12) break; } return x; };
	auto ck = [&] (const char* n, std::string g, std::string e) { bool ok = g == e; bad += !ok; printf ("%s %s: %s\n", ok ? "ok  " : "FAIL", n, g.c_str ()); if (!ok) printf ("     erwartet %s\n", e.c_str ()); };
	auto click = [&] (double x, double y) { u.mouseDown (x, y); return u.mouseUp (x, y); };
	auto shot = [&] (const char* f) { CC c; u.draw (c); cairo_surface_write_to_png (c.s, f); };
	// Schaltflaeche anhand der Beschriftung druecken; Zeile ueber y-Bereich (Grundton/Bass gleich beschriftet)
	auto press = [&] (const std::string& l, double y0 = 82, double y1 = 245) { Pos c; u.draw (c); for (auto& p : c.t) if (p.first == l && p.second.second > y0 && p.second.second < y1 && (p.second.second > 110 || p.second.first > 300)) { click (p.second.first, p.second.second); return; } printf ("Knopf fehlt: %s\n", l.c_str ()); ++bad; };
	const double k = 746 / 32., X0 = 70, Y = 265; auto X = [&] (double q) { return X0 + q * k; };
	{ CC c; u.draw (c); }
	const char* start = "C@0-4 Am@4-8 F@8-12 G@12-16"; ck ("Start", names (), start);
	click (X (6), Y); shot ("/tmp/e1.png");
	press ("D", 105, 130); press ("m9"); ck ("Grundton und Typ", names (), "C@0-4 Dm9@4-8 F@8-12 G@12-16");
	press ("F", 205, 245); ck ("Slash-Bass", names (), "C@0-4 Dm9/F@4-8 F@8-12 G@12-16"); shot ("/tmp/e2.png");
	{ auto v = voice (m.analysis (), m.settings ()); std::string x; for (auto& n : v) if (n.on == 4) x += std::to_string (n.pitch) + " "; ck ("klingende Noten", x, "50 53 57 60 64 41 "); }
	{ Settings q = m.settings (); q.depth = 0; m.setSettings (q); ck ("bleibt bei anderer Akkordtiefe", names (), "C@0-4 Dm9/F@4-8 F@8-12 G@12-16"); }
	{ Settings q = m.settings (); q.bass = 0; m.setSettings (q); ck ("ohne Basston", names (), "C@0-4 Dm9@4-8 F@8-12 G@12-16"); q.bass = 1; q.depth = 1; m.setSettings (q); }
	press ("Automatik"); ck ("Automatik", names (), start);
	{ CC c; u.draw (c); } press ("R\xC3\xBC" "ckg\xC3\xA4ngig"); ck ("Rueckgaengig", names (), "C@0-4 Dm9/F@4-8 F@8-12 G@12-16");
	for (int i = 0; i < 3; ++i) press ("R\xC3\xBC" "ckg\xC3\xA4ngig"); ck ("alles zurueck", names (), start);
	press ("Teilen"); ck ("Teilen", names (), "C@0-4 Am@4-6 Am@6-8 F@8-12 G@12-16"); press ("E", 105, 130); ck ("linke Haelfte aendern", names (), "C@0-4 Em@4-6 Am@6-8 F@8-12 G@12-16");
	press ("Verbinden"); ck ("Verbinden", names (), "C@0-4 Em@4-8 F@8-12 G@12-16"); press ("Entfernen"); ck ("Entfernen", names (), "C@0-4 F@8-12 G@12-16");
	click (X (6), Y); ck ("Luecke fuellen", names (), "C@0-4 C@4-8 F@8-12 G@12-16"); press ("Fertig");
	auto drag = [&] (double a, double c) { u.mouseDown (X (a), Y); for (int i = 1; i <= 10; ++i) u.mouseDragged (X (a + (c - a) * i / 10), Y); u.mouseUp (X (c), Y); };
	while (m.undoEdit ()) {} { CC c; u.draw (c); }
	drag (4, 2.1); ck ("Grenze ziehen, rastet ein", names (), "C@0-2 Am@2-8 F@8-12 G@12-16"); drag (2, 10); ck ("ueber Nachbarn hinweg", names (), "C@0-10 F@10-12 G@12-16");
	m.undoEdit (); m.undoEdit (); ck ("je Ziehen ein Schritt", names () + (m.canUndoEdit () ? "?" : ""), start);
	{ CC c; u.draw (c); } u.mouseDown (X (4), Y); u.mouseDragged (X (6), Y); u.mouseDragged (X (4), Y); u.mouseUp (X (4), Y); ck ("hin und zurueck", names () + (m.canUndoEdit () ? "?" : ""), start);
	{ // Raster "pro Takt": jeder Akkord ist genau einen Schritt lang
		Settings q = m.settings (); q.grid = kBar; m.setSettings (q); { CC c; u.draw (c); } drag (4, 7.5); ck ("pro Takt nach rechts", names (), "C@0-8 F@8-12 G@12-16"); m.undoEdit (); { CC c; u.draw (c); } drag (8, 4.6); ck ("pro Takt nach links", names (), "C@0-4 F@4-12 G@12-16"); m.undoEdit ();
		q.grid = kEighth; m.setSettings (q); { CC c; u.draw (c); } drag (4, 5.4); ck ("Achtel", names (), "C@0-5.5 Am@5.5-8 F@8-12 G@12-16"); m.undoEdit ();
		q.grid = kHalfBar; m.setSettings (q); { CC c; u.draw (c); } drag (4, 5.4); ck ("halber Takt", names (), "C@0-6 Am@6-8 F@8-12 G@12-16"); m.undoEdit (); q.grid = kQuarter; m.setSettings (q); CC c; u.draw (c); }
	ck ("Zeiger ueber Grenze", u.mouseMoved (X (4) + 6, Y) && u.overBorder () && u.mouseMoved (X (6), Y) && !u.overBorder () ? "ok" : "?", "ok");
	u.mouseMoved (X (4), Y); shot ("/tmp/b1.png"); u.mouseDown (X (4), Y); u.mouseDragged (X (6), Y); shot ("/tmp/b2.png"); u.mouseDragged (X (4), Y); u.mouseUp (X (4), Y); { CC c; u.draw (c); }
	click (X (4) + 5, Y); ck ("Klick nahe der Grenze waehlt aus", u.editing () ? "ok" : "?", "ok"); { CC c; u.draw (c); } press ("Fertig");
	click (X (6), Y); press ("Entfernen"); { CC c; u.draw (c); } drag (4, 6); ck ("in Luecke ziehen", names (), "C@0-6 F@8-12 G@12-16"); drag (6, 3); ck ("Luecke bleibt leer", names (), "C@0-3 F@8-12 G@12-16"); drag (8, 5); ck ("linker Rand", names (), "C@0-3 F@5-12 G@12-16");
	// alle entfernen: Stueck bleibt bearbeitbar
	{ Edit e; e.none = true; e.off = 32; std::vector<Edit> v; paintEdit (v, e); m.setEdits (v, true); CC c; u.draw (c); click (X (1), Y); ck ("leere Spur neu fuellen", names (), "C@0-4"); }
	{ // Pfeiltasten
		m.setEdits ({}, false); press ("Fertig"); { CC c; u.draw (c); } ck ("ohne Editor nicht verbraucht", u.moveFocus (1) ? "?" : "ok", "ok");
		click (X (1), Y); press ("D", 105, 130); u.moveFocus (1); { CC c; u.draw (c); } press ("m7"); u.moveFocus (1); { CC c; u.draw (c); } press ("maj7"); u.moveFocus (-1); { CC c; u.draw (c); } press ("H", 105, 130);
		ck ("Aendern und weiterspringen", names (), "D@0-4 Hm7@4-8 Fmaj7@8-12 G@12-16"); u.moveFocus (-1); u.moveFocus (-1); u.moveFocus (-1); { CC c; u.draw (c); } press ("E", 105, 130); ck ("Anfang", names ().substr (0, 5), "E@0-4");
		for (int i = 0; i < 20; ++i) u.moveFocus (1); { CC c; u.draw (c); } press ("C", 105, 130); ck ("Ende", m.analysis ().chords.back ().name, "C"); shot ("/tmp/e5.png");
		for (int i = 0; i < 20; ++i) u.moveFocus (-1); { CC c; u.draw (c); } press ("Teilen"); u.moveFocus (1); { CC c; u.draw (c); } press ("Entfernen"); ck ("Entfernen schliesst Editor", u.editing () ? "?" : "ok", "ok");
		click (X (1), Y); u.moveFocus (1); { CC c; u.draw (c); } press ("G", 105, 130); ck ("springt ueber Luecke", names (), "E@0-2 Gm7@4-8 Fmaj7@8-12 G@12-16"); press ("Fertig"); }
	{ m.setEdits ({}, true); CC c; u.draw (c); click (550, 28); { CC d; u.draw (d); cairo_surface_write_to_png (d.s, "/tmp/e3.png"); } click (16 + 146 + 200, 56 + 129); ck ("Schalter es", std::to_string (m.settings ().names), "1"); click (16 + 146 + 340, 56 + 129); ck ("Schalter is", std::to_string (m.settings ().names), "2"); click (550, 28); { CC d; u.draw (d); } click (X (1), Y); press ("Dis", 105, 130); ck ("Dis", names ().substr (0, 7), "Dis@0-4"); shot ("/tmp/e4.png"); }
	{ // Sprache und Notenschreibweise
		m.setEdits ({}, true); { CC c; u.draw (c); } if (u.editing ()) press ("Fertig"); { Settings q = m.settings (); q.names = 0; m.setSettings (q); CC c; u.draw (c); } click (550, 28); { CC c; u.draw (c); } click (16 + 574 + 150, 56 + 129); ck ("Schalter Englisch: B", std::to_string (m.settings ().german), "0"); shot ("/tmp/l1.png");
		click (16 + 808 - 16 - 45, 56 + 17); ck ("Schalter English", std::to_string (m.settings ().lang), "1"); shot ("/tmp/l2.png"); click (550, 28); { CC c; u.draw (c); } click (X (1), Y); press ("B", 105, 130); press ("m7b5"); ck ("englische Namen", names ().substr (0, 9), "Bm7b5@0-4"); shot ("/tmp/l3.png"); press ("Done"); ck ("Dateiname", m.exportName (), "Test Chords.mid"); shot ("/tmp/l4.png");
		{ Pos p; u.draw (p); std::string de; for (auto& x : p.t) for (const char* w : {"Takt", "Akkord ", "Bass ", "ohne", "Ohne", "Mit ", "Lage", "ffnen", "schen", "Einst", "Beginn", "Datei", "ziehen"}) if (x.first.find (w) != std::string::npos) de += x.first + "|"; ck ("keine deutschen Reste", de, ""); }
		click (550, 28); { CC c; u.draw (c); } click (16 + 808 - 16 - 135, 56 + 17); click (16 + 574 + 50, 56 + 129); ck ("zurueck auf Deutsch", std::to_string (m.settings ().lang) + std::to_string (m.settings ().german), "01"); click (550, 28); CC c; u.draw (c); }
	unsigned rnd = 3; bool sane = true; for (int i = 0; i < 20000; ++i) { auto R = [&] (int n) { rnd = rnd * 1103515245u + 12345u; return (int)(rnd >> 16) % n; }; double x = 16 + R (808), y = 60 + R (236); u.mouseDown (x, y); if (R (2)) u.mouseDragged (x + R (300) - 150, y); u.mouseMoved (x, y); u.mouseUp (x + (R (2) ? 0 : R (200)), y); if (R (3) == 0) u.moveFocus (R (2) ? 1 : -1); if (R (50) == 0) { Settings q = m.settings (); q.grid = R (4); q.depth = R (3); m.setSettings (q); }
		double last = 0; for (auto& c : m.analysis ().chords) { if (c.on < last - 1e-6 || c.off <= c.on || c.off > 32.001 || c.tones.empty ()) sane = false; last = c.off; } }
	ck ("20000 Zufallsklicks", sane ? "ok" : "?", "ok"); Bytes z = m.saveState (); Model m2; ck ("Speichern/Laden", m2.loadState (z.data (), z.size ()) && m2.song ().edits == m.song ().edits ? "ok" : "?", "ok");
	for (size_t n = 0; n < z.size (); ++n) { Model q; q.loadState (z.data (), n); }
	return bad;
}
