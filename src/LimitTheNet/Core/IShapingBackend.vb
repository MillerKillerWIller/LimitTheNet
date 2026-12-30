Namespace LimitTheNet.Core
    ''' <summary>
    ' Schnittstelle fuer Bandbreiten-Backends. Klare Trennung UI <-> Regel-Engine <-> Backend.
    ' Primary: QosRegistryBackend (Windows-QoS-Richtlinien via Registry, ohne zusaetzliche Treiber).
    ' Optional: NamedPipeBackend fuer ein externes natives C++/WFP-Shaping-Team
    '           (echtes PID-Shaping, falls Windows-QoS bei Launchern/CDNs nicht greift).
    ' </summary>
    Public Interface IShapingBackend
        ReadOnly Property BackendName As String

        ''' <summary>Regel aktiv im Backend anlegen. BackendId = Referenz fuer Update/Undo.</summary>
        Function Apply(rule As BandwidthRule) As BackendResult

        ''' <summary>Bestehende Regel im Backend aktualisieren (identische BackendId).</summary>
        Function Update(rule As BandwidthRule, backendId As String) As BackendResult

        ''' <summary>Regel aus dem Backend entfernen (Undo-Baustein).</summary>
        Function Remove(backendId As String) As BackendResult
    End Interface
End Namespace