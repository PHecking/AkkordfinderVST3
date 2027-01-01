#include "ui.h"
#include "version.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace akf {
namespace {
struct Theme { const char* name; uint32_t bg, panel, line, text, dim, accentText, note, chordA, chordB, bgA, bgB; }; // bgA -> bgB: Verlauf des Hintergrunds, bg liegt dazwischen
const Theme kThemes[] = {
	{"Anthrazit",   0x17191eff, 0x20232aff, 0x343944ff, 0xeceef2ff, 0x9aa1aeff, 0xf2b13cff, 0x6f9ad8ff, 0x3a3324ff, 0x2f2b22ff, 0x1f232dff, 0x131418ff},
	{"Schwarz",     0x000000ff, 0x101113ff, 0x2c2f36ff, 0xf2f3f5ff, 0x9299a5ff, 0xf2b13cff, 0x6f9ad8ff, 0x332c1cff, 0x25211aff, 0x0e1016ff, 0x000000ff},
	{"Nachtblau",   0x0f1a30ff, 0x182643ff, 0x2d3f63ff, 0xe9eef8ff, 0x98a8c6ff, 0xf2b13cff, 0x7fb2f0ff, 0x3b3a3fff, 0x2c3245ff, 0x152549ff, 0x0b1323ff},
	{"Petrol",      0x0c2629ff, 0x14353aff, 0x27525aff, 0xe6f3f3ff, 0x93b5b8ff, 0xf2b13cff, 0x62c4c9ff, 0x3a4436ff, 0x263d3aff, 0x113336ff, 0x081c20ff},
	{"Waldgr\xC3\xBCn", 0x14231aff, 0x1d3125ff, 0x334c3cff, 0xeaf3ecff, 0x9cb5a4ff, 0xf2b13cff, 0x7cc492ff, 0x3f4128ff, 0x2c3827ff, 0x1c3224ff, 0x0f1b14ff},
	{"Bordeaux",    0x2a1219ff, 0x3a1b24ff, 0x5a303bff, 0xf7e9ecff, 0xc79ea8ff, 0xf2b13cff, 0xe58a9bff, 0x57312aff, 0x472528ff, 0x391824ff, 0x1f0d12ff},
	{"Hellgrau",    0xd9dce2ff, 0xeff1f4ff, 0xb9bec8ff, 0x1d2026ff, 0x565d6bff, 0x7a4b00ff, 0x3a6fb8ff, 0xf6dfaeff, 0xf3e7ccff, 0xe6e9efff, 0xc9ced8ff},
	{"Creme",       0xe9dfcbff, 0xf8f2e5ff, 0xcfc2a6ff, 0x2a2419ff, 0x6a5f4aff, 0x7a4b00ff, 0x4a7a86ff, 0xf5d99dff, 0xf3e4c2ff, 0xf2eadbff, 0xddcfb3ff},
};
constexpr int kNumThemes = sizeof (kThemes) / sizeof (kThemes[0]);
constexpr uint32_t kAccent = 0xf2b13cff, kInk = 0x1b1609ff;

// Farbe zwischen a (t = 0) und b (t = 1)
uint32_t mix (uint32_t a, uint32_t b, double t)
{
	uint32_t o = 0;
	for (int s = 0; s < 32; s += 8) { const double x = (a >> s) & 255, y = (b >> s) & 255; o |= uint32_t (x + (y - x) * t + .5) << s; }
	return o;
}

// Farbe a, verschoben um den Abstand von b nach c
uint32_t shift (uint32_t a, uint32_t b, uint32_t c, double k)
{
	uint32_t o = a & 255;
	for (int s = 8; s < 32; s += 8) { const double v = double ((a >> s) & 255) + (double ((c >> s) & 255) - double ((b >> s) & 255)) * k; o |= uint32_t (std::clamp (v, 0.0, 255.0) + .5) << s; }
	return o;
}
void backdrop (Canvas& c, const Theme& t, Rect r, double q = 0) { c.gradient (r, t.bgA, t.bgB, q); }
// Feld auf dem Hintergrund der Flaeche a: folgt dessen Verlauf, der Abstand zum Hintergrund bleibt ueberall gleich
void panel (Canvas& c, const Theme& t, Rect a, Rect r, double q)
{
	auto at = [&] (double x, double y) { return shift (t.panel, t.bg, mix (t.bgA, t.bgB, std::clamp (((x - a.x) * a.w + (y - a.y) * a.h) / (a.w * a.w + a.h * a.h), 0.0, 1.0)), 1); };
	c.gradient (r, at (r.x, r.y), at (r.x + r.w, r.y + r.h), q);
}

void centered (Canvas& c, const std::string& s, Rect r, double size, bool bold, uint32_t col)
{
	c.text (s, r.x + (r.w - c.textWidth (s, size, bold)) / 2, r.y + (r.h - size * 1.2) / 2, size, bold, col);
}

// Logo wie bilder/logo.svg: ein A aus drei verbundenen Notenkoepfen, dem Dreiklang. Entwurf auf 96 x 96.
void drawLogo (Canvas& c, double x, double y, double size)
{
	const double k = size / 96;
	auto line = [&] (double a, double b, double d, double e) { c.line (x + a * k, y + b * k, x + d * k, y + e * k, kInk, 6.5 * k); };
	c.fill ({x, y, size, size}, kAccent, 22 * k);
	line (24, 71, 48, 24); line (48, 24, 72, 71); line (32.7, 54, 63.3, 54);
	// Notenkopf: Ellipse 13 x 9,5, um 22 Grad geneigt, als Huelle von Kreisen
	const double a = 13, b = 9.5, f = a * a - b * b, end = f / a, cs = std::cos (.384), sn = std::sin (.384);
	for (auto [px, py] : {std::pair {48., 24.}, {24., 71.}, {72., 71.}})
		for (int i = -4; i <= 4; ++i) {
			const double u = end * i / 4;
			c.circle (x + (px + u * cs) * k, y + (py - u * sn) * k, b * std::sqrt (1 - u * u / f) * k, kInk);
		}
}
}

void Ui::clampSize (int& w, int& h)
{
	w = std::clamp (w, kMinW, kMaxW);
	h = std::clamp (h, kMinH, kMaxH);
}

void Ui::setSize (double w, double h)
{
	scale_ = std::max (.1, std::min (w / kW, h / kH));
	w_ = w / scale_; h_ = h / scale_;
	main_ = {16, 56, w_ - 32, h_ - 230};
	open_ = {w_ - 16 - 96, 14, 96, 28};
	clear_ = {open_.x - 8 - 108, 14, 108, 28};
	setR_ = {clear_.x - 8 - 108, 14, 108, 28};
	drag_ = {w_ - 16 - 240, h_ - 158, 240, 106};
	save_ = {drag_.x + 12, drag_.y + 72, 216, 26};
}

