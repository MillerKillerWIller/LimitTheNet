Imports System.Drawing
Imports System.IO
Imports System.Windows.Forms

Namespace LimitTheNet
    ''' <summary>Regel-Editor: freie Eingabe in MB/s UND kbit/s (getrennte Felder, MB/s geht vor).</summary>
    Friend Class RuleDialog
        Inherits Form

        Private ReadOnly _rule As Core.BandwidthRule
        Private ReadOnly _txtName As New TextBox()
        Private ReadOnly _txtPath As New TextBox()
        Private ReadOnly _txtSha As New TextBox()
        Private ReadOnly _txtDownMb As New TextBox()
        Private ReadOnly _txtDownKbit As New TextBox()
        Private ReadOnly _txtUpMb As New TextBox()
        Private ReadOnly _txtUpKbit As New TextBox()
        Private ReadOnly _cmbDscp As New ComboBox()
        Private ReadOnly _chkBlock As New CheckBox()
        Private ReadOnly _txtQuotaDownMb As New TextBox()
        Private ReadOnly _txtQuotaUpMb As New TextBox()
        Private ReadOnly _txtSchedFrom As New TextBox()
        Private ReadOnly _txtSchedTo As New TextBox()
        Private ReadOnly _chkEnabled As New CheckBox()
        Private ReadOnly _lblError As New Label()

        Public Result As Core.BandwidthRule

        Sub New(existing As Core.BandwidthRule, presetPath As String, presetName As String)
            _rule = If(existing, New Core.BandwidthRule())
            BuildUi()
            LoadState(existing, presetPath, presetName)
        End Sub

        Private Sub BuildUi()
            Me.Text = "Bandbreitenregel"
            Me.FormBorderStyle = FormBorderStyle.FixedDialog
            Me.StartPosition = FormStartPosition.CenterParent
            Me.MaximizeBox = False
            Me.MinimizeBox = False
            Me.ClientSize = New Size(560, 520)

            Dim lblX As Integer = 16
            Dim inputX As Integer = 150
            Dim inputW As Integer = 380
            Dim y As Integer = 16

            AddLabel("Prozess:", lblX, y + 3)
            _txtName.Location = New Point(inputX, y)
            _txtName.Size = New Size(inputW, 23)
            _txtName.ReadOnly = True
            Me.Controls.Add(_txtName)
            y += 32

            AddLabel("Exe-Pfad:", lblX, y + 3)
            _txtPath.Location = New Point(inputX, y)
            _txtPath.Size = New Size(inputW - 70, 23)
            _txtPath.ReadOnly = True
            Me.Controls.Add(_txtPath)
            Dim btnBrowse As New Button()
            btnBrowse.Text = "Datei…"
            btnBrowse.Location = New Point(inputX + inputW - 62, y - 1)
            btnBrowse.Size = New Size(70, 25)
            AddHandler btnBrowse.Click, AddressOf BtnBrowseClick
            Me.Controls.Add(btnBrowse)
            y += 32

            AddLabel("SHA-256:", lblX, y + 3)
            _txtSha.Location = New Point(inputX, y)
            _txtSha.Size = New Size(inputW, 23)
            _txtSha.ReadOnly = True
            Me.Controls.Add(_txtSha)
            y += 38

            AddLabel("Download MB/s:", lblX, y + 3)
            _txtDownMb.Location = New Point(inputX, y)
            _txtDownMb.Size = New Size(120, 23)
            _txtDownMb.PlaceholderText = "z. B. 8"
            Me.Controls.Add(_txtDownMb)
            AddLabel("Download kbit/s:", lblX + 150, y + 3)
            _txtDownKbit.Location = New Point(inputX + 150, y)
            _txtDownKbit.Size = New Size(120, 23)
            _txtDownKbit.PlaceholderText = "z. B. 64000"
            Me.Controls.Add(_txtDownKbit)
            AddLabel("(MB/s geht vor; leer = ungedrosselt)", lblX + 300, y + 3)
            y += 32

            AddLabel("Upload MB/s:", lblX, y + 3)
            _txtUpMb.Location = New Point(inputX, y)
            _txtUpMb.Size = New Size(120, 23)
            _txtUpMb.PlaceholderText = "z. B. 1"
            Me.Controls.Add(_txtUpMb)
            AddLabel("Upload kbit/s:", lblX + 150, y + 3)
            _txtUpKbit.Location = New Point(inputX + 150, y)
            _txtUpKbit.Size = New Size(120, 23)
            _txtUpKbit.PlaceholderText = "z. B. 8000"
            Me.Controls.Add(_txtUpKbit)
            AddLabel("(MB/s geht vor; leer = ungedrosselt)", lblX + 300, y + 3)
            y += 38

            AddLabel("DSCP (0-63):", lblX, y + 3)
            _cmbDscp.Location = New Point(inputX, y)
            _cmbDscp.Size = New Size(80, 23)
            _cmbDscp.DropDownStyle = ComboBoxStyle.DropDownList
            For i As Integer = 0 To 63
                _cmbDscp.Items.Add(i.ToString())
            Next
            Me.Controls.Add(_cmbDscp)
            AddLabel("0 = Best Effort", lblX + 100, y + 3)
            y += 34

            _chkBlock.Text = "Anwendung blockieren (Kill-Switch; nur NamedPipe-Shaper-Backend)"
            _chkBlock.Location = New Point(lblX, y)
            Me.Controls.Add(_chkBlock)
            y += 32

            AddLabel("Tages-Quota DL MB:", lblX, y + 3)
            _txtQuotaDownMb.Location = New Point(inputX, y)
            _txtQuotaDownMb.Size = New Size(90, 23)
            _txtQuotaDownMb.PlaceholderText = "0 = aus"
            Me.Controls.Add(_txtQuotaDownMb)
            AddLabel("UL MB:", lblX + 250, y + 3)
            _txtQuotaUpMb.Location = New Point(lblX + 330, y)
            _txtQuotaUpMb.Size = New Size(90, 23)
            _txtQuotaUpMb.PlaceholderText = "0 = aus"
            Me.Controls.Add(_txtQuotaUpMb)
            y += 32

            AddLabel("Aktiv von:", lblX, y + 3)
            _txtSchedFrom.Location = New Point(inputX, y)
            _txtSchedFrom.Size = New Size(70, 23)
            _txtSchedFrom.PlaceholderText = "HH:mm"
            Me.Controls.Add(_txtSchedFrom)
            AddLabel("bis:", lblX + 250, y + 3)
            _txtSchedTo.Location = New Point(lblX + 300, y)
            _txtSchedTo.Size = New Size(70, 23)
            _txtSchedTo.PlaceholderText = "HH:mm"
            Me.Controls.Add(_txtSchedTo)
            AddLabel("(leer = immer aktiv)", inputX + 250, y + 3)
            y += 34

            _chkEnabled.Text = "Regel aktiv (Auto-Apply beruecksichtigt sie)"
            _chkEnabled.Location = New Point(lblX, y)
            _chkEnabled.Checked = True
            Me.Controls.Add(_chkEnabled)
            y += 32

            _lblError.AutoSize = True
            _lblError.ForeColor = Color.Firebrick
            _lblError.Location = New Point(lblX, y)
            _lblError.Text = ""
            Me.Controls.Add(_lblError)
            y += 32

            Dim btnOk As New Button()
            btnOk.Text = "OK"
            btnOk.Location = New Point(340, y)
            btnOk.Size = New Size(90, 28)
            AddHandler btnOk.Click, AddressOf BtnOkClick
            Me.Controls.Add(btnOk)

            Dim btnCancel As New Button()
            btnCancel.Text = "Abbrechen"
            btnCancel.Location = New Point(440, y)
            btnCancel.Size = New Size(90, 28)
            btnCancel.DialogResult = DialogResult.Cancel
            Me.Controls.Add(btnCancel)

            Me.AcceptButton = btnOk
            Me.CancelButton = btnCancel
        End Sub

        Private Sub AddLabel(text As String, x As Integer, y As Integer)
            Dim l As New Label()
            l.Text = text
            l.Location = New Point(x, y)
            l.AutoSize = True
            Me.Controls.Add(l)
        End Sub

        Private Sub LoadState(existing As Core.BandwidthRule, presetPath As String, presetName As String)
            If existing IsNot Nothing Then
                _txtName.Text = existing.ProcessName
                _txtPath.Text = existing.ExePath
                _txtSha.Text = existing.ExeSha256
                _txtDownMb.Text = If(existing.DownBps > 0, (existing.DownBps / 1.0E+6).ToString("0.######"), "")
                _txtUpMb.Text = If(existing.UpBps > 0, (existing.UpBps / 1.0E+6).ToString("0.######"), "")
                _chkBlock.Checked = existing.Block
                _txtQuotaDownMb.Text = If(existing.QuotaDownMB > 0, existing.QuotaDownMB.ToString("0.######"), "0")
                _txtQuotaUpMb.Text = If(existing.QuotaUpMB > 0, existing.QuotaUpMB.ToString("0.######"), "0")
                _txtSchedFrom.Text = existing.SchedFrom
                _txtSchedTo.Text = existing.SchedTo
                _chkEnabled.Checked = existing.Enabled
            Else
                _txtName.Text = presetName
                _txtPath.Text = presetPath
                If presetPath <> "" Then
                    _txtSha.Text = Core.ProcessScanner.Sha256OfFile(presetPath)
                    If _txtName.Text = "" Then _txtName.Text = Path.GetFileNameWithoutExtension(presetPath)
                End If
            End If
            _cmbDscp.SelectedIndex = If(existing IsNot Nothing, Math.Min(63, Math.Max(0, existing.Dscp)), 0)
        End Sub

        Private Sub BtnBrowseClick(sender As Object, e As EventArgs)
            Using dlg As New OpenFileDialog()
                dlg.Filter = "Ausfuehbare Dateien (*.exe)|*.exe|Alle Dateien (*.*)|*.*"
                dlg.Title = "Programm waehlen (z. B. Launcher.exe)"
                If dlg.ShowDialog(Me) = DialogResult.OK Then
                    _txtPath.Text = dlg.FileName
                    _txtName.Text = Path.GetFileNameWithoutExtension(dlg.FileName)
                    _txtSha.Text = Core.ProcessScanner.Sha256OfFile(dlg.FileName)
                End If
            End Using
        End Sub

        Private Sub BtnOkClick(sender As Object, e As EventArgs)
            Dim downBps As Long = ParseBps(_txtDownMb.Text, _txtDownKbit.Text)
            Dim upBps As Long = ParseBps(_txtUpMb.Text, _txtUpKbit.Text)
            If downBps <= 0 AndAlso upBps <= 0 AndAlso Not _chkBlock.Checked Then
                _lblError.Text = "Mindestens ein Limit (Download oder Upload) muss > 0 sein - oder die Anwendung blockieren."
                Return
            End If
            If Not File.Exists(_txtPath.Text) Then
                _lblError.Text = "Exe-Pfad existiert nicht."
                Return
            End If

            Dim quotaDownMb As Double = ParseNonNegativeMb(_txtQuotaDownMb.Text)
            Dim quotaUpMb As Double = ParseNonNegativeMb(_txtQuotaUpMb.Text)
            Dim schedFrom As String = _txtSchedFrom.Text.Trim()
            Dim schedTo As String = _txtSchedTo.Text.Trim()
            If (schedFrom = "") <> (schedTo = "") Then
                _lblError.Text = "Zeitplan: 'von' und 'bis' muessen beide gesetzt oder beide leer sein (HH:mm)."
                Return
            End If
            If schedFrom <> "" AndAlso Not IsValidHhMm(schedFrom) Then
                _lblError.Text = $"Zeitplan 'von': '{schedFrom}' ist kein gueltiges HH:mm."
                Return
            End If
            If schedTo <> "" AndAlso Not IsValidHhMm(schedTo) Then
                _lblError.Text = $"Zeitplan 'bis': '{schedTo}' ist kein gueltiges HH:mm."
                Return
            End If

            _rule.ProcessName = _txtName.Text
            _rule.ExePath = _txtPath.Text
            _rule.ExeSha256 = _txtSha.Text
            _rule.DownBps = downBps
            _rule.UpBps = upBps
            _rule.Dscp = Integer.Parse(CStr(If(_cmbDscp.SelectedItem, "0")))
            _rule.Block = _chkBlock.Checked
            _rule.QuotaDownMB = quotaDownMb
            _rule.QuotaUpMB = quotaUpMb
            _rule.SchedFrom = schedFrom
            _rule.SchedTo = schedTo
            _rule.Enabled = _chkEnabled.Checked
            _rule.StatusText = "Geaendert - noch nicht angewendet"
            Result = _rule
            Me.DialogResult = DialogResult.OK
        End Sub

        Private Shared Function ParseNonNegativeMb(text As String) As Double
            Dim v As Double
            If Double.TryParse(text, Globalization.NumberStyles.Float, Globalization.CultureInfo.InvariantCulture, v) AndAlso v > 0 Then
                Return v
            End If
            Return 0.0
        End Function

        Private Shared Function IsValidHhMm(text As String) As Boolean
            If text.Length <> 5 OrElse text(2) <> ":"c Then Return False
            Dim h As Integer, m As Integer
            If Not Integer.TryParse(text.Substring(0, 2), h) Then Return False
            If Not Integer.TryParse(text.Substring(3, 2), m) Then Return False
            Return h <= 23 AndAlso m <= 59
        End Function

        ''' <summary>MB/s hat Vorrang; sonst kbit/s (1 kbit/s = 1000 bit/s = 125 B/s).</summary>
        Private Shared Function ParseBps(mbText As String, kbitText As String) As Long
            Dim mb As Double
            If Double.TryParse(mbText, Globalization.NumberStyles.Float, Globalization.CultureInfo.InvariantCulture, mb) Then
                Return CLng(Math.Round(mb * 1.0E+6))
            End If
            Dim kbit As Double
            If Double.TryParse(kbitText, Globalization.NumberStyles.Float, Globalization.CultureInfo.InvariantCulture, kbit) Then
                Return CLng(Math.Round(kbit * 125.0))
            End If
            Return 0
        End Function
    End Class
End Namespace