# AkkordfinderVST3

*[Deutsche Beschreibung weiter unten](#deutsch)*

VST3 and Audio Unit plugin for chord recognition in MIDI tracks, for Cubase, Logic Pro and other DAWs. It reads a MIDI part, determines the chords and outputs them as MIDI.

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
| Linux | 64-bit, X11 desktop (tested under xrdp; no release package yet, build from source) |

The VST3 version is in use in Cubase on Apple Silicon, the Audio Unit has been tested in Logic Pro. The versions for Windows and Intel Macs are new and have seen little testing so far. The Linux version is new: loading in REAPER and drawing the editor are tested, use inside a DAW is still untested. The plugins are not signed with a developer certificate or notarized.

## Installation

The ready-made packages are available under [Releases](../../releases).

**macOS, VST3** (`Akkordfinder-macOS.zip`)**:** Quit the DAW, unpack the ZIP in the “Downloads” folder and run in Terminal:

```sh
mkdir -p ~/Library/Audio/Plug-Ins/VST3
rm -rf ~/Library/Audio/Plug-Ins/VST3/Akkordfinder.vst3
cp -R ~/Downloads/Akkordfinder.vst3 ~/Library/Audio/Plug-Ins/VST3/
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Akkordfinder.vst3
```

**macOS, Audio Unit** (`Akkordfinder-macOS-AU.zip`), for Logic Pro and other DAWs without VST3 support:

```sh
mkdir -p ~/Library/Audio/Plug-Ins/Components
rm -rf ~/Library/Audio/Plug-Ins/Components/Akkordfinder.component
cp -R ~/Downloads/Akkordfinder.component ~/Library/Audio/Plug-Ins/Components/
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/Akkordfinder.component
killall -9 AudioComponentRegistrar
```

The command `auval -v aumi akkf Akkf` checks the MIDI effect, `auval -v aumu akkf Akkf` the instrument. If `AudioComponentRegistrar` is not running, the message “No matching processes” can be ignored.

**Windows:** Quit the DAW, unpack the ZIP and copy the folder `Akkordfinder.vst3` to `C:\Program Files\Common Files\VST3`.

**Linux:** No release package yet. Build from source (`./build.sh linux`, see Building) and copy the bundle to the user plugin folder:

```sh
mkdir -p ~/.vst3
rsync -a --delete build/linux/Akkordfinder.vst3 ~/.vst3/
```

Then rescan the plug-ins in the DAW. Requirements: an X11 session (Xorg or XWayland); file dialogs (Tk, zenity or kdialog) and drag & drop via Xdnd (MIDI files in and out) work there, as verified under Reaper. Wayland without XWayland is not yet supported.

The plugin appears in the DAW as an instrument, the Audio Unit also as a MIDI effect named “Akkordfinder MIDI”. The interface starts in German; it can be switched to English under “Einstellungen” → “Sprache”. Note names are switched separately under “Note names”.

## Usage

- **Position:** The DAW does not tell the plugin where a dropped part is located in the project. If the part does not start in bar 1, the project bar is set with “Part at bar”. Playhead, MIDI output and bar numbers follow this setting.
- **MIDI output:** In Cubase, select the Akkordfinder output as MIDI input on the target instrument track and switch on Monitor.
- **Logic Pro:** Insert “Akkordfinder MIDI” in the MIDI FX slot of an instrument track. During playback, that instrument then plays the chords. While chords are being output, notes from the track itself are not passed on; with MIDI Out switched off or playback stopped, they pass through unchanged.
- **Editor:** Click a chord. The arrow keys move to the previous or next chord.

  ![Chord editor](bilder/editor-en.png)

- **Settings:** Background colour, language, note names and contents of the MIDI file. “Save as default” applies to newly loaded instances; everything is saved automatically in the DAW project.

  ![Settings](bilder/settings-en.png)

- **Zoom:** Pinch gesture, on Windows also Ctrl and mouse wheel.
- **SysEx track in Cubase:** Chord names, tempo and time signature are written to the MIDI file only on request, because Cubase creates a separate track for them. This requires “Auto Dissolve Format 0” to be enabled in Cubase under Preferences → MIDI → MIDI File.
- Drums on channel 10 are ignored.

## Building

```sh
./build.sh mac   # VST3, universal bundle in build/mac
./build.sh au    # Audio Unit, universal bundle in build/au
./build.sh win   # Windows 64-bit in build/win, using Zig
./build.sh linux # VST3 for this machine's architecture in build/linux (needs libx11-dev, libcairo2-dev)
```

The script downloads the Steinberg VST3 SDK if needed. Requirements are listed at the top of the file. The packages so far were built on Linux; building directly on a Mac is intended but not yet tested.

## Structure

| Path | Contents |
|---|---|
| `src/song.*` | Reading and writing MIDI files |
| `src/chords.*` | Chord recognition, voice leading |
| `src/edits.*` | Edited chords |
| `src/ui.*` | Interface, platform-independent |
| `src/platform_mac.cpp`, `src/platform_win.cpp`, `src/platform_linux.cpp` | Window, drag & drop, dialogs |
| `src/plugin.cpp` | VST3 integration |
| `src/au.*`, `src/au_view.cpp` | Audio Unit integration |
| `shim`, `stubs` | Declarations for building the Mac plugin on Linux |
| `tests` | Tests for recognition, plugin, editor, Audio Unit, hosts (Windows, Linux) and the Linux GUI (in Xephyr; `tests/build_tests.sh`) |

## License

MIT, see [LICENSE](LICENSE).

Uses the VST3 SDK, © Steinberg Media Technologies GmbH, MIT license. VST and Cubase are trademarks of Steinberg Media Technologies GmbH.

---

## Deutsch

VST3- und Audio-Unit-Plugin zur Akkorderkennung in MIDI-Spuren, für Cubase, Logic Pro und andere DAWs. Es liest einen MIDI-Part ein, ermittelt die Akkorde und gibt sie als MIDI wieder aus.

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
| Linux | 64 Bit, X11-Desktop (unter xrdp getestet; noch kein Release-Paket, aus Quelltext bauen) |

In Cubase auf Apple Silicon ist die VST3-Version im Einsatz, die Audio Unit ist in Logic Pro getestet. Die Versionen für Windows und Intel-Macs sind neu und bisher wenig erprobt. Die Linux-Version ist neu: Laden in Reaper und Zeichnen des Editors sind getestet, der DAW-Alltag nicht. Die Plugins sind nicht signiert oder notarisiert.

### Installation

Die fertigen Pakete liegen unter [Releases](../../releases).

**macOS, VST3** (`Akkordfinder-macOS.zip`)**:** DAW beenden, ZIP im Ordner „Downloads“ entpacken und im Terminal ausführen:

```sh
mkdir -p ~/Library/Audio/Plug-Ins/VST3
rm -rf ~/Library/Audio/Plug-Ins/VST3/Akkordfinder.vst3
cp -R ~/Downloads/Akkordfinder.vst3 ~/Library/Audio/Plug-Ins/VST3/
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Akkordfinder.vst3
```

**macOS, Audio Unit** (`Akkordfinder-macOS-AU.zip`), für Logic Pro und andere DAWs ohne VST3:

```sh
mkdir -p ~/Library/Audio/Plug-Ins/Components
rm -rf ~/Library/Audio/Plug-Ins/Components/Akkordfinder.component
cp -R ~/Downloads/Akkordfinder.component ~/Library/Audio/Plug-Ins/Components/
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/Akkordfinder.component
killall -9 AudioComponentRegistrar
```

Der Befehl `auval -v aumi akkf Akkf` prüft den MIDI-Effekt, `auval -v aumu akkf Akkf` das Instrument. Läuft `AudioComponentRegistrar` gerade nicht, kann die Meldung „No matching processes“ ignoriert werden.

**Windows:** DAW beenden, ZIP entpacken und den Ordner `Akkordfinder.vst3` nach `C:\Program Files\Common Files\VST3` kopieren.

**Linux:** Noch kein Release-Paket. Aus dem Quelltext bauen (`./build.sh linux`, siehe Bauen) und das Bundle in den Benutzer-Ordner kopieren:

```sh
mkdir -p ~/.vst3
rsync -a --delete build/linux/Akkordfinder.vst3 ~/.vst3/
```

Anschließend in der DAW die Plug-ins neu einlesen. Vorausgesetzt wird eine X11-Sitzung (Xorg oder XWayland); Datei-Dialoge (Tk, zenity oder kdialog) und Drag & Drop über Xdnd (MIDI-Dateien rein und raus) funktionieren dort, unter Reaper getestet. Wayland ohne XWayland wird noch nicht unterstützt.

Das Plugin erscheint in der DAW als Instrument, die Audio Unit zusätzlich als MIDI-Effekt „Akkordfinder MIDI“.

### Bedienung

- **Position:** Das Plugin erfährt von der DAW nicht, wo ein hineingezogener Part im Projekt liegt. Beginnt er nicht in Takt 1, wird der Projekttakt bei „Part ab Takt“ eingestellt. Playhead, MIDI-Ausgang und Taktzahlen richten sich danach.
- **MIDI-Ausgang:** In Cubase auf der Ziel-Instrumentenspur den Ausgang von Akkordfinder als MIDI-Eingang wählen und den Monitor einschalten.
- **Logic Pro:** „Akkordfinder MIDI“ auf einer Instrumentenspur in den Slot „MIDI-FX“ laden. Bei der Wiedergabe spielt das Instrument dieser Spur dann die Akkorde. Solange Akkorde ausgegeben werden, gelangen Noten der Spur selbst nicht zum Instrument; bei ausgeschaltetem MIDI-Out oder gestoppter Wiedergabe laufen sie unverändert durch.
- **Editor:** Klick auf einen Akkord. Die Pfeiltasten wechseln zum vorigen oder nächsten Akkord.

  ![Akkord-Editor](bilder/editor.png)

- **Einstellungen:** Farbhintergrund, Sprache, Notennamen und Inhalt der MIDI-Datei. „Als Standard speichern“ gilt für neu geladene Instanzen, im DAW-Projekt wird alles automatisch gesichert.

  ![Einstellungen](bilder/einstellungen.png)

- **Zoom:** Pinch-Geste, unter Windows auch Strg und Mausrad.
- **SysEx-Spur in Cubase:** Akkordnamen, Tempo und Taktart werden nur auf Wunsch in die MIDI-Datei geschrieben, weil Cubase dafür eine eigene Spur anlegt. Voraussetzung ist, dass in Cubase unter Programmeinstellungen → MIDI → MIDI-Datei die Option „Format 0 automatisch auflösen“ („Auto Dissolve Format 0“) eingeschaltet ist.
- Schlagzeug auf Kanal 10 wird ignoriert.

### Bauen

```sh
./build.sh mac   # VST3, Universal-Bundle nach build/mac
./build.sh au    # Audio Unit, Universal-Bundle nach build/au
./build.sh win   # Windows 64 Bit nach build/win, mit Zig
./build.sh linux # VST3 für die Architektur dieses Rechners nach build/linux (libx11-dev, libcairo2-dev)
```

Das Skript lädt bei Bedarf das VST3-SDK von Steinberg. Voraussetzungen stehen am Anfang der Datei. Die bisherigen Pakete wurden unter Linux erzeugt; der Build direkt auf einem Mac ist vorgesehen, aber noch nicht getestet.

### Aufbau

| Pfad | Inhalt |
|---|---|
| `src/song.*` | MIDI-Dateien lesen und schreiben |
| `src/chords.*` | Akkorderkennung, Stimmführung |
| `src/edits.*` | Bearbeitete Akkorde |
| `src/ui.*` | Oberfläche, plattformunabhängig |
| `src/platform_mac.cpp`, `src/platform_win.cpp`, `src/platform_linux.cpp` | Fenster, Drag & Drop, Dialoge |
| `src/plugin.cpp` | VST3-Anbindung |
| `src/au.*`, `src/au_view.cpp` | Audio-Unit-Anbindung |
| `shim`, `stubs` | Deklarationen zum Bauen des Mac-Plugins unter Linux |
| `tests` | Tests für Erkennung, Plugin, Editor, Audio Unit, Hosts (Windows, Linux) und GUI (Linux, in Xephyr; `tests/build_tests.sh`) |

### Lizenz

MIT, siehe [LICENSE](LICENSE).

Verwendet das VST3-SDK, © Steinberg Media Technologies GmbH, MIT-Lizenz. VST und Cubase sind Marken der Steinberg Media Technologies GmbH.
