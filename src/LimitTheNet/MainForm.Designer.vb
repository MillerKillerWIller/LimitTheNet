Imports System.Drawing
Imports System.Windows.Forms

Namespace LimitTheNet
    Partial Class MainForm
        Private Sub InitializeComponent()
            Me.components = New System.ComponentModel.Container()

            Me.tlpMain = New TableLayoutPanel()
            Me.pnlProfile = New Panel()
            Me.lblProfile = New Label()
            Me.txtProfileName = New TextBox()
            Me.cmbProfiles = New ComboBox()
            Me.btnProfileNew = New Button()
            Me.btnProfileSave = New Button()
            Me.btnProfileDelete = New Button()
            Me.chkAutoApply = New CheckBox()
            Me.chkResetOnExit = New CheckBox()

            Me.pnlGlobal = New Panel()
            Me.lblGlobal = New Label()
            Me.txtGlobalDownMB = New TextBox()
            Me.txtGlobalUpMB = New TextBox()
            Me.btnGlobalApply = New Button()
            Me.btnGlobalClear = New Button()
            Me.btnPauseGames = New Button()

            Me.grpProcesses = New GroupBox()
            Me.lvProcesses = New ListView()
            Me.colProcName = New ColumnHeader()
            Me.colProcPid = New ColumnHeader()
            Me.colProcDown = New ColumnHeader()
            Me.colProcUp = New ColumnHeader()
            Me.colProcPath = New ColumnHeader()
            Me.pnlProcButtons = New Panel()
            Me.btnRefreshProc = New Button()
            Me.btnAddFromProc = New Button()
            Me.btnPickExe = New Button()

            Me.grpRules = New GroupBox()
            Me.lvRules = New ListView()
            Me.colRuleName = New ColumnHeader()
            Me.colRulePath = New ColumnHeader()
            Me.colRuleDown = New ColumnHeader()
            Me.colRuleUp = New ColumnHeader()
            Me.colRuleDscp = New ColumnHeader()
            Me.colRuleStatus = New ColumnHeader()
            Me.pnlRuleButtons = New Panel()
            Me.btnRuleEdit = New Button()
            Me.btnRuleRemove = New Button()
            Me.btnApply = New Button()
            Me.btnUndoAll = New Button()
            Me.lblBackend = New Label()
            Me.cmbBackend = New ComboBox()
            Me.lblSnapshot = New Label()

            Me.statusStrip = New StatusStrip()
            Me.lblAdmin = New ToolStripStatusLabel()
            Me.lblBackendStatus = New ToolStripStatusLabel()
            Me.lblRates = New ToolStripStatusLabel()

            Me.tProcess = New System.Windows.Forms.Timer(Me.components)
            Me.tRate = New System.Windows.Forms.Timer(Me.components)
            Me.tStats = New System.Windows.Forms.Timer(Me.components)

            ' tlpMain
            Me.tlpMain.Dock = DockStyle.Fill
            Me.tlpMain.ColumnCount = 1
            Me.tlpMain.ColumnStyles.Add(New ColumnStyle(SizeType.Percent, 100.0F))
            Me.tlpMain.RowCount = 5
            Me.tlpMain.RowStyles.Add(New RowStyle(SizeType.Absolute, 44.0F))
            Me.tlpMain.RowStyles.Add(New RowStyle(SizeType.Percent, 40.0F))
            Me.tlpMain.RowStyles.Add(New RowStyle(SizeType.Percent, 54.0F))
            Me.tlpMain.RowStyles.Add(New RowStyle(SizeType.Absolute, 40.0F))
            Me.tlpMain.RowStyles.Add(New RowStyle(SizeType.Absolute, 26.0F))
            Me.tlpMain.Controls.Add(Me.pnlProfile, 0, 0)
            Me.tlpMain.Controls.Add(Me.grpProcesses, 0, 1)
            Me.tlpMain.Controls.Add(Me.grpRules, 0, 2)
            Me.tlpMain.Controls.Add(Me.pnlGlobal, 0, 3)
            Me.tlpMain.Controls.Add(Me.statusStrip, 0, 4)

            ' pnlProfile
            Me.pnlProfile.Dock = DockStyle.Fill
            Me.pnlProfile.Controls.Add(Me.lblProfile)
            Me.pnlProfile.Controls.Add(Me.txtProfileName)
            Me.pnlProfile.Controls.Add(Me.btnProfileNew)
            Me.pnlProfile.Controls.Add(Me.btnProfileSave)
            Me.pnlProfile.Controls.Add(Me.btnProfileDelete)
            Me.pnlProfile.Controls.Add(Me.cmbProfiles)
            Me.pnlProfile.Controls.Add(Me.chkAutoApply)
            Me.pnlProfile.Controls.Add(Me.chkResetOnExit)

            Me.lblProfile.Text = "Profil:"
            Me.lblProfile.AutoSize = True
            Me.lblProfile.Location = New Point(8, 12)
            Me.txtProfileName.Location = New Point(56, 9)
            Me.txtProfileName.Size = New Size(140, 23)
            Me.btnProfileNew.Text = "Neu"
            Me.btnProfileNew.Location = New Point(204, 8)
            Me.btnProfileNew.Size = New Size(50, 25)
            Me.btnProfileSave.Text = "Speichern"
            Me.btnProfileSave.Location = New Point(258, 8)
            Me.btnProfileSave.Size = New Size(80, 25)
            Me.btnProfileDelete.Text = "Löschen"
            Me.btnProfileDelete.Location = New Point(342, 8)
            Me.btnProfileDelete.Size = New Size(70, 25)
            Me.cmbProfiles.Location = New Point(420, 9)
            Me.cmbProfiles.Size = New Size(160, 23)
            Me.cmbProfiles.DropDownStyle = ComboBoxStyle.DropDownList
            Me.chkAutoApply.Text = "Auto-Apply beim Start"
            Me.chkAutoApply.AutoSize = True
            Me.chkAutoApply.Location = New Point(596, 12)
            Me.chkResetOnExit.Text = "Limits beim Beenden zurücksetzen"
            Me.chkResetOnExit.AutoSize = True
            Me.chkResetOnExit.Location = New Point(760, 12)

            ' grpProcesses
            Me.grpProcesses.Dock = DockStyle.Fill
            Me.grpProcesses.Text = "Laufende Prozesse & Pfad-Auswahl"
            Me.grpProcesses.Controls.Add(Me.lvProcesses)
            Me.grpProcesses.Controls.Add(Me.pnlProcButtons)

            Me.lvProcesses.Dock = DockStyle.Fill
            Me.lvProcesses.View = View.Details
            Me.lvProcesses.FullRowSelect = True
            Me.lvProcesses.HideSelection = False
            Me.lvProcesses.MultiSelect = False
            Me.lvProcesses.Columns.Add(Me.colProcName)
            Me.lvProcesses.Columns.Add(Me.colProcPid)
            Me.lvProcesses.Columns.Add(Me.colProcDown)
            Me.lvProcesses.Columns.Add(Me.colProcUp)
            Me.lvProcesses.Columns.Add(Me.colProcPath)
            Me.colProcName.Text = "Name"
            Me.colProcName.Width = 160
            Me.colProcPid.Text = "PID"
            Me.colProcPid.Width = 60
            Me.colProcDown.Text = "DL/s"
            Me.colProcDown.Width = 90
            Me.colProcUp.Text = "UL/s"
            Me.colProcUp.Width = 90
            Me.colProcPath.Text = "Exe-Pfad"
            Me.colProcPath.Width = 480

            Me.pnlProcButtons.Dock = DockStyle.Bottom
            Me.pnlProcButtons.Height = 36
            Me.pnlProcButtons.Controls.Add(Me.btnRefreshProc)
            Me.pnlProcButtons.Controls.Add(Me.btnAddFromProc)
            Me.pnlProcButtons.Controls.Add(Me.btnPickExe)
            Me.btnRefreshProc.Text = "Aktualisieren"
            Me.btnRefreshProc.Location = New Point(8, 6)
            Me.btnRefreshProc.Size = New Size(100, 25)
            Me.btnAddFromProc.Text = "Regel für ausgewählten Prozess…"
            Me.btnAddFromProc.Location = New Point(114, 6)
            Me.btnAddFromProc.Size = New Size(220, 25)
            Me.btnPickExe.Text = ".exe-Datei wählen…"
            Me.btnPickExe.Location = New Point(340, 6)
            Me.btnPickExe.Size = New Size(140, 25)

            ' grpRules
            Me.grpRules.Dock = DockStyle.Fill
            Me.grpRules.Text = "Bandbreitenregeln"
            Me.grpRules.Controls.Add(Me.lvRules)
            Me.grpRules.Controls.Add(Me.pnlRuleButtons)

            Me.lvRules.Dock = DockStyle.Fill
            Me.lvRules.View = View.Details
            Me.lvRules.FullRowSelect = True
            Me.lvRules.HideSelection = False
            Me.lvRules.MultiSelect = False
            Me.lvRules.Columns.Add(Me.colRuleName)
            Me.lvRules.Columns.Add(Me.colRulePath)
            Me.colRuleName.Text = "Prozess"
            Me.colRuleName.Width = 150
            Me.colRulePath.Text = "Pfad"
            Me.colRulePath.Width = 300
            Me.colRuleDown.Text = "Download"
            Me.colRuleDown.Width = 170
            Me.colRuleUp.Text = "Upload"
            Me.colRuleUp.Width = 170
            Me.colRuleDscp.Text = "DSCP"
            Me.colRuleDscp.Width = 50
            Me.colRuleStatus.Text = "Status"
            Me.colRuleStatus.Width = 260

            Me.pnlRuleButtons.Dock = DockStyle.Bottom
            Me.pnlRuleButtons.Height = 38
            Me.pnlRuleButtons.Controls.Add(Me.btnRuleEdit)
            Me.pnlRuleButtons.Controls.Add(Me.btnRuleRemove)
            Me.pnlRuleButtons.Controls.Add(Me.btnApply)
            Me.pnlRuleButtons.Controls.Add(Me.btnUndoAll)
            Me.pnlRuleButtons.Controls.Add(Me.lblBackend)
            Me.pnlRuleButtons.Controls.Add(Me.cmbBackend)
            Me.pnlRuleButtons.Controls.Add(Me.lblSnapshot)
            Me.btnRuleEdit.Text = "Bearbeiten…"
            Me.btnRuleEdit.Location = New Point(8, 6)
            Me.btnRuleEdit.Size = New Size(90, 26)
            Me.btnRuleRemove.Text = "Entfernen"
            Me.btnRuleRemove.Location = New Point(102, 6)
            Me.btnRuleRemove.Size = New Size(85, 26)
            Me.btnApply.Text = "Anwenden"
            Me.btnApply.Location = New Point(191, 6)
            Me.btnApply.Size = New Size(85, 26)
            Me.btnUndoAll.Text = "Undo All (Notfall)"
            Me.btnUndoAll.Location = New Point(280, 6)
            Me.btnUndoAll.Size = New Size(130, 26)
            Me.lblBackend.Text = "Backend:"
            Me.lblBackend.AutoSize = True
            Me.lblBackend.Location = New Point(430, 11)
            Me.cmbBackend.Location = New Point(486, 8)
            Me.cmbBackend.Size = New Size(140, 23)
            Me.cmbBackend.DropDownStyle = ComboBoxStyle.DropDownList
            Me.cmbBackend.Items.AddRange(New Object() {"QoS-Registry", "NamedPipe-Shaper"})
            Me.cmbBackend.SelectedIndex = 0
            Me.lblSnapshot.AutoSize = True
            Me.lblSnapshot.Location = New Point(640, 11)
            Me.lblSnapshot.Text = "Snapshot: -"

            ' pnlGlobal (PC-Gesamtlimit + Pause fuer Spiele)
            Me.pnlGlobal.Dock = DockStyle.Fill
            Me.pnlGlobal.Controls.Add(Me.lblGlobal)
            Me.pnlGlobal.Controls.Add(Me.txtGlobalDownMB)
            Me.pnlGlobal.Controls.Add(Me.txtGlobalUpMB)
            Me.pnlGlobal.Controls.Add(Me.btnGlobalApply)
            Me.pnlGlobal.Controls.Add(Me.btnGlobalClear)
            Me.pnlGlobal.Controls.Add(Me.btnPauseGames)
            Me.lblGlobal.Text = "PC-Gesamtlimit:"
            Me.lblGlobal.AutoSize = True
            Me.lblGlobal.Location = New Point(8, 11)
            Me.lblGlobalDown = New Label()
            Me.lblGlobalDown.Text = "DL MB/s:"
            Me.lblGlobalDown.AutoSize = True
            Me.lblGlobalDown.Location = New Point(120, 11)
            Me.pnlGlobal.Controls.Add(Me.lblGlobalDown)
            Me.txtGlobalDownMB.Location = New Point(185, 8)
            Me.txtGlobalDownMB.Size = New Size(70, 23)
            Me.txtGlobalDownMB.PlaceholderText = "z. B. 50"
            Me.lblGlobalUp = New Label()
            Me.lblGlobalUp.Text = "UL MB/s:"
            Me.lblGlobalUp.AutoSize = True
            Me.lblGlobalUp.Location = New Point(275, 11)
            Me.pnlGlobal.Controls.Add(Me.lblGlobalUp)
            Me.txtGlobalUpMB.Location = New Point(340, 8)
            Me.txtGlobalUpMB.Size = New Size(70, 23)
            Me.txtGlobalUpMB.PlaceholderText = "leer = offen"
            Me.btnGlobalApply.Text = "Gesamtlimit anwenden"
            Me.btnGlobalApply.Location = New Point(430, 6)
            Me.btnGlobalApply.Size = New Size(160, 26)
            Me.btnGlobalClear.Text = "Löschen"
            Me.btnGlobalClear.Location = New Point(596, 6)
            Me.btnGlobalClear.Size = New Size(80, 26)
            Me.btnPauseGames.Text = "Pause für Spiele"
            Me.btnPauseGames.Location = New Point(686, 6)
            Me.btnPauseGames.Size = New Size(140, 26)

            ' statusStrip
            Me.statusStrip.Dock = DockStyle.Fill
            Me.statusStrip.Items.Add(Me.lblAdmin)
            Me.statusStrip.Items.Add(Me.lblBackendStatus)
            Me.statusStrip.Items.Add(Me.lblRates)
            Me.lblAdmin.Text = "Admin: prüfen…"
            Me.lblBackendStatus.Text = "Backend: QoS-Registry"
            Me.lblRates.Text = "Adapter: ↓ – / ↑ –"
            Me.lblRates.Spring = True
            Me.lblRates.TextAlign = ContentAlignment.MiddleRight

            ' Timer
            Me.tProcess.Interval = 5000
            Me.tRate.Interval = 1000
            Me.tStats.Interval = 2000

            ' MainForm
            Me.AutoScaleDimensions = New SizeF(7.0F, 15.0F)
            Me.AutoScaleMode = AutoScaleMode.Font
            Me.ClientSize = New Size(1000, 680)
            Me.Controls.Add(Me.tlpMain)
            Me.MinimumSize = New Size(860, 520)
            Me.Text = "LimitTheNet - pro-Programm-Bandbreitenlimits (QoS)"
        End Sub

        Private components As System.ComponentModel.IContainer
        Private tlpMain As TableLayoutPanel
        Private pnlProfile As Panel
        Private lblProfile As Label
        Private txtProfileName As TextBox
        Private cmbProfiles As ComboBox
        Private btnProfileNew As Button
        Private btnProfileSave As Button
        Private btnProfileDelete As Button
        Private chkAutoApply As CheckBox
        Private chkResetOnExit As CheckBox
        Private pnlGlobal As Panel
        Private lblGlobal As Label
        Private lblGlobalDown As Label
        Private lblGlobalUp As Label
        Private txtGlobalDownMB As TextBox
        Private txtGlobalUpMB As TextBox
        Private btnGlobalApply As Button
        Private btnGlobalClear As Button
        Private btnPauseGames As Button
        Private grpProcesses As GroupBox
        Private lvProcesses As ListView
        Private colProcName As ColumnHeader
        Private colProcPid As ColumnHeader
        Private colProcDown As ColumnHeader
        Private colProcUp As ColumnHeader
        Private colProcPath As ColumnHeader
        Private pnlProcButtons As Panel
        Private btnRefreshProc As Button
        Private btnAddFromProc As Button
        Private btnPickExe As Button
        Private grpRules As GroupBox
        Private lvRules As ListView
        Private colRuleName As ColumnHeader
        Private colRulePath As ColumnHeader
        Private colRuleDown As ColumnHeader
        Private colRuleUp As ColumnHeader
        Private colRuleDscp As ColumnHeader
        Private colRuleStatus As ColumnHeader
        Private pnlRuleButtons As Panel
        Private btnRuleEdit As Button
        Private btnRuleRemove As Button
        Private btnApply As Button
        Private btnUndoAll As Button
        Private lblBackend As Label
        Private cmbBackend As ComboBox
        Private lblSnapshot As Label
        Private statusStrip As StatusStrip
        Private lblAdmin As ToolStripStatusLabel
        Private lblBackendStatus As ToolStripStatusLabel
        Private lblRates As ToolStripStatusLabel
        Private tProcess As System.Windows.Forms.Timer
        Private tRate As System.Windows.Forms.Timer
        Private tStats As System.Windows.Forms.Timer
    End Class
End Namespace