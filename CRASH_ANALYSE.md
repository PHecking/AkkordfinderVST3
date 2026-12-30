# Crash-Analyse: Reaper-Absturz beim Projekt-Laden/Schließen (VST3, Windows)

## Crash-Analyse: Reaper-Absturz beim Projekt-Laden/Schließen (VST3, Windows)

## Stand (ENDE: Fall ABGESCHLOSSEN – FIX #3 in Reaper bestaetigt, Nutzer meldet KEIN Craschen mehr)
Der Nutzer hat den Fix-#3-Build in Reaper getestet (genau die alte Crash-Sequenz: Projekt mit
Akkordfinder, Tab-Wechsel, Editor-Fenster zu/auf): **crasht nicht mehr.**
Damit ist die in Session 5 per Minidumps bewiesene Root Cause (GDI+-Static-Use-after-free nach
`GdiplusShutdown`) durch FIX #3 (GDI+ einmal pro Modul, nie shutdown) beendet. Die gesamte
Kette war: FIX #1 (Thread-/Teardown-Absicherung) -> FIX #2 (Zombie-Fenster + DLL-Pinning,
damit .data/Code garantiert erhalten bleibt) -> FIX #3 (GDI+-Lifetime). Die gepinnte DLL
("entlaedt nicht") ist gewollter Sollstand, kein Bug.
Aufraeumen optional: crashanalysis/-Skripte und Dumps duerfen bleiben (Dokumentationswert);
crashdata/ ist gitignore. Mac-Zweig ist von allen Fixes nicht betroffen (nur platform_win.cpp).

## Stand (alt: FIX #3 IMPLEMENTIERT – GDI+ einmal pro Modul, nie shutdown; Wine-Tests gruen; Reaper-Gegentest ausstehend)
Session 6 hat den in Session 5 empfohlenen Fix umgesetzt:
1. `src/platform_win.cpp`: `Gdi::token`-Mitglied ersetzt durch Magic-Static-Funktion `Gdi::token()` –
   `GdiplusStartup` laeuft genau einmal pro Modul/Prozess (thread-sicher).
2. `~Gdi()` ruft **kein `GdiplusShutdown`** mehr, gibt nur eigene Objekte frei
   (fonts/regular/semibold). Begruendung ausfuehrlich im Quelltextkommentar (Dangling der
   Header-Statiken `StringFormat::genericTypographic` / `FontFamily::GenericSansSerif` im gepinnten .data).
3. Neuer Wine-Regressionstest `test_teardown.exe 9`: View schliessen + Re-Attach + erzwungener
   Redraw, 2 Runden. Achtung: **Wine crasht auch mit dem alten Stand NICHT** – Weines GDI+ erhaelt
   Generic-StringFormats prozessweit, Native-GdiPlus.dll zerstoert sie beim Shutdown. Der Test ist nur
   ein Ablauf-/Sanity-Check; der Beweis kommt weiterhin aus den 4 echten Windows-Minidumps.
4. Verifikation nach Fix: alle 9 Teardown-Szenarien Exit 0 (DLL gepinnt = Sollstand),
   `host_win.exe` „alles bestanden“ (30 Checks, inkl. 60 Fenstern, Zombie, Pinning).
5. Naechster Schritt: Nutzer laesst den neuen Build in Reaper (Projekt mit Akkordfinder,
   Tab-Wechsel + Fenster zu/auf – genau die Crash-Sequenz). Fehlt der Crash -> Fall abschliessen.
   => ERLEDIGT (Session 12, echte Windows-Meldung des Nutzers): VST3 UND CLAP laufen in Reaper,
   "crasht nicht". **Fall ist abgeschlossen** – der GDI+-Crash ist nicht mehr reproduzierbar.

## Stand (alt: ROOT CAUSE GEFUNDEN – GDI+-Static-Use-after-free; Fix noch NICHT implementiert)
**Session 5 hat die Dumps fertig ausgewertet. Alle vier Crashes haben eine gemeinsame Ursache:**
der GDI+-Header-Static `Gdiplus::StringFormat::genericTypographic` lebt in UNSEREM .data und
zeigt nach `GdiplusShutdown` (in `~Gdi`) auf ein freigegebenes natives Objekt -> naechster Paint
nach erneutem `GdiplusStartup` claunt das dangling-Objekt -> Access Violation.
Details unten in "Session 5". Fix-Vorschlag dort = GDI+ einmal pro Modul starten, NIE shudden.

## Stand (alt: FIX #2 IMPLEMENTIERT, Wine-Tests gruen – Reaper-Gegentest lief Crash, Ursache siehe Session 5)
### Was FIX #2 getan hat:
1. `detach()` ist **leer**. Kein DestroyWindow/PostMessage; das Fenster ueberlebt das View-Release bewusst ("Zombie", gehoert der DAW).
2. ViewState haengt am Fenster: `attached()` setzt `st_->self_ = st_` + `attachedFlag=true`; `removed()`/Dto loeschen das Flag. Host-Aktionen (Dialoge, requestSize, changed, Tasten, Drop) sind am Zombie abgeschaltet; Modell/Gdi/Ui bleiben per shared_ptr gueltig.
3. DLL-Pinning doppelt: Klasse wird `call_once` registriert und **nie** deregistriert (`UnregisterClassW` entfernt); zusaetzlich erhoht `pinModule()` (GetModuleHandleExW FROM_ADDRESS) den Ladezaehler dauerhaft. `openViews` und `kMsgShutdown` sind raus.
4. `WM_NCDESTROY` ist der einzige Raeum-Punkt (idempotent ueber `cleaned`): USERDATA=0, RevokeDragDrop, self_.reset(), erst `DefWindowProcW`, dann `releaseResources()` (OleUninitialize nur bei Thread-Match, sonst bewusstes Leak).
5. Re-Attach derselben View: erlaubt, wenn altes Fenster demselben Thread gehoert (wird synchron zerstoeset, `cleaned` zurueckgesetzt); bei fremdem Thread wird abgelehnt statt zwei Fenster zu riskieren.

6. Neu entdeckt (Szenario 8): `CreateWindowExW` mit Elternfenster eines anderen Threads sendet
   `WM_PARENTNOTIFY` per SendMessage an den Eltern-Thread. Endet der Worker sofort (join ohne Pumpen),
   deadlockt schon das Attach – erklaert den sehr langen Scan mit der weg huschenden Fehlermeldung im
   Fix-#1-Build unabhaengig vom Teardown. Test 8 laesst deshalb den Hauptthread pumpen.
7. FreeLibrary-Semantik: mit Pin heißt `FreeLibrary==TRUE` nur "Zaehler dekrementiert". Echtes Entladen
   prueft man ueber `GetModuleHandleA()==nullptr`. Beide Tests pruefen jetzt "DLL gepinnt" – das ist gewollt.
