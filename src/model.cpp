#include "model.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace akf {
using Lock = std::lock_guard<std::mutex>;

void Model::refreshLocked () { base_ = analyze (song_, set_); overlayLocked (); }
void Model::overlayLocked () { ana_ = applyEdits (base_, song_.edits, set_); publishLocked (); }

void Model::publishLocked ()
{
	auto* s = new Schedule;
	s->enabled = set_.midiOut != 0;
	s->notes = voice (ana_, set_);
	for (auto& n : s->notes) { n.on += song_.origin; n.off += song_.origin; s->maxLen = std::max (s->maxLen, n.off - n.on); }
	std::stable_sort (s->notes.begin (), s->notes.end (), [] (const OutNote& a, const OutNote& b) { return a.on < b.on; });
	schedule.publish (s);
}

namespace { double firstBarLen (const Song& s) { return s.sigs.empty () ? 4.0 : 4.0 * s.sigs[0].num / s.sigs[0].den; } }

bool Model::load (const uint8_t* data, size_t n, const std::string& name)
{
	Song s;
	if (!parseMidi (data, n, s)) return false;
	s.name = name;
	Lock l (m_);
	// Enthaelt die Datei Leertakte vor der ersten Note, stimmt ihre Position schon. Sonst bleibt der
	// eingestellte Takt nur stehen, wenn derselbe Part noch einmal geladen wird.
	if (!song_.notes.empty () && s.name == song_.name && s.notes.front ().on < firstBarLen (s) - 1e-6) s.origin = song_.origin;
	cleared_ = Song {};
	history_.clear ();
	song_ = std::move (s);
	refreshLocked ();
	++version_;
	return true;
}

void Model::setSettings (const Settings& s)
{
	Lock l (m_);
	if (s == set_) return;
	set_ = s;
	refreshLocked ();
	++version_;
}

Bytes Model::midi () const { Lock l (m_); return chordsToMidi (song_, ana_, set_); }

std::string Model::exportName () const
{
	Lock l (m_);
	const std::string word = set_.lang ? "Chords" : "Akkorde";
	std::string n = song_.name.empty () ? word : song_.name + " " + word;
	for (char& c : n) if (strchr ("/:\\<>\"|?*", c) || (unsigned char)c < 32) c = '-';
	if (n[0] == '.') n[0] = '_';
	return n + ".mid";
}

int Model::startBar (const Song& s) { return (int)std::floor (s.origin / firstBarLen (s) + 1e-6) + 1; }

void Model::setStartBar (int bar)
{
	Lock l (m_);
	song_.origin = (std::clamp (bar, 1, 9999) - 1) * firstBarLen (song_);
	publishLocked ();
	++version_;
}

void Model::setEdits (std::vector<Edit> e, bool remember)
{
	Lock l (m_);
	if (e == song_.edits) return;
	if (remember) {
		if (history_.size () >= 200) history_.erase (history_.begin ());
		history_.push_back (song_.edits);
	}
	song_.edits = std::move (e);
	overlayLocked ();
	++version_;
}

bool Model::undoEdit ()
{
	Lock l (m_);
	if (history_.empty ()) return false;
	song_.edits = std::move (history_.back ());
	history_.pop_back ();
	overlayLocked ();
	++version_;
	return true;
}

void Model::clear ()
{
	Lock l (m_);
	if (song_.notes.empty ()) return;
	history_.clear ();
	cleared_ = std::move (song_);
	song_ = Song {};
	refreshLocked ();
	++version_;
}

bool Model::undoClear ()
{
	Lock l (m_);
	if (cleared_.notes.empty ()) return false;
	song_ = std::move (cleared_);
	cleared_ = Song {};
	refreshLocked ();
	++version_;
	return true;
}

