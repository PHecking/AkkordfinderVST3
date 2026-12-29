# Crash-Protokoll unter Windows sammeln (für Reaper + Akkordfinder)

Der aktuelle Build (`build/win/Akkordfinder.vst3`, Stand Fix #2) enthält jetzt
Symbolinformationen (`build/win/Akkordfinder.pdb`). Damit man einen Absturz
einem Stück Code zuordnen kann, brauchen wir eines der folgenden Dinge.

## 1. Minidump (wichtigstes Stück)
Reaper Absturz wie gehabt reproduzieren, dann im Datei-Explorer eingeben:

    %LOCALAPPDATA%\CrashDumps

Dort liegt bei einem echten Absturz eine Datei `Reaper.exe_...<Datum>.dmp`
(Windows 10/11 schreibt die automatisch). Ältere löschen, die aktuelle behalten
und schicken.

## 2. Ereignisprotokoll-Text (auch ohne Dump nutzbar)
PowerShell (Windows-Taste, „PowerShell" eintippen) ausführen:

    Get-WinEvent -MaxEvents 50 -ErrorAction SilentlyContinue |
      Where-Object { $_.Message -match 'Reaper' } |
      Format-List TimeCreated, Id, ProviderName, Message |
      Out-File $env:USERPROFILE\Desktop\crash.txt

Datei `Desktop\crash.txt` schicken. Wichtig sind Zeilen wie
„Modulname: Akkordfinder.vst3, Version ..., Fehleroffset: 0x000abcd" –
damit können wir die Fehlerstelle in unserem Code finden.

## 3. Kurzes Scan-Fehlerfenster lesbar machen
Beim Reaper-Start vorab Win+G (Xbox-Spieleleiste) öffnen und
„Letzte 30 Sekunden aufnehmen" starten (oder einfach per Handy mitschneiden),
dann den Scan laufen lassen. Foto/Screenshot des Fehlerfensters schicken.

## 4. Drei Fragen zu dem Projekt, in dem Reaper abstürzt (beantwortet, Stand Fix #2)
1. Wie viele Akkordfinder-Instanzen sind in diesem Projekt geladen? → genau eine
2. War das Akkordfinder-Fenster offen oder geschlossen, als du den Tab gewechselt hast? → offen,
   Absturz aber auch mit vorher geschlossenem Fenster
3. Enthält das andere Projekt, das du in den anderen Tab geladen hast, ebenfalls Akkordfinder? → nein
(Alle anderen Plugins im Projekt verhalten sich unauffällig.)

## Hinweis
Dass sich die DLL nach Fix #2 bewusst nicht entladen lässt, ist gewollt und
kein Fehler – bitte nicht als Ursache melden.
