# Live-Testplan — Throttle (Zielanwendung)

Ziel: Auf einem echten Rechner verifizieren, dass (a) die WinDivert-Laufzeit
geprüft neben dem Binary liegt, (b) die Engine echten Traffic formt, (c) Regeln
persistiert werden und (d) Fehlerausgaben bei Admin-/Treiber-/Proxy-Problemen
aktionierbar sind. Jeder Schritt enthält eine **Gegenprüfung außerhalb von
Throttle** (Ressourcenmonitor `resmon` bzw. Task-Manager), damit keine
„Fake-Grün"-Messung bleibt.

Hinweis: Die GUI-Eingabe für Limits nimmt einen Zahlenwert plus
Einheiten-Dropdown entgegen (Default **MB/s**, Basis 1024; Dezimakomma wird
akzeptiert, z. B. `8,5`). Die Regel-Zusammenfassungsspalte zeigt den Zustand
(`Dn 8.50 MB/s`, `Off`, `Blocked`, …).

---

## 0. Voraussetzungen

- Windows 10/11 x64, **Admin-Rechte** (das `requireAdministrator`-Manifest
  löst einen UAC-Prompt aus; ohne Elevations startet der Shaper nicht).
- Build vorhanden: `target\release\throttle.exe` **plus** `WinDivert.dll` und
  `WinDivert64.sys` im selben Ordner (build.rs deployed und verifiziert bei
  jedem Release-Build automatisch).
- Virenscanner: Falls `WinDivert64.sys` in Quarantäne geraten ist, Datei
  wiederherstellen und Ausnahme setzen (häufiger False Positive; Details in
  `THIRD_PARTY_NOTICES.md` und `docs/WINDIVERT-VERIFICATION.md`).

## 1. Hash-Verifikation (vor dem ersten Start)

In PowerShell im Repo-Root:

```powershell
$offdll = "C1E060EE19444A259B2162F8AF0F3FE8C4428A1C6F694DCE20DE194AC8D7D9A2"
$offsys = "8DA085332782708D8767BCACE5327A6EC7283C17CFB85E40B03CD2323A90DDC2"
Get-FileHash .\target\release\WinDivert.dll  -Algorithm SHA256 | Format-List Hash   # muss $offdll sein
Get-FileHash .\target\release\WinDivert64.sys -Algorithm SHA256 | Format-List Hash   # muss $offsys sein
```

Erwartung: beide Hashes **identisch** zu den offiziellen WinDivert-2.2.2-A-Werten
(Vollständiges Skript mit allen sechs Pfaden: `docs/WINDIVERT-VERIFICATION.md`).

## 2. Start & Basislinie

1. `throttle.exe` per Doppelklick starten (UAC bestätigen).
2. GUI öffnet sich, die Prozessliste füllt sich; unbekannte Kernel-/System-
   Verbindungen erscheinen als „Unknown“-Zeile.
3. **Gegenprüfung:** `resmon` → Register „Netzwerk“ → „Prozesse mit aktiver
   Netzwerkaktivität“. Die Download-Rate des Testprozesses in Throttle muss
   gegen `resmon` +/- 10 % stimmen. Zweite Gegenprüfung: Task-Manager →
   Prozesse → Spaltenrechtecksklick → „Netzwerk“ (Win11).

## 3. Traffic-Erzeuger

- Beispiel 1: `curl.exe -L -o NUL "https://speed.cloudflare.com/__down?bytes=1000000000"`
  (mehrfach ausführen, bis eine messbare Dauer-Übertragung läuft).
- Beispiel 2: realer Download eines Game-Launchers (z. B. Steam), damit auch
  der Child-Prozess-Fall abgedeckt ist (Launcher + Kinder werden über die
  Socket-Tabellen bzw. FLOW-Events zugeordnet).

## 4. Cap-Test (8,5 MB/s Download)

1. In Throttle: Regel für den Testprozess anlegen (z. B. `curl.exe` oder
   `steam.exe`), Richtung **Down**, Wert `8,5`, Einheit **MB/s**.
2. Erwartung: Nach einem kurzen Burst (Token-Bucket mit 1 s Burst-Erlaubnis)
   pendelt sich die Rate bei ca. **8,5 MB/s** ein; `resmon` zeigt denselben
   Einbruch. Die Regel-Zusammenfassung zeigt `Dn 8.50 MB/s`.