namespace {
constexpr int kNumThemes = 8;
void clampSettings (Settings& s)
{
	s.depth = std::clamp (s.depth, 0, 2); s.grid = std::clamp (s.grid, 0, 3);
	s.voicing = std::clamp (s.voicing, 0, 1); s.bass = std::clamp (s.bass, 0, 1);
	s.extras = std::clamp (s.extras, 0, 1); s.names = std::clamp (s.names, 0, 2); s.german = std::clamp (s.german, 0, 1); s.lang = std::clamp (s.lang, 0, 1); s.midiOut = std::clamp (s.midiOut, 0, 1); s.theme = std::clamp (s.theme, 0, kNumThemes - 1);
}
#ifdef _WIN32
std::wstring wide (const std::string& s)
{
	int n = MultiByteToWideChar (CP_UTF8, 0, s.c_str (), (int)s.size (), nullptr, 0);
	std::wstring w ((size_t)n, 0);
	MultiByteToWideChar (CP_UTF8, 0, s.c_str (), (int)s.size (), &w[0], n);
	return w;
}
FILE* openUtf8 (const std::string& p, const char* mode) { return _wfopen (wide (p).c_str (), wide (mode).c_str ()); }
std::string defaultsPath (bool create)
{
	const wchar_t* base = _wgetenv (L"APPDATA");
	if (!base || !*base) return {};
	std::wstring p = std::wstring (base) + L"\\Akkordfinder";
	if (create) CreateDirectoryW (p.c_str (), nullptr);
	p += L"\\Standard.akkordfinder";
	int n = WideCharToMultiByte (CP_UTF8, 0, p.c_str (), (int)p.size (), nullptr, 0, nullptr, nullptr);
	std::string u ((size_t)n, 0);
	WideCharToMultiByte (CP_UTF8, 0, p.c_str (), (int)p.size (), &u[0], n, nullptr, nullptr);
	return u;
}
#elif __linux__
FILE* openUtf8 (const std::string& p, const char* mode) { return fopen (p.c_str (), mode); }
std::string defaultsPath (bool create)
{
	const char* xdg = getenv ("XDG_CONFIG_HOME");
	std::string p = (xdg && *xdg) ? xdg : (getenv ("HOME") ? std::string (getenv ("HOME")) + "/.config" : std::string ());
	if (p.empty ()) return {};
	p += "/Akkordfinder";
	if (create) mkdir (p.c_str (), 0755);
	return p + "/Standard.akkordfinder";
}
#else
FILE* openUtf8 (const std::string& p, const char* mode) { return fopen (p.c_str (), mode); }
std::string defaultsPath (bool create)
{
	const char* home = getenv ("HOME");
	if (!home || !*home) return {};
	std::string p = home;
	for (const char* d : {"/Library", "/Application Support", "/Akkordfinder"}) { p += d; if (create) mkdir (p.c_str (), 0755); }
	return p + "/Standard.akkordfinder";
}
#endif
const char kMagic[] = "Akkordfinder-Einstellungen 1";
}

bool Model::saveSettings (const std::string& path) const
{
	std::string p = path.empty () ? defaultsPath (true) : path;
	FILE* f = p.empty () ? nullptr : openUtf8 (p, "w");
	if (!f) return false;
	Settings s = settings ();
	bool ok = fprintf (f, "%s\ntiefe=%d\nraster=%d\nlage=%d\nbass=%d\nzusatzdaten=%d\nfarbe=%d\nmidiout=%d\nnotennamen=%d\ndeutschenoten=%d\nsprache=%d\nbreite=%d\nhoehe=%d\n", kMagic,
	                   s.depth, s.grid, s.voicing, s.bass, s.extras, s.theme, s.midiOut, s.names, s.german, s.lang, viewW.load (), viewH.load ()) > 0;
	return fclose (f) == 0 && ok;
}

