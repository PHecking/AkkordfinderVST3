// Akkorderkennung und Erzeugung der Akkord-Noten.
#pragma once
#include "song.h"

namespace akf {

enum Depth { kTriads = 0, kSevenths = 1, kExtended = 2 };
enum Grid { kBar = 0, kHalfBar = 1, kQuarter = 2, kEighth = 3 };
enum Names { kNamesByKey = 0, kNamesFlat = 1, kNamesSharp = 2 }; // nach Tonart / Des, Es, As / Cis, Dis, Gis
enum Voicing { kRootPosition = 0, kVoiceLeading = 1 };

struct Settings {
	int depth = kSevenths;
	int grid = kQuarter;
	int voicing = kRootPosition;
	int bass = 1;
	int extras = 0;               // Akkordnamen, Tempo, Taktart in die MIDI-Datei schreiben
	int midiOut = 1;              // Akkorde waehrend der Wiedergabe am MIDI-Ausgang senden
	int names = kNamesByKey;
	int german = 1;               // 1: H, B, Cis, Es   0: B, Bb, C#, Eb
	int lang = 0;                 // Sprache der Oberflaeche: 0 Deutsch, 1 Englisch
	int theme = 0;                // Farbhintergrund
	bool operator== (const Settings& o) const {
		return depth == o.depth && grid == o.grid && voicing == o.voicing && bass == o.bass && extras == o.extras && midiOut == o.midiOut && theme == o.theme && names == o.names && german == o.german && lang == o.lang;
	}
};

struct Chord {
	double on = 0, off = 0;
	int root = 0;                 // 0..11
	int bass = 0;                 // 0..11 (Basston, ungleich root bei Slash-Akkorden)
	std::vector<int> tones;       // Intervalle ab Grundton, aufsteigend (Erweiterungen > 12)
	std::string name;
	std::string suffix;           // Name ohne Grundton und Bass
	int ownBass = 0;              // Basston auch bei ausgeschaltetem Bass
	bool edited = false;
};

struct Analysis {
	std::vector<Chord> chords;
	int keyRoot = 0; bool keyMinor = false;
	std::string keyName;
	std::vector<double> bars;     // Taktanfaenge inkl. Endpunkt
	std::vector<double> grid;     // Rasterpunkte inkl. Endpunkt
};

std::string noteName (int pc, int majTonic, int names, bool german = true);
std::string chordName (int root, int bass, const std::string& suffix, int majTonic, int names, bool german = true);

Analysis analyze (const Song& song, const Settings& set);
std::vector<OutNote> voice (const Analysis& a, const Settings& set);
Bytes chordsToMidi (const Song& song, const Analysis& a, const Settings& set);

} // namespace akf
