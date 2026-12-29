// Song-Datenmodell sowie Lesen/Schreiben von Standard-MIDI-Dateien.
// Alle Zeiten sind in Viertelnoten (double) ab Dateianfang angegeben.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace akf {

struct Note { double on = 0, off = 0; int pitch = 60, vel = 100, ch = 0; };
struct TimeSig { double pos = 0; int num = 4, den = 4; };
struct Tempo { double pos = 0; double bpm = 120; };

// Bearbeiteter Zeitbereich; none = hier soll kein Akkord klingen
struct Edit {
	double on = 0, off = 0;
	bool none = false;
	int root = 0, bass = 0;
	std::vector<int> tones;
	std::string suffix;
	bool operator== (const Edit& o) const {
		return on == o.on && off == o.off && none == o.none && root == o.root && bass == o.bass && tones == o.tones && suffix == o.suffix;
	}
};

struct Song {
	std::string name;
	double origin = 0;           // Projektposition (Viertel), an der das Stueck in der DAW beginnt
	std::vector<Edit> edits;     // von Hand geaenderte Akkorde, sortiert und ueberschneidungsfrei
	std::vector<Note> notes;     // nach on sortiert
	std::vector<TimeSig> sigs;   // nie leer, erstes Element bei 0
	std::vector<Tempo> tempos;   // darf leer sein (= keine Tempoinfo in der Quelle)
	double end () const;
	void normalize ();           // sortieren, Mindestwerte sicherstellen
};

using Bytes = std::vector<uint8_t>;

// Sucht "MThd" auch innerhalb umhuellter Daten. false, wenn keine Noten enthalten sind.
bool parseMidi (const uint8_t* data, size_t size, Song& out);

struct OutNote { double on, off; int pitch, vel; };
struct OutText { double pos; std::string text; };
// extras = false: nur Spurname und Noten. Uebrige Meta-Events (Text, Tempo, Taktart) legt Cubase
// beim Import sonst auf einer eigenen SysEx-Spur ab.
// extras = true schreibt deshalb Format 0, sonst Format 1; mit Format 1 entsteht in Cubase keine SysEx-Spur.
Bytes writeMidi (const Song& src, const std::vector<OutNote>& notes,
                 const std::vector<OutText>& texts, const std::string& trackName, bool extras);

// Kompakte Serialisierung fuer den Plugin-Zustand im DAW-Projekt
void serializeSong (const Song& s, Bytes& out);
bool deserializeSong (const uint8_t*& p, const uint8_t* end, Song& s);

} // namespace akf
