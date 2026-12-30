
 <img width="1598" height="1004" alt="Unbenannt" src="https://github.com/user-attachments/assets/656bd093-78b9-43aa-9062-4f06ff4efbec" />

 
# LimitTheNet

Lokales Windows-Desktop-Tool (VB.NET WinForms, x64, Zielplattform Windows 10/11) als
NetLimiter-Alternative: pro-Programm-Bandbreitenlimits (Download/Upload-Cap in MB/s und
kbit/s), mit Undo/Rollback, JSON-Profilen, JSONL-Audit-Log und Admin/UAC-Sicherheitspruefung.

Zwei Backends (Umschalter im UI):
- **QoS-Registry** (Standard): Windows-QoS-Richtlinien + DSCP-Markierung, Snapshot/Restore.
- **NamedPipe-Shaper**: natives x64-C++-Backend (`LimitTheNetShaper.exe`) mit echtem
  Paket-Shaping ueber WinDivert: Token-Bucket-Caps pro App UND Globalem PC-Gesamtlimit,
  Block-Regeln (Kill-Switch), Tages-Quotas, Zeitplaene, "Pause fuer Spiele" (Filter sauber
  entladen - Anti-Cheat-sicher), Per-Prozess-Live-Raten und Traffic-Logging (usage.jsonl).
  SHA-256-Pruefung von WinDivert.dll/WinDivert64.sys vor dem Laden (optional per config.json
  hart vorgegeben). Lizenz-/Herkunftsdetails: `THIRD_PARTY_NOTICES.md`.

## Projektstruktur

```
LimitTheNet.sln
THIRD_PARTY_NOTICES.md          Lizenzen + uebernommene Patterns (Throttle/OpenNetLimit/WinDivert)
native/LimitTheNetShaper/       C++17-x64-Backend (CMake, VS2022): Pipe-Server, ProcessTree,
                                TokenBucket, WinDivertShaper (FLOW+NETWORK), MonitorShaper,
                                ShapingEngine (Regeln/Quotas/Zeitplaene/Pause/Stats), Journal,
                                Sha256 (CNG) - Logs + data IM Repo-Ordner (exeDir)
src/LimitTheNet/
  LimitTheNet.vbproj            SDK-Projekt, net9.0-windows, x64, OptionStrict On
  app.manifest                 asInvoker (UAC wird zur Laufzeit angefordert), Win10/11-kompatibel
  Program.vb                   Einstieg: Single-Instance, DPI, Admin-Check, Exception-Audit
  MainForm.vb / .Designer.vb   UI: Profile, Prozessliste, Regel-Grid, Telemetrie, Undo All
  RuleDialog.vb                Regel-Editor (freie MB/s- und kbit/s-Eingabe, DSCP, SHA-256)
  Core/
    AppInfo.vb                 Pfade: Alles lokal neben der EXE (Logs\, data\, data\profiles\)
    Models.vb                  BandwidthRule, RuleProfile, BackendResult
    AdminCheck.vb              Elevated-Erkennung + Neustart mit UAC-Erhoezung (runas)
    AuditLog.vb                JSONL-Audit: Logs\safety-<datum>.jsonl
    ProcessScanner.vb          Laufende Prozesse (Name/PID/Pfad) + SHA-256 einer EXE
    ProfileStore.vb            Profile als JSON (data\profiles\<Name>.json)
    RateMonitor.vb             Adapter-Telemetrie (GetIfEntry, B/s Summe, 32-Bit-Overflow-sicher)
    IShapingBackend.vb         Schnittstelle Backend (Apply/Update/Remove) - ARCHsaechliche Trennwand
    QosBackend.vb              PRIMARY: QoS-Richtlinien in HKLM + Snapshot/Restore (Backup/Undo)
    NamedPipeBackend.vb        OPTIONAL: Client fuer natives C++/WFP-PID-Shaping (Named Pipe)
    BackendHost.vb             Regel-Engine: Journal, Snapshot-Backup, UndoAll, Hash-Verify
  Logs/                        zur Laufzeit: safety-*.jsonl (Audit)
  data/                        zur Laufzeit: profiles\, journal.jsonl, qos-snapshot.json, settings.json
```

