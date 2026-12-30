Imports System.IO

Namespace LimitTheNet.Core
    ''' <summary>Pfaden und Verzeichnisse. Alles lokal neben der EXE (kein %TEMP%-Chaos).</summary>
    Friend NotInheritable Class AppInfo
        Private Sub New()
        End Sub

        Public Shared ReadOnly AppDir As String = AppContext.BaseDirectory
        Public Shared ReadOnly LogDir As String = Path.Combine(AppDir, "Logs")
        Public Shared ReadOnly DataDir As String = Path.Combine(AppDir, "data")
        Public Shared ReadOnly ProfilesDir As String = Path.Combine(DataDir, "profiles")

        Public Shared Sub EnsureDirs()
            Directory.CreateDirectory(LogDir)
            Directory.CreateDirectory(ProfilesDir)
        End Sub

        Public Shared Function FmtBytesPerSec(bps As Double) As String
            If bps >= 1.0E+6 Then
                Return (bps / 1.0E+6).ToString("0.00") & " MB/s"
            End If
            If bps >= 1.0E+3 Then
                Return (bps / 1.0E+3).ToString("0.0") & " kB/s"
            End If
            Return bps.ToString("0") & " B/s"
        End Function
    End Class
End Namespace