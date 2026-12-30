Imports System.Diagnostics
Imports System.IO

Namespace LimitTheNet.Core
    Public Structure ProcInfo
        Public Name As String
        Public Pid As Integer
        Public Path As String
    End Structure

    Friend NotInheritable Class ProcessScanner
        Private Sub New()
        End Sub

        Public Shared Function Scan() As List(Of ProcInfo)
            Dim list As New List(Of ProcInfo)()
            For Each p As Process In Process.GetProcesses()
                Dim path As String = ""
                Try
                    path = p.MainModule.FileName
                Catch
                    ' Geschuetzte/Systemprozesse: ohne Pfad listen.
                End Try
                list.Add(New ProcInfo With {.Name = p.ProcessName, .Pid = p.Id, .Path = path})
            Next
            list.Sort(Function(a, b) String.Compare(a.Name, b.Name, StringComparison.OrdinalIgnoreCase))
            Return list
        End Function

        ''' <summary>SHA-256 (hex) einer Datei. Leer bei Fehler/nicht vorhandener Datei.</summary>
        Public Shared Function Sha256OfFile(path As String) As String
            Try
                If Not File.Exists(path) Then Return ""
                Using fs As FileStream = File.OpenRead(path)
                    Using sha As Security.Cryptography.SHA256 = Security.Cryptography.SHA256.Create()
                        Dim hash As Byte() = sha.ComputeHash(fs)
                        Return Convert.ToHexString(hash)
                    End Using
                End Using
            Catch
                Return ""
            End Try
        End Function
    End Class
End Namespace