## Build & Start

```
dotnet build LimitTheNet.sln -c Release
src\LimitTheNet\bin\Release\net9.0-windows\LimitTheNet.exe

# natives Shaper-Backend (x64 Release, 0 Fehler):
cmake -S native\LimitTheNetShaper -B build\shaper -G "Visual Studio 17 2022" -A x64
cmake --build build\shaper --config Release
build\shaper\Release\LimitTheNetShaper.exe   ' als Admin fuer echtes Shaping starten
```

- Start ohne Admin ist moeglich (App ist inspektierbar); "Anwenden"/"Undo All" erzwingen
  dann einen klaren UAC-Hinweis + Neustart als Administrator (kein stiller Fehlstart).
- Vor dem Verteilen: SHA-256 der EXE pruefen (`Get-FileHash .\LimitTheNet.exe -Algorithm SHA256`)
  und den Hash verteilen; die App prueft zusaetzlich bei jedem Apply den Hash der ZIEL-exe
  gegen den beim Anlegen der Regel gespeicherten Hash (Warnung bei Abweichung).

## Safety-/Undo-Mechanismus

1. Vor der allerersten Regelaenderung wird der komplette QoS-Zweig
   `HKLM\SOFTWARE\Policies\Microsoft\Windows\Policies\QoS` als Snapshot gesichert
   (`data\qos-snapshot.json`).
2. Jede Operation (apply/update/remove) wird in `data\journal.jsonl` protokolliert.
3. "Undo All" / "Limits beim Beenden zuruecksetzen":
   a) entfernt alle per LimitTheNet erzeugten Richtlinien (Prefix `LimitTheNet:` im DisplayName),
   b) spielt den Snapshot vollstaendig zurueck (fremde QoS-Richtlinien bleiben erhalten),
   c) markiert alle Regeln als "Undo erledigt".
4. Snapshot + Journal ueberleben einen Crash; die restore-Funktion laeuft erneut ueber
   "Undo All".

## Testplan (Verifikation)

Voraussetzung: Test-Download mit sichtbarer Rate (z. B. `curl.exe -L -o NUL https://speed.hetzner.de/100MB.bin`
oder ein beliebiges Launch-Setup),LimitTheNet als Admin gestartet.

1. **Registrierungs-Nachweis**: Regel fuer `Launcher.exe` (oder Test.exe) mit DL 8 MB/s / UL 1 MB/s
   anlegen + Anwenden. Pruefen:
   `Get-ChildItem 'HKLM:\SOFTWARE\Policies\Microsoft\Windows\Policies\QoS' -Recurse | Get-ItemProperty`
   → neuer UnterSchluessel mit `DisplayName=LimitTheNet: <Name>`, `ApplicationName=<Pfad>`,
   `OutputDSCPValue`/`IncomingDSCPValue`. Audit-Log: `Logs\safety-<datum>.jsonl` enthaelt
   `rule.apply`-Zeilen; `data\journal.jsonl` dasselbe.
2. **8-9 MB/s-Nachweis**: Test-Download mit Rate observeren.
   - Mit QoS-faehigem Netzwerk/Router (DSCP-Markierung wird uebernommen): Drosselung bemerkbar.
   - Im normalen Heimnetz/TCP-Mixed-Traffic: Windows-QoS setzt nur DSCP-Markierungen -
     ein harter MB/s-Cap ist WITHOUT extra backend NICHT guaranteed. Dann im UI umschalten auf
     "NamedPipe-Shaper" (siehe Grenzen) oder Limit als Informationstraeger nutzen.
   EHRICHE ERWARTUNG: Ohne WFP/TDI-Backend hält Windows keine harten Caps - das Tool
   dokumentiert Limit + Markierung, erzwingt aber nicht. Fuer harte Caps ist das native
   Backend noetig (Schnittstelle steht: IShapingBackend + Named Pipe).
