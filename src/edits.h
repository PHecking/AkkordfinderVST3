// Von Hand geaenderte Akkorde. Sie liegen als Zeitbereiche ueber der Analyse: ausserhalb davon
// gelten weiter die automatisch erkannten Akkorde, auch wenn Tiefe oder Raster geaendert werden.
#pragma once
#include "chords.h"

namespace akf {

struct ChordType { const char* label; const char* suffix; std::vector<int> tones; };
constexpr int kTypesPerRow = 11;
const std::vector<ChordType>& chordTypes ();   // 3 Reihen zu kTypesPerRow

Edit editFrom (const Chord& c);                                  // aktueller Inhalt als Bearbeitung
void cutEdits (std::vector<Edit>& v, double a, double b);        // Bereich wieder der Analyse ueberlassen
void paintEdit (std::vector<Edit>& v, const Edit& e);            // Bereich ueberschreiben
Analysis applyEdits (const Analysis& base, const std::vector<Edit>& v, const Settings& set);

void serializeEdits (const std::vector<Edit>& v, Bytes& out);
bool deserializeEdits (const uint8_t*& p, const uint8_t* end, std::vector<Edit>& v);

} // namespace akf