static bool blackKey (int pitch) { return 0b010101001010 >> ((pitch + 120) % 12) & 1; }

std::vector<Ui::Seg> Ui::segs () const
{
	const double x = 146, w = drag_.x - 18 - x, h = 28, y = drag_.y;
	return {
		{tr ("Akkordtiefe", "Chord depth"), {tr ("Grundakkord", "Triads"), tr ("+ Septimen", "+ Sevenths"), tr ("+ Erweiterungen", "+ Extensions")}, &Settings::depth, {x, y + 0, w, h}},
		{tr ("Akkordwechsel", "Chord changes"), {tr ("pro Takt", "per bar"), tr ("\xC2\xBD Takt", "\xC2\xBD bar"), tr ("Viertel", "Quarter"), tr ("Achtel", "Eighth")}, &Settings::grid, {x, y + 38, w, h}},
		{tr ("Lage", "Voicing"), {tr ("Grundstellung", "Root position"), tr ("Weiche Stimmf\xC3\xBChrung", "Smooth voice leading")}, &Settings::voicing, {x, y + 76, w, h}},
		{"Bass", {tr ("Ohne Basston", "No bass note"), tr ("Mit Basston", "With bass note")}, &Settings::bass, {x, y + 114, w, h}},
	};
}

Rect Ui::dragRect () const { return {drag_.x, drag_.y, drag_.w, drag_.h - 38}; }

void Ui::sync ()
{
	int v = m_.version ();
	if (v == ver_) return;
	std::string old = song_.name; size_t on = song_.notes.size ();
	song_ = m_.song (); ana_ = m_.analysis (); set_ = m_.settings ();
	if (song_.name != old || song_.notes.size () != on) { zoom_ = 1; sel_ = -1; scroll_ = song_.notes.empty () ? 0 : std::floor (song_.notes.front ().on) * ppq (tl ().w) - 20; if (ver_ >= 0) showSettings_ = false; }
	ver_ = v;
	hoverQ_ = -1;
	if (selected () < 0) sel_ = -1;
}

double Ui::ppq (double width) const
{
	double total = ana_.bars.empty () ? 1 : std::max (1.0, ana_.bars.back ());
	const double fit = width / total; // kleinste Stufe: ganzes Stueck sichtbar
	return std::clamp (baseZoom (fit) * zoom_, fit, std::max (fit, 480.0));
}

// Klaviatur wie im Key-Editor: jede Halbtonzeile der Notenansicht trifft ihre Taste
void Ui::drawKeys (Canvas& c, double top, double nh, int lo, int hi, bool sounding)
{
	// Tastenfarben aus dem Farbhintergrund: gedaempft, damit die Klaviatur nicht heraussticht
	const Theme& T = kThemes[set_.theme];
	const bool dark = (T.panel >> 24) < 128;
	const uint32_t white = dark ? mix (T.panel, T.dim, .45) : mix (T.panel, T.line, .3);
	const uint32_t black = dark ? T.bg : mix (T.dim, T.line, .25), gap = dark ? mix (T.panel, T.dim, .15) : T.line;
	const Rect K {main_.x + 8, top, kKeys - 4, nh * (hi - lo + 1)};
	const double bw = K.w * .6;
	auto y = [&] (int p) { return top + (hi - p) * nh; };
	bool on[128] = {};
	if (sounding) { const double q = playQ (); for (auto& n : song_.notes) if (n.on <= q && q < n.off) on[n.pitch & 127] = true; }
	c.pushClip (K);
	c.fill (K, white);
	for (int p = lo; p <= hi; ++p) if (!blackKey (p) && p >= 0 && p < 128 && on[p]) {
		// weisse Tasten reichen bis zur Mitte der schwarzen Nachbarn
		const double a = y (p) - (blackKey (p + 1) ? nh / 2 : 0), b = y (p) + nh + (blackKey (p - 1) ? nh / 2 : 0);
		c.fill ({K.x, a, K.w, b - a}, kAccent);
	}
	for (int p = lo; p <= hi; ++p) {
		const int pc = (p + 120) % 12;
		if (blackKey (p)) c.line (K.x + bw, y (p) + nh / 2, K.x + K.w, y (p) + nh / 2, gap, .75);
		else if (pc == 4 || pc == 11) c.line (K.x, y (p), K.x + K.w, y (p), gap, .75);
	}
	for (int p = lo; p <= hi; ++p) if (blackKey (p)) c.fill ({K.x, y (p) + nh * .06, bw, nh * .88}, p >= 0 && p < 128 && on[p] ? kAccent : black, std::min (1.5, nh / 4));
	if (nh * 12 >= 16) for (int p = lo; p <= hi; ++p) if (p % 12 == 0 && p > lo && p < hi) { // am Rand waere die Schrift angeschnitten
		const std::string s = "C" + std::to_string (p / 12 - 2); // MIDI-Note 60 = C3
		const double sz = std::clamp (nh * 1.4, 7.5, 10.0);
		c.text (s, K.x + K.w - 3 - c.textWidth (s, sz, true), y (p) + nh * .25 - sz * .6 + nh / 2 - nh * .25, sz, true, p >= 0 && p < 128 && on[p] ? kInk : T.text);
	}
	c.popClip ();
}

