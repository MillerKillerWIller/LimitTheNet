Imports System.Runtime.InteropServices

Namespace LimitTheNet.Core
    ''' <summary>
    ' Adapter-Telemetrie (Send/Recv Bytes/s) ueber iphlpapi GetIfEntry.
    ' Hinweis: Windows bietet KEIN Per-Prozess-Netzwerk-Objekt ohne Treiber/ETW.
    ' LimitTheNet zeigt daher die Rate der aktiven Adapter (Summe aller "up"-Adapter,
    ' Loopback ausgenommen) plus die TCP-Verbindungszahl pro ueberwachtem Prozess.
    ' </summary>
    Friend NotInheritable Class RateMonitor
        Private Sub New()
        End Sub

        <StructLayout(LayoutKind.Sequential, CharSet:=CharSet.Ansi)>
        Private Structure MIB_IFROW
            <MarshalAs(UnmanagedType.ByValArray, SizeConst:=256)>
            Public wszName() As Byte
            Public dwIndex As UInteger
            Public dwType As UInteger
            Public dwMtu As UInteger
            Public dwSpeed As UInteger
            Public dwPhysAddrLen As UInteger
            <MarshalAs(UnmanagedType.ByValArray, SizeConst:=8)>
            Public bPhysAddr() As Byte
            Public dwAdminStatus As UInteger
            Public dwOperStatus As UInteger
            Public dwLastChange As UInteger
            Public dwInOctets As UInteger
            Public dwInUcastPkts As UInteger
            Public dwInNUcastPkts As UInteger
            Public dwInDiscards As UInteger
            Public dwInErrors As UInteger
            Public dwInUnknownProtos As UInteger
            Public dwOutOctets As UInteger
            Public dwOutUcastPkts As UInteger
            Public dwOutNUcastPkts As UInteger
            Public dwOutDiscards As UInteger
            Public dwOutErrors As UInteger
            Public dwOutQLen As UInteger
            Public dwDescrLen As UInteger
            <MarshalAs(UnmanagedType.ByValArray, SizeConst:=256)>
            Public bDescr() As Byte
        End Structure

        <DllImport("iphlpapi.dll", SetLastError:=True)>
        Private Shared Function GetIfEntry(<Out()> ByRef row As MIB_IFROW) As Integer
        End Function

        Private Structure IfCounters
            Public Rx As ULong
            Public Tx As ULong
        End Structure

        Private Shared _prev As New Dictionary(Of UInteger, IfCounters)()
        Private Shared _lastTime As DateTime = DateTime.MinValue

        ''' <summary>Liefert (Rx B/s, Tx B/s) seit dem letzte Aufruf. Erster Aufruf: (0,0).</summary>
        Public Shared Function Sample() As (Rx As Double, Tx As Double)
            Dim now As DateTime = DateTime.UtcNow
            Dim cur = CollectTotals()
            If _lastTime = DateTime.MinValue Then
                _lastTime = now
                _prev = cur
                Return (0.0, 0.0)
            End If

            Dim dt As Double = (now - _lastTime).TotalSeconds
            _lastTime = now
            If dt <= 0.0 Then Return (0.0, 0.0)

            Dim rx As Double = 0.0
            Dim tx As Double = 0.0
            For Each kvp As KeyValuePair(Of UInteger, IfCounters) In cur
                If Not _prev.ContainsKey(kvp.Key) Then Continue For
                Dim p As IfCounters = _prev(kvp.Key)
                rx += CDec(Delta(p.Rx, kvp.Value.Rx))
                tx += CDec(Delta(p.Tx, kvp.Value.Tx))
            Next
            _prev = cur
            Return (rx / dt, tx / dt)
        End Function

        Private Shared Function CollectTotals() As Dictionary(Of UInteger, IfCounters)
            Dim result As New Dictionary(Of UInteger, IfCounters)()
            For i As Integer = 1 To 255
                Dim row As New MIB_IFROW With {
                    .wszName = New Byte(255) {},
                    .bPhysAddr = New Byte(7) {},
                    .bDescr = New Byte(255) {}}
                If GetIfEntry(row) <> 0 Then Continue For
                If row.dwOperStatus <> 1 Then Continue For ' nur "up"
                If row.dwType = 24 Then Continue For ' Software-Loopback
                result(CUInt(row.dwIndex)) = New IfCounters With {
                    .Rx = row.dwInOctets,
                    .Tx = row.dwOutOctets}
            Next
            Return result
        End Function

        ''' <summary>32-Bit-Counter-Overflow beruecksichtigen (dwInOctets/dwOutOctets sind DWORD).</summary>
        Private Shared Function Delta(prev As ULong, cur As ULong) As ULong
            If cur >= prev Then Return cur - prev
            Return (4294967296UL - prev) + cur
        End Function
    End Class
End Namespace