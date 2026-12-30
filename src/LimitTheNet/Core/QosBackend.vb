Imports Microsoft.Win32
Imports System.Text.Json

Namespace LimitTheNet.Core
    ''' <summary>
    ' Primary-Backend: Windows-QoS-Richtlinien (Policy-based QoS) ueber die Registry.
    ' Pfad: HKLM\SOFTWARE\Policies\Microsoft\Windows\Policies\QoS\{GUID}
    ' Pro Regel: DisplayName, ApplicationName (Exe-Pfad), Output/IncomingDSCPValue.
    '
    ' EHRliche Grenze: Windows-QoS-Richtlinien setzen DSCP-Markierungen und lassen
    ' QoS-faehige Netzwerke/Router throttlen; ein harter MB/s-Cap ohne Treiber ist
    ' mit reinen Windows-Mitteln nicht moeglich. Dafuer steht das IShapingBackend-
    ' Interface fuer ein natives WFP-Backend (siehe NamedPipeBackend) zur Verfuegung.
    ' </summary>
    Friend Class QosBackend
        Implements IShapingBackend

        Public Const QosKeyPath As String = "SOFTWARE\Policies\Microsoft\Windows\Policies\QoS"
        Private Const Prefix As String = "LimitTheNet:"

        Public ReadOnly Property BackendName As String Implements IShapingBackend.BackendName
            Get
                Return "QoS-Registry"
            End Get
        End Property

        Public Function Apply(rule As BandwidthRule) As BackendResult Implements IShapingBackend.Apply
            Try
                Dim id As String = "{" & Guid.NewGuid().ToString().ToUpperInvariant() & "}"
                Using root As RegistryKey = Registry.LocalMachine.CreateSubKey(QosKeyPath)
                    Using k As RegistryKey = root.CreateSubKey(id)
                        WriteValues(k, rule)
                    End Using
                End Using
                Return New BackendResult With {.Ok = True, .BackendId = id, .Message = "QoS-Richtlinie erstellt " & id}
            Catch ex As Exception
                Return Fail(ex)
            End Try
        End Function

        Public Function Update(rule As BandwidthRule, backendId As String) As BackendResult Implements IShapingBackend.Update
            Try
                If Not IsValidId(backendId) Then Return New BackendResult With {.Message = "Ungueltige BackendId"}
                Using root As RegistryKey = Registry.LocalMachine.CreateSubKey(QosKeyPath)
                    root.DeleteSubKeyTree(backendId, False)
                    Using k As RegistryKey = root.CreateSubKey(backendId)
                        WriteValues(k, rule)
                    End Using
                End Using
                Return New BackendResult With {.Ok = True, .BackendId = backendId, .Message = "QoS-Richtlinie aktualisiert " & backendId}
            Catch ex As Exception
                Return Fail(ex)
            End Try
        End Function

        Public Function Remove(backendId As String) As BackendResult Implements IShapingBackend.Remove
            Try
                If Not IsValidId(backendId) Then Return New BackendResult With {.Message = "Ungueltige BackendId"}
                Using root As RegistryKey = Registry.LocalMachine.OpenSubKey(QosKeyPath, True)
                    If root Is Nothing Then Return New BackendResult With {.Ok = True, .Message = "Kein QoS-Schluessel vorhanden"}
                    root.DeleteSubKeyTree(backendId, False)
                End Using
                Return New BackendResult With {.Ok = True, .Message = "QoS-Richtlinie entfernt " & backendId}
            Catch ex As Exception
                Return Fail(ex)
            End Try
        End Function

        ''' <summary>Alle von LimitTheNet erzeugten Richtlinien entfernen (Deaktivieren/Undo).</summary>
        Public Function RemoveAllLimitTheNet() As Integer
            Dim count As Integer = 0
            Using root As RegistryKey = Registry.LocalMachine.OpenSubKey(QosKeyPath, True)
                If root Is Nothing Then Return 0
                For Each name As String In root.GetSubKeyNames()
                    Using k As RegistryKey = root.OpenSubKey(name)
                        If k Is Nothing Then Continue For
                        Dim display As String = TryCast(k.GetValue("DisplayName"), String)
                        If display IsNot Nothing AndAlso display.StartsWith(Prefix, StringComparison.OrdinalIgnoreCase) Then
                            root.DeleteSubKeyTree(name, False)
                            count += 1
                        End If
                    End Using
                Next
            End Using
            Return count
        End Function

        Private Shared Sub WriteValues(k As RegistryKey, rule As BandwidthRule)
            k.SetValue("DisplayName", Prefix & " " & rule.ProcessName)
            k.SetValue("ApplicationName", rule.ExePath)
            k.SetValue("OutputDSCPValue", CInt(rule.Dscp))
            k.SetValue("IncomingDSCPValue", CInt(rule.Dscp))
        End Sub

        Private Shared Function IsValidId(id As String) As Boolean
            Return id IsNot Nothing AndAlso id.Length = 38 AndAlso id.StartsWith("{") AndAlso id.EndsWith("}")
        End Function

        Private Shared Function Fail(ex As Exception) As BackendResult
            AuditLog.Write("service.error", New With {.backend = "qos", .error = ex.Message})
            Return New BackendResult With {.Message = ex.Message}
        End Function

        ' ---- Snapshot (Backup/Restore fuer Undo) ----

        Public Class RegValueDto
            Public Property Kind As String = "String" ' String | DWord | QWord | ExpandString | MultiString | Binary
            Public Property Text As String = ""
            Public Property Dword As Integer
            Public Property Qword As Long
            Public Property B64 As String = ""
        End Class

        Public Class RegKeyDto
            Public Property SubKeys As New Dictionary(Of String, RegKeyDto)()
            Public Property Values As New Dictionary(Of String, RegValueDto)()
        End Class

        ''' <summary>Vollstaendigen Snapshot des QoS-Zweigs lesen (Backup vor der ersten Aenderung).</summary>
        Public Shared Function ReadSnapshot() As RegKeyDto
            Dim root As New RegKeyDto()
            Using lm As RegistryKey = Registry.LocalMachine.OpenSubKey(QosKeyPath, False)
                If lm Is Nothing Then Return root
                ReadInto(lm, root)
            End Using
            Return root
        End Function

        Private Shared Sub ReadInto(src As RegistryKey, dto As RegKeyDto)
            For Each name As String In src.GetSubKeyNames()
                Dim child As New RegKeyDto()
                dto.SubKeys(name) = child
                Using k As RegistryKey = src.OpenSubKey(name)
                    If k Is Nothing Then Continue For
                    For Each v As String In k.GetValueNames()
                        Dim val As Object = k.GetValue(v)
                        Dim kind As RegistryValueKind = k.GetValueKind(v)
                        dto.Values(v) = ToDto(val, kind)
                    Next
                    ReadInto(k, child)
                End Using
            Next
        End Sub

        Private Shared Function ToDto(val As Object, kind As RegistryValueKind) As RegValueDto
            Dim d As New RegValueDto()
            Select Case kind
                Case RegistryValueKind.String, RegistryValueKind.ExpandString
                    d.Kind = If(kind = RegistryValueKind.String, "String", "ExpandString")
                    d.Text = TryCast(val, String)
                Case RegistryValueKind.DWord
                    d.Kind = "DWord"
                    d.Dword = If(val Is Nothing, 0, CInt(val))
                Case RegistryValueKind.QWord
                    d.Kind = "QWord"
                    d.Qword = If(val Is Nothing, 0L, CLng(val))
                Case RegistryValueKind.MultiString
                    d.Kind = "MultiString"
                    d.Text = String.Join(ControlChars.NullChar, If(TryCast(val, String()), Array.Empty(Of String)()))
                Case RegistryValueKind.Binary
                    d.Kind = "Binary"
                    d.B64 = Convert.ToBase64String(If(TryCast(val, Byte()), Array.Empty(Of Byte)()))
                Case Else
                    d.Kind = "String"
                    d.Text = If(val?.ToString(), "")
            End Select
            Return d
        End Function

        ''' <summary>Snapshot zurueckspielen: kompletten Zweig leeren und aus dem JSON neu aufbauen.</summary>
        Public Shared Sub RestoreSnapshot(dto As RegKeyDto)
            Using root As RegistryKey = Registry.LocalMachine.CreateSubKey(QosKeyPath)
                For Each name As String In root.GetSubKeyNames()
                    root.DeleteSubKeyTree(name, False)
                Next
                WriteTree(root, dto)
            End Using
        End Sub

        Private Shared Sub WriteTree(dst As RegistryKey, dto As RegKeyDto)
            For Each kvp As KeyValuePair(Of String, RegValueDto) In dto.Values
                WriteValue(dst, kvp.Key, kvp.Value)
            Next
            For Each kvp As KeyValuePair(Of String, RegKeyDto) In dto.SubKeys
                Using child As RegistryKey = dst.CreateSubKey(kvp.Key)
                    WriteTree(child, kvp.Value)
                End Using
            Next
        End Sub

        Private Shared Sub WriteValue(k As RegistryKey, name As String, d As RegValueDto)
            Select Case d.Kind
                Case "DWord"
                    k.SetValue(name, d.Dword, RegistryValueKind.DWord)
                Case "QWord"
                    k.SetValue(name, d.Qword, RegistryValueKind.QWord)
                Case "ExpandString"
                    k.SetValue(name, d.Text, RegistryValueKind.ExpandString)
                Case "MultiString"
                    k.SetValue(name, If(d.Text = "", Array.Empty(Of String)(), d.Text.Split(ControlChars.NullChar)), RegistryValueKind.MultiString)
                Case "Binary"
                    k.SetValue(name, Convert.FromBase64String(If(d.B64, "")), RegistryValueKind.Binary)
                Case Else
                    k.SetValue(name, d.Text, RegistryValueKind.String)
            End Select
        End Sub

        Public Shared Function SnapshotToJson(dto As RegKeyDto) As String
            Return JsonSerializer.Serialize(dto, New JsonSerializerOptions With {.WriteIndented = True})
        End Function

        Public Shared Function SnapshotFromJson(json As String) As RegKeyDto
            Return JsonSerializer.Deserialize(Of RegKeyDto)(json)
        End Function
    End Class
End Namespace