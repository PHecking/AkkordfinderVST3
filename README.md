# AkkordfinderVST3

*[Deutsche Beschreibung weiter unten](#deutsch)*

VST3 plugin for chord recognition in MIDI tracks, for Cubase and other DAWs. It reads a MIDI part, determines the chords and outputs them as MIDI.

![Plugin window](bilder/window-en.png)

## Features

- Three levels of chord depth: triads, with sevenths, with extensions. For a pad track, this allows plain triads to be output even if the original contains tensions.
- Shortest distance between chord changes: bar, half bar, quarter or eighth note
- MIDI parts and MIDI files in by drag & drop, chords out by drag & drop or as a file
- Chord editing: root, type, bass note, moving boundaries, splitting, joining
- MIDI output in sync with playback
- The view follows playback: the playhead runs to the middle of the window, then the content scrolls
- Root position or smooth voice leading, with or without bass note
- Interface and note names can be set separately to English (B, C#, Eb) or German (H, Cis, Es)
- Resizable window, eight background colours

## Systems

| System | Requirement |
|---|---|
| macOS | Apple Silicon from macOS 11, Intel from macOS 10.15 |
| Windows | Windows 10 and 11, 64-bit |

The plugin is in use in Cubase on Apple Silicon. The versions for Windows and Intel Macs are new and have seen little testing so far. The plugins are not signed with a developer certificate or notarized.

## Installation

The ready-made packages are available under [Releases](../../releases).

**macOS:** Quit the DAW, unpack the ZIP in the “Downloads” folder and run in Terminal:

```sh
mkdir -p ~/Library/Audio/Plug-Ins/VST3
rm -rf ~/Library/Audio/Plug-Ins/VST3/Akkordfinder.vst3
cp -R ~/Downloads/Akkordfinder.vst3 ~/Library/Audio/Plug-Ins/VST3/
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Akkordfinder.vst3
```

**Windows:** Quit the DAW, unpack the ZIP and copy the folder `Akkordfinder.vst3` to `C:\Program Files\Common Files\VST3`.

The plugin appears in the DAW as an instrument. The interface starts in German; it can be switched to English under “Einstellungen” → “Sprache”. Note names are switched separately under “Note names”.

## Usage

- **Position:** The DAW does not tell the plugin where a dropped part is located in the project. If the part does not start in bar 1, the project bar is set with “Part at bar”. Playhead, MIDI output and bar numbers follow this setting.
- **MIDI output:** In Cubase, select the Akkordfinder output as MIDI input on the target instrument track and switch on Monitor.
- **Editor:** Click a chord. The arrow keys move to the previous or next chord.

  ![Chord editor](bilder/editor-en.png)

- **Settings:** Background colour, language, note names and contents of the MIDI file. “Save as default” applies to newly loaded instances; everything is saved automatically in the DAW project.

  ![Settings](bilder/settings-en.png)

- **Zoom:** Pinch gesture, on Windows also Ctrl and mouse wheel.
- **SysEx track in Cubase:** Chord names, tempo and time signature are written to the MIDI file only on request, because Cubase creates a separate track for them. This requires “Auto Dissolve Format 0” to be enabled in Cubase under Preferences → MIDI → MIDI File.
- Drums on channel 10 are ignored.

## Building

```sh
./build.sh mac   # universal bundle in build/mac
./build.sh win   # Windows 64-bit in build/win, using Zig
```

The script downloads the Steinberg VST3 SDK if needed. Requirements are listed at the top of the file. The packages so far were built on Linux; building directly on a Mac is intended but not yet tested.

## Structure

| Path | Contents |
|---|---|
| `src/song.*` | Reading and writing MIDI files |
| `src/chords.*` | Chord recognition, voice leading |
| `src/edits.*` | Edited chords |
| `src/ui.*` | Interface, platform-independent |
| `src/platform_mac.cpp`, `src/platform_win.cpp` | Window, drag & drop, dialogs |
| `src/plugin.cpp` | VST3 integration |
| `shim`, `stubs` | Declarations for building the Mac plugin on Linux |
| `tests` | Tests for recognition, plugin, editor and Windows host |

## License

MIT, see [LICENSE](LICENSE).

Uses the VST3 SDK, © Steinberg Media Technologies GmbH, MIT license. VST and Cubase are trademarks of Steinberg Media Technologies GmbH.

---

## Deutsch

VST3-Plugin zur Akkorderkennung in MIDI-Spuren, für Cubase und andere DAWs. Es liest einen MIDI-Part ein, ermittelt die Akkorde und gibt sie als MIDI wieder aus.

![Plugin-Fenster](bilder/fenster.png)

### Funktionen

- Akkordtiefe in drei Stufen: Grundakkord, mit Septimen, mit Erweiterungen. Für eine Pad-Spur lassen sich so reine Dreiklänge ausgeben, auch wenn das Original Tensions enthält.
- Kleinster Abstand der Akkordwechsel: Takt, halber Takt, Viertel oder Achtel
- MIDI-Parts und MIDI-Dateien per Drag & Drop hinein, Akkorde per Drag & Drop oder als Datei hinaus
- Akkorde bearbeiten: Grundton, Typ, Basston, Grenzen verschieben, teilen, verbinden
- MIDI-Ausgang synchron zur Wiedergabe
- Die Ansicht folgt der Wiedergabe: Der Playhead läuft bis zur Fenstermitte, danach scrollt der Inhalt
- Grundstellung oder Stimmführung, mit oder ohne Basston
- Oberfläche und Notennamen getrennt auf Deutsch (H, Cis, Es) oder Englisch (B, C#, Eb)
- Skalierbares Fenster, acht Farbhintergründe

### Systeme

| System | Voraussetzung |
|---|---|
| macOS | Apple Silicon ab macOS 11, Intel ab macOS 10.15 |
| Windows | Windows 10 und 11, 64 Bit |

In Cubase auf Apple Silicon ist das Plugin im Einsatz. Die Versionen für Windows und Intel-Macs sind neu und bisher wenig erprobt. Die Plugins sind nicht signiert oder notarisiert.

### Installation

Die fertigen Pakete liegen unter [Releases](../../releases).

**macOS:** DAW beenden, ZIP im Ordner „Downloads“ entpacken und im Terminal ausführen:

```sh
mkdir -p ~/Library/Audio/Plug-Ins/VST3
rm -rf ~/Library/Audio/Plug-Ins/VST3/Akkordfinder.vst3
cp -R ~/Downloads/Akkordfinder.vst3 ~/Library/Audio/Plug-Ins/VST3/
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Akkordfinder.vst3
```

**Windows:** DAW beenden, ZIP entpacken und den Ordner `Akkordfinder.vst3` nach `C:\Program Files\Common Files\VST3` kopieren.

Das Plugin erscheint in der DAW als Instrument.

### Bedienung

- **Position:** Das Plugin erfährt von der DAW nicht, wo ein hineingezogener Part im Projekt liegt. Beginnt er nicht in Takt 1, wird der Projekttakt bei „Part ab Takt“ eingestellt. Playhead, MIDI-Ausgang und Taktzahlen richten sich danach.
- **MIDI-Ausgang:** In Cubase auf der Ziel-Instrumentenspur den Ausgang von Akkordfinder als MIDI-Eingang wählen und den Monitor einschalten.
- **Editor:** Klick auf einen Akkord. Die Pfeiltasten wechseln zum vorigen oder nächsten Akkord.

  ![Akkord-Editor](bilder/editor.png)

- **Einstellungen:** Farbhintergrund, Sprache, Notennamen und Inhalt der MIDI-Datei. „Als Standard speichern“ gilt für neu geladene Instanzen, im DAW-Projekt wird alles automatisch gesichert.

  ![Einstellungen](bilder/einstellungen.png)

- **Zoom:** Pinch-Geste, unter Windows auch Strg und Mausrad.
- **SysEx-Spur in Cubase:** Akkordnamen, Tempo und Taktart werden nur auf Wunsch in die MIDI-Datei geschrieben, weil Cubase dafür eine eigene Spur anlegt. Voraussetzung ist, dass in Cubase unter Programmeinstellungen → MIDI → MIDI-Datei die Option „Format 0 automatisch auflösen“ („Auto Dissolve Format 0“) eingeschaltet ist.
- Schlagzeug auf Kanal 10 wird ignoriert.

### Bauen

```sh
./build.sh mac   # Universal-Bundle nach build/mac
./build.sh win   # Windows 64 Bit nach build/win, mit Zig
```

Das Skript lädt bei Bedarf das VST3-SDK von Steinberg. Voraussetzungen stehen am Anfang der Datei. Die bisherigen Pakete wurden unter Linux erzeugt; der Build direkt auf einem Mac ist vorgesehen, aber noch nicht getestet.

### Aufbau

| Pfad | Inhalt |
|---|---|
| `src/song.*` | MIDI-Dateien lesen und schreiben |
| `src/chords.*` | Akkorderkennung, Stimmführung |
| `src/edits.*` | Bearbeitete Akkorde |
| `src/ui.*` | Oberfläche, plattformunabhängig |
| `src/platform_mac.cpp`, `src/platform_win.cpp` | Fenster, Drag & Drop, Dialoge |
| `src/plugin.cpp` | VST3-Anbindung |
| `shim`, `stubs` | Deklarationen zum Bauen des Mac-Plugins unter Linux |
| `tests` | Tests für Erkennung, Plugin, Editor und Windows-Host |

### Lizenz

MIT, siehe [LICENSE](LICENSE).

Verwendet das VST3-SDK, © Steinberg Media Technologies GmbH, MIT-Lizenz. VST und Cubase sind Marken der Steinberg Media Technologies GmbH.
