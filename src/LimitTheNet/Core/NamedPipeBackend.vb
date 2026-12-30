Imports System.IO
Imports System.IO.Pipes
Imports System.Text
Imports System.Text.Json

Namespace LimitTheNet.Core
    ''' <summary>
    ' Optionales Backend fuer echtes PID-Shaping: verbindet sich mit einem lokalen
    ' Dienst (z. B. natives C++/WFP-Callout) ueber die Named Pipe \\.\pipe\LimitTheNet.Shaper.
    '
    ' Protokoll (zeilenbasiertes JSON):
    '   Request : {"action":"apply|remove","rule":{"name":..,"path":..,"downBps":..,"upBps":..,"dscp":..}}
    '   Response: {"ok":true,"backendId":"...","message":"..."}
    '
    ' Faellt das Backend aus, meld LimitTheNet "service.error" im Audit-Log und im
    ' Status der Regel - die App bleibt bedienbar (Fallback auf QoS-Registry).
    ' </summary>
    Friend Class NamedPipeBackend
        Implements IShapingBackend

        Public Const PipeName As String = "LimitTheNet.Shaper"
        Private Const TimeoutMs As Integer = 3000

        Public ReadOnly Property BackendName As String Implements IShapingBackend.BackendName
            Get
                Return "NamedPipe-Shaper"
            End Get
        End Property

        Public Function Apply(rule As BandwidthRule) As BackendResult Implements IShapingBackend.Apply
            Return SendRequest(New Dictionary(Of String, Object) From {
                {"action", "apply"},
                {"rule", RuleDto(rule)}
            })
        End Function

        Public Function Update(rule As BandwidthRule, backendId As String) As BackendResult Implements IShapingBackend.Update
            Return SendRequest(New Dictionary(Of String, Object) From {
                {"action", "update"},
                {"backendId", backendId},
                {"rule", RuleDto(rule)}
            })
        End Function

        Public Function Remove(backendId As String) As BackendResult Implements IShapingBackend.Remove
            Return SendRequest(New Dictionary(Of String, Object) From {
                {"action", "remove"},
                {"backendId", backendId}
            })
        End Function

        Private Shared Function RuleDto(rule As BandwidthRule) As Dictionary(Of String, Object)
            Return New Dictionary(Of String, Object) From {
                {"id", rule.Id.ToString()},
                {"name", rule.ProcessName},
                {"path", rule.ExePath},
                {"sha256", rule.ExeSha256},
                {"downBps", rule.DownBps},
                {"upBps", rule.UpBps},
                {"dscp", rule.Dscp},
                {"block", rule.Block},
                {"quotaDownMB", rule.QuotaDownMB},
                {"quotaUpMB", rule.QuotaUpMB},
                {"schedFrom", rule.SchedFrom},
                {"schedTo", rule.SchedTo}
            }
        End Function

        ' ---------- Erweiterte Befehle (Shaper-Service) ----------

        ''' <summary>Shaping pausieren (alle WinDivert-Filter/Handles schliessen - Anti-Cheat-sicher).</summary>
        Public Function Pause() As BackendResult
            Return SendRequest(New Dictionary(Of String, Object) From {{"action", "pause"}})
        End Function

        ''' <summary>Gepaustes Shaping fortsetzen (Regeln werden erneuert).</summary>
        ''' <remarks>"Resume" ist ein VB-Schluesselwort - Methode daher ResumeShaping.</remarks>
        Public Function ResumeShaping() As BackendResult
            Return SendRequest(New Dictionary(Of String, Object) From {{"action", "resume"}})
        End Function

        ''' <summary>Globales PC-Gesamtlimit (Byte/s je Richtung; 0 = unbegrenzt).</summary>
        Public Function SetGlobal(downBps As Long, upBps As Long) As BackendResult
            Return SendRequest(New Dictionary(Of String, Object) From {
                {"action", "global.set"},
                {"downBps", downBps},
                {"upBps", upBps}
            })
        End Function

        Public Function ClearGlobal() As BackendResult
            Return SendRequest(New Dictionary(Of String, Object) From {{"action", "global.clear"}})
        End Function

        ''' <summary>Tages-Quota zuruecksetzen (ruleId leer = alle Regeln).</summary>
        Public Function QuotaReset(ruleId As String) As BackendResult
            Dim payload As New Dictionary(Of String, Object) From {{"action", "quota.reset"}}
            If ruleId <> "" Then payload("ruleId") = ruleId
            Return SendRequest(payload)
        End Function

        Public Function UndoAll() As BackendResult
            Return SendRequest(New Dictionary(Of String, Object) From {{"action", "undo.all"}})
        End Function

        ''' <summary>Rohantwort des stats-Befehls (leer, wenn Dienst nicht erreichbar).</summary>
        Public Function StatsJson() As String
            Return SendRaw(New Dictionary(Of String, Object) From {{"action", "stats"}})
        End Function

        ''' <summary>
        ' Treiber-Preflight: prueft vor rule.apply DLL/SYS-Vorhandensein, SHA-256-Gate,
        ' Signatur, Treiberbereit-Status und Adminrechte. Rohantwort (JSON) mit Feld
        ' "code" ("" = OK, sonst wd_dll_missing/wd_sys_missing/wd_hash_mismatch_dll/
        ' wd_hash_mismatch_sys/wd_unsigned_driver/wd_driver_not_ready) + Hashes.
        ' </summary>
        Public Function PreflightJson() As String
            Return SendRaw(New Dictionary(Of String, Object) From {{"action", "preflight"}})
        End Function

        ''' <summary>Sendet ein Payload und gibt die Rohergebnis-Zeile zurueck ("" bei Fehler).</summary>
        Private Function SendRaw(payload As Dictionary(Of String, Object)) As String
            Dim json As String = JsonSerializer.Serialize(payload)
            Try
                Using pipe As New NamedPipeClientStream(".", PipeName, PipeDirection.InOut, PipeOptions.Asynchronous)
                    pipe.Connect(TimeoutMs)
                    Using writer As New StreamWriter(pipe)
                        writer.WriteLine(json)
                        writer.Flush()
                    End Using
                    Using reader As New StreamReader(pipe)
                        Dim line As String = reader.ReadLine()
                        Return If(line, "")
                    End Using
                End Using
            Catch ex As Exception
                AuditLog.Write("service.error", New With {.backend = "namedpipe", .pipe = PipeName, .error = ex.Message})
                Return ""
            End Try
        End Function

        Private Function SendRequest(payload As Dictionary(Of String, Object)) As BackendResult
            Dim json As String = JsonSerializer.Serialize(payload)
            Try
                Using pipe As New NamedPipeClientStream(".", PipeName, PipeDirection.InOut, PipeOptions.Asynchronous)
                    pipe.Connect(TimeoutMs)
                    Using writer As New StreamWriter(pipe)
                        writer.WriteLine(json)
                        writer.Flush()
                    End Using
                    Using reader As New StreamReader(pipe)
                        Dim line As String = reader.ReadLine()
                        If line Is Nothing Then Return Fail("Shaper-Dienst hat keine Antwort gesendet.")
                        Using doc As JsonDocument = JsonDocument.Parse(line)
                            Dim root = doc.RootElement
                            Dim ok As Boolean = False
                            Dim okEl As System.Text.Json.JsonElement
                            If root.TryGetProperty("ok", okEl) Then ok = okEl.GetBoolean()
                            Dim id As String = ""
                            Dim idEl As System.Text.Json.JsonElement
                            If root.TryGetProperty("backendId", idEl) Then id = idEl.GetString()
                            Dim msg As String = ""
                            Dim msgEl As System.Text.Json.JsonElement
                            If root.TryGetProperty("message", msgEl) Then msg = msgEl.GetString()
                            Return New BackendResult With {.Ok = ok, .BackendId = id, .Message = msg}
                        End Using
                    End Using
                End Using
            Catch ex As Exception
                Return Fail(ex.Message)
            End Try
        End Function

        Private Shared Function Fail(msg As String) As BackendResult
            AuditLog.Write("service.error", New With {.backend = "namedpipe", .pipe = PipeName, .error = msg})
            Return New BackendResult With {.Message = msg}
        End Function
    End Class
End Namespace