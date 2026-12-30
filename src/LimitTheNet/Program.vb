Imports System.Diagnostics
Imports System.Threading
Imports System.Windows.Forms

Namespace LimitTheNet
    Friend NotInheritable Class Program
        Private Sub New()
        End Sub

        <STAThread()>
        Shared Sub Main()
            Application.SetHighDpiMode(HighDpiMode.PerMonitorV2)
            Application.EnableVisualStyles()
            Application.SetCompatibleTextRenderingDefault(False)

            Using mutex As New Mutex(True, "Local\LimitTheNet.SingleInstance")
                If Not mutex.WaitOne(TimeSpan.Zero, True) Then
                    MessageBox.Show("LimitTheNet laeuft bereits (doppelte Instanz blockiert).",
                        "LimitTheNet", MessageBoxButtons.OK, MessageBoxIcon.Information)
                    Return
                End If

                Core.AppInfo.EnsureDirs()

                ' Kein stiller Fehlstart: Admin-Fehlt wird deutlich kommuniziert.
                If Not Core.AdminCheck.IsElevated() Then
                    Dim r As DialogResult = MessageBox.Show(
                        "LimitTheNet wurde OHNE Administratorrechte gestartet." & vbCrLf & vbCrLf &
                        "Anwenden/Entfernen von QoS-Richtlinien schreibt nach HKLM und erfordert Adminrechte." & vbCrLf &
                        "Ohne Erhoehung ist die App nur inspektierbar (Profile, Prozesse, Telemetrie)." & vbCrLf & vbCrLf &
                        "Jetzt als Administrator neu starten? (UAC-Prompt)",
                        "Adminrechte erforderlich", MessageBoxButtons.YesNo, MessageBoxIcon.Warning)
                    If r = DialogResult.Yes Then Core.AdminCheck.RelaunchElevated()
                End If

                Core.AuditLog.Write("app.start", New With {
                    .pid = Process.GetCurrentProcess().Id,
                    .elevated = Core.AdminCheck.IsElevated(),
                    .version = "1.0.0"})

                AddHandler Application.ThreadException,
                    Sub(s, e) Core.AuditLog.Write("service.error", New With {.op = "ui_thread", .error = e.Exception.Message})
                AddHandler AppDomain.CurrentDomain.UnhandledException,
                    Sub(s, e) Core.AuditLog.Write("service.error", New With {.op = "unhandled", .error = e.ExceptionObject?.ToString()})

                Application.Run(New MainForm())
            End Using
        End Sub
    End Class
End Namespace