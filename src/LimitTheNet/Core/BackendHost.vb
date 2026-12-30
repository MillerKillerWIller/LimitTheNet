Imports System.Collections.Generic
Imports System.IO
Imports System.Text

Namespace LimitTheNet.Core
    ''' <summary>
    ' Regel-Engine: waehlt das Backend,journalt jede Aenderung (data\journal.jsonl),
    ' legt vor der ersten Aenderung einen QoS-Snapshot als Backup an (data\qos-snapshot.json)
    ' und stellt per UndoAll den Zustand wieder her. Keine verwaisten Regeln nach Crash:
    ' Snapshot + Journal ueberleben den Prozess; "Undo All" bzw. der Start-Assistent
    ' stellt jederzeit wieder her.
    ' </summary>
    Friend Class BackendHost
        Public Property Mode As String = "qos" ' "qos" | "pipe"

        Private ReadOnly _qos As New QosBackend()
        Private ReadOnly _pipe As New NamedPipeBackend()
        Private ReadOnly _snapshotPath As String = Path.Combine(AppInfo.DataDir, "qos-snapshot.json")
        Private ReadOnly _journalPath As String = Path.Combine(AppInfo.DataDir, "journal.jsonl")

        Public Function Backend() As IShapingBackend
            Return If(Mode = "pipe", CType(_pipe, IShapingBackend), CType(_qos, IShapingBackend))
        End Function

        Public Function SnapshotExists() As Boolean
            Return File.Exists(_snapshotPath)
        End Function

        ''' <summary>Backup des kompletten QoS-Zweigs, aber nur wenn noch keines existiert.</summary>
        Public Sub EnsureSnapshot()
            If SnapshotExists() Then Return
            Try
                Dim dto As QosBackend.RegKeyDto = QosBackend.ReadSnapshot()
                File.WriteAllText(_snapshotPath, QosBackend.SnapshotToJson(dto), Encoding.UTF8)
                AuditLog.Write("snapshot.create", New With {.file = _snapshotPath})
            Catch ex As Exception
                AuditLog.Write("service.error", New With {.op = "snapshot.create", .error = ex.Message})
                Throw
            End Try
        End Sub

        ''' <summary>Snapshot einspielen (entfernt ALLE QoS-Regeln und stellt den Backup-Zustand wieder her).</summary>
        Public Sub RestoreSnapshot()
            If Not SnapshotExists() Then Return
            Dim dto As QosBackend.RegKeyDto = QosBackend.SnapshotFromJson(File.ReadAllText(_snapshotPath, Encoding.UTF8))
            QosBackend.RestoreSnapshot(dto)
            AuditLog.Write("snapshot.restore", New With {.file = _snapshotPath})
        End Sub

        Public Sub DeleteSnapshot()
            If SnapshotExists() Then File.Delete(_snapshotPath)
        End Sub

        ''' <summary>SHA-256-Pruefung: stimmt die Datei mit dem im Profil gespeicherten Hash ueberein?</summary>
        Public Shared Function VerifyHash(rule As BandwidthRule) As Boolean
            If rule.ExeSha256 = "" Then Return True ' keine Referenz vorhanden
            If Not File.Exists(rule.ExePath) Then Return False
            Return String.Equals(ProcessScanner.Sha256OfFile(rule.ExePath), rule.ExeSha256, StringComparison.OrdinalIgnoreCase)
        End Function

        Public Function Apply(rule As BandwidthRule) As BackendResult
            EnsureSnapshot()
            Dim result As BackendResult
            If rule.Applied AndAlso rule.BackendId <> "" Then
                result = Backend().Update(rule, rule.BackendId)
            Else
                result = Backend().Apply(rule)
            End If

            If result.Ok Then
                rule.BackendId = result.BackendId
                rule.Applied = True
                rule.LastAppliedUtc = DateTime.UtcNow.ToString("o")
                rule.StatusText = "Aktiv (gedrosselt via " & Backend().BackendName & ")"
                Journal("rule.apply", rule, result)
            Else
                rule.StatusText = "Fehler: " & result.Message
                Journal("service.error", rule, result)
            End If
            Return result
        End Function

        Public Sub Remove(rule As BandwidthRule)
            If rule.Applied AndAlso rule.BackendId <> "" Then
                Dim result As BackendResult = Backend().Remove(rule.BackendId)
                If Not result.Ok Then
                    rule.StatusText = "Fehler beim Entfernen: " & result.Message
                    Journal("service.error", rule, result)
                    Return
                End If
                Journal("rule.remove", rule, result)
            End If
            rule.BackendId = ""
            rule.Applied = False
            rule.StatusText = "Nicht angewendet"
        End Sub

        ' ---------- Erweiterte Pipe-Backend-Funktionen ----------

        Public Function PauseShaping() As BackendResult
            If Mode <> "pipe" Then Return New BackendResult With {.Ok = False, .Message = "Nur im NamedPipe-Shaper-Modus verfuegbar."}
            Return _pipe.Pause()
        End Function

        Public Function ResumeShaping() As BackendResult
            If Mode <> "pipe" Then Return New BackendResult With {.Ok = False, .Message = "Nur im NamedPipe-Shaper-Modus verfuegbar."}
            Return _pipe.ResumeShaping()
        End Function

        Public Function SetGlobalLimit(downBps As Long, upBps As Long) As BackendResult
            If Mode <> "pipe" Then Return New BackendResult With {.Ok = False, .Message = "Nur im NamedPipe-Shaper-Modus verfuegbar."}
            Return _pipe.SetGlobal(downBps, upBps)
        End Function

        Public Function ClearGlobalLimit() As BackendResult
            If Mode <> "pipe" Then Return New BackendResult With {.Ok = False, .Message = "Nur im NamedPipe-Shaper-Modus verfuegbar."}
            Return _pipe.ClearGlobal()
        End Function

        Public Function QuotaReset(ruleId As String) As BackendResult
            If Mode <> "pipe" Then Return New BackendResult With {.Ok = False, .Message = "Nur im NamedPipe-Shaper-Modus verfuegbar."}
            Return _pipe.QuotaReset(ruleId)
        End Function

        ''' <summary>Rohe stats-JSON-Antwort des Shaper-Dienstes ("" wenn nicht pipe/erreichbar).</summary>
        Public Function StatsJson() As String
            If Mode <> "pipe" Then Return ""
            Return _pipe.StatsJson()
        End Function

        ''' <summary>Rohe Preflight-Antwort (DLL/SYS/Hash/Signatur/Treiber/Admin; "" wenn nicht pipe).</summary>
        Public Function PreflightJson() As String
            If Mode <> "pipe" Then Return ""
            Return _pipe.PreflightJson()
        End Function

        ''' <summary>Notfall-Reset: Snapshot wiederherstellen, alle Regeln als "Undo erledigt" markieren.</summary>
        Public Sub UndoAll(rules As List(Of BandwidthRule))
            Dim removedByBackend As Integer = 0
            Try
                ' 1) Alles, was LimitTheNet OWNED, direkt removing (faengt ein, falls Snapshot fehlt).
                removedByBackend = _qos.RemoveAllLimitTheNet()
                ' 1b) Pipe-Shaper: alle Regeln + globales Limit entfernen (keine verwaisten Filter).
                If Mode = "pipe" Then
                    _pipe.UndoAll()
                    _pipe.ClearGlobal()
                End If
                ' 2) Kompletten Backup-Zustand wiederherstellen.
                RestoreSnapshot()
                For Each r As BandwidthRule In rules
                    If r.Applied Then
                        r.StatusText = "Undo erledigt"
                        Journal("rule.remove", r, New BackendResult With {.Ok = True, .Message = "undo-all"})
                    End If
                    r.BackendId = ""
                    r.Applied = False
                Next
            Catch ex As Exception
                AuditLog.Write("service.error", New With {.op = "undo_all", .error = ex.Message})
                Throw
            Finally
                DeleteSnapshot()
            End Try
            AuditLog.Write("rule.undo_all", New With {.removed = removedByBackend, .rules = rules.Count})
        End Sub

        Private Sub Journal(evt As String, rule As BandwidthRule, result As BackendResult)
            Try
                AppInfo.EnsureDirs()
                Dim rec As New Dictionary(Of String, Object) From {
                    {"ts", DateTime.UtcNow.ToString("o")},
                    {"event", evt},
                    {"backend", Backend().BackendName},
                    {"backendId", result.BackendId},
                    {"rule", New With {
                        .id = rule.Id.ToString(),
                        .name = rule.ProcessName,
                        .path = rule.ExePath,
                        .sha256 = rule.ExeSha256,
                        .downBps = rule.DownBps,
                        .upBps = rule.UpBps,
                        .dscp = rule.Dscp,
                        .enabled = rule.Enabled
                    }},
                    {"message", result.Message}
                }
                File.AppendAllText(_journalPath, System.Text.Json.JsonSerializer.Serialize(rec) & Environment.NewLine, Encoding.UTF8)
            Catch
            End Try
        End Sub
    End Class
End Namespace