3. **Gegenprüfung:** Throttle beenden → Rate steigt wieder an. Das beweist,
   dass das Shaping aktiv war (und nicht zufällig niedriger Traffic).
4. Optional Upload-Cap analog (z. B. `Up` = `1` MB/s bei einem Upload-Test).

## 5. Block-Test (Kill-Switch)

1. `Block` für die Regel aktivieren → Traffic des Prozesses auf **0 B/s**
   (`resmon`), die Anwendung meldet Verbindungsfehler.
2. Block wieder deaktivieren → Traffic läuft unverändert weiter.
3. Die Regel-Zusammenfassung zeigt `Blocked`.

## 6. Aktiv/Inaktiv & Persistenz

1. Regel auf `Off` (deaktiviert) setzen → Cap/Blokkung greift nicht mehr;
   reaktivieren → wirkt sofort wieder.
2. Throttle beenden und neu starten → **alle Regeln sind mit allen Einstellungen
   vorhanden** (Aktiv/Inaktiv, DL-Cap, UL-Cap, Block).
3. Gegenprüfung der Persistenzdatei: `%APPDATA%\Throttle\rules.json`
   (Schlüssel = Kleinbuchstaben-EXE-Pfad; Felder `down_limit`, `up_limit`,
   `blocked`, `disabled`).

## 7. Proxy-/VPN-Fall

Läuft ein lokaler Proxy oder ein VPN (z. B. NordVPN mit „Threat Protection“),
landet der Traffic unter dem **Proxy-/VPN-Prozess**, nicht unter der
ursprünglichen App. Konsequenzen:

- Regel muss auf den Prozess gelegt werden, der die Verbindung tatsächlich
  besitzt (Proxy-Client bzw. Browser), nicht auf die Original-App.
- Throttle schließt Loopback bewusst aus (`!loopback`), damit Proxy-Redirects
  nicht brechen.
- Nicht zuordenbare Pakete zählt Throttle unter „Unknown“ und loggt bis zu 5
  Beispiele in `throttle.log` — das ist der Hinweis, dass hier ein Proxy/VPN
  dazwischenfunct.

## 8. Headless-Smoke-Test (ohne GUI, optional)

```powershell
.\target\release\throttle.exe --headless 15
```

(Läuft als Admin.) Das Backend läuft 15 s, macht Konnektivitäts-Probes
(Cloudflare/Microsoft/DNS), loggt Snapshots und fährt sauber herunter.
Auswertung in `%APPDATA%\Throttle\throttle.log`.

## 9. Fehlerausgaben (Negativtests)

- **Ohne Admin / Elevations verweigert:** Fehlerfenster mit aktionierbarem
  Report (`src/backend/diagnose.rs`): Error 5 = nicht eleviert **vs.**
  Policy-/AV-Blockade (wird per Elevations-Token unterschieden), Error 2 =
  veraltete WinDivert-Service-Registration, Error 1275 = Treiber blockiert
  (ERROR_DRIVER_BLOCKED). Zusätzlich Eintrag in `throttle.log`.
- **WinDivert-Datei fehlt/bewegt:** klarer Fehler + Log-Eintrag; das Programm
  startet nicht mit halbfunktionierendem Shaper.

## 10. Sauberes Entladen

- Throttle beenden → Engine-Thread stoppt, das einzelne WinDivert-Handle wird
  beim Prozessende geschlossen; keine hängenden Filter.
- **Gegenprüfung:** Task-Manager → kein `throttle.exe`-Prozess mehr;
  `resmon`-Verlauf normal. Die Service-Registration von `WinDivert64.sys` darf
  in der Registry verbleiben (harmlos; Throttle meldet veraltete Registrationen
  nur im Fehlerfall).

## 11. Log-Prüfung

In `%APPDATA%\Throttle\throttle.log` erscheinen alle 5 s `engine`-Einträge mit
`recv_ok`/`sent`/`unattributed`/`queued`/`dropped`. Bei aktivem Cap sind
`dropped`-Zuwächsenormal (TCP-Backpressure bei überlaufenden Queues:
256 Pakete / 1 MiB); `calc_err`/`send_err` dürfen nicht dauerhaft wachsen.