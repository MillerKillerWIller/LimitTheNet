Imports System.Collections.Generic
Imports System.IO
Imports System.Text.Json

Namespace LimitTheNet.Core
    ''' <summary>
    ' JSONL-Audit-Log (analog safety-*.jsonl): eine JSON-Zeile pro Ereignis.
    ' Events: app.start, app.exit, rule.apply, rule.remove, rule.update,
    '         rule.verify_hash, snapshot.create, snapshot.restore, service.error.
    ' </summary>
    Friend NotInheritable Class AuditLog
        Private Sub New()
        End Sub

        Private Shared ReadOnly _lock As New Object()

        Public Shared Sub Write(evt As String, data As Object)
            Try
                Dim logFile As String = Path.Combine(AppInfo.LogDir, $"safety-{DateTime.Now:yyyyMMdd}.jsonl")
                Dim rec As New Dictionary(Of String, Object) From {
                    {"ts", DateTime.UtcNow.ToString("o")},
                    {"event", evt},
                    {"data", data}
                }
                Dim line As String = JsonSerializer.Serialize(rec) & Environment.NewLine
                SyncLock _lock
                    System.IO.File.AppendAllText(logFile, line)
                End SyncLock
            Catch
                ' Audit-Log darf die App nie zum Absturz bringen.
            End Try
        End Sub
    End Class
End Namespace