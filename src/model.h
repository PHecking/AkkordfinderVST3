// Gemeinsamer Zustand von Audio-Teil, DAW-Projektspeicherung und Oberflaeche.
#pragma once
#include "chords.h"
#include "chordout.h"
#include "edits.h"
#include <atomic>
#include <mutex>

namespace akf {

class Model {
public:
	ScheduleSlot schedule;        // Noten fuer den MIDI-Ausgang
	// Transport der DAW, bei jedem Audioblock aktualisiert
	std::atomic<double> hostPos {0}, hostTempo {120};
	std::atomic<bool> hostPlaying {false}, hostValid {false};
	std::atomic<int> viewW {840}, viewH {470}; // zuletzt benutzte Fenstergroesse

	// --- alle folgenden Methoden sind durch mutex geschuetzt ---
	bool load (const uint8_t* data, size_t n, const std::string& name);
	void setSettings (const Settings& s);
	Settings settings () const { std::lock_guard<std::mutex> l (m_); return set_; }
	Song song () const { std::lock_guard<std::mutex> l (m_); return song_; }
	Analysis analysis () const { std::lock_guard<std::mutex> l (m_); return ana_; }
	int version () const { return version_.load (); }
	Bytes midi () const;
	std::string exportName () const;

	// Projekttakt, in dem das Stueck beginnt (ab 1). Taktlaenge nach der ersten Taktart.
	void setStartBar (int bar);
	static int startBar (const Song& s);

	// Bearbeitete Akkorde ersetzen. remember: vorigen Stand fuer undoEdit() merken
	void setEdits (std::vector<Edit> e, bool remember);
	bool undoEdit ();
	bool canUndoEdit () const { std::lock_guard<std::mutex> l (m_); return !history_.empty (); }

	void clear ();                // Noten und Akkorde entfernen; undoClear() holt sie zurueck
	bool undoClear ();
	bool canUndoClear () const { std::lock_guard<std::mutex> l (m_); return !cleared_.notes.empty (); }

	// Einstellungen (ohne Noten) als Textdatei; "" = Standard fuer neue Instanzen
	bool saveSettings (const std::string& path = {}) const;
	bool loadSettings (const std::string& path = {});

	Bytes saveState () const;
	bool loadState (const uint8_t* d, size_t n);

private:
	void refreshLocked ();        // Analyse und MIDI-Ausgang neu berechnen
	void overlayLocked ();        // nur Bearbeitungen neu anwenden
	void publishLocked ();
	mutable std::mutex m_;
	Song song_;
	Song cleared_;                // zuletzt geloeschtes Stueck
	Settings set_;
	Analysis base_;               // reine Analyse
	Analysis ana_;                // Analyse mit Bearbeitungen
	std::vector<std::vector<Edit>> history_;
	std::atomic<int> version_ {0};
};

} // namespace akf
