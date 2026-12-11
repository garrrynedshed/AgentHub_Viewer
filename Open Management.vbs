Option Explicit
Dim shell, files, root, helper, page, probe, i
Set shell = CreateObject("WScript.Shell")
Set files = CreateObject("Scripting.FileSystemObject")
root = files.GetParentFolderName(WScript.ScriptFullName)
page = files.BuildPath(root, "index.html")
helper = files.BuildPath(root, "workspace\host\HubWorkspace.exe")
If files.FileExists(helper) And LCase(root) = "f:\agenthub_viewplatform" Then
    Set probe = CreateObject("MSXML2.ServerXMLHTTP.6.0")
    probe.setTimeouts 200, 200, 200, 500
    For i = 0 To 30
        On Error Resume Next
        Err.Clear
        probe.open "GET", "http://127.0.0.1:46831/api/workspace", False
        probe.send
        If Err.Number = 0 Then
            If probe.status = 200 Then
                shell.Run "http://127.0.0.1:46831/index.html#management", 1, False
                WScript.Quit
            End If
        End If
        On Error GoTo 0
        If i = 0 Then shell.Run Chr(34) & helper & Chr(34), 0, False
        WScript.Sleep 150
    Next
    MsgBox "Workspace updates are unavailable. Opening the saved dashboard.", vbInformation, "Agent Hub"
End If
shell.Run "file:///" & Replace(page, "\", "/") & "#management", 1, False
