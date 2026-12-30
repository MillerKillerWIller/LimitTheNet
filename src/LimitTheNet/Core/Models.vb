Imports System.Collections.Generic
Imports System.Text.Json.Serialization

Namespace LimitTheNet.Core
    ''' <summary>Eine Bandbreitenregel fuer ein Programm (Pfad-basiert, optional an PID gebunden).</summary>
    Public Class BandwidthRule
        Public Property Id As Guid = Guid.NewGuid()
        Public Property ProcessName As String = ""
        Public Property ExePath As String = ""
        Public Property ExeSha256 As String = ""
        ''' <summary>Download-Limit in Byte/s (freieingebaut aus MB/s oder kbit/s).</summary>
        Public Property DownBps As Long
        ''' <summary>Upload-Limit in Byte/s.</summary>
        Public Property UpBps As Long
        ''' <summary>DSCP-Markierung fuer die QoS-Richtlinie (0..63, 0 = Best Effort).</summary>
        Public Property Dscp As Integer
        ''' <summary>Kill-Switch: alle Verbindungen der Anwendung blockieren (nur Pipe-Shaper-Backend).</summary>
        Public Property Block As Boolean
        ''' <summary>Tages-Quota Download in MB (0 = deaktiviert).</summary>
        Public Property QuotaDownMB As Double
        ''' <summary>Tages-Quota Upload in MB (0 = deaktiviert).</summary>
        Public Property QuotaUpMB As Double
        ''' <summary>Zeitplan: Limit nur aktiv ab "HH:mm" (leer = immer aktiv; nur Pipe-Shaper).</summary>
        Public Property SchedFrom As String = ""
        ''' <summary>Zeitplan: Limit nur aktiv bis "HH:mm" (leer = immer aktiv).</summary>
        Public Property SchedTo As String = ""
        Public Property Enabled As Boolean = True
        Public Property Applied As Boolean
        ''' <summary>Backend-Identitaet (QoS-Registry GUID oder Pipe-Antwort-ID).</summary>
        Public Property BackendId As String = ""
        Public Property LastAppliedUtc As String = ""

        <JsonIgnore()>
        Public Property StatusText As String = "Nicht angewendet"
    End Class

    ''' <summary>Profil: Rule-Set + Verhalten beim Start/Beenden. Wird als JSON gespeichert.</summary>
    Public Class RuleProfile
        Public Property Name As String = "Standard"
        Public Property AutoApply As Boolean
        Public Property ResetOnExit As Boolean
        Public Property Rules As List(Of BandwidthRule) = New List(Of BandwidthRule)()
    End Class

    ''' <summary>Ergebnis eines Backend-Aufrufs.</summary>
    Public Class BackendResult
        Public Property Ok As Boolean
        Public Property BackendId As String = ""
        Public Property Message As String = ""
    End Class
End Namespace