### Wine-Ergebnisse nach FIX #2 (Wine 9.0, DISPLAY :10)
- `host_win.exe`: alles bestanden (inkl. "Fenster ueberlebt removed (Zombie)", "DLL gepinnt", "mehrfach oeffnen").
- `test_teardown.exe` Szenarien 1–8: alle durchgelaufen, Exit 0, jeweils "DLL entladen=0 (0=gepinnt und gewollt)".
  Szenario 8 neu: attached auf Worker ohne je zu pumpen, removed()+release() auf Hauptthread – kein Crash, kein Haenger.
### Nutzer-Feedback zum Fix-#1-Build (Windows, echt Reaper):
- Plugin-Scan in Reaper dauerte **sehr lange**, dann kam eine **Fehlermeldung, die zu schnell weg war** (nicht lesbar).
- Plugin ließ sich laden, aber **nach Schließen des Plugin-Fensters crashte Reaper wieder**.

### Interpretation (Arbeitshypothesen, Stand jetzt)
1. **Ursprünglicher Crash** (Fix #1 sollte ihn decken): Klassen-Deregistrierung, solange das Fenster noch lebt
   → DLL wird entladen → Zombie-Fenster-Nachrichten landen in entladenem Code. Fix #1 hat das nur teilweise
   gefedert (PostMessage-Shutdown hängt davon ab, dass der Fenster-Thread pumpen UND am Leben ist).
2. **Neues Scan-Zeitproblem** könnte von Fix #1 kommen: wenn Reaper das Editor-Fenster auf einem
   **Scan-Worker-Thread** erzeugt, der danach ohne Nachrichten zu pumpen endet, wird das gepostete
   kMsgShutdown nie abgearbeitet; ExitThread zerstört Fenster **ohne WM_NCDESTROY** → Our
   `releaseResources()` läuft nie → Klasse bleibt registriert → DLL blockiert → Reaper wartet (Timeout)
   und meldet Fehler. (Der alte Build deregistrierte die Klasse bedingungslos → Entladen ging „schnell“ schief, aber ohne Scan-Hang.)

### Geplanter defensiver Umbau (FIX #2) — SO IMPLEMENTIERT, siehe Zusammenfassung oben (Warum-Notizen:)  – hier Implementierungsreihenfolge)
**Grundsatz: Der Code darf nie in Abhängigkeit vom Fremd-Thread „korrekt“ aufgeräumt werden müssen –
alles so umbauen, dass jede Reihenfolge/Fremdthreadigkeit maximal undokumentiert aber sicher (kein Crash) ist.**
1. `WinPlugView::detach()` **leer machen** (nur Kommentar, warum). Kein DestroyWindow, kein PostMessage.
   Das Fenster gehört der DAW; es überlebt das View-Release bewusst („Zombie“), das ist sicher, solange:
2. **ViewState-Lifecycle ans Fenster hängen statt ans View**:
   - in `attached()` nach Fenstererzeugung: `st_->self_ = st_;` (Self-Zyklus, ViewState überlebt das View-Release,
     USERDATA zeigt nie auf einen freigegebenen ViewState, solange das Fenster lebt),
   - `perform`/wndProc-Aktionen zusätzlich durch `std::atomic<bool> attachedFlag` absichern
     (`attached()`: true, `removed()`: false; Dateidialog etc. nur wenn attached) — sonst könnte ein
     Zombie-Fenster-Klick nach Release den längst gelöschten Model/Controller treffen.
3. **DLL-Pinning** (verhindert Entladen, solange Fenster/Klasse existieren) — zweifach:
   - `registerClass()` **genau einmal** ausführen und **niemals `UnregisterClassW`** aufrufen
     (kommentieren!) → Windows hält die DLL mit registrierter Klasse im Speicher,
   - plus explizit in `attached()`: `GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)&someStatic, &h)`
     ohne `UNCHANGED_REFCOUNT` → Last-Zähler dauerhaft erhöht.
   - `openViews`-Zähler und `kMsgShutdown`-Post-Logik damit **entfernen** (obsolet).
4. **WM_NCDESTROY** bleibt der einzige Aufräum-Punkt (läuft garantiert auf Fenster-Thread, wenn es läuft):
   USERDATA=0, `RevokeDragDrop`, `hwnd=nullptr`, `gdi.reset()`, `OleUninitialize()` nur bei Thread-Match
   (sonst bewusst Leak in Kauf — ein geleaktes OLE ist kein Crash), `self_.reset()`; Reihenfolge:
   erst `DefWindowProcW`, dann Ressourcen los (UnregisterClass entfällt komplett).
   Idempotent machen (`std::atomic<bool> cleaned`; exchange(true) → return) falls je doppelt aufgerufen.
5. `attached()`-Fehlerpfad (CreateWindow fehlgeschlagen): direkte Aufräumung ohne Fenster bleibt ok.
6. **Dann Beweislage verbessern** (nutzer-seitig einsammeln, bevor weiter gerätselt wird):
   - Windows-Ereignisanzeige → Anwendungsprotokoll: Eintrag „Application Error“ REAPER.exe mit
     **Exception-Code + fehlerhaftes Modul + Offset** (Offset gegen `build/win/Akkordfinder.pdb`/Disassembly zuordnen),
   - Minidumps unter `%LOCALAPPDATA%\CrashDumps\`,
   - Reaper: Optionen → „Logging“ / Scan-Log ansehen (welche Plugin-Phase hängt/dauert lange).

### Was FIX #1 war (bleibt im Code, wird teilweise überarbeitet)
`ViewState`: `hwnd` atomar, `thread`, `ole`, `self_`, `releaseResources()`; `openViews` atomar;
`kMsgShutdown = WM_APP+4` (fremder Thread → PostMessage statt Fremd-Destroy); WM_NCDESTROY räumt nach
`DefWindowProcW` auf; `closed()`/`ole_` entfernt. Diff: `git diff src/platform_win.cpp` (44+/18-).

- Windows-Build: `./build.sh win` → `build/win/Akkordfinder.vst3` (Zig-Crosscompile, venv: `build/zigenv`).
- Sicherheit: keine Backdoors gefunden (Vollaudit).
- Test-Infrastruktur (unter Wine ausführbar, Xorg auf DISPLAY :10):
  - `tests/host_win.cpp` → `build/win/host_win.exe`: UI-Kompletttest, **alle 30 Checks bestanden** („alles bestanden"), inkl. 60 Fenstern und `FreeLibrary` (DLL entladen: ok).
  - `tests/test_teardown.cpp` → `build/win/test_teardown.exe`: 7 Teardown-Szenarien
    (removed / ohne removed / Elternfenster vorher zerstört / fremder Thread / Audio-Thread läuft mit) —
    **alle 7 ohne Crash, jeweils mit „DLL entladen=1"**.

## Ursache (Hauptverdacht, war plausibel)
Thread-Bindungs-Fehler im View-Teardown (`src/platform_win.cpp`, früher `WinPlugView::detach`):
1. `detach()` rief `DestroyWindow`, `RevokeDragDrop`, `OleUninitialize` auf dem **Aufrufer-Thread**.
   VST3-Views können auf einem fremden Thread released werden (Reaper entlässt FX beim Projektwechsel verzögert).
   - `DestroyWindow` über Threads schlägt still fehl → **Zombie-Fenster blieb alive**.
   - `OleUninitialize` über Threads ist undefined behavior.
2. `closed()` führte trotzdem `UnregisterClassW` aus → Klassen-Pinnung der DLL entfiel →
   DAW entlud die DLL, während das Zombie-Fenster noch lebte → nächste Window-Message springt in entladenen Code → **Crash**.

## Implementierter Fix (src/platform_win.cpp)
- `ViewState`:
  - `hwnd` ist jetzt `std::atomic<HWND>`; neu: `DWORD thread` (Erzeuger-Thread), `bool ole`,
    `std::shared_ptr<ViewState> self_` (hält ViewState lebendig, bis ein geposteter Shutdown abgearbeitet ist),
    Methode `releaseResources()` (gdi.reset, OleUninitialize **nur bei Thread-Match**, `--openViews`,
    `UnregisterClassW` wenn 0).
  - `openViews` ist `std::atomic<int>`; `ole_`/`closed()` aus `WinPlugView` entfernt.
- `WinPlugView::detach()`:
  - Fremder Thread (via `GetWindowThreadProcessId`): `st_->self_ = st_; PostMessageW(h, kMsgShutdown, 0, 0); return;`
    → der Fenster-Thread macht das Fenster zu; `WinPlugView`-Destruktor kann trotzdem ablaufen.
  - Gleicher Thread: `DestroyWindow(h)` (WM_NCDESTROY räumt synchron auf).
- `wndProc`:
  - `kMsgShutdown = WM_APP + 4` → `DestroyWindow` + `self_.reset()`.
  - **WM_NCDESTROY ist der zentrale Aufräum-Punkt** (läuft immer auf dem Fenster-Thread, auch wenn die DAW
    das Elternfenster zuerst zerstört): USERDATA=0, `RevokeDragDrop`, `hwnd=nullptr`, `self_.reset()`,
    dann **erst `DefWindowProcW` (Fenster fertig zerstören), danach `releaseResources()`** —
    `UnregisterClassW` schlägt sonst ggf. fehl, solange das Fenster noch „open" ist (Echt-Windows!).
    Identität ist garantiert: `hwnd` wird erst in NCDESTROY genullt, USERDATA=0 blockiert Nachfolgenachrichten.
  - `WM_CLOSE` bewusst ohne eigenen Handler (Fenster gehört der DAW; DestroyWindow/Default löst NCDESTROY aus).
- `attached()`: speichert `st_->ole`/`st_->thread`; Fehlerpfad (CreateWindow fehlgeschlagen) räumt direkt mit
  `releaseResources()` auf (kein Fenster, daher hier direkt UnregisterClass/OleUninitialize).

## Testergebnisse (Wine 9.0, DISPLAY=:10)
- `host_win.exe`: **alles bestanden** (30/30).
- `test_teardown.exe` Szenarien 1–7: alle „durchgelaufen", jeweils „DLL entladen=1".
- Hinweis Test-Wiederholung: `host_win.exe` speichert am Ende Einstellungen (inkl. Sprache) in
  `%APPDATA%\Akkordfinder\Standard.akkordfinder` (Wine-prefix). Ein Vorlauf mit umgeschalteter Sprache
  ließ den „Dateiname"-Check des Folgelaufs scheitern („MIDI-Clip Chords.mid" statt „MIDI-Clip Akkorde.mid").
  Seit Session 11 loescht der Test diese Datei beim Start selbst (Idempotenz) – Vorloeschen nicht mehr noetig:
  `rm -f ~/.wine/drive_c/users/clickibunti/AppData/Roaming/Akkordfinder/Standard.akkordfinder`

## Build-Befehle
```
PATH="$PWD/build/zigenv/bin:$PATH" ./build.sh win
Z=build/zigenv/bin/python; SDK=vst3sdk
BASE="base/source/{baseiids,fbuffer,fdebug,fobject,fstreamer,fstring,updatehandler} \
      base/thread/source/flock pluginterfaces/base/{conststringtable,coreiids,funknown,ustring} \
      public.sdk/source/common/{commoniids,pluginview,memorystream} public.sdk/source/vst/vstinitiids"
SRC=(); for f in $BASE; do SRC+=("$SDK/$f.cpp"); done   # geschweifte Klammern im echten Aufruf expandieren!
COMMON=(-std=c++17 -O1 -target x86_64-windows-gnu -DUNICODE -D_UNICODE -Ivst3sdk -I. \
        -Wno-deprecated-declarations -Wno-multichar -lgdi32 -luser32 -lole32 -loleaut32 -luuid -lshell32 -ladvapi32)
$Z -m ziglang c++ "${COMMON[@]}" -o build/win/test_teardown.exe tests/test_teardown.cpp "${SRC[@]}"
$Z -m ziglang c++ "${COMMON[@]}" -o build/win/host_win.exe tests/host_win.cpp \
   src/{song,chords,edits,model,ui,platform_win}.cpp "${SRC[@]}" -lgdiplus -lcomdlg32
# CLAP-Fenstertest (Windows-Block in tests/test_clap.cpp):
$Z -m ziglang c++ -std=c++17 -O1 -target x86_64-windows-gnu -DUNICODE -D_UNICODE -I. -Iclap/include \
   -Wno-deprecated-declarations -Wno-multichar -o build/test_clap_win.exe \
   tests/test_clap.cpp src/{model,song,chords,edits}.cpp -lgdi32 -luser32 -lole32 -loleaut32 -luuid -lshell32 -ladvapi32
# Wine: DISPLAY=:98, aus Repo-Root. Xephyr-Bildschirm MINDESTENS 1600x1000!
# (Bei 1100x760 klemmt SetCursorPos am Rand -> Eckgriff/"Host lehnt ab" berichten Unsinn.)
# Beispiel: Xephyr -screen 1680x1050 -ac :98 &
wine build/win/host_win.exe      "$PWD/build/win/Akkordfinder.vst3/Contents/x86_64-win/Akkordfinder.vst3"
wine build/win/test_teardown.exe <1..9> "$PWD/build/win/Akkordfinder.vst3/Contents/x86_64-win/Akkordfinder.vst3"
wine build/test_clap_win.exe build/clap-win/Akkordfinder.clap
```
 Achtung: `./build.sh win` löscht `build/win/` komplett (auch die Test-Exes) → danach neu kompilieren.

## Nächste Schritte
1. ~~FIX #2 implementieren~~ – erledigt (Punkte 1–5 + Re-Attach + Pinning, Tests angepasst).
2. ~~Szenario 8~~ – erledigt; "DLL bewusst nicht entladbar" ist jetzt Sollstand beider Tests.
3. **Nutzer laesst Fix #2 in Reaper laufen**; parallel Ereignisanzeige/CrashDumps sichern wie oben.
   Wichtig: Die DLL laesst sich nun bewusst nicht entladen – das ist der Schutz, kein Fehler.
   → Nutzer-Feedback Fix #2: crasht WEITER, aber nur in DIESEM einen Projekt, und erst nach
     Tab-Wechsel (anderes Projekt geladen) + Rueckkehr. Editor zu/auf vorher war ok. Das spricht
     gegen das Zombie/Pinning-Thema und fuer etwas Projekt-/State-Spezifisches.
     Build hat jetzt PDB (`-gcodeview`, heisst `build/win/Akkordfinder.pdb`); Sammelanleitung:
     `windows-crashprotokoll.md`. Naechster Schritt: Dump/Ereignisoffset abwarten und symbolisieren.
   Nutzer-Antworten zur Reproduktion (important, unveraendert so gemeint):
   - Genau EINE Akkordfinder-Instanz in dem abstuerzenden Projekt.
   - Editorfenster war beim Tab-Wechsel OFFEN; crasht genauso, wenn es vorher geschlossen wurde.
   - Das andere Projekt (in den anderen Tab geladen) enthaelt KEINEN Akkordfinder.
   - Alle anderen Plugins in dem Projekt machen keine Probleme.
   Konsequenz: Multi-Instance-/View-Wiederverwendung als Ursache unwahrscheinlich; der Crash haengt
   an genau einer Instanz + deren Zustand/Ablauf. Offene und geschlossene View craschen gleich –
   das schwaecht das Fenster-Modell als Ursache weiter ab, laesst es aber offen (Tab-Wechsel mit
   offenem Fenster durchlaeuft trotzdem removed()/ggf. attached-Pfade).
4. optional: Mac-Build (`./build.sh mac`) nicht geprueft – Fix betrifft nur `platform_win.cpp`.
   Aber: neuer heisser Kandidat (fensterunabhaengig; erklaert Projekt-/Zeitabhaengigkeit) – `ChordOut::reset()` lief ungesichert
   gegen das laufende `process()`: Reaper ruft `setActive(false)` auf dem Hauptthread, waehrend der
   Audio-Thread noch in `process()` steckt (klassisches VST3-Muster). Fix: `reset()` schreibt jetzt nur
   noch einen Atomic-Zaehler, der Audio-Thread raeumt sich selbst (see `src/chordout.h`).
5. Windows-Build erzeugt PDB (`-gcodeview`, `build/win/Akkordfinder.pdb`); Crash-Offset aus dem
   Ereignisprotokoll laesst sich damit hier symbolisieren. Anleitung fuer Nutzer: `windows-crashprotokoll.md`.
6. Wine-Hinweis unveraendert: vor host_win-Lauf `Standard.akkordfinder` loeschen.

## Nutzer-Round mit Race-Fix-Build (bb089ad) – Ergebnis
- Plugin-Scan/Load: OHNE Verzoegerung, kein Fehlerfenster mehr (Vorfehler behoben?).
- Akkordfinder-Projekt laden, Fenster auf/zu: ok. Neues Projekt in Tab 2: ok. Zurueck zu Tab 1: ok.
- ABER: beim SCHLIESSEN des Akkordfinder-Fensters crashte Reaper erneut (2 Crashes).
- Dumps liegen im Repo unter `crashdata/` (in .gitignore ergaenzt, nicht committen!):
  `reaper.exe.20236.dmp`, `reaper.exe.9748.dmp`.

## Dump-Analyse (Anfang, Session-Abbruch – hier weitermachen)
- Python-Paket `minidump` ist in `build/zigenv` bereits verfuegbar
  (`build/zigenv/bin/python`). Analyse-Skript war in /tmp/mdump.py (-fluechtig, neu schreiben).
- Aus `reaper.exe.20236.dmp`, ExceptionStream:
  `EXCEPTION_ACCESS_VIOLATION`, Thread 0x1a9c, ExceptionAddress `0x7ff8fc865bee`,
  Write=0 (READ) auf Adresse `276367408` = `0x107AD050`.
- OFFENE naechste Schritte (in neuer Session):
  1. ExceptionAddress + Thread-Context (RIP/RSP) via minidump-Paket den Modulen zuordnen
     (md.modules.modules: start_addr/end_addr/name). Pruefen, ob IP in `Akkordfinder.vst3` liegt.
  2. Falls ja: Offset = IP - Modul-Basis; mit `build/win/Akkordfinder.pdb` symbolisieren
     (CodeView 7.00; z.B. eigenes Parsing der Publics-/Symbol-Streams, oder llvm-pdbutil falls verfuegbar).
  3. Stack-Speicher ab RSP scannen, alle 8-Zeiler, die in Modultext zeigen, als Rueckadresstraeger sammeln.
  4. Beide Dumps vergleichen (gleiche Stelle?). Die gelesen-addresse `0x107AD050` sieht nach
     Heap-Zeiger-ins-Nichts aus (dangling?) – Kontext aus Register-/Stacknaehe lesen.
  5. Ergebnis hier eintragen und Fix gezielt ableiten (kein Raten mehr).


## Dump-Analyse (Session 2 – ERGEBNISSE, noch nicht fertig)

### Bestaetigt: Alle 3 Crashes sind in UNSEREM Modul
Minidump 0.0.24, Module-Mapping (Offset = RVA ab Modulbasis):

| Dump | Thread | Exception | Ort | Gearier-Addresse |
|---|---|---|---|---|
| reaper.exe.9748 | 0x1CC8 | ACCESS_VIOLATION (read) | Akkordfinder.vst3+0x5CCE | 0x118E0530 |
| reaper.exe.20236 | 0x1A9C | ACCESS_VIOLATION (read) | Akkordfinder.vst3+0x5BCE | 0x107AD050 |
| reaper.exe.12812 | 0x4934 | ACCESS_VIOLATION (read) | Akkordfinder.vst3+0x5CCE | 0x112605F0 |

- 0x5BCE und 0x5CCE liegen 0x100 auseinander – vermutlich gleiche/benachbarte Funktion.
- Alle Leseadressen im Bereich 0x10–0x12 MB (typischer Heap unter 4 GB) -> Dangling/Freed-Pointer.
- Exception-Addresse im ExceptionRecord ist die IP (nicht Thread-Kontext verwechseln!).

### Minidump-API-Notizen (minidump 0.0.24)
- `md.exception.exception_records[i]`: `.ThreadId`, `.ExceptionRecord.ExceptionAddress/.ExceptionCode/.ExceptionInformation`, `.ThreadContext` (LocationDescriptor).
- Thread-Eintraege: `md.threads.threads[].ThreadId` (nicht thread_id).
- Module: `md.modules.modules[].baseaddress/endaddress/name` (nicht start_addr).
- CONTEXT x64: Bytes direkt aus Dump-Datei bei `ThreadContext.Rva` lesen (Datei-Offset==RVA);
  Register-Offsets: rax=0x78 rcx=0x80 rdx=0x88 rbx=0x90 rsp=0x98 rbp=0xa0 rsi=0xa8 rdi=0xb0
  r8..r15=0xb8..0xf0, rip=0xf8.
- Warnung: ExceptionRecord-Addresse und Thread-Kontext-rip koennen abweichen – ExceptionRecord benutzen!

### PDB-Parsen (MSF) – FEHLGESCHLAGEN, verwerfen
- ziglang-Paket hat KEIN capstone, KEIN llvm-pdbutil, `-Wl,/MAP/-MAP/--map` wird nicht unterstuetzt.
- Selbstgeschriebener MSF-Reader (/tmp/pdb1.py) liest Superblock+Stream-Verzeichnis korrekt,
  aber zig schreibt sein PDB mit EIGENEM Linker – DBI-/ModInfo-Layout wie MSVC/lld stimmt nicht
  (Stream 9 beginnt 0x10BBF, kein 0xFFFFFFFF-Signaturstream auffindbar). Nicht weiterverfolgen.
- IDEE fuer naechste Session: zuerst `build/zigenv/bin/python -m ziglang objdump --symbols <vst3>`
  bzw. `--file-headers` testen – zig objdump koennte PDB lesen.

### Plan Session 3 (empfohlener Weg: Byte-Pattern-Matching ohne PDB)
1. PE-Sektionstabelle von build/win/Akkordfinder.vst3/Contents/x86_64-win/Akkordfinder.vst3
   in Python parsen (e_lfanew bei 0x3C; Sektions-Header: Name, VA(p+12), SizeOfRawData(p+16),
   PointerToRawData(p+20)); RVA->Dateioffset = ptr + (rva - va).
2. 16–32 Code-Bytes bei RVA 0x5BCE und 0x5CCE extrahieren.
3. build/win/obj/*.o (COFF, Machine 0x8664, Sektionen .text*): Rohbytes durchsuchen.
   ACHTUNG: Relocations ueberschreiben Bytes im finalen Bild – kurzes Muster waehlen oder
   Positionen der Section-Relocs (COFF-Reloc-Tabelle) als Wildcard maskieren.
4. Fundstelle -> COFF-Symbolsymtabelle des .o: Symbol mit SectionNumber==sekt+1 und
   groesstem Value <= Offset = Funktionsname (Name: First8==0 -> Stringtabelle bei
   PointerToSymbolTable+18*nsym + [8:12]).
5. Alternativ/Rueckfall: Disassembly-Kontext manuell lesen oder Test in Wine nachbauen
   (Fenster schliessen NACH Tab-Wechsel – genau diese Sequenz in tests/test_teardown.cpp fehlt).
6. Danach gezielten Fix ableiten. Vermutung: UI-Teardownpfad referenziert nach Tab-Wechsel ein
   freigesetztes Objekt (CView/Edit), gelesen bei Fenster-Zerstoerung (WM_DESTROY/NCDESTROY).

### Status
- Code unveraendert (HEAD e2e63c7, Stand Race-Fix bb089ad ist getestet und gut bis auf den
  einen Crash-Pfad).
- Scripts: /tmp/md1.py (Dump-Kontext, laeuft), /tmp/pdb1.py (MSF-Basis, nutzlos).
- Dumps: crashdata/*.dmp (in .gitignore).

## Session 3 (Pattern-Match – DURCHGEBROCHEN)
### Methode (ohne PDB, funktioniert): .pdata + Byte-Pattern + COFF-Symbole
1. `/tmp`-Skripte jetzt gesichert unter **crashanalysis/** (md3.py, pdata.py, wndproc_dis.txt).
2. md3.py: minidump-Menü -> Exception-Stream + Thread-Kontexte aller 3 Dumps OK.
3. pdata.py: PE Data-Dir[3] bei pe+24+112+3*8 (PE32+!), .pdata RVA 0xF6000/Size 0x88C8,
   12-Byte-Eintraege (BeginRVA, EndRVA, UnwindRVA). Randfall: letzte Entry abschneiden.
4. Muster: 48 Bytes ab Image-Dateioffset 0x400+(0x5A20-0x1000) in build/win/obj/*.o gesucht
   -> Fund in **obj/1.o** (1. Uebersetzungseinheit = src/platform_win.cpp), .text-Offset 0x1C40.
   COFF-Symbol (szopt=0, secoff=20! Long-Name: Stringtab-Offset bei p+4, psym=0xE0E24, nsym=992):
   `_ZN3akf12_GLOBAL__N_17wndProcEP6HWND__jyx` = **akf::(anonymous)::wndProc(HWND*,UINT,WPARAM,LPARAM)**.
5. Funktionsgrenze laut .pdata: **RVA 0x5A20–0x64BF** (0xA9F Bytes; wndProc mit grosszuegig
   inlined: perform/askPath/DrawString-Pfade etc.). Komplettes Disassembly: crashanalysis/wndproc_dis.txt.

### Crashstellen (3 Dumps, alle IN wndProc)
- rvA +0x5BEE (Dump 9748): liegt NACH `mov 0x438(%rdi),%rax` (0x5BE7); +0x5BEE selbst =
  `lea 0xbd89b(%rip),%rcx` # 0x1800C3490 (.rdata) – ExceptionAddress zeigt in Instruktion
  DER LADUNG des Objekt-Zeigers (0x438(%rdi)); Zugriff erfolgt 1 Instruktion frueher/spaeter
  je nach Praezision -> minidump-Adressen koennen um 1–2 Byte verrutschen (RVA 0x5D0E faellt
  bei linearer Decode-Mitte in Instruktion 0x5D0D `mov %eax,0x20(%rsp)` – Decode-Desync
  beachten, Anker = umgebende Muster statt exakte Adresse).
- RVA +0x5C6E (Dump 20236 rip 0x…005b9f?): `mov (%rax),%rcx` – liest VMT/ersten Wort aus
  Objekt, rax = muell (freigegeben). Sprung dorthin u.a. von 0x63F9 (`jne 0x5C6E`).
- RVA +0x5D0E (Dump 12812): Container/Naehe OPENFILENAME-Aufbau (movl $0xcc0020,0x40(%rsp)).
- Gemeinsames Muster aller 3: EXCEPTION_ACCESS_VIOLATION, READ, Fault-Adresse == rax
  (Heap-Zeiger, z.B. 0x10790830 – freigegeben/korrupt). rdx konstant 0x9FC0.
  rdi/r14/rsi zeigen in Dumps teils in .rdata/.text des Plugins (0xC7678, 0xB8A30) –
  ggf. ASLR-/Basiskorrektur je Dump pruefen (Modulliste des Dumps, nicht Stapel-Schaetzung)!

### Naechste Schritte (Session 4)
1. Je Dump die AKKORDE Modulliste (Akkordfinder.vst3 Base) aus dem Minidump ziehen
   (minidump minidump-modules-stream) und RVA NEU berechnen – die rdi/rsi-"in .text"-Werte
   sind verdaechtig, Base evtl. falsch.
2. IAT aufloesen: die `call *0x…(%rip)`-Ziele bei 0x1800DE3B8/3C0/3D8/3E8 (in .rdata,
   RVA 0xDE3B8…) per `objdump -p $V` (Import-Dir, Ordinal/Namen) -> welche API (Gdiplus?,
   SendMessageW?, MeasureString?) – ordnet die Inline-Blöcke den Quellstellen zu.
3. `mov 0x438(%rdi),%rax` / `0x1c0(%rdi)` / `0x830/0x838(%rdi)`: Offset-Tabelle ViewState
   (Member: model, changed(std::function), ui, gdi, self_, requestSize(std::function)…)
   per sizeof-Rechnung oder Test-Zuweisung in Source mappen. std::function-Member
   (changed/requestSize) = prime veraechtige: gefixtes Ziel, deren internals gelesen werden.
4. Hypothese: wndProc laeuft mit `st` aus GetWindowLongPtr(USERDATA); wenn USERDATA je
   freigegebenen ViewState traf (Warum? Re-Attach-Pfad DestroyWindow + neues attached()
   UEBERSCHNEIDEN mit alter Fenster-Zerstoerung?), sind alle Member-Lesungen MUELL und der
   Crash in 0x5C6E = `mov (%rax),%rcx` = Laden der VMT aus freigegebenem std::function.
   Pruefen: attached() zerstoert altes Fenster, aber GWLP_USERDATA des AELTEREN Fensters
   zeigt bis WM_NCDESTROY auf denselben ViewState – i.O.; ABER SetWindowLongPtrW in
   attached() passiert VOR DestroyWindow(old) NICHT – Reihenfolge in attached() lesen!
5. Wine-Repro: tests/test_teardown.cpp anlegen (Editor oeffnen, Tab wechseln, Fenster
   schliessen, Re-Attach) – war schon Session 2 als Rueckfall geplant.

### Status
- HEAD unveraendert; Fundstelle = wndProc, Quelle src/platform_win.cpp.
- crashanalysis/ im Repo (Skripte + Disassembly), Dumps bleiben gitignore.

---

## Session 4 (neuer Crash in GdiPlus.dll + eigener Minidump-Parser)

### Neuer Dump
crashdata/reaper.exe.7524.dmp (12.8 MB, Windows 10 build 19041, echte Windows-Umgebung).
Exception: EXCEPTION_ACCESS_VIOLATION (read) in **GdiPlus.dll+0x78031** – nicht mehr direkt
in Akkordfinder.vst3. rail: rbx=0x4d4900000808 (kaputter Zeiger), rax=0, rdx=0xffffffff,
rcx=0x184490@GdiPlus (Datenstruktur), Fault-Adresse = rbx. rbp/rsp ~0x14e7b0/0x14e700.
Die frueheren 3 Dumps crashen weiterhin in wndProc RVA 0x5c6e/0x5bee (rax = Heap-Zeiger,
VMT-Load `mov (%rax),%rcx` auf freed object) – bestaetigt Session-3-Befund, Register jetzt
sauber geparst (9748: rax=0x118e0830 = Fault-Addr, rdx=0x9fc0, rcx=rdata+0xc3490).

### Parser-Status (wichtig!)
Die Python-Lib `minidump` scheitert an diesen Dumps (PEB-Fehler) UND hat teils falsche
Struct-Layouts. Neuer eigener Parser **crashanalysis/md4.py** parst alle 4 Dumps korrekt.
Validierte Layouts (diese Dumps, MS-Writer):
- Header: StreamCount u32@8, StreamDirectoryRva u32@12 (Version 2B+Impl 2B!).
- Directory-Eintrag: 12 Bytes (Type u32, DataSize u32, Rva u32).
- Streams: 3 Thread, 4 Module, 5 MemoryList, 6 Exception, 7 SysInfo, 14 Unloaded, 15 Misc, 16 MemInfo.
- Exception-Stream: tid u32@0, code u32@8, addr qword@24, npar u32@32, info[15] qwords@40
  (info[0]=flag, info[1]=Fault-Addr), ThreadContext LDL (size u32, rva u32) @ **160**.
- ThreadList: count u32@0, Entry 48B; ABER Thread-Context-LDL im ThreadList-Eintrag ist in
  diesen Dumps Muell -> IMMER Context aus Exception-Stream (LDL@160) nehmen!
  Stack-Descriptor im Thread-Eintrag: va qword@24 (stimmt hier auch nicht mit rsp ueberein ->
  fuer Stack-Scan stattdessen MemoryList-Segment nutzen, das rsp enthaelt).
- CONTEXT_AMD64: rax@0x78 rcx@0x80 rdx@0x88 rbx@0x90 rsp@0x98 rbp@0xa0 rsi@0xa8 rdi@0xb0
  r8..r15@0xb8..0xf0 rip@0xf8. RVA == Dateioffset in diesen Dumps.
- MemoryList: count u32@0, Deskriptor 16B: va qword@4, size u32@12, rva u32@16.

### Offene Faden (naechste Session, in dieser Reihenfolge)
1. md4.py: Stack-Scan fixen – nicht Thread-Stack verwenden, sondern das MemoryList-Segment
   suchen, das rsp enthaelt, von rsp abwaerts scannen, alle.return addresses in Modulen
   (reaper.exe!, GdiPlus.dll) ausgeben. Damit Call-Kette GdiPlus+0x78031 -> Re-Attach-Pfad
   rekonstruieren. (Der 7524-Stack enthaelt laut altem Scan KEINE Akkordfinder-Rueck Adresse,
   d.h. Crash laeuft vermutlich NACH Teardown aus Reaper/SWELL-eigenem GDI+-Code ODER plugin
   ruft GDI+ mit gelöschtem Objekt auf.)
2. src/platform_win.cpp ansehen: Reihenfolge GdiplusStartup/GdiplusShutdown,Lifetime der
   Gdi+-Objekte (FontFamily/Graphics/Image in struct Gdi) vs. Fenster-Zerstoerung
   (WM_DESTROY/WM_NCDESTROY) und vs. unload. Hypothese: GDI+-Objekte werden freigegeben,
   spaeter/gleichzeitig laeuft noch WM_PAINT oder Reaper zeichnet weiter -> use-after-free.
3. ViewState offsets: 0x438 (std::function changed?), 0x1c0, 0x830, 0x838 aus struct mappen.
4. Fix-Kandidaten: (a) alter HWND GWLP_USERDATA vor DestroyWindow(null) setzen;
   (b) GdiplusShutdown erst NACH letztem Fenster; (c) WM_PAINT-Guard gegen totes 'gdi'.
5. Danach: build.sh win, Test in Reaper.

### Status
- md4.py funktionsfaehig (alle 4 Dumps: Exception+Registers+Module OK).
- HEAD: 2c884bc + commit dieser Session (md4.py + Doku).

---

## Session 7 (ABSCHLUSS)
Nutzer-Feedback zum Fix-#3-Build: Plugin-Scan ok, Akkordfinder-Projekt laden/entladen,
Tab-Wechsel, Editor-Fenster oeffnen/schliessen – **kein Absturz mehr**. Ehemalige
Crash-Sequenz reproduzierte nicht. Fall abgeschlossen; Historie/Methodik in diesem Dokument
und unter crashanalysis/ aufbewahrt (Minidump-Parser md4.py, stackscan.py, objdump_view.py,
pe_map.py – bei Bedarf fuer kinftige Crashes wiederverwendbar, Hinweis auf Memory64List-
Streams vom Typ 9 ergaenzen, falls kinftige Windows-Versionen nur noch diese schreiben).

---

## Session 6 (FIX #3 IMPLEMENTIERT + verifiziert)
1. Fix gem. Session-5-Empfehlung in `src/platform_win.cpp` eingebaut (siehe „Stand aktuell“ oben):
   GDI+-Token als Magic Static, `~Gdi()` ohne `GdiplusShutdown`, ausfuehrliche Warum-Kommentare.
2. `tests/test_teardown.cpp` um Szenario 9 erweitert (View zu/auf + `RedrawWindow(RDW_UPDATENOW|RDW_ALLCHILDREN)`,
   2 Runden – trifft genau den WM_PAINT-Pfad mit `GdiCanvas::fmt {GenericTypographic()}`).
3. Wine-Gegenprobe (alter Stand per git stash, Szenario 9): **kein Crash unter Wine** – Weines
   Gdiplus-Shutdown laesst Generic-Formate leben. Reproduktion des native-Crashes ist mit Wine nicht
   moeglich; Beweislage bleibt Session 5 (4 Dumps, wndProc+0x24E = `mov (%rax),%rcx` vor
   GdipCloneStringFormat, rdi = .data-Static genericTypographic).
4. Alles neu gebaut (`./build.sh win` loescht build/win inkl. Test-Exes -> beide kompiliert),
   Szenarien 1–9 + host_win: alles bestanden, Exit 0.
5. Build mit PDB unveraendert (`build/win/Akkordfinder.pdb`) – falls Reaper doch nochmal crasht,
   wie in `windows-crashprotokoll.md` gesammelt symbolisieren.

---

## Session 5 (DUMP-ANALYSE ABGESCHLOSSEN – ROOT CAUSE BENANNT)

### Werkzeuge (alle unter crashanalysis/, Python: build/zigenv/bin/python)
- `md4.py` – eigener Minidump-Parser (Exception, Module, MemoryList, MemoryInfo, Thread-Kontext).
- `stackscan.py DUMP [-w SIZE]` – findet das MemoryList-Segment, das rsp enthaelt, und listet
  Rueckadress-Kandidaten ab rsp (gibt bei getruenkten Dumps jetzt eine klare WARNUNG statt struct.error).
- `objdump_view.py DUMP` – Register als Modul+RVA und Hexdump-Snapshots um die Register.
- `pe_map.py` – PE-Sektionen, RVA->Dateioffset, Importverzeichniss (ILT **und** IAT registrieren!),
  `import_at(slot)`. Wichtige Peinlichkeit behoben: COFF-Header `<HHIIIHH` (NSym ist 4 Byte!).
- `zig objdump` kann **keine** Disassembly – alles above ist reines Python, laeuft.
- Hinweis: neue Windows-Dumps nutzen ggf. StreamType 9 (Memory64List,VA-Only); diese hier nutzen
  alle Typ 5 (MemoryList) + Typ 6 (MemInfo) – md4.py unterstuetzt nur Typ 5.

### Dump-Validitaet
- `reaper.exe.9748/20236/12812.dmp`: **komplett & auswertbar** (Stack-Segment zu rsp vorhanden).
- `reaper.exe.7524.dmp`: **getruenkt** – Datei exakt 0xC40000 Byte (12,288 MB), MemoryList
  behauptet aber 5707 Segmente mit RVAs bis 0x142FD8F; nur 18 Segmente liegen im Dateibereich.
  Beim Kopieren/Upload kaputtgegangen. Fuer die Analyse irrelevant (gleicher Root Cause),
  aber bitte beim naechsten Mal per 7-Zip-archiv/volle Datei sichern.

### Crashstelle exakt bestimmt (Disassembly + IAT aufgelöst)
Alle funktionsfaehigen Dumps crashen bei RVA **0x5C6E** = `mov (%rax),%rcx` in wndProc-RVA
0x5A20–0x64BF (Session 3), konkret im **WM_PAINT-Block** (Quellzuordnung durch IAT-Aufloesung):
```
0x5ae2 BeginPaint → 0x5aec GetClientRect → 0x5b0f CreateCompatibleDC → 0x5b28 CreateCompatibleBitmap
→ 0x5b37 SelectObject → 0x5b63 GdipCreateFromHDC → 0x5b7a GdipSetSmoothingMode(4=AntiAlias)
→ 0x5b95 GdipSetPixelOffsetMode(4=Half) → 0x5bb0 GdipSetTextRenderingHint(5=ClearTypeGridFit)
→ GdipScaleWorldTransform(scale aus [rdi+0x1c0])
→ Inline-Geruest von Gdiplus::StringFormat::GenericTypographic()
→ 0x5c6e mov (%rax),%rcx   ← CRASH   → GdipCloneStringFormat (IAT-Slot 0xde278)
```
Gdiplus-IAT-Slots (plugin.modul): de268 GdipAlloc, de278 GdipCloneStringFormat, de298 GdipCreateFromHDC,
de358 GdipScaleWorldTransform, de370 SetPixelOffsetMode, de378 SetSmoothingMode, de388 SetTextRenderingHint,
de390 GdipStringFormatGetGenericTypographic.

### Der entscheidende Befund
- `rdi = Modulbasis+0xF3F58` (.data) = Adresse des GDI+-Header-Statics
  **`Gdiplus::StringFormat::genericTypographic`** (MinGW `gdiplusheaders.h`: die Inline-Implementierung
  von `GenericTypographic()` cacht das native `GpStringFormat*` in einem **statischen Klassenmitglied**,
  das beim Einbinden des Headers in **jedem Modul** instantiated wird – hier also in UNSEREM .data!).
- Crash-Kontext 9748: `*(0xF3F58) = 0x118E0830` (Heap) = **freigegebener Block** (Fault-Addresse = rax,
  Session-3-Tabelle). 12812 analog: 0x11260xx-Bereich. 20236: 0x107AD050 – alle dieselbe Struktur.
- `mov (%rax),%rcx` holt den Native-Zeiger aus dem StringFormat-Wrapper, direkt danach
  `GdipCloneStringFormat` – das ist der **Kopier-Constructor** von
  `Gdiplus::StringFormat fmt {Gdiplus::StringFormat::GenericTypographic ()};` (platform_win.cpp Zeile 81,
  Mitglied von `GdiCanvas`, wird bei JEDEM Paint neu konstruiert).
- Dump 7524 (aelterer Stand): identischer UAF, nur ist der Block bis zum Zugriff anders ueberschrieben
  (rbx=0x4D4900000808) und der Crash liegt tiefer in GdiPlus.dll+0x78031 (Clone-Interner).
- Stack-Scan 9748 ab rsp: user32-Paint-Kette (user32+0xef5c/ec40/e8cc), reaper.exe+0x1b9a20,
  `Akkordfinder.vst3+0x5a20` (wndProc) mehrfach → bestaetigt WM_PAINT auf Reaper-Hauptthread.
  (Der Kandidat `+0xc3490` ist ein False Positive: .rdata-Zeigerarray, kein Code.)
- `0xC3F20` (.rdata, Inhalt qword `0x1800F3F58`) = Adress-Referenz auf den Static – die
  `mov be318(%rip),%rdi`-Konstante; damit war rdi zweifelsfrei zugeordnet.

### Mechanismus (erklaert ALLE Nutzerbeobachtungen)
1. `Gdi::Gdi()` ruft `GdiplusStartup(&token,...)` (einmal pro Fenster),
   `Gdi::~Gdi()` ruft **`GdiplusShutdown(token)`** (Zeile 65) – z.B. wenn das Plugin-Fenster
   geschlossen / das Projekt mit Akkordfinder gewechselt/geladen wird (WM_NCDESTROY → gdi.reset()).
2. `GdiplusShutdown` zerstoert die internen nativen Objekte jener GDI+-Sitzung – auch das
   `genericTypographic`-StringFormat. **Der Static in unserem .data bleibt unveraendert zeigen**
   (DLL ist durch FIX #2 gepinnt, .data bleibt).
3. Naechstes Laden des Projekts / Oeffnen des Editors: neues `Gdi` → `GdiplusStartup` (neue Sitzung),
   erster `WM_PAINT` → `GenericTypographic()` sieht "cache != null" und liefert das **laengst freie**
   Objekt → `fmt`-Kopierctor → AV.
4. Deshalb: immer genau DAS eine Projekt mit Akkordfinder; Tab-Wechsel und Fenster-zu/auf sind
   dieselbe Shutdown/Startup-Sequenz; die ersten Runden "ok" waren die Projekte OHNE Akkordfinder.

### Fix (NOCH NICHT UMGESETZT – Empfehlung neue Session)
Grundsatz: **GDI+ darf innerhalb der Lebenszeit des Moduls nie heruntergefahren werden**, solange
Header-Statiken native Objekte cachen (DLL ist gepinnt, also gefahrlos):
1. In `struct Gdi` (src/platform_win.cpp, Zeile ~50): `token`-Mitglied ersetzen durch
   ```cpp
   static ULONG_PTR token ()
   {
       static ULONG_PTR t = [] { ULONG_PTR x = 0; Gdiplus::GdiplusStartupInput in;
                                 Gdiplus::GdiplusStartup (&x, &in, nullptr); return x; } ();
       return t;
   }
   ```
   (Magic-Static = thread-sicher, genau ein Startup je Modul/Prozess.)
2. `~Gdi()` ohne `GdiplusShutdown` – nur eigene Objekte freigeben:
   `fonts.clear(); regular.reset(); semibold.reset();` (Reihenfolge egal, GDI+ bleibt an).
3. Effekt: `GenericTypographic()`- und `FontFamily::GenericSansSerif()`-Caches der Header bleiben
   konsistent gültig; Reaper-eigene GdiplusStartups werden durch unseren dauerhaften Token nicht
   gestoert (GDI+ referenziert pro Token).
4. Abgeliehene Alternativen (warum verworfen):
   - Static-Manual-Reset vor Shutdown:_member_ `nativeFormat` ist protected, Header-abhaengig, zerbrechlich.
   - Eigener StringFormat pro Gdi ueber Flat-API `GdipStringFormatGetGenericTypographic`:
     funktioniert, bekampft aber nur dieses eine Cache-Beispiel; generisches Problem bleibt.
5. Doku im Code ergaenzen (Kommentar an `~Gdi`, warum KEIN Shutdown).
6. Wine-Repro vorab moeglich: `test_teardown`-Szenario 9 = Fenster oeffnen→schliessen→wieder oeffnen
   →muss im ALTEN Stand (Shutdown-Version) bereits unter Wine craschen; nach Fix nicht mehr.
   (Das bestaetigt den Mechanismus lokal, ohne Reaper.)

### Naechste Schritte (neue Session)
1. Fix (Punkte 1–3) einbauen, `./build.sh win`.
2. Wine: Szenario "Fenster zu/auf" (Szenario-9-Ergaenzung in tests/test_teardown.cpp) + host_win neu bauen.
3. Nutzer-laesst-Build-in-Reaper; wenn weg → Session abschliessen (Fix #3 = GDI+-Lifetime).
