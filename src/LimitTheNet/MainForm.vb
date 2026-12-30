Imports System.Collections.Generic
Imports System.IO
Imports System.Windows.Forms

Namespace LimitTheNet
    Partial Class MainForm
        Inherits Form

        Private _profile As Core.RuleProfile = New Core.RuleProfile()
        Private _host As New Core.BackendHost()
        Private _processes As New List(Of Core.ProcInfo)()
        Private _settingsPath As String = Path.Combine(Core.AppInfo.DataDir, "settings.json")
        ' Per-Prozess-Telemetrie aus dem Shaper (kumulative Bytes -> Rate): pid -> {down, up, lastTicks}
        Private _pidLast As New Dictionary(Of Integer, Long())()
        Private _pidRates As New Dictionary(Of Integer, Double())() ' pid -> {downRate, upRate}
        Private _paused As Boolean

        Public Sub New()
            InitializeComponent()
            Core.AppInfo.EnsureDirs()
            LoadSettings()
            AddHandlers()
            RefreshProfiles()
            RefreshProcesses()
            RefreshRules()
            UpdateAdminLabel()
            UpdateSnapshotLabel()

            AddHandler tProcess.Tick, Sub(s, e) RefreshProcesses()
            AddHandler tRate.Tick, AddressOf RateTick
            AddHandler tStats.Tick, AddressOf StatsTick
            tProcess.Start()
            tRate.Start()
            tStats.Start()

            ' Auto-Apply beim Start (wenn im Profil gewuenscht und Adminrechte vorhanden).
            If _profile.AutoApply AndAlso Core.AdminCheck.IsElevated() AndAlso HasAppliedRules() Then
                ApplyAllRules()
            End If
        End Sub

        ' ---------- Settings ----------

        Private Sub LoadSettings()
            Try
                If File.Exists(_settingsPath) Then
                    Dim doc As System.Text.Json.JsonDocument =
                        System.Text.Json.JsonDocument.Parse(File.ReadAllText(_settingsPath))
                    Dim root = doc.RootElement
                    Dim modeEl As System.Text.Json.JsonElement
                    If root.TryGetProperty("mode", modeEl) Then
                        _host.Mode = If(modeEl.GetString() = "pipe", "pipe", "qos")
                    End If
                    Dim profEl As System.Text.Json.JsonElement
                    If root.TryGetProperty("profile", profEl) Then
                        Dim name As String = profEl.GetString()
                        If name <> "" AndAlso Core.ProfileStore.ListNames().Contains(name) Then
                            _profile = Core.ProfileStore.Load(name)
                        End If
                    End If
                    Dim gDownEl As System.Text.Json.JsonElement
                    If root.TryGetProperty("globalDownMB", gDownEl) Then
                        txtGlobalDownMB.Text = gDownEl.GetDouble().ToString("0.######")
                    End If
                    Dim gUpEl As System.Text.Json.JsonElement
                    If root.TryGetProperty("globalUpMB", gUpEl) Then
                        txtGlobalUpMB.Text = gUpEl.GetDouble().ToString("0.######")
                    End If
                    doc.Dispose()
                End If
            Catch ex As Exception
                Core.AuditLog.Write("service.error", New With {.op = "load_settings", .error = ex.Message})
            End Try
            chkAutoApply.Checked = _profile.AutoApply
            chkResetOnExit.Checked = _profile.ResetOnExit
            txtProfileName.Text = _profile.Name
            cmbBackend.SelectedIndex = If(_host.Mode = "pipe", 1, 0)
        End Sub

        Private Sub SaveSettings()
            Try
                _profile.AutoApply = chkAutoApply.Checked
                _profile.ResetOnExit = chkResetOnExit.Checked
                Dim rec As New Dictionary(Of String, Object) From {
                    {"mode", _host.Mode},
                    {"profile", _profile.Name},
                    {"globalDownMB", ParseMbOrZero(txtGlobalDownMB.Text)},
                    {"globalUpMB", ParseMbOrZero(txtGlobalUpMB.Text)}
                }
                File.WriteAllText(_settingsPath, System.Text.Json.JsonSerializer.Serialize(rec))
            Catch
            End Try
        End Sub

        ' ---------- Wiring ----------

        Private Sub AddHandlers()
            AddHandler btnRefreshProc.Click, Sub(s, e) RefreshProcesses()
            AddHandler btnAddFromProc.Click, AddressOf BtnAddFromProcClick
            AddHandler btnPickExe.Click, AddressOf BtnPickExeClick
            AddHandler lvProcesses.DoubleClick, Sub(s, e) BtnAddFromProcClick(s, Nothing)

            AddHandler btnRuleEdit.Click, AddressOf BtnRuleEditClick
            AddHandler btnRuleRemove.Click, AddressOf BtnRuleRemoveClick
            AddHandler btnApply.Click, AddressOf BtnApplyClick
            AddHandler btnUndoAll.Click, AddressOf BtnUndoAllClick
            AddHandler cmbBackend.SelectedIndexChanged, AddressOf CmbBackendChanged

            AddHandler btnProfileNew.Click, AddressOf BtnProfileNewClick
            AddHandler btnProfileSave.Click, AddressOf BtnProfileSaveClick
            AddHandler btnProfileDelete.Click, AddressOf BtnProfileDeleteClick
            AddHandler cmbProfiles.SelectedIndexChanged, AddressOf CmbProfilesChanged

            AddHandler btnGlobalApply.Click, AddressOf BtnGlobalApplyClick
            AddHandler btnGlobalClear.Click, AddressOf BtnGlobalClearClick
            AddHandler btnPauseGames.Click, AddressOf BtnPauseGamesClick

            AddHandler chkAutoApply.CheckedChanged, Sub(s, e) _profile.AutoApply = chkAutoApply.Checked
            AddHandler chkResetOnExit.CheckedChanged, Sub(s, e) _profile.ResetOnExit = chkResetOnExit.Checked

            AddHandler Me.FormClosing, AddressOf FormClosingHandler
        End Sub

        ' ---------- Profile ----------

        Private Sub RefreshProfiles()
            cmbProfiles.BeginUpdate()
            cmbProfiles.Items.Clear()
            For Each n As String In Core.ProfileStore.ListNames()
                cmbProfiles.Items.Add(n)
            Next
            cmbProfiles.EndUpdate()
            Dim idx As Integer = cmbProfiles.Items.IndexOf(_profile.Name)
            If idx >= 0 Then cmbProfiles.SelectedIndex = idx
        End Sub

        Private Sub BtnProfileNewClick(sender As Object, e As EventArgs)
            CommitCurrentProfileIfAny()
            _profile = New Core.RuleProfile With {.Name = "Neues Profil"}
            txtProfileName.Text = _profile.Name
            RefreshRules()
        End Sub

        Private Sub BtnProfileSaveClick(sender As Object, e As EventArgs)
            _profile.Name = If(String.IsNullOrWhiteSpace(txtProfileName.Text), "Standard", txtProfileName.Text.Trim())
            _profile.AutoApply = chkAutoApply.Checked
            _profile.ResetOnExit = chkResetOnExit.Checked
            Core.ProfileStore.Save(_profile)
            SaveSettings()
            RefreshProfiles()
        End Sub

        Private Sub BtnProfileDeleteClick(sender As Object, e As EventArgs)
            If cmbProfiles.SelectedIndex < 0 Then Return
            Dim name As String = CStr(cmbProfiles.SelectedItem)
            If MessageBox.Show($"Profil '{name}' wirklich löschen?", "Profil löschen",
                MessageBoxButtons.YesNo, MessageBoxIcon.Question) <> DialogResult.Yes Then Return
            Core.ProfileStore.Delete(name)
            If _profile.Name = name Then
                _profile = New Core.RuleProfile()
                txtProfileName.Text = _profile.Name
                RefreshRules()
            End If
            RefreshProfiles()
        End Sub

        Private Sub CmbProfilesChanged(sender As Object, e As EventArgs)
            If cmbProfiles.SelectedIndex < 0 Then Return
            CommitCurrentProfileIfAny()
            _profile = Core.ProfileStore.Load(CStr(cmbProfiles.SelectedItem))
            txtProfileName.Text = _profile.Name
            chkAutoApply.Checked = _profile.AutoApply
            chkResetOnExit.Checked = _profile.ResetOnExit
            RefreshRules()
        End Sub

        ''' <summary>Offene Aenderungen des bisherige Profils sichern, bevor gewechselt wird.</summary>
        Private Sub CommitCurrentProfileIfAny()
            Try
                _profile.AutoApply = chkAutoApply.Checked
                _profile.ResetOnExit = chkResetOnExit.Checked
                If _profile.Rules.Count > 0 Then Core.ProfileStore.Save(_profile)
            Catch
            End Try
        End Sub

        ' ---------- Processes ----------

        Private Sub RefreshProcesses()
            _processes = Core.ProcessScanner.Scan()
            Dim selectedPid As Integer = If(lvProcesses.SelectedItems.Count > 0,
                CInt(lvProcesses.SelectedItems(0).SubItems(1).Text), -1)
            lvProcesses.BeginUpdate()
            lvProcesses.Items.Clear()
            For Each p As Core.ProcInfo In _processes
                Dim item As New ListViewItem(p.Name)
                item.SubItems.Add(p.Pid.ToString())
                item.SubItems.Add("") ' DL/s (wird von StatsTick gefuellt)
                item.SubItems.Add("") ' UL/s
                item.SubItems.Add(p.Path)
                item.Tag = p
                lvProcesses.Items.Add(item)
            Next
            lvProcesses.EndUpdate()
            UpdatePidRateColumns()
            If selectedPid >= 0 Then
                For Each item As ListViewItem In lvProcesses.Items
                    If CInt(item.SubItems(1).Text) = selectedPid Then
                        item.Selected = True
                        item.EnsureVisible()
                        Exit For
                    End If
                Next
            End If
        End Sub

        Private Function SelectedProc() As Core.ProcInfo?
            If lvProcesses.SelectedItems.Count = 0 Then Return Nothing
            Return DirectCast(lvProcesses.SelectedItems(0).Tag, Core.ProcInfo)
        End Function

        Private Sub BtnAddFromProcClick(sender As Object, e As EventArgs)
            Dim sel = SelectedProc()
            If sel Is Nothing Then
                MessageBox.Show("Bitte zuerst einen Prozess in der Liste auswählen.", "Kein Prozess gewählt",
                    MessageBoxButtons.OK, MessageBoxIcon.Information)
                Return
            End If
            Dim p As Core.ProcInfo = sel.Value
            OpenRuleDialog(Nothing, p.Path, p.Name)
        End Sub

        Private Sub BtnPickExeClick(sender As Object, e As EventArgs)
            OpenRuleDialog(Nothing, "", "")
        End Sub

        ' ---------- Rules ----------

        Private Sub OpenRuleDialog(existing As Core.BandwidthRule, presetPath As String, presetName As String)
            Using dlg As New RuleDialog(existing, presetPath, presetName)
                If dlg.ShowDialog(Me) = DialogResult.OK Then
                    If existing Is Nothing Then
                        _profile.Rules.Add(dlg.Result)
                    Else
                        ' Edit: Felder werden am bestehenden Objekt aktualisiert (Id bleibt).
                        existing.ProcessName = dlg.Result.ProcessName
                        existing.ExePath = dlg.Result.ExePath
                        existing.ExeSha256 = dlg.Result.ExeSha256
                        existing.DownBps = dlg.Result.DownBps
                        existing.UpBps = dlg.Result.UpBps
                        existing.Dscp = dlg.Result.Dscp
                        existing.Block = dlg.Result.Block
                        existing.QuotaDownMB = dlg.Result.QuotaDownMB
                        existing.QuotaUpMB = dlg.Result.QuotaUpMB
                        existing.SchedFrom = dlg.Result.SchedFrom
                        existing.SchedTo = dlg.Result.SchedTo
                        existing.Enabled = dlg.Result.Enabled
                        existing.StatusText = "Geaendert - noch nicht angewendet"
                    End If
                    RefreshRules()
                End If
            End Using
        End Sub

        Private Function SelectedRule() As Core.BandwidthRule
            If lvRules.SelectedItems.Count = 0 Then Return Nothing
            Return DirectCast(lvRules.SelectedItems(0).Tag, Core.BandwidthRule)
        End Function

        Private Sub BtnRuleEditClick(sender As Object, e As EventArgs)
            Dim r = SelectedRule()
            If r Is Nothing Then Return
            OpenRuleDialog(r, "", "")
        End Sub

        Private Sub BtnRuleRemoveClick(sender As Object, e As EventArgs)
            Dim r = SelectedRule()
            If r Is Nothing Then Return
            If Not Core.AdminCheck.IsElevated() Then
                RequireAdmin("Regel entfernen")
                Return
            End If
            _host.Remove(r)
            _profile.Rules.Remove(r)
            RefreshRules()
        End Sub

        Private Sub BtnApplyClick(sender As Object, e As EventArgs)
            If Not Core.AdminCheck.IsElevated() Then
                RequireAdmin("Regeln anwenden")
                Return
            End If
            ApplyAllRules()
        End Sub

        Private Sub ApplyAllRules()
            RunPreflightAudit()
            Dim applied As Integer = 0
            For Each r As Core.BandwidthRule In _profile.Rules
                If Not r.Enabled Then
                    r.StatusText = "Inaktiv"
                    Continue For
                End If
                ' SHA-256-Pruefung vor dem Eingriff: Datei seit Profillegung geaendert?
                If Not BackendHostVerify(r) Then Continue For
                Dim result As Core.BackendResult = _host.Apply(r)
                If result.Ok Then applied += 1
            Next
            Core.ProfileStore.Save(_profile)
            RefreshRules()
            lblBackendStatus.Text = $"Backend: {_host.Backend().BackendName} - {applied} Regel(n) angewendet"
        End Sub

        ''' <summary>
        ' Preflight vor rule.apply (nur Pipe-Modus): WinDivert DLL/SYS vorhanden,
        ' SHA-256-Gate, Authenticode-Signatur, Treiberbereit-Status, Adminrechte.
        ' Das Ergebnis landet als Event "backend.preflight" im Audit-Log
        ' (Logs\safety-<datum>.jsonl). Der Shaper selbst ist beim Gate fail-closed
        ' (verdaechtige DLL wird nicht geladen); die App bleibt fail-open bedienbar
        ' und meldet den Grund in der Statuszeile.
        ' </summary>
        Private Sub RunPreflightAudit()
            If _host.Mode <> "pipe" Then Return
            Dim raw As String = _host.PreflightJson()
            If raw = "" Then
                Core.AuditLog.Write("backend.preflight",
                    New With {.reachable = False, .error = "Shaper-Dienst nicht erreichbar"})
                Return
            End If
            Try
                Using doc As System.Text.Json.JsonDocument = System.Text.Json.JsonDocument.Parse(raw)
                    Dim root = doc.RootElement
                    Dim code As String = ""
                    Dim reason As String = ""
                    Dim dllSha As String = ""
                    Dim sysSha As String = ""
                    Dim ok As Boolean = False
                    Dim admin As Boolean = False
                    Dim hashOk As Boolean = False
                    Dim sigOk As Boolean = False
                    Dim drvOk As Boolean = False
                    Dim el As System.Text.Json.JsonElement
                    If root.TryGetProperty("code", el) Then code = el.GetString()
                    If root.TryGetProperty("reason", el) Then reason = el.GetString()
                    If root.TryGetProperty("dllSha256", el) Then dllSha = el.GetString()
                    If root.TryGetProperty("sysSha256", el) Then sysSha = el.GetString()
                    If root.TryGetProperty("ok", el) Then ok = el.GetBoolean()
                    If root.TryGetProperty("admin", el) Then admin = el.GetBoolean()
                    If root.TryGetProperty("hashOk", el) Then hashOk = el.GetBoolean()
                    If root.TryGetProperty("signatureOk", el) Then sigOk = el.GetBoolean()
                    If root.TryGetProperty("driverReady", el) Then drvOk = el.GetBoolean()
                    Core.AuditLog.Write("backend.preflight", New With {
                        .ok = ok, .code = code, .reason = reason, .admin = admin,
                        .hashOk = hashOk, .signatureOk = sigOk, .driverReady = drvOk,
                        .dllSha256 = dllSha, .sysSha256 = sysSha})
                    If Not ok Then
                        lblBackendStatus.Text = "Treiber-Preflight: " & If(code = "", "Fehlgeschlagen", code) &
                            " - " & reason & " (Regeln werden weiter verwaltet, nicht erzwungen)"
                    End If
                End Using
            Catch
                ' Preflight-Parsefehler darf den Apply-Pfad nie blockieren.
            End Try
        End Sub

        Private Function BackendHostVerify(r As Core.BandwidthRule) As Boolean
            If Core.BackendHost.VerifyHash(r) Then Return True
            Dim answer As DialogResult = MessageBox.Show(
                $"SHA-256-Prüfung schlägt fehl:{Environment.NewLine}{r.ExePath}" & vbCrLf &
                "Die Datei stimmt nicht mit dem beim Anlegen der Regel gespeicherten Hash ueberein" & vbCrLf &
                "(Datei geaendert/ersetzt?). Trotzdem anwenden?",
                "Hash-Abweichung", MessageBoxButtons.YesNo, MessageBoxIcon.Warning)
            Core.AuditLog.Write("rule.verify_hash", New With {
                .rule = r.ProcessName, .path = r.ExePath,
                .expected = r.ExeSha256, .actual = Core.ProcessScanner.Sha256OfFile(r.ExePath),
                .override = answer = DialogResult.Yes})
            Return answer = DialogResult.Yes
        End Function

        Private Sub BtnUndoAllClick(sender As Object, e As EventArgs)
            If Not Core.AdminCheck.IsElevated() Then
                RequireAdmin("Undo All")
                Return
            End If
            If MessageBox.Show(
                "NOTFALL-RESET: Alle von LimitTheNet erzeugten QoS-Richtlinien werden entfernt" & vbCrLf &
                "und der Snapshot (Backup vor der ersten Aenderung) wiederhergestellt.",
                "Undo All", MessageBoxButtons.YesNo, MessageBoxIcon.Warning) <> DialogResult.Yes Then Return
            Try
                _host.UndoAll(_profile.Rules)
                Core.ProfileStore.Save(_profile)
                RefreshRules()
                lblBackendStatus.Text = "Undo All erledigt"
            Catch ex As Exception
                MessageBox.Show("Undo fehlgeschlagen: " & ex.Message, "Fehler",
                    MessageBoxButtons.OK, MessageBoxIcon.Error)
            End Try
        End Sub

        Private Sub CmbBackendChanged(sender As Object, e As EventArgs)
            _host.Mode = If(cmbBackend.SelectedIndex = 1, "pipe", "qos")
            lblBackendStatus.Text = "Backend: " & _host.Backend().BackendName
            SaveSettings()
        End Sub

        Private Sub RefreshRules()
            lvRules.BeginUpdate()
            lvRules.Items.Clear()
            For Each r As Core.BandwidthRule In _profile.Rules
                Dim item As New ListViewItem(r.ProcessName)
                item.SubItems.Add(r.ExePath)
                item.SubItems.Add(Core.AppInfo.FmtBytesPerSec(r.DownBps))
                item.SubItems.Add(Core.AppInfo.FmtBytesPerSec(r.UpBps))
                item.SubItems.Add(r.Dscp.ToString())
                item.SubItems.Add(r.StatusText)
                item.Tag = r
                lvRules.Items.Add(item)
            Next
            lvRules.EndUpdate()
            UpdateSnapshotLabel()
        End Sub

        Private Sub UpdateSnapshotLabel()
            lblSnapshot.Text = If(_host.SnapshotExists(), "Snapshot: vorhanden (Backup aktiv)", "Snapshot: - (wird vor 1. Änderung erzeugt)")
        End Sub

        Private Function HasAppliedRules() As Boolean
            For Each r As Core.BandwidthRule In _profile.Rules
                If r.Enabled Then Return True
            Next
            Return False
        End Function

        ' ---------- Safety / Lifecycle ----------

        Private Sub RequireAdmin(action As String)
            Dim r As DialogResult = MessageBox.Show(
                $"Aktion '{action}' erfordert Administratorrechte (Schreibzugriff auf HKLM-QoS-Richtlinien)." & vbCrLf & vbCrLf &
                "LimitTheNet jetzt als Administrator neu starten? (UAC-Prompt)",
                "Adminrechte erforderlich", MessageBoxButtons.YesNo, MessageBoxIcon.Warning)
            If r = DialogResult.Yes Then
                SaveSettings()
                Core.AdminCheck.RelaunchElevated()
                Application.Exit()
            End If
        End Sub

        Private Sub UpdateAdminLabel()
            lblAdmin.Text = If(Core.AdminCheck.IsElevated(),
                "Admin: ja",
                "Admin: NEIN -regeln nur inspezierbar (UAC noetig fuer Anwenden)")
        End Sub

        ' ---------- Live-Telemetrie / Globales Limit / Pause ----------

        ''' <summary>Liest per-PID-Bytes aus den Shaper-Stats und berechnet echte Raten.</summary>
        Private Sub StatsTick(sender As Object, e As EventArgs)
            If _host.Mode <> "pipe" Then
                If _pidRates.Count > 0 Then
                    _pidRates.Clear()
                    _pidLast.Clear()
                    UpdatePidRateColumns()
                End If
                Return
            End If
            Dim raw As String = _host.StatsJson()
            If raw = "" Then Return
            Try
                Using doc As System.Text.Json.JsonDocument = System.Text.Json.JsonDocument.Parse(raw)
                    Dim root = doc.RootElement
                    Dim pidEl As System.Text.Json.JsonElement
                    If Not root.TryGetProperty("perPid", pidEl) Then Return
                    If pidEl.ValueKind <> System.Text.Json.JsonValueKind.Array Then Return
                    Dim nowTicks As Long = DateTime.UtcNow.Ticks
                    For Each el In pidEl.EnumerateArray()
                        Dim pidProp As System.Text.Json.JsonElement
                        Dim downProp As System.Text.Json.JsonElement
                        Dim upProp As System.Text.Json.JsonElement
                        If Not el.TryGetProperty("pid", pidProp) Then Continue For
                        If Not el.TryGetProperty("down", downProp) Then Continue For
                        If Not el.TryGetProperty("up", upProp) Then Continue For
                        Dim pid As Integer = pidProp.GetInt32()
                        Dim down As Long = downProp.GetInt64()
                        Dim up As Long = upProp.GetInt64()
                        Dim rates As Double() = Nothing
                        If _pidLast.ContainsKey(pid) Then
                            Dim last As Long() = _pidLast(pid)
                            Dim dtSec As Double = CDbl(nowTicks - last(2)) / CDbl(TimeSpan.TicksPerSecond)
                            If dtSec > 0.05 Then
                                rates = New Double() {Math.Max(0.0, (down - last(0)) / dtSec),
                                                      Math.Max(0.0, (up - last(1)) / dtSec)}
                            End If
                        End If
                        _pidLast(pid) = New Long() {down, up, nowTicks}
                        If rates IsNot Nothing Then _pidRates(pid) = rates
                    Next
                End Using
            Catch
                ' Stats-Parsefehler: naechster Tick folgt.
            End Try
            UpdatePidRateColumns()
        End Sub

        Private Sub UpdatePidRateColumns()
            lvProcesses.BeginUpdate()
            For Each item As ListViewItem In lvProcesses.Items
                Dim pid As Integer = -1
                If Integer.TryParse(item.SubItems(1).Text, pid) Then
                    If _pidRates.ContainsKey(pid) Then
                        item.SubItems(2).Text = Core.AppInfo.FmtBytesPerSec(_pidRates(pid)(0))
                        item.SubItems(3).Text = Core.AppInfo.FmtBytesPerSec(_pidRates(pid)(1))
                    Else
                        item.SubItems(2).Text = "-"
                        item.SubItems(3).Text = "-"
                    End If
                End If
            Next
            lvProcesses.EndUpdate()
        End Sub

        Private Sub BtnGlobalApplyClick(sender As Object, e As EventArgs)
            If _host.Mode <> "pipe" Then
                MessageBox.Show("Das PC-Gesamtlimit benoetigt das Backend 'NamedPipe-Shaper' (Auswahl unter 'Bandbreitenregeln').",
                    "Backend noetig", MessageBoxButtons.OK, MessageBoxIcon.Information)
                Return
            End If
            Dim downMb As Double = ParseMbOrZero(txtGlobalDownMB.Text)
            Dim upMb As Double = ParseMbOrZero(txtGlobalUpMB.Text)
            If downMb <= 0 AndAlso upMb <= 0 Then
                MessageBox.Show("Bitte mindestens ein Limit (MB/s) fuer den Gesamt-PC eingeben.",
                    "Kein Limit", MessageBoxButtons.OK, MessageBoxIcon.Information)
                Return
            End If
            Dim result As Core.BackendResult = _host.SetGlobalLimit(
                CLng(Math.Round(downMb * 1.0E+6)), CLng(Math.Round(upMb * 1.0E+6)))
            lblBackendStatus.Text = If(result.Ok, "Gesamtlimit: " & result.Message, "Fehler: " & result.Message)
            Core.AuditLog.Write("global.limit", New With {
                .downMB = downMb, .upMB = upMb, .ok = result.Ok, .message = result.Message})
        End Sub

        Private Sub BtnGlobalClearClick(sender As Object, e As EventArgs)
            Dim result As Core.BackendResult = _host.ClearGlobalLimit()
            txtGlobalDownMB.Text = ""
            txtGlobalUpMB.Text = ""
            lblBackendStatus.Text = If(result.Ok, "Gesamtlimit geloescht", "Fehler: " & result.Message)
            Core.AuditLog.Write("global.limit", New With {.cleared = True, .ok = result.Ok})
        End Sub

        ''' <summary>Ein-Klick-Schalter: WinDivert-Filter sauber entladen (Anti-Cheat) bzw. fortsetzen.</summary>
        Private Sub BtnPauseGamesClick(sender As Object, e As EventArgs)
            If _host.Mode <> "pipe" Then
                MessageBox.Show("'Pause fuer Spiele' benoetigt das Backend 'NamedPipe-Shaper' (Auswahl unter 'Bandbreitenregeln').",
                    "Backend noetig", MessageBoxButtons.OK, MessageBoxIcon.Information)
                Return
            End If
            If Not _paused Then
                Dim result As Core.BackendResult = _host.PauseShaping()
                If result.Ok Then
                    _paused = True
                    btnPauseGames.Text = "Shaping fortsetzen"
                    lblBackendStatus.Text = "Shaping pausiert - alle Filter/Handles entladen (Anti-Cheat-sicher)"
                Else
                    lblBackendStatus.Text = "Pause fehlgeschlagen: " & result.Message
                End If
            Else
                Dim result As Core.BackendResult = _host.ResumeShaping()
                If result.Ok Then
                    _paused = False
                    btnPauseGames.Text = "Pause für Spiele"
                    lblBackendStatus.Text = "Shaping fortgesetzt - Regeln erneuert"
                Else
                    lblBackendStatus.Text = "Fortsetzen fehlgeschlagen: " & result.Message
                End If
            End If
            Core.AuditLog.Write("shaping.pause", New With {.paused = _paused})
        End Sub

        Private Shared Function ParseMbOrZero(text As String) As Double
            Dim v As Double
            If Double.TryParse(text, Globalization.NumberStyles.Float, Globalization.CultureInfo.InvariantCulture, v) AndAlso v > 0 Then
                Return v
            End If
            Return 0.0
        End Function

        Private Sub RateTick(sender As Object, e As EventArgs)
            Dim sample = Core.RateMonitor.Sample()
            Dim rx As Double = sample.Rx
            Dim tx As Double = sample.Tx
            lblRates.Text = $"Adapter gesamt: ↓ {Core.AppInfo.FmtBytesPerSec(rx)}  ↑ {Core.AppInfo.FmtBytesPerSec(tx)}" &
                            $"   |  ueberwachte Prozesse: {_profile.Rules.Count}"
        End Sub

        Private Sub FormClosingHandler(sender As Object, e As FormClosingEventArgs)
            SaveSettings()
            ' Optional: alle Limits beim Beenden zuruecksetzen (keine verwaisten Regeln).
            If chkResetOnExit.Checked AndAlso Core.AdminCheck.IsElevated() Then
                Try
                    _host.UndoAll(_profile.Rules)
                    Core.AuditLog.Write("app.exit", New With {.reset_on_exit = True})
                    Return
                Catch ex As Exception
                    Core.AuditLog.Write("service.error", New With {.op = "exit_reset", .error = ex.Message})
                End Try
            End If
            Core.AuditLog.Write("app.exit", New With {.reset_on_exit = False})
        End Sub
    End Class
End Namespace