void Ui::drawTimeline (Canvas& c, Rect r)
{
	const Theme& T = kThemes[set_.theme];
	const double k = ppq (r.w), total = ana_.bars.back ();
	scroll_ = std::clamp (scroll_, 0.0, std::max (0.0, total * k - r.w));
#ifdef _WIN32
	const double off = std::round (scroll_ * scale_) / scale_; // ganze Pixel: GDI+-Schrift flimmert sonst beim Scrollen
#else
	const double off = scroll_;
#endif
	auto X = [&] (double q) { return r.x + q * k - off; };
	const double top = r.y + 22, laneH = 46, bottom = r.y + r.h - laneH - 6;
	int lo = 127, hi = 0;
	for (auto& n : song_.notes) { lo = std::min (lo, n.pitch); hi = std::max (hi, n.pitch); }
	if (hi - lo < 18) { int m = (hi + lo) / 2; lo = m - 9; hi = m + 9; }
	--lo; ++hi;
	const double nh = (bottom - top) / (hi - lo + 1);
	drawKeys (c, top, nh, lo, hi, playInSong ());
	c.pushClip (r);
	// Zeilen der schwarzen Tasten abgedunkelt, Oktavlinien unter jedem C
	for (int p = lo; p <= hi; ++p) {
		const double y = top + (hi - p) * nh;
		if (blackKey (p)) c.fill ({r.x, y, r.w, nh}, (T.bg & 0xffffff00) | 0x70);
		if (p % 12 == 0) c.line (r.x, y + nh, r.x + r.w, y + nh, T.line, 1);
	}
	const int firstBar = Model::startBar (song_);
	double lastLabel = -1e9;
	for (size_t i = 0; i < ana_.bars.size (); ++i) {
		double x = X (ana_.bars[i]);
		if (x < r.x - 60 || x > r.x + r.w + 1) continue;
		const bool label = i + 1 < ana_.bars.size () && x - lastLabel > 28;
		if (label || i + 1 == ana_.bars.size () || (ana_.bars[i + 1] - ana_.bars[i]) * k > 8) c.line (x, r.y + 4, x, r.y + r.h, T.line, 1);
		if (label) { c.text (std::to_string (firstBar + (int)i), x + 5, r.y + 4, 10, false, T.dim); lastLabel = x; }
	}
	for (auto& n : song_.notes) {
		double x0 = X (n.on), x1 = X (n.off);
		if (x1 < r.x || x0 > r.x + r.w) continue;
		c.fill ({x0, top + (hi - n.pitch) * nh, std::max (1.5, x1 - x0 - 1), std::max (2.0, nh - .5)}, T.note, 1);
	}
	const bool showHead = playInSong ();
	const int si = selected ();
	const double head = playQ ();
	bool alt = false;
	for (auto& h : ana_.chords) {
		double x0 = X (h.on), x1 = X (h.off);
		alt = !alt;
		if (x1 < r.x || x0 > r.x + r.w) continue;
		Rect b {x0 + 1, r.y + r.h - laneH, x1 - x0 - 2, laneH - 6};
		const bool now = showHead && head >= h.on && head < h.off;
		c.fill (b, now ? kAccent : alt ? T.chordA : T.chordB, 4);
		c.fill ({b.x, b.y, 3, b.h}, kAccent, 1);
		if (si >= 0 && &h == &ana_.chords[(size_t)si]) c.stroke ({b.x + 1, b.y + 1, b.w - 2, b.h - 2}, T.text, 4, 2);
		if (h.edited && b.w > 16) c.circle (b.x + b.w - 7, b.y + 7, 2.5, now ? kInk : T.note);
		double sz = 15;
		while (sz > 7.5 && c.textWidth (h.name, sz, true) > b.w - 12) sz -= .5;
		const double tw = c.textWidth (h.name, sz, true), pad = std::clamp ((b.w - tw) / 2 + 1, 4.0, 8.0);
		if (tw > b.w - 5) continue; // zu schmal: erst beim Hineinzoomen beschriften
		c.pushClip (b);
		c.text (h.name, std::max (b.x + pad, std::min (r.x + 6, b.x + b.w - 8 - tw)), b.y + (b.h - sz * 1.2) / 2, sz, true, now ? kInk : T.text);
		c.popClip ();
	}
	if (press_ == Press::Border && bd_.moved) { // Raster und Fuehrungslinie beim Ziehen
		if (set_.grid >= kQuarter || k > 10)
			for (double g : ana_.grid) if (X (g) >= r.x && X (g) <= r.x + r.w) c.line (X (g), bottom - 10, X (g), bottom + 4, T.dim, 1);
		c.line (X (bd_.at), r.y + 18, X (bd_.at), r.y + r.h - 6, T.accentText, 2);
	} else if (hoverQ_ >= 0) {
		const double x = X (hoverQ_);
		c.fill ({x - 2.5, r.y + r.h - laneH, 5, laneH - 6}, T.text, 2);
	}
	if (showHead) {
		const double x = r.x + head * k - scroll_;
		c.line (x, r.y + 2, x, r.y + r.h - 5, T.text, 1.5);
		c.fill ({x - 4, r.y + 1, 8, 5}, T.text, 1.5);
	}
	c.popClip ();
	if (total * k > r.w + 1) {
		double w = std::max (24.0, r.w * r.w / (total * k));
		c.fill ({r.x + (r.w - w) * scroll_ / (total * k - r.w), r.y + r.h - 3, w, 3}, T.dim, 1.5);
	}
}

int Ui::chordAt (double q) const
{
	for (size_t i = 0; i < ana_.chords.size (); ++i) if (q >= ana_.chords[i].on && q < ana_.chords[i].off) return (int)i;
	return -1;
}

int Ui::borderAt (double x, double y) const
{
	if (!hasSong () || showSettings_ || !lane ().has (x, y)) return -1;
	const double k = ppq (tl ().w), px = x - tl ().x + scroll_;
	int best = -1; double d = 1e9;
	for (size_t i = 0; i < ana_.chords.size (); ++i) {
		const Chord& h = ana_.chords[i];
		const double tol = std::min (8.0, (h.off - h.on) * k / 3); // schmale Akkorde: Mitte bleibt anklickbar
		const double a = std::fabs (h.on * k - px), b = std::fabs (h.off * k - px);
		if (a <= tol && a < d && h.on > 1e-6) { d = a; best = (int)i * 2; }
		if (b <= tol && b < d) { d = b; best = (int)i * 2 + 1; }
	}
	return best;
}

bool Ui::mouseMoved (double x, double y)
{
	const int b = borderAt (x, y);
	const double q = b < 0 ? -1 : b % 2 ? ana_.chords[(size_t)b / 2].off : ana_.chords[(size_t)b / 2].on;
	if (q == hoverQ_) return false;
	hoverQ_ = q;
	return true;
}

void Ui::beginBorder (int b)
{
	const auto& C = ana_.chords;
	const int i = b / 2, li = b % 2 ? i : i - 1, ri = b % 2 ? i + 1 : i, n = (int)C.size (), s = selected ();
	bd_ = Border {};
	bd_.t = bd_.at = b % 2 ? C[(size_t)i].off : C[(size_t)i].on;
	bd_.l = li >= 0 && std::fabs (C[(size_t)li].off - bd_.t) < 1e-6;
	bd_.r = ri < n && std::fabs (C[(size_t)ri].on - bd_.t) < 1e-6;
	if (bd_.l) bd_.L = C[(size_t)li];
	if (bd_.r) bd_.R = C[(size_t)ri];
	// Ueber Nachbarakkorde hinweg ziehen ueberschreibt sie. Nur der Rand zu einer Luecke darf den
	// eigenen Akkord nicht ganz aufbrauchen.
	bd_.lo = bd_.l && !bd_.r ? bd_.L.on + 1e-3 : -1e-6;
	bd_.hi = bd_.r && !bd_.l ? bd_.R.off - 1e-3 : ana_.bars.back () + 1e-6;
	bd_.selR = bd_.r && s == ri;
	bd_.base = song_.edits;
}

