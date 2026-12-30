# THIRD PARTY NOTICES — LimitTheNet

Stand: 2026-12-30. LimitTheNet ist eine **eigene Implementierung** (VB.NET + natives C++).
Es wurde **keinerlei Quellcode** der nachfolgenden Projekte kopiert oder blind portiert —
uebernommen wurden ausschliesslich **Funktionsideen, Algorithmen und Architektur-Muster**,
die neu in der eigenen Codebasis umgesetzt wurden. Diese Datei dokumentiert die jeweiligen
Lizenzen und die Uebernahme-Beziehungen.

---

## 1. WinDivert (basil00/WinDivert) — LGPL-3.0 (dual: GPL / proprietäre Option)

- **Rolle in LimitTheNet:** optionale Laufzeit-Abhaengigkeit fuer echtes Packet-Shaping.
  `LimitTheNetShaper.exe` laedt `WinDivert.dll` **zur Laufzeit** (`LoadLibraryA`) und
  verifiziert vor dem Vertrauen in die DLL/ den Treiber deren SHA-256 (CNG/bcrypt);
  Abweichung von einem in `config.json` vorgegebenen Soll-Hash => Laden wird verweigert.
- **Weitergabe:** WinDivert.dll/WinDivert64.sys werden **nicht mitgeliefert** (kein
  Redistributable im Repo). Wer echtes Shaping will, installiert WinDivert 2.x selbst
  (signierter Treiber oder Test-Signing-Modus). Wird eine Kopie ausgegeben, gelten die
  LGPL-3.0-Bedingungen fuer diese Kopie (ersetzbare dynamische Komponente).
- **Bekannte Hashes (WinDivert 2.2.2, Quelle: OpenNetLimit-Doku / Native.WinDivert-NuGet):**
  - `WinDivert.dll`  — `C1E060EE19444A259B2162F8AF0F3FE8C4428A1C6F694DCE20DE194AC8D7D9A2`
  - `WinDivert64.sys` — `8DA085332782708D8767BCACE5327A6EC7283C17CFB85E40B03CD2323A90DDC2`
  Diese Werte koennen in `native/LimitTheNetShaper/config.json`
  (`expectedDllSha256`/`expectedSysSha256`) hart eingetragen werden; leer = nur protokollieren.
- **AV-Hinweis (dokumentiert, nicht behoben):** mehrere Virenscanner (Bitdefender, Defender,
  Malwarebytes) meldeten WinDivert64.sys als False Positive — das ist bei Packet-Filter-
  Treibern verbreitet und kein Hinweis auf LimitTheNet.

## 2. Throttle (FrancescoCoding/Throttle) — MIT

- **Lizenz:** MIT License, Copyright (c) 2026 Francesco Gruosso (Volltext geprueft am
  2026-12-30). Throttle bundelt WinDivert 2.2.2 als separate, dynamisch geladene
  Komponente (LGPL, s. o.) — Throttle selbst bleibt MIT.
- **Uebernommene Muster (Neuimplementierung in C++):**
  - Token-Bucket **pro (Prozess, Richtung)** mit **1-Sekunden-Burst**
    (`TokenBucket.h/.cpp`, Burst = Rate * 1 s).
  - Regeln **persistiert per exe-Pfad** (uebersteht Reboots) — bei LimitTheNet:
    Profile als JSON im Repo-Datenordner (`data\profiles\`).
  - overflow-Verhalten: Throttle dropped nach Queue-Limit (TCP-Backpressure). LimitTheNet
    trifft die Policy **explizit** statt implizit: `fail-open` (durchlassen + zaehlen) oder
    `fail-closed` (droppen) — konfigurierbar in `config.json`.
  - Ein-Prozess-ein-Cap-Gedanke inkl. Launcher+Kindprozesse (bei Throttle nicht vorhanden;
    hier zusaetzlich ueber `ProcessTree` gelöst).

## 3. OpenNetLimit (SysAdminDoc/OpenNetLimit, Fork: mehmettonl/OpenNetLimit) — MIT

- **Lizenz:** MIT License (GitHub-Angabe + Repo-Doku, Review 2026-12-30). Achtung: die
  RESEARCH.md des Projekts dokumentiert, dass Engine/Test-Suite teils nicht builden —
  uebernommen wurden nur dokumentierte Funktionsmaessige Muster, kein Code.
- **Uebernommene Muster (Neuimplementierung):**
  - **Globales PC-Gesamtlimit** zusaetzlich zu Pro-App-Regeln (`global.set`/`global.clear`,
    ein gemeinsamer Token-Bucket im NETWORK-Thread; hier ohne Prioritaets-Stufen —
    YAGNI, Addition bei Bedarf).
  - **Block-Button pro Zeile** (Kill-Switch) → `block`-Flag in Regeln; Net-Thread dropt
    alle Pakete der zugeordneten PIDs.
  - **Quotas + Zeitplaene + Usage-Historie** (leichtgewichtig statt SQLite):
    `data\quota-state.json` (Tages-Baselines, Rollover bei Datumswechsel),
    `data\usage.jsonl` (60-s-Samples), Journal-Events `quota.exceeded`,
    `schedule.off/on`, `quota.reset`.
  - **Driver-Trust-Praxis:** SHA-256-Vergleich der geladenen WinDivert-Komponenten gegen
    veroeffentlichte Soll-Werte (siehe oben) + ehrliche Statusmeldung, wenn der Treiber
    blockiert wird (Regeln bleiben verwaltet, enforced=false).
  - Service/UI-Trennung ueber Named Pipe — entspricht der bestehenden
    IShapingBackend/NamedPipeBackend-Architektur.

## 4. Lizenzstatus LimitTheNet selbst

- Eigener Code (VB.NET + C++): noch keine Lizenz gesetzt — der Projektverantwortliche waehlt
  beim oeffentlichen Verteilen eine Lizenz (EMPFEHLUNG fuer diese Struktur: MIT, analog
  Throttle/OpenNetLimit, mit separat weiterzugebender WinDivert-Komponente unter LGPL).
- Diese Datei muss bei jeder Weitergabe mitgeliefert werden.

---

### Pruef-Protokoll (2026-12-30)

| Quelle | Lizenz | Code uebernommen? | Was ueberommen |
|---|---|---|---|
| FrancescoCoding/Throttle | MIT | Nein | Token-Bucket/Direction+Burst, exe-pfad-Persistenz, Backpressure-Notiz |
| SysAdminDoc/OpenNetLimit | MIT | Nein | Global-Limit, Block, Quota/Schedule/Usage, Driver-Hash-Check |
| basil00/WinDivert | LGPL-3.0 (dual GPL/proprietär) | Nein (nur Laufzeit-DLL) | Packet-Interception via FLOW/NETWORK-Layer, Runtime-Load + Hash-Verify |