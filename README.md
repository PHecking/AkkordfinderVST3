# AkkordfinderVST3

VST3-Plugin zur Akkorderkennung in MIDI-Spuren, für Cubase und andere DAWs. Es liest einen MIDI-Part ein, ermittelt die Akkorde und gibt sie als MIDI wieder aus.

![Plugin-Fenster](bilder/fenster.png)

## Funktionen

- Akkordtiefe in drei Stufen: Grundakkord, mit Septimen, mit Erweiterungen. Für eine Pad-Spur lassen sich so reine Dreiklänge ausgeben, auch wenn das Original Tensions enthält.
- Kleinster Abstand der Akkordwechsel: Takt, halber Takt, Viertel oder Achtel
- MIDI-Parts und MIDI-Dateien per Drag & Drop hinein, Akkorde per Drag & Drop oder als Datei hinaus
- Akkorde bearbeiten: Grundton, Typ, Basston, Grenzen verschieben, teilen, verbinden
- MIDI-Ausgang synchron zur Wiedergabe
- Die Ansicht folgt der Wiedergabe: Der Playhead läuft bis zur Fenstermitte, danach scrollt der Inhalt
- Grundstellung oder Stimmführung, mit oder ohne Basston
- Oberfläche und Notennamen getrennt auf Deutsch (H, Cis, Es) oder Englisch (B, C#, Eb)
- Skalierbares Fenster, acht Farbhintergründe

## Systeme

| System | Voraussetzung |
|---|---|
| macOS | Apple Silicon ab macOS 11, Intel ab macOS 10.15 |
| Windows | Windows 10 und 11, 64 Bit |

In Cubase auf Apple Silicon ist das Plugin im Einsatz. Die Versionen für Windows und Intel-Macs sind neu und bisher wenig erprobt. Die Plugins sind nicht signiert oder notarisiert.

## Installation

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

## Bedienung

- **Position:** Das Plugin erfährt von der DAW nicht, wo ein hineingezogener Part im Projekt liegt. Beginnt er nicht in Takt 1, wird der Projekttakt bei „Part ab Takt“ eingestellt. Playhead, MIDI-Ausgang und Taktzahlen richten sich danach.
- **MIDI-Ausgang:** In Cubase auf der Ziel-Instrumentenspur den Ausgang von Akkordfinder als MIDI-Eingang wählen und den Monitor einschalten.
- **Editor:** Klick auf einen Akkord. Die Pfeiltasten wechseln zum vorigen oder nächsten Akkord.

  ![Akkord-Editor](bilder/editor.png)

- **Einstellungen:** Farbhintergrund, Sprache, Notennamen und Inhalt der MIDI-Datei. „Als Standard speichern“ gilt für neu geladene Instanzen, im DAW-Projekt wird alles automatisch gesichert.

  ![Einstellungen](bilder/einstellungen.png)

- **Zoom:** Pinch-Geste, unter Windows auch Strg und Mausrad.
- **SysEx-Spur in Cubase:** Akkordnamen, Tempo und Taktart werden nur auf Wunsch in die MIDI-Datei geschrieben, weil Cubase dafür eine eigene Spur anlegt.
- Schlagzeug auf Kanal 10 wird ignoriert.

## Bauen

```sh
./build.sh mac   # Universal-Bundle nach build/mac
./build.sh win   # Windows 64 Bit nach build/win, mit Zig
```

Das Skript lädt bei Bedarf das VST3-SDK von Steinberg. Voraussetzungen stehen am Anfang der Datei. Die bisherigen Pakete wurden unter Linux erzeugt; der Build direkt auf einem Mac ist vorgesehen, aber noch nicht getestet.

## Aufbau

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

## Lizenz

MIT, siehe [LICENSE](LICENSE).

Verwendet das VST3-SDK, © Steinberg Media Technologies GmbH, MIT-Lizenz. VST und Cubase sind Marken der Steinberg Media Technologies GmbH.