bool Ui::moveBorder (double q)
{
	double best = bd_.t;
	for (double g : ana_.grid) if (g > bd_.lo && g < bd_.hi && std::fabs (g - q) < std::fabs (best - q)) best = g;
	if (std::fabs (best - bd_.at) < 1e-6) return false;
	bd_.at = best;
	std::vector<Edit> e = bd_.base;
	if (std::fabs (best - bd_.t) > 1e-6) {
		if (bd_.l != bd_.r) { // Rand zu einer Luecke: frei werdender Bereich bleibt leer
			Edit gap; gap.none = true; gap.on = std::min (best, bd_.t); gap.off = std::max (best, bd_.t);
			paintEdit (e, gap);
		}
		if (bd_.l) { Edit x = editFrom (bd_.L); x.off = best; paintEdit (e, x); }
		if (bd_.r) { Edit x = editFrom (bd_.R); x.on = best; paintEdit (e, x); }
	}
	m_.setEdits (std::move (e), !bd_.moved);
	bd_.moved = true;
	if (bd_.selR) sel_ = best + 1e-4;
	sync ();
	return true;
}

void Ui::clickLane (double x)
{
	const double q = qAt (x);
	const int i = chordAt (q);
	if (i >= 0) { sel_ = i == selected () ? -1 : ana_.chords[(size_t)i].on + 1e-4; return; }
	// Luecke: neuer Akkord (Tonika), hoechstens einen Takt lang
	auto b = std::upper_bound (ana_.bars.begin (), ana_.bars.end (), q);
	if (q < 0 || b == ana_.bars.begin () || b == ana_.bars.end ()) return;
	Edit e;
	e.on = *(b - 1); e.off = *b;
	for (auto& c : ana_.chords) { if (c.off <= q) e.on = std::max (e.on, c.off); if (c.on > q) e.off = std::min (e.off, c.on); }
	const ChordType& t = chordTypes ()[ana_.keyMinor ? 1 : 0];
	e.root = e.bass = ana_.keyRoot; e.tones = t.tones; e.suffix = t.suffix;
	auto v = song_.edits;
	paintEdit (v, e);
	m_.setEdits (std::move (v), true);
	sync ();
	sel_ = e.on + 1e-4;
}

std::vector<Ui::EdBtn> Ui::editorButtons () const
{
	std::vector<EdBtn> v;
	const int si = selected ();
	if (si < 0) return v;
	const Chord& c = ana_.chords[(size_t)si];
	const Rect e = editor ();
	const double x0 = e.x + 74, w = e.w - 74 - 8, h = 21, gap = 4;
	const int mt = ana_.keyMinor ? (ana_.keyRoot + 3) % 12 : ana_.keyRoot;
	auto row = [&] (int r) { return e.y + 5 + r * (h + gap); };
	const struct { Ed what; const char* label; bool en; } act[] = {
		{Ed::Split, tr ("Teilen", "Split"), true}, {Ed::Join, tr ("Verbinden", "Join"), (size_t)si + 1 < ana_.chords.size ()}, {Ed::Remove, tr ("Entfernen", "Remove"), true},
		{Ed::Auto, tr ("Automatik", "Automatic"), c.edited}, {Ed::Undo, tr ("R\xC3\xBC" "ckg\xC3\xA4ngig", "Undo"), m_.canUndoEdit ()}, {Ed::Done, tr ("Fertig", "Done"), true}};
	const double aw = 84;
	for (int i = 0; i < 6; ++i) v.push_back ({act[i].what, 0, {e.x + e.w - 8 - (6 - i) * (aw + gap) + gap, row (0), aw, h}, act[i].label, act[i].what == Ed::Done, act[i].en});
	const double rw = (w + gap) / 12;
	for (int i = 0; i < 12; ++i) {
		v.push_back ({Ed::Root, i, {x0 + i * rw, row (1), rw - gap, h}, noteName (i, mt, set_.names, set_.german != 0), c.root == i, true});
		v.push_back ({Ed::Bass, i, {x0 + i * rw, row (5), rw - gap, h}, noteName (i, mt, set_.names, set_.german != 0), c.bass == i, set_.bass != 0});
	}
	const double tw = (w + gap) / kTypesPerRow;
	const auto& T = chordTypes ();
	for (int i = 0; i < (int)T.size (); ++i)
		v.push_back ({Ed::Type, i, {x0 + (i % kTypesPerRow) * tw, row (2 + i / kTypesPerRow), tw - gap, h}, i ? T[(size_t)i].label : tr ("Dur", "maj"), c.suffix == T[(size_t)i].suffix, true});
	return v;
}

void Ui::drawEditor (Canvas& c)
{
	const Theme& T = kThemes[set_.theme];
	const int si = selected ();
	if (si < 0) return;
	const Chord& h = ana_.chords[(size_t)si];
	const Rect e = editor ();
	c.pushClip (e); drawBackdrop (c); c.popClip (); // verdeckt Klaviatur und Noten auch an den runden Ecken
	backdrop (c, T, e, 6); c.stroke (e, T.line, 6, 1);
	c.text (h.name, e.x + 10, e.y + 6, 15, true, T.accentText);
	const int bar = Model::startBar (song_) - 1 + (int)(std::upper_bound (ana_.bars.begin (), ana_.bars.end (), h.on + 1e-6) - ana_.bars.begin ());
	c.text (std::string (tr ("Takt ", "Bar ")) + std::to_string (bar) + "  \xC2\xB7  \xE2\x86\x90 \xE2\x86\x92", e.x + 20 + c.textWidth (h.name, 15, true), e.y + 9, 11.5, false, T.dim);
	const char* lab[] = {tr ("Grundton", "Root"), tr ("Akkordtyp", "Chord type"), "", "", "Bass"};
	for (int i = 0; i < 5; ++i) c.text (lab[i], e.x + 10, e.y + 5 + (i + 1) * 25 + 3, 11.5, false, T.dim);
	for (auto& b : editorButtons ()) {
		const bool on = b.on && b.enabled;
		c.fill (b.r, on ? kAccent : T.panel, 4);
		if (!on) c.stroke (b.r, T.line, 4, 1);
		double sz = 11.5;
		while (sz > 8 && c.textWidth (b.label, sz, on) > b.r.w - 6) sz -= .5;
		centered (c, b.label, b.r, sz, on, on ? kInk : b.enabled ? T.text : T.dim);
	}
}