3. **Undo-Nachweis**: "Undo All" klicken → QoS-Zweig ist wieder exakt der Snapshot-Zustand
   (`Get-ChildItem`-Vergleich vor/nach), Status der Regeln = "Undo erledigt",
   Audit-Log enthaelt `snapshot.restore` + `rule.remove`.
4. **Crash-Simulation**: LimitTheNet beenden waehrend eine Regel aktiv ist, ohne
   "Reset on Exit" → Neustart → "Undo All" stellt trotzdem den Snapshot wieder her.
5. **Admin-Pfad**: App ohne Admin starten → Apply-Klick → klarer UAC-Hinweis, kein Crash.
6. **Hash-Check**: Ziel-exe nach dem Anlegen der Regel ersetzen (Inhalt) → Apply fragt
   nach (SHA-256-Abweichung), Audit-Log `rule.verify_hash`.

### Testplan Pipe-Shaper (harte Caps, 8-9 MB/s-Nachweis)

Voraussetzung: `LimitTheNetShaper.exe` als Admin starten; WinDivert 2.x installiert
(WinDivert.dll + WinDivert64.sys im DLL-Suchpfad, Treiber signiert oder Test-Signing).

1. **Ping/Modus**: `{"action":"ping"}` → `enforcing:true` + `shaper:"windivert"`
   (bei `shaper:"monitor"`/`enforcing:false` fehlt Treiber/Admin → ehrliche Fail-Open-Meldung).
2. **8-9 MB/s-Cap**: UI auf "NamedPipe-Shaper", Regel fuer Test-Download (z. B. Browser/
   Launcher.exe) DL 8 MB/s / UL 1 MB/s + Anwenden; Test-Download starten.
   Nachweis A: Rate im UI (Spalten DL/s, UL/s der Prozessliste = echte Per-Prozess-Raten
   aus den Shaper-Stats) pendelt um ~8 MB/s.
   Nachweis B: `build\shaper\Release\data\usage.jsonl` zeigt kumulative Bytes; die
   Regel-Stats ("downTotal") wachsen mit ~8 MB/s.
   Nachweis C (fail-closed-Modus): `"mode":"fail-closed"` in config.json → ueberschuessiger
   Traffic wird gedroppt, Rate bleibt hart unter dem Cap.
3. **Globales PC-Gesamtlimit**: Feld "PC-Gesamtlimit" z. B. DL 20 MB/s setzen + Anwenden;
   mit 2 parallelen Downloads (je 15 MB/s, jeweils ueber dem Gesamtlimit) bleibt die Summe unter ~20 MB/s
   (Journal: `global.set`; UI-Status "Globales PC-Gesamtlimit aktiv").
4. **Block-Regel (Kill-Switch)**: Regel mit "Anwendung blockieren" fuer einen Testprozess
   (z. B. notepad++/curl) → dessen Netzwerkverkehr reisst sofort ab, andere Apps laufen
   weiter; Journal `limit.set` mit `block:true`, Stats zeigen `droppedPackets`.
5. **Pause fuer Spiele**: Button "Pause für Spiele" klicken → Journal `pause`, alle
   WinDivert-Handles geschlossen (Prozesshat nicht mehr oeffnen koennen; Anti-Cheat-sicher);
   "Shaping fortsetzen" → Journal `resume`, Regeln mit frischen PIDs erneuert.
   Sauberes Entladen: Nach `undo.all` + Prozessenden bleiben keine Filter/Handles zurueck
   (Journal `limit.clear` + `shutdown`; Task-Manager: kein WinDivert-Handle mehr im Shaper).
