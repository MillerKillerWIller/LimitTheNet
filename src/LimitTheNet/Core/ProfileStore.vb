Imports System.Collections.Generic
Imports System.IO
Imports System.Text.Json

Namespace LimitTheNet.Core
    ''' <summary>Profile als JSON unter data\profiles\&lt;Name&gt;.json (lokal, nachvollziehbar).</summary>
    Friend NotInheritable Class ProfileStore
        Private Sub New()
        End Sub

        Private Shared ReadOnly _options As New JsonSerializerOptions With {
            .WriteIndented = True,
            .Encoder = System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping}

        Public Shared Function ListNames() As List(Of String)
            Dim list As New List(Of String)()
            Try
                For Each f As String In Directory.GetFiles(AppInfo.ProfilesDir, "*.json")
                    list.Add(Path.GetFileNameWithoutExtension(f))
                Next
            Catch
            End Try
            list.Sort(StringComparer.OrdinalIgnoreCase)
            Return list
        End Function

        Public Shared Sub Save(profile As RuleProfile)
            AppInfo.EnsureDirs()
            Dim safe As String = Sanitize(profile.Name)
            Dim filePath As String = Path.Combine(AppInfo.ProfilesDir, safe & ".json")
            System.IO.File.WriteAllText(filePath, JsonSerializer.Serialize(profile, _options))
        End Sub

        Public Shared Function Load(name As String) As RuleProfile
            Dim filePath As String = Path.Combine(AppInfo.ProfilesDir, Sanitize(name) & ".json")
            If Not System.IO.File.Exists(filePath) Then Return New RuleProfile With {.Name = name}
            Dim p As RuleProfile = JsonSerializer.Deserialize(Of RuleProfile)(System.IO.File.ReadAllText(filePath), _options)
            If p Is Nothing Then p = New RuleProfile With {.Name = name}
            If p.Rules Is Nothing Then p.Rules = New List(Of BandwidthRule)()
            Return p
        End Function

        Public Shared Sub Delete(name As String)
            Dim filePath As String = Path.Combine(AppInfo.ProfilesDir, Sanitize(name) & ".json")
            If System.IO.File.Exists(filePath) Then System.IO.File.Delete(filePath)
        End Sub

        Private Shared Function Sanitize(name As String) As String
            Dim invalid As Char() = Path.GetInvalidFileNameChars()
            For Each c As Char In invalid
                name = name.Replace(c, "_"c)
            Next
            If String.IsNullOrWhiteSpace(name) Then name = "Standard"
            Return name.Trim()
        End Function
    End Class
End Namespace