Action Ui::editorClick (double x, double y)
{
	const int si = selected ();
	if (si < 0) return Action::None;
	const Chord c = ana_.chords[(size_t)si];
	Edit e = editFrom (c);
	auto v = song_.edits;
	for (auto& b : editorButtons ()) {
		if (!b.r.has (x, y)) continue;
		if (!b.enabled) return Action::None;
		switch (b.what) {
			case Ed::Done: sel_ = -1; return Action::None;
			case Ed::Undo: m_.undoEdit (); sync (); return Action::Changed;
			case Ed::Auto: cutEdits (v, c.on, c.off); break;
			case Ed::Root:
				if (b.val == c.root) return Action::None;
				if (e.bass == e.root) e.bass = b.val; // ohne Slash wandert der Bass mit
				e.root = b.val;
				paintEdit (v, e);
				break;
			case Ed::Type:
				if (b.on) return Action::None;
				e.tones = chordTypes ()[(size_t)b.val].tones; e.suffix = chordTypes ()[(size_t)b.val].suffix;
				paintEdit (v, e);
				break;
			case Ed::Bass:
				if (b.val == c.bass) return Action::None;
				e.bass = b.val;
				paintEdit (v, e);
				break;
			case Ed::Split: {
				const double mid = (c.on + c.off) / 2;
				double at = -1;
				for (double g : ana_.grid) if (g > c.on + 1e-3 && g < c.off - 1e-3 && (at < 0 || std::fabs (g - mid) < std::fabs (at - mid))) at = g;
				if (at < 0) { setMessage ("K\xC3\xBCrzer geht nur mit feinerem Akkordwechsel", "Choose finer chord changes to split further"); return Action::None; }
				Edit r = e; e.off = r.on = at;
				paintEdit (v, e); paintEdit (v, r);
				break;
			}
			case Ed::Join: e.off = ana_.chords[(size_t)si + 1].off; paintEdit (v, e); break;
			case Ed::Remove: e.none = true; paintEdit (v, e); break;
		}
		m_.setEdits (std::move (v), true);
		sync ();
		return Action::Changed;
	}
	return Action::None;
}

Rect Ui::swatch (int i) const
{
	double w = std::min (120.0, (main_.w - 24) / kNumThemes);
	return {main_.x + 12 + i * w, main_.y + 34, w, 76};
}
Rect Ui::fileButton (int i) const
{
	static const double w[3] = {176, 140, 100};
	double x = main_.x + 146;
	for (int k = 0; k < i; ++k) x += w[k] + 8;
	return {x, main_.y + 177, w[i], 28};
}

void Ui::drawSettings (Canvas& c)
{
	const Theme& T = kThemes[set_.theme];
	c.text (tr ("Farbhintergrund", "Background colour"), main_.x + 16, main_.y + 11, 12.5, true, T.text);
	for (int i = 0; i < kNumThemes; ++i) {
		const Theme& t = kThemes[i];
		Rect s = swatch (i), b {s.x + 5, s.y, s.w - 10, 52};
		backdrop (c, t, b, 6);
		panel (c, t, b, {b.x + 7, b.y + 7, b.w - 14, b.h - 14}, 3);
		c.fill ({b.x + 13, b.y + 14, b.w * .4, 3}, t.note, 1);
		c.fill ({b.x + 13 + b.w * .3, b.y + 21, b.w * .35, 3}, t.note, 1);
		c.fill ({b.x + 13, b.y + 32, b.w - 26, 6}, kAccent, 2);
		c.stroke (b, i == set_.theme ? kAccent : T.line, 6, i == set_.theme ? 2.5 : 1);
		static const char* en[kNumThemes] = {"Anthracite", "Black", "Night blue", "Teal", "Forest green", "Burgundy", "Light grey", "Cream"};
		centered (c, tr (t.name, en[i]), {s.x, s.y + 55, s.w, 18}, 11.5, i == set_.theme, i == set_.theme ? T.text : T.dim);
	}
	c.text (tr ("Notennamen", "Note names"), main_.x + 16, main_.y + 121, 12.5, true, T.text);
	auto pills = [&] (Rect first, const char* const* label, int n, int sel) {
		c.fill ({first.x, first.y, first.w * n, first.h}, T.bg, 6);
		for (int i = 0; i < n; ++i) {
			Rect q {first.x + first.w * i, first.y, first.w, first.h};
			if (sel == i) c.fill ({q.x + 2, q.y + 2, q.w - 4, q.h - 4}, kAccent, 5);
			centered (c, label[i], q, 12.5, sel == i, sel == i ? kInk : T.text);
		}
	};
	const bool g = set_.german != 0;
	const char* nm[3] = {tr ("nach Tonart", "follow key"), g ? "Des, Es, Ges, As" : "Db, Eb, Gb, Ab", g ? "Cis, Dis, Fis, Gis" : "C#, D#, F#, G#"};
	pills (namesRect (0), nm, 3, set_.names);
	const char* gm[2] = {tr ("Deutsch: H", "German: H"), tr ("Englisch: B", "English: B")};
	pills (germanRect (0), gm, 2, g ? 0 : 1);
	const char* ln[2] = {"Deutsch", "English"};
	pills (langRect (0), ln, 2, set_.lang);
	const char* sp = tr ("Sprache", "Language");
	c.text (sp, langRect (0).x - 12 - c.textWidth (sp, 12.5, true), main_.y + 10, 12.5, true, T.text);
	Rect e = extrasRect ();
	const char* extrasLabel = tr ("Akkordnamen, Tempo und Taktart mitschreiben", "Include chord names, tempo and time signature");
	c.text (tr ("MIDI-Datei", "MIDI file"), main_.x + 16, e.y + 4, 12.5, true, T.text);
	Rect box {e.x, e.y + 4, 16, 16};
	c.fill (box, set_.extras ? kAccent : T.bg, 4);
	c.stroke (box, set_.extras ? kAccent : T.dim, 4, 1);
	if (set_.extras) { c.line (box.x + 4, box.y + 8.5, box.x + 7, box.y + 11.5, kInk, 2); c.line (box.x + 7, box.y + 11.5, box.x + 12.5, box.y + 4.5, kInk, 2); }
	c.text (extrasLabel, box.x + 24, e.y + 4, 12.5, false, T.text);
	c.text (tr ("Manche DAWs legen daf\xC3\xBCr eine SysEx-Spur an", "Some DAWs create a SysEx track for this"), box.x + 24 + c.textWidth (extrasLabel, 12.5, false) + 12, e.y + 5, 11.5, false, T.dim);
	c.text (tr ("Einstellungen", "Settings"), main_.x + 16, main_.y + 183, 12.5, true, T.text);
	const char* lab[3] = {tr ("Als Standard speichern", "Save as default"), tr ("Speichern unter \xE2\x80\xA6", "Save as \xE2\x80\xA6"), tr ("Laden \xE2\x80\xA6", "Load \xE2\x80\xA6")};
	for (int i = 0; i < 3; ++i) { Rect b = fileButton (i); c.fill (b, T.bg, 6); c.stroke (b, T.line, 6, 1); centered (c, lab[i], b, 12.5, true, T.text); }
	c.text (tr ("Der Standard gilt f\xC3\xBCr neu geladene Instanzen. Im DAW-Projekt wird alles automatisch gesichert.", "The default applies to newly loaded instances. The DAW project stores everything automatically."),
	        main_.x + 146, main_.y + 212, 11.5, false, T.dim);
	const Rect up = updateRect ();
	c.fill (up, T.bg, 6); c.stroke (up, T.line, 6, 1);
	centered (c, tr ("Updates auf GitHub", "Updates on GitHub"), up, 12.5, true, T.text);
	const std::string ver = "Version " AKF_VERSION;
	c.text (ver, up.x + up.w - c.textWidth (ver, 11.5, false), main_.y + 212, 11.5, false, T.dim);
}

