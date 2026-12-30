Imports System.Diagnostics
Imports System.Security.Principal

Namespace LimitTheNet.Core
    Friend NotInheritable Class AdminCheck
        Private Sub New()
        End Sub

        Public Shared Function IsElevated() As Boolean
            Using id As WindowsIdentity = WindowsIdentity.GetCurrent()
                Dim principal As New WindowsPrincipal(id)
                Return principal.IsInRole(WindowsBuiltInRole.Administrator)
            End Using
        End Function

        ''' <summary>Startet die eigene EXE mit UAC-Erhoezung. Gibt False zurueck, wenn abgebrochen.</summary>
        Public Shared Function RelaunchElevated() As Boolean
            Try
                Dim exe As String = Process.GetCurrentProcess().MainModule.FileName
                Process.Start(New ProcessStartInfo With {
                    .FileName = exe,
                    .UseShellExecute = True,
                    .Verb = "runas"})
                Return True
            Catch ex As Exception
                AuditLog.Write("service.error", New With {.op = "relaunch_elevated", .error = ex.Message})
                Return False
            End Try
        End Function
    End Class
End Namespace