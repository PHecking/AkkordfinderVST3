# Crash-Analyse: Reaper-Absturz beim Projekt-Laden/Schließen (VST3, Windows)

## Stand (aktuell: FIX #1 REICHT NICHT – NEUER PLAN UNTEN, NOCH NICHT IMPLEMENTIERT)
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

### Geplanter defensiver Umbau (FIX #2, NICHT IMPLEMENTIERT – hier Implementierungsreihenfolge)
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
  lässt den „Dateiname"-Check des Folgelaufs scheitern („MIDI-Clip Chords.mid" statt „MIDI-Clip Akkorde.mid").
  Vor dem Lauf löschen:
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
# Wine: DISPLAY=:10.0, cd build/win
wine ./host_win.exe      "$PWD/Akkordfinder.vst3/Contents/x86_64-win/Akkordfinder.vst3"
wine ./test_teardown.exe <1..7> "$PWD/Akkordfinder.vst3/Contents/x86_64-win/Akkordfinder.vst3"
```
 Achtung: `./build.sh win` löscht `build/win/` komplett (auch die Test-Exes) → danach neu kompilieren.

## Nächste Schritte
1. **FIX #2 implementieren** (siehe oben, Punkte 1–5) — detach leeren, self_ bei attached,
   Klasse nie deregistieren, DLL pinnt, attachedFlag, NCDESTROY idempotent.
2. Test-Suite erweitern: Szenario 8 „attached auf Worker-Thread, der ohne Pumpen endet“ +
   danach removed()+release vom Hauptthread (erwartet: kein Crash/Hang, DLL evtl. bewusst nicht entladbar —
   dann `FreeLibrary` schlägt fehl, das ist OK und KEIN Bug).
3. Nutzer lässt Fix #2 in Reaper laufen; parallel Ereignisanzeige/ CrashDump wie oben sichern.
4. optional: Mac-Build (`./build.sh mac`) nicht geprüft — Fix betrifft nur `platform_win.cpp`.