void Ui::drawBackdrop (Canvas& c)
{
	const bool has = hasSong ();
	const std::string key = std::to_string (set_.theme) + (has ? "a" : "") + (showSettings_ ? "b" : "") + (set_.midiOut ? "c" : "") + std::to_string (w_) + "x" + std::to_string (h_) + "x" + std::to_string (scale_);
	c.layer (w_, h_, key, [&] (Canvas& k) {
		const Theme& T = kThemes[set_.theme];
		const Rect all {0, 0, w_, h_};
		backdrop (k, T, all);
		panel (k, T, all, main_, 8);
		for (Rect r : {clear_, open_, originRect ()}) panel (k, T, all, r, 6);
		for (auto& s : segs ()) panel (k, T, all, s.r, 6);
		if (!showSettings_) panel (k, T, all, setR_, 6);
		if (!has) panel (k, T, all, drag_, 8);
		if (!set_.midiOut) panel (k, T, all, outRect (), 6);
	});
}

void Ui::draw (Canvas& c)
{
	sync ();
	const Theme& T = kThemes[set_.theme];
	c.pixel = scale_;
	drawBackdrop (c);
	drawLogo (c, 16, 15, 26);
	c.title ("Akkordfinder", 50, 15.5, 19, T.text);
	const bool has = hasSong ();
	std::string info;
	if (msgTicks_ > 0) info = msg_[set_.lang];
	else if (has) info = std::string (tr ("Tonart ", "Key ")) + ana_.keyName + "  \xC2\xB7  " + std::to_string (ana_.chords.size ()) + (ana_.chords.size () == 1 ? tr (" Akkord", " chord") : tr (" Akkorde", " chords"));
	if (msgTicks_ <= 0 && has) {
		auto n = std::count_if (ana_.chords.begin (), ana_.chords.end (), [] (const Chord& h) { return h.edited; });
		info += n ? "  \xC2\xB7  " + std::to_string (n) + tr (" bearbeitet", " edited") : tr ("  \xC2\xB7  zum Bearbeiten anklicken", "  \xC2\xB7  click a chord to edit");
	}
	double tx = 50 + Canvas::titleWidth ("Akkordfinder", 19) + 18;
	double isz = 12;
	while (isz > 9 && c.textWidth (info, isz, false) > setR_.x - tx - 10) isz -= .25;
	c.pushClip ({tx, 0, setR_.x - tx - 10, 50});
	c.text (info, tx, 21 + (12 - isz) * .96, isz, false, msgTicks_ > 0 ? T.accentText : T.dim);
	c.popClip ();

	const bool undo = !has && m_.canUndoClear ();
	c.stroke (clear_, T.line, 6, 1);
	centered (c, undo ? tr ("R\xC3\xBC" "ckg\xC3\xA4ngig", "Undo") : tr ("L\xC3\xB6schen", "Clear"), clear_, 12.5, true, has || undo ? T.text : T.dim);
	if (showSettings_) c.fill (setR_, kAccent, 6);
	if (!showSettings_) c.stroke (setR_, T.line, 6, 1);
	centered (c, showSettings_ ? tr ("Fertig", "Done") : tr ("Einstellungen", "Settings"), setR_, 12.5, true, showSettings_ ? kInk : T.text);
	c.stroke (open_, T.line, 6, 1);
	centered (c, tr ("\xC3\x96" "ffnen \xE2\x80\xA6", "Open \xE2\x80\xA6"), open_, 12.5, true, T.text);

	auto big = [&] (const std::string& a, const std::string& b) {
		centered (c, a, {main_.x, main_.y + main_.h / 2 - 32, main_.w, 24}, 17, true, T.text);
		centered (c, b, {main_.x, main_.y + main_.h / 2 - 2, main_.w, 20}, 12.5, false, T.dim);
	};
	if (showSettings_) drawSettings (c);
	else if (has) {
		drawTimeline (c, tl ());
		if (sel_ >= 0) drawEditor (c);
	}
	else big (tr ("MIDI-Clip oder MIDI-Datei hierher ziehen", "Drag a MIDI clip or MIDI file here"), tr ("oder klicken, um eine Datei auszuw\xC3\xA4hlen", "or click to choose a file"));
	if (hover_) { c.fill (main_, 0xf2b13c22, 8); c.stroke (main_, kAccent, 8, 2); }
	else if (!has && !showSettings_) c.stroke ({main_.x + 8, main_.y + 8, main_.w - 16, main_.h - 16}, T.dim, 6, 1.5, true);

	for (auto& s : segs ()) {
		c.text (s.label, 16, s.r.y + 6, 12.5, false, T.dim);
		double w = s.r.w / (double)s.items.size ();
		for (size_t i = 0; i < s.items.size (); ++i) {
			Rect r {s.r.x + w * (double)i, s.r.y, w, s.r.h};
			bool sel = set_.*(s.field) == (int)i;
			if (sel) c.fill ({r.x + 2, r.y + 2, r.w - 4, r.h - 4}, kAccent, 5);
			centered (c, s.items[i], r, 12.5, sel, sel ? kInk : T.text);
		}
	}

	if (has) c.fill (drag_, kAccent, 8);
	uint32_t ink = has ? kInk : T.dim;
	Rect d = dragRect ();
	// Griffpunkte
	for (int i = 0; i < 6; ++i) c.circle (d.x + d.w / 2 - 15 + (i % 3) * 15, d.y + 11 + (i / 3) * 8, 2, ink);
	centered (c, tr ("Akkorde als MIDI", "Chords as MIDI"), {d.x, d.y + 25, d.w, 20}, 15, true, ink);
	centered (c, has ? tr ("von hier in die DAW ziehen", "drag from here into your DAW") : tr ("noch nichts analysiert", "nothing analysed yet"), {d.x, d.y + 46, d.w, 18}, 12.5, false, ink);
	c.stroke (save_, has ? 0x1b160988 : T.line, 5, 1);
	centered (c, tr ("Als Datei sichern \xE2\x80\xA6", "Save as file \xE2\x80\xA6"), save_, 12, true, ink);
	const Rect mo = outRect (), o = originRect ();
	if (set_.midiOut) c.fill (mo, kAccent, 6);
	if (!set_.midiOut) c.stroke (mo, T.line, 6, 1);
	centered (c, set_.midiOut ? tr ("MIDI-Out an", "MIDI Out on") : tr ("MIDI-Out aus", "MIDI Out off"), mo, 12, true, set_.midiOut ? kInk : T.dim);
	c.stroke (o, T.line, 6, 1);
	const int bar = has ? Model::startBar (song_) : 1;
	const uint32_t up = has ? T.text : T.dim, down = has && bar > 1 ? T.text : T.dim;
	const double my = o.y + o.h / 2, x0 = o.x + 11, x1 = o.x + o.w - 11;
	c.line (x0 - 4, my, x0 + 4, my, down, 1.5);
	c.line (x1 - 4, my, x1 + 4, my, up, 1.5); c.line (x1, my - 4, x1, my + 4, up, 1.5);
	centered (c, tr ("Part ab Takt ", "Part at bar ") + std::to_string (bar), o, bar > 99 ? 10 : 11, true, has ? T.text : T.dim);
	for (double g : {4., 8., 12.}) c.line (w_ - 2 - g, h_ - 2, w_ - 2, h_ - 2 - g, T.dim, 1);
}