bool Model::loadSettings (const std::string& path)
{
	std::string p = path.empty () ? defaultsPath (false) : path;
	FILE* f = p.empty () ? nullptr : openUtf8 (p, "r");
	if (!f) return false;
	char line[128];
	bool ok = fgets (line, sizeof line, f) && !strncmp (line, kMagic, strlen (kMagic));
	Settings s = settings ();
	int w = viewW, h = viewH;
	struct { const char* key; int* v; } map[] = {{"tiefe", &s.depth}, {"raster", &s.grid}, {"lage", &s.voicing}, {"bass", &s.bass},
		{"zusatzdaten", &s.extras}, {"farbe", &s.theme}, {"midiout", &s.midiOut}, {"notennamen", &s.names}, {"deutschenoten", &s.german}, {"sprache", &s.lang}, {"breite", &w}, {"hoehe", &h}};
	while (ok && fgets (line, sizeof line, f))
		if (char* eq = strchr (line, '=')) {
			*eq = 0;
			for (auto& m : map) if (!strcmp (m.key, line)) *m.v = atoi (eq + 1);
		}
	fclose (f);
	if (!ok) return false;
	clampSettings (s);
	viewW = w; viewH = h; // Grenzen setzt die Oberflaeche
	setSettings (s);
	return true;
}

Bytes Model::saveState () const
{
	Lock l (m_);
	Bytes b {'A', 'K', 'F', '8', (uint8_t)set_.depth, (uint8_t)set_.grid, (uint8_t)set_.voicing, (uint8_t)set_.bass,
	         (uint8_t)set_.extras, (uint8_t)set_.theme, (uint8_t)set_.midiOut, (uint8_t)set_.names, (uint8_t)set_.german, (uint8_t)set_.lang};
	for (int v : {viewW.load (), viewH.load ()}) { b.push_back ((uint8_t)v); b.push_back ((uint8_t)(v >> 8)); }
	uint8_t o[8];
	memcpy (o, &song_.origin, 8);
	b.insert (b.end (), o, o + 8);
	serializeSong (song_, b);
	serializeEdits (song_.edits, b);
	return b;
}

bool Model::loadState (const uint8_t* d, size_t n)
{
	if (n < 8 || !std::equal (d, d + 3, "AKF")) return false;
	// Aeltere Projekte: Version 1 ohne Fenstergroesse, Version 2 ohne Farbe/Zusatzdaten, Version 3 ohne Projektposition,
	// Version 4 ohne MIDI-Ausgang, Version 5 ohne bearbeitete Akkorde,
	// Version 6 ohne Notennamen, Version 7 ohne Sprachwahl
	const int ver = d[3] - '0';
	if (ver < 1 || ver > 8) return false;
	const size_t sz = ver >= 8 ? 14 : ver >= 7 ? 12 : ver >= 5 ? 11 : ver >= 3 ? 10 : 8, head = ver == 1 ? 8 : sz + (ver >= 4 ? 12 : 4);
	if (n < head) return false;
	Settings st = settings ();
	st.depth = d[4]; st.grid = d[5]; st.voicing = d[6]; st.bass = d[7];
	if (ver >= 3) { st.extras = d[8]; st.theme = d[9]; }
	if (ver >= 5) st.midiOut = d[10];
	if (ver >= 7) st.names = d[11];
	if (ver >= 8) { st.german = d[12]; st.lang = d[13]; }
	else { st.german = 1; st.lang = 0; } // aeltere Projekte bleiben deutsch
	clampSettings (st);
	Song s;
	const uint8_t* p = d + head;
	if (!deserializeSong (p, d + n, s)) return false;
	if (ver >= 6 && !deserializeEdits (p, d + n, s.edits)) return false;
	if (ver >= 4) { memcpy (&s.origin, d + sz + 4, 8); if (!std::isfinite (s.origin)) s.origin = 0; }
	if (ver > 1) { viewW = d[sz] | d[sz + 1] << 8; viewH = d[sz + 2] | d[sz + 3] << 8; }
	Lock l (m_);
	set_ = st;
	cleared_ = Song {};
	history_.clear ();
	song_ = std::move (s);
	refreshLocked ();
	++version_;
	return true;
}

} // namespace akf
