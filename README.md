<img src="bilder/logo.svg" width="96" height="96" alt="Akkordfinder logo">

# AkkordfinderVST3

*[Deutsche Beschreibung weiter unten](#deutsch)*

![Akkordfinder, 3D view of the plugin window](bilder/plugin-3d-en.jpg)

VST3, Audio Unit and CLAP plugin for chord recognition in MIDI tracks, for Cubase, Logic Pro, Bitwig Studio, REAPER and other DAWs. It reads a MIDI part, determines the chords and outputs them as MIDI.

**Download and updates:** the latest version is available under [Releases](../../releases/latest). An update is installed in the same way as the first [installation](#installation). On macOS, all commands listed there are needed again each time, because macOS blocks every newly downloaded copy.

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
- Resizable window, eight backgrounds with a subtle colour gradient

## Systems

| System | Requirement |
|---|---|
| macOS | Apple Silicon from macOS 11, Intel from macOS 10.15 |
| Windows | Windows 10 and 11, 64-bit |
| Linux | 64-bit (x86_64), glibc 2.28 or newer, X11 or XWayland |

The VST3 version is in use in Cubase on Apple Silicon, the Audio Unit has been tested in Logic Pro. The CLAP version loads in REAPER and passes clap-validator. The Windows version has been tested and runs. Both Linux versions have been tested on Fedora 45 without errors. The version for Intel Macs has seen little testing so far. The plugins are not signed with a developer certificate or notarized.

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

**macOS, CLAP** (`Akkordfinder-macOS-CLAP.zip`), for Bitwig Studio, REAPER and other DAWs with CLAP support:

```sh
mkdir -p ~/Library/Audio/Plug-Ins/CLAP
rm -rf ~/Library/Audio/Plug-Ins/CLAP/Akkordfinder.clap
cp -R ~/Downloads/Akkordfinder.clap ~/Library/Audio/Plug-Ins/CLAP/
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/CLAP/Akkordfinder.clap
```

**Windows, VST3** (`Akkordfinder-Windows.zip`)**:** Quit the DAW, unpack the ZIP and copy the folder `Akkordfinder.vst3` to `C:\Program Files\Common Files\VST3`.

**Windows, CLAP** (`Akkordfinder-Windows-CLAP.zip`)**:** Quit the DAW, unpack the ZIP and copy the file `Akkordfinder.clap` to `C:\Program Files\Common Files\CLAP`.

**Linux, VST3** (`Akkordfinder-Linux.zip`)**:** Quit the DAW and run in a terminal:

```sh
mkdir -p ~/.vst3
rm -rf ~/.vst3/Akkordfinder.vst3
unzip -o ~/Downloads/Akkordfinder-Linux.zip -d ~/.vst3
```

**Linux, CLAP** (`Akkordfinder-Linux-CLAP.zip`), for Bitwig Studio, REAPER and other DAWs with CLAP support:

```sh
mkdir -p ~/.clap
unzip -o ~/Downloads/Akkordfinder-Linux-CLAP.zip Akkordfinder.clap -d ~/.clap
```

The libraries libX11 and cairo are required, which desktop systems usually have. File dialogs need `zenity` or `kdialog`. The CLAP window opens only in DAWs that support CLAP timers.

The plugin appears in the DAW as an instrument, the Audio Unit and CLAP versions also as a MIDI effect named “Akkordfinder MIDI”. The interface starts in German; it can be switched to English under “Einstellungen” → “Sprache”. Note names are switched separately under “Note names”.

## Usage

- **Position:** The DAW does not tell the plugin where a dropped part is located in the project. If the part does not start in bar 1, the project bar is set with “Part at bar”. Playhead, MIDI output and bar numbers follow this setting.
- **MIDI output:** In Cubase, select the Akkordfinder output as MIDI input on the target instrument track and switch on Monitor.
- **Logic Pro:** Insert “Akkordfinder MIDI” in the MIDI FX slot of an instrument track. During playback, that instrument then plays the chords. While chords are being output, notes from the track itself are not passed on; with MIDI Out switched off or playback stopped, they pass through unchanged.
- **CLAP:** “Akkordfinder MIDI” is a note effect and is placed before the instrument. It behaves like the MIDI effect in Logic Pro.
- **Editor:** Click a chord. The arrow keys move to the previous or next chord.

  ![Chord editor](bilder/editor-en.png)

- **Settings:** Background colour, language, note names and contents of the MIDI file. “Save as default” applies to newly loaded instances; everything is saved automatically in the DAW project. “Updates on GitHub” opens this page in the browser; the plugin itself does not check for updates.

  ![Settings](bilder/settings-en.png)

- **Zoom:** Pinch gesture, on Windows and Linux Ctrl and mouse wheel.
- **SysEx track in Cubase:** Chord names, tempo and time signature are written to the MIDI file only on request, because Cubase creates a separate track for them. This requires “Auto Dissolve Format 0” to be enabled in Cubase under Preferences → MIDI → MIDI File.
- Drums on channel 10 are ignored.

## Building

```sh
./build.sh mac   # VST3, universal bundle in build/mac
./build.sh au    # Audio Unit, universal bundle in build/au
./build.sh win   # Windows 64-bit in build/win, using Zig
./build.sh clap-mac   # CLAP for macOS in build/clap-mac
./build.sh clap-win   # CLAP for Windows in build/clap-win
./build.sh linux      # VST3 for Linux in build/linux, needs libx11-dev and libcairo2-dev
./build.sh clap-linux # CLAP for Linux in build/clap-linux, same requirements
```

The script downloads the Steinberg VST3 SDK and the CLAP headers if needed. Requirements are listed at the top of the file. The packages so far were built on Linux; building directly on a Mac is intended but not yet tested.

## Structure

| Path | Contents |
|---|---|
| `src/song.*` | Reading and writing MIDI files |
| `src/chords.*` | Chord recognition, voice leading |
| `src/edits.*` | Edited chords |
| `src/ui.*` | Interface, platform-independent |
| `src/font.cpp`, `schrift` | Wordmark in Academico |
| `src/platform_mac.cpp`, `src/platform_win.cpp`, `src/platform_linux.cpp` | Window, drag & drop, dialogs |
| `src/plugin.cpp` | VST3 integration |
| `src/au.*`, `src/au_view.cpp` | Audio Unit integration |
| `src/clap_plugin.cpp` | CLAP integration |
| `shim`, `stubs` | Declarations for building the Mac plugin on Linux |
| `tests` | Tests for recognition, plugin, editor, Audio Unit, CLAP, Windows host and Linux window |

## License

MIT, see [LICENSE](LICENSE).

Uses the VST3 SDK, © Steinberg Media Technologies GmbH, MIT license, and the CLAP headers, © Alexandre Bique, MIT license. The wordmark in the plugin window is set in Academico Bold, © Steinberg Media Technologies GmbH, [SIL Open Font License 1.1](schrift/OFL.txt). VST and Cubase are trademarks of Steinberg Media Technologies GmbH.

---

## Deutsch

![Akkordfinder, 3D-Ansicht des Plugin-Fensters](bilder/plugin-3d.jpg)

VST3-, Audio-Unit- und CLAP-Plugin zur Akkorderkennung in MIDI-Spuren, für Cubase, Logic Pro, Bitwig Studio, REAPER und andere DAWs. Es liest einen MIDI-Part ein, ermittelt die Akkorde und gibt sie als MIDI wieder aus.

**Download und Updates:** Die neueste Version steht unter [Releases](../../releases/latest). Ein Update wird genauso installiert wie beim ersten Mal, siehe [Installation](#installation-1). Unter macOS sind dabei jedes Mal alle dort genannten Befehle nötig, weil macOS jede neu heruntergeladene Kopie sperrt.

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
- Skalierbares Fenster, acht Hintergründe mit leichtem Farbverlauf

### Systeme

| System | Voraussetzung |
|---|---|
| macOS | Apple Silicon ab macOS 11, Intel ab macOS 10.15 |
| Windows | Windows 10 und 11, 64 Bit |
| Linux | 64 Bit (x86_64), ab glibc 2.28, X11 oder XWayland |

In Cubase auf Apple Silicon ist die VST3-Version im Einsatz, die Audio Unit ist in Logic Pro getestet. Die CLAP-Version lädt in REAPER und besteht den clap-validator. Die Windows-Version ist als lauffähig getestet. Beide Linux-Versionen sind unter Fedora 45 ohne Fehler getestet. Die Version für Intel-Macs ist bisher wenig erprobt. Die Plugins sind nicht signiert oder notarisiert.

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

**macOS, CLAP** (`Akkordfinder-macOS-CLAP.zip`), für Bitwig Studio, REAPER und andere DAWs mit CLAP-Unterstützung:

```sh
mkdir -p ~/Library/Audio/Plug-Ins/CLAP
rm -rf ~/Library/Audio/Plug-Ins/CLAP/Akkordfinder.clap
cp -R ~/Downloads/Akkordfinder.clap ~/Library/Audio/Plug-Ins/CLAP/
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/CLAP/Akkordfinder.clap
```

**Windows, VST3** (`Akkordfinder-Windows.zip`)**:** DAW beenden, ZIP entpacken und den Ordner `Akkordfinder.vst3` nach `C:\Program Files\Common Files\VST3` kopieren.

**Windows, CLAP** (`Akkordfinder-Windows-CLAP.zip`)**:** DAW beenden, ZIP entpacken und die Datei `Akkordfinder.clap` nach `C:\Program Files\Common Files\CLAP` kopieren.

**Linux, VST3** (`Akkordfinder-Linux.zip`)**:** DAW beenden und im Terminal ausführen:

```sh
mkdir -p ~/.vst3
rm -rf ~/.vst3/Akkordfinder.vst3
unzip -o ~/Downloads/Akkordfinder-Linux.zip -d ~/.vst3
```

**Linux, CLAP** (`Akkordfinder-Linux-CLAP.zip`), für Bitwig Studio, REAPER und andere DAWs mit CLAP-Unterstützung:

```sh
mkdir -p ~/.clap
unzip -o ~/Downloads/Akkordfinder-Linux-CLAP.zip Akkordfinder.clap -d ~/.clap
```

Benötigt werden die Bibliotheken libX11 und cairo, die auf Desktop-Systemen meist vorhanden sind. Für Dateidialoge ist `zenity` oder `kdialog` nötig. Das CLAP-Fenster öffnet sich nur in DAWs, die CLAP-Zeitgeber unterstützen.

Das Plugin erscheint in der DAW als Instrument, als Audio Unit und CLAP zusätzlich als MIDI-Effekt „Akkordfinder MIDI“.

### Bedienung

- **Position:** Das Plugin erfährt von der DAW nicht, wo ein hineingezogener Part im Projekt liegt. Beginnt er nicht in Takt 1, wird der Projekttakt bei „Part ab Takt“ eingestellt. Playhead, MIDI-Ausgang und Taktzahlen richten sich danach.
- **MIDI-Ausgang:** In Cubase auf der Ziel-Instrumentenspur den Ausgang von Akkordfinder als MIDI-Eingang wählen und den Monitor einschalten.
- **Logic Pro:** „Akkordfinder MIDI“ auf einer Instrumentenspur in den Slot „MIDI-FX“ laden. Bei der Wiedergabe spielt das Instrument dieser Spur dann die Akkorde. Solange Akkorde ausgegeben werden, gelangen Noten der Spur selbst nicht zum Instrument; bei ausgeschaltetem MIDI-Out oder gestoppter Wiedergabe laufen sie unverändert durch.
- **CLAP:** „Akkordfinder MIDI“ ist ein Noten-Effekt und wird vor das Instrument gesetzt. Er verhält sich wie der MIDI-Effekt in Logic Pro.
- **Editor:** Klick auf einen Akkord. Die Pfeiltasten wechseln zum vorigen oder nächsten Akkord.

  ![Akkord-Editor](bilder/editor.png)

- **Einstellungen:** Farbhintergrund, Sprache, Notennamen und Inhalt der MIDI-Datei. „Als Standard speichern“ gilt für neu geladene Instanzen, im DAW-Projekt wird alles automatisch gesichert. „Updates auf GitHub“ öffnet diese Seite im Browser; das Plugin sucht nicht selbst nach Updates.

  ![Einstellungen](bilder/einstellungen.png)

- **Zoom:** Pinch-Geste, unter Windows und Linux Strg und Mausrad.
- **SysEx-Spur in Cubase:** Akkordnamen, Tempo und Taktart werden nur auf Wunsch in die MIDI-Datei geschrieben, weil Cubase dafür eine eigene Spur anlegt. Voraussetzung ist, dass in Cubase unter Programmeinstellungen → MIDI → MIDI-Datei die Option „Format 0 automatisch auflösen“ („Auto Dissolve Format 0“) eingeschaltet ist.
- Schlagzeug auf Kanal 10 wird ignoriert.

### Bauen

```sh
./build.sh mac   # VST3, Universal-Bundle nach build/mac
./build.sh au    # Audio Unit, Universal-Bundle nach build/au
./build.sh win   # Windows 64 Bit nach build/win, mit Zig
./build.sh clap-mac   # CLAP für macOS nach build/clap-mac
./build.sh clap-win   # CLAP für Windows nach build/clap-win
./build.sh linux      # VST3 für Linux nach build/linux, braucht libx11-dev und libcairo2-dev
./build.sh clap-linux # CLAP für Linux nach build/clap-linux, gleiche Voraussetzungen
```

Das Skript lädt bei Bedarf das VST3-SDK von Steinberg. Voraussetzungen stehen am Anfang der Datei. Die bisherigen Pakete wurden unter Linux erzeugt; der Build direkt auf einem Mac ist vorgesehen, aber noch nicht getestet.

### Aufbau

| Pfad | Inhalt |
|---|---|
| `src/song.*` | MIDI-Dateien lesen und schreiben |
| `src/chords.*` | Akkorderkennung, Stimmführung |
| `src/edits.*` | Bearbeitete Akkorde |
| `src/ui.*` | Oberfläche, plattformunabhängig |
| `src/font.cpp`, `schrift` | Schriftzug in Academico |
| `src/platform_mac.cpp`, `src/platform_win.cpp`, `src/platform_linux.cpp` | Fenster, Drag & Drop, Dialoge |
| `src/plugin.cpp` | VST3-Anbindung |
| `src/au.*`, `src/au_view.cpp` | Audio-Unit-Anbindung |
| `src/clap_plugin.cpp` | CLAP-Anbindung |
| `shim`, `stubs` | Deklarationen zum Bauen des Mac-Plugins unter Linux |
| `tests` | Tests für Erkennung, Plugin, Editor, Audio Unit, CLAP, Windows-Host und Linux-Fenster |

### Lizenz

MIT, siehe [LICENSE](LICENSE).

Verwendet das VST3-SDK, © Steinberg Media Technologies GmbH, und die CLAP-Header, © Alexandre Bique, beide MIT-Lizenz. Der Schriftzug im Plugin-Fenster ist in Academico Bold gesetzt, © Steinberg Media Technologies GmbH, [SIL Open Font License 1.1](schrift/OFL.txt). VST und Cubase sind Marken der Steinberg Media Technologies GmbH.