Action Ui::mouseDown (double x, double y)
{
	sync ();
	px_ = x; py_ = y;
	press_ = Press::None;
	if (clear_.has (x, y)) press_ = Press::Clear;
	else if (open_.has (x, y)) press_ = Press::Open;
	else if (setR_.has (x, y)) press_ = Press::Settings;
	else if (showSettings_ && main_.has (x, y)) {
		const Press p[3] = {Press::Default, Press::SaveSet, Press::LoadSet};
		for (int i = 0; i < 3; ++i) if (fileButton (i).has (x, y)) { press_ = p[i]; return Action::None; }
		if (updateRect ().has (x, y)) { press_ = Press::Updates; return Action::None; }
		Settings n = set_;
		for (int i = 0; i < kNumThemes; ++i) if (swatch (i).has (x, y)) n.theme = i;
		for (int i = 0; i < 3; ++i) if (namesRect (i).has (x, y)) n.names = i;
		for (int i = 0; i < 2; ++i) { if (germanRect (i).has (x, y)) n.german = !i; if (langRect (i).has (x, y)) n.lang = i; }
		if (extrasRect ().has (x, y)) n.extras = !n.extras;
		if (n == set_) return Action::None;
		m_.setSettings (n);
		return Action::Changed;
	}
	else if (outRect ().has (x, y)) {
		Settings n = set_;
		n.midiOut = !n.midiOut;
		m_.setSettings (n);
		return Action::Changed;
	}
	else if (hasSong () && originRect ().has (x, y)) {
		// linke Haelfte zurueck, rechte Haelfte vor; Halten wiederholt
		press_ = x < originRect ().x + originRect ().w / 2 ? Press::BarDown : Press::BarUp;
		repeat_ = now () + .45;
		stepBar ();
		return Action::Changed;
	}
	else if (main_.has (x, y) && !hasSong ()) press_ = Press::Panel;
	else if (main_.has (x, y)) {
		const int b = borderAt (x, y);
		if (b >= 0) { beginBorder (b); press_ = Press::Border; }
		else if (lane ().has (x, y)) press_ = Press::Lane;
		else if (sel_ >= 0 && editor ().has (x, y)) return editorClick (x, y);
	}
	else if (save_.has (x, y) && hasChords ()) press_ = Press::Save;
	else if (drag_.has (x, y) && hasChords ()) press_ = Press::Drag;
	else for (auto& s : segs ())
		if (s.r.has (x, y)) {
			int i = std::clamp ((int)((x - s.r.x) / (s.r.w / (double)s.items.size ())), 0, (int)s.items.size () - 1);
			Settings n = set_;
			n.*(s.field) = i;
			if (n == set_) return Action::None;
			m_.setSettings (n);
			return Action::Changed;
		}
	return Action::None;
}

Action Ui::mouseDragged (double x, double y)
{
	if (press_ == Press::Border) {
		if (!bd_.moved && std::fabs (x - px_) < 3) return Action::None; // Klick mit leichtem Zittern
		const bool m = moveBorder (qAt (x));
		hoverQ_ = bd_.at;
		return m ? Action::Changed : Action::None;
	}
	if (press_ == Press::Drag && std::hypot (x - px_, y - py_) > 3) { press_ = Press::None; return Action::BeginDrag; }
	return Action::None;
}

Action Ui::mouseUp (double x, double y)
{
	Press p = press_;
	press_ = Press::None;
	if (p == Press::Border) {
		if (bd_.moved && std::fabs (bd_.at - bd_.t) < 1e-6) m_.undoEdit (); // zurueckgeschoben: kein leerer Schritt
		if (bd_.moved) return Action::Changed;
		p = Press::Lane; // nur geklickt: Akkord auswaehlen
	}
	if (p == Press::Lane && lane ().has (x, y) && std::fabs (x - px_) < 5) {
		const int v = m_.version ();
		clickLane (x);
		return m_.version () != v ? Action::Changed : Action::None;
	}
	if (p == Press::Open && open_.has (x, y)) return Action::OpenFile;
	if (p == Press::Panel && main_.has (x, y)) return Action::OpenFile;
	if (p == Press::Save && save_.has (x, y)) return Action::SaveFile;
	if (p == Press::Settings && setR_.has (x, y)) { showSettings_ = !showSettings_; sel_ = -1; return Action::None; }
	if (p == Press::Default && fileButton (0).has (x, y)) {
		if (m_.saveSettings ()) setMessage ("Als Standard gespeichert", "Saved as default"); else setMessage ("Speichern fehlgeschlagen", "Could not save");
		return Action::None;
	}
	if (p == Press::SaveSet && fileButton (1).has (x, y)) return Action::SaveSettings;
	if (p == Press::Updates && updateRect ().has (x, y)) { setMessage ("GitHub-Seite im Browser ge\xC3\xB6" "ffnet", "GitHub page opened in the browser"); return Action::OpenUpdates; }
	if (p == Press::LoadSet && fileButton (2).has (x, y)) return Action::LoadSettings;
	if (p == Press::Clear && clear_.has (x, y)) {
		if (hasSong ()) { m_.clear (); setMessage ("Akkorde gel\xC3\xB6scht", "Chords cleared"); }
		else if (m_.undoClear ()) setMessage ("Akkorde wiederhergestellt", "Chords restored");
		else return Action::None;
		return Action::Changed;
	}
	return Action::None;
}