6. **Tages-Quota**: Regel mit Quota DL 50 MB → nach Verbrauch von 50 MB suspendiert die
   App (Journal `quota.exceeded`, Stats `suspended:true, reason:quota`); `quota.reset`
   bzw. Tageswechsel (Rollover, Journal `quota.reset reason:daily_rollover`) hebt auf.
7. **Zeitplan**: Regel mit "Aktiv von/bis HH:mm" → ausserhalb des Fensters laeuft die App
   ungedrosselt (Journal `schedule.off/on`, Stats `suspended reason:schedule`).
8. **WinDivert-Hash-Check**: `expectedDllSha256`/`expectedSysSha256` in config.json setzen
   (bekannte WinDivert-2.2.2-Werte stehen in THIRD_PARTY_NOTICES.md); bei Abweichung
   verweigert der Shaper das Laden (Journal `error`, Fallback Monitor/fail-open).

## EHRliche Grenzen (Windows-QoS ohne Treiber)

- **QoS-Richtlinien markieren nur DSCP.** Windows selbst begrenzt damit KEINE Byterate.
  Die Drosselung wirkt nur, wenn nachgeordnete Netzwerke (Router/Switch mit QoS) die
  Markierung auswerten. Ein harter 8-MB/s-Cap pro Prozess ist mit reinen Windows-Mitteln
  nicht implementierbar - dafuer existiert die `IShapingBackend`-Schnittstelle.
- **HTTPS/CDN**: Verschluesselte Transporte sind fuer Deep-Ins ohnehin undurchdringbar;
  prozessbezogenes Shaping bleibt der einzige sinnvolle Hebel (genau dafuer das Pipe-Backend).
- **QUIC/HTTP/3 (UDP/443)**: Viele Router/QLs brechen oder umgehen DSCP-Markierungen;
  klassische QoS-Geräte filtern UDP-QuIC oft gar nicht mit.
- **Per-Prozess-Telemetrie**: Windows stellt ohne Treiber/ETW keine Send/Recv-Raten pro
  Prozess bereit. LimitTheNet zeigt daher die Rate des aktiven Adapters (Summe) plus
  Verbindungszahlen - keine erfundenen Prozesswerte.
- **Kein Speicher-/Binaryeingriff** in fremde Launcher (kein Cheat-/Patch-Ansatz) -
  bewusst ausgeschlossen (Scope + Rechtslage).
- **DSCP-Wert 0** = Best Effort: reine Markierung ohne Wirkung; fuer spuerbare
  Vorrangsteuerung 1..63 waehlen (z. B. AF11=10 fuer gedrosselten Traffic).

## Optionales natives Backend (echtes PID-Shaping)

`NamedPipeBackend` spricht `\\.\pipe\LimitTheNet.Shaper` mit zeilenbasiertem JSON:

```
Request : {"action":"ping|apply|update|remove|undo.all|stats|global.set|global.clear|pause|resume|quota.reset",
           "backendId":"...","downBps":N,"upBps":N,"ruleId":"...",
           "rule":{"id","name","path","sha256","downBps","upBps","dscp","block","quotaDownMB","quotaUpMB","schedFrom","schedTo"}}
Response: {"ok":true,"backendId":"...","message":"...","enforced":bool,...}
stats   : zusaetzlich "perPid":[{"pid","down","up"}] (kumulative Bytes -> echte Raten),
          "rules":[...], "paused", "hasGlobal", Adapter-Totale, tcpConnections
```

Implementiert wird die Pipe vom mitgelieferten `LimitTheNetShaper.exe` (C++, siehe
THIRD_PARTY_NOTICES.md fuer WinDivert-Lage). LimitTheNet bleibt UI-Engine und schaltet bei
Auswahl "NamedPipe-Shaper" vollautomatisch um. Faellt der Dienst aus, meldet die App
`service.error` im Audit-Log und bleibt bedienbar (QoS-Fallback).