bool Ui::wheel (double dx, double dy)
{
	if (!hasSong () || showSettings_) return false;
	double old = scroll_;
	double w = tl ().w, max = std::max (0.0, ana_.bars.back () * ppq (w) - w);
	scroll_ = std::clamp (scroll_ - (std::fabs (dx) > std::fabs (dy) ? dx : dy), 0.0, max);
	userScrolled ();
	return scroll_ != old;
}

bool Ui::moveFocus (int dir)
{
	sync ();
	const int i = selected ();
	if (i < 0 || showSettings_) return false;
	if (press_ == Press::Border) return true; // waehrend des Ziehens nicht wechseln
	const int n = std::clamp (i + dir, 0, (int)ana_.chords.size () - 1);
	const Chord& c = ana_.chords[(size_t)n];
	sel_ = c.on + 1e-4;
	// Ausschnitt nachfuehren
	const double w = tl ().w, k = ppq (w), a = c.on * k, b = c.off * k;
	if (a < scroll_) scroll_ = a - 20;
	else if (b > scroll_ + w) scroll_ = std::min (a - 20, b - w + 20);
	scroll_ = std::clamp (scroll_, 0.0, std::max (0.0, ana_.bars.back () * k - w));
	return true;
}

bool Ui::magnify (double x, double y, double amount)
{
	if (!hasSong () || showSettings_ || !main_.has (x, y)) return false;
	const double w = tl ().w, k0 = ppq (w), 
		px = engaged_ ? std::clamp (playX (), 0.0, w) : std::clamp (x - tl ().x, 0.0, w); // laufender Playhead bleibt stehen
	const double base = baseZoom (w / std::max (1.0, ana_.bars.back ()));
	const double q = (px + scroll_) / k0;
	zoom_ = k0 / base * std::clamp (1 + amount, .5, 2.0);
	const double k1 = ppq (w);
	zoom_ = k1 / base; // auf den erlaubten Bereich begrenzt
	scroll_ = std::clamp (q * k1 - px, 0.0, std::max (0.0, ana_.bars.back () * k1 - w));
	if (!engaged_) userScrolled ();
	return std::fabs (k1 - k0) > 1e-6;
}

bool Ui::resetZoom (double x, double y)
{
	if (zoom_ == 1 || showSettings_ || !main_.has (x, y)) return false;
	zoom_ = 1;
	return true; // draw() begrenzt scroll_
}

bool Ui::playVisible () const
{
	const double w = tl ().w, x = playQ () * ppq (w) - scroll_;
	return x >= 0 && x <= w;
}

double Ui::now () const { return clock ? clock () : std::chrono::duration<double> (std::chrono::steady_clock::now ().time_since_epoch ()).count (); }

void Ui::stepBar ()
{
	m_.setStartBar (Model::startBar (song_) + (press_ == Press::BarUp ? 1 : -1));
	sync ();
}

// Die DAW meldet die Position nur je Audioblock. Dazwischen laeuft die Anzeige mit dem Tempo weiter
// und gleicht sich sanft an die gemeldeten Werte an.
void Ui::updateClock ()
{
	const double now = this->now ();
	const double raw = m_.hostPos, perSec = m_.hostTempo / 60.0, dt = std::clamp (now - clkT_, 0.0, .25);
	const bool play = m_.hostPlaying;
	if (raw != clkRaw_) clkRawT_ = now;
	if (!play || !clkPlay_) pos_ = raw;
	else {
		double est = pos_ + (now - clkRawT_ < .25 ? dt * perSec : 0); // keine Meldungen mehr: stehen bleiben
		const double err = raw - est;
		pos_ = std::fabs (err) > .2 * perSec ? raw : est + .1 * err;
	}
	clkT_ = now; clkRaw_ = raw; clkPlay_ = play;
}

// Nach Scrollen oder Zoomen von Hand: ausserhalb des Bildes ruht das Mitlaufen bis zum naechsten Start,
// rechts der Mitte wartet es, bis der Playhead den Rand erreicht.
void Ui::userScrolled ()
{
	engaged_ = false;
	follow_ = !playInSong () || playVisible ();
	hold_ = playInSong () && playVisible () && playX () > tl ().w / 2;
}

// true, wenn sich die Ansicht geaendert hat. Der Playhead laeuft bis zur Mitte und bleibt dort stehen,
// waehrend der Inhalt darunter scrollt; am Ende des Stuecks laeuft er bis zum Rand weiter.
bool Ui::trackPlayhead ()
{
	updateClock ();
	if (!hasSong () || showSettings_) return false;
	const double pos = pos_;
	const bool play = m_.hostPlaying, in = playInSong ();
	const bool jump = pos < lastPos_ - .05 || pos > lastPos_ + 2 || (play && !lastPlay_);
	lastPos_ = pos; lastPlay_ = play;
	if (!in) {
		follow_ = true;
		engaged_ = hold_ = false;
		bool was = drawnX_ > -1e8;
		drawnX_ = -1e9;
		return was;
	}
	const double w = tl ().w, mid = w / 2, max = std::max (0.0, ana_.bars.back () * ppq (w) - w), before = scroll_;
	auto place = [&] (double x) { scroll_ = std::clamp (playQ () * ppq (w) - x, 0.0, max); };
	if (jump) engaged_ = hold_ = false;
	if (!editing ()) { // beim Bearbeiten bleibt der Ausschnitt stehen
		if (jump && !playVisible ()) place (mid);
		if (playVisible () && !hold_) follow_ = true;
		if (play && follow_) {
			const double x = playX ();
			if (!engaged_ && x >= (hold_ ? w : mid)) { engaged_ = true; hold_ = false; ease_ = x - mid; }
			if (engaged_) { ease_ = std::fabs (ease_) < .5 ? 0 : ease_ * .85; place (mid + ease_); }
		} else engaged_ = false;
	} else engaged_ = false;
	const double x = playX ();
	if (std::fabs (x - drawnX_) < .25 && std::fabs (scroll_ - before) < .01) return false;
	drawnX_ = x;
	return true;
}

bool Ui::tick ()
{
	if ((press_ == Press::BarDown || press_ == Press::BarUp) && now () >= repeat_) { stepBar (); repeat_ = now () + .07; }
	bool re = m_.version () != ver_;
	if (trackPlayhead ()) re = true;
	if (msgTicks_ > 0 && --msgTicks_ == 0) re = true;
	return re;
}

} // namespace akf
