param(
    [Parameter(Mandatory)][string]$Source,
    [string]$Executable = (Join-Path $PSScriptRoot '..\..\releases\Phoneway-File-Unpacker\PhonewayFileUnpacker.exe')
)
$ErrorActionPreference = 'Stop'
$sourcePath = (Resolve-Path -LiteralPath $Source).Path
$before = Get-Item -LiteralPath $sourcePath
if($before.Extension -ne '.ops'){throw 'OPS source required'}
$stream=$before.OpenRead()
try {
    $stream.Position=$stream.Length-512
    $tail=[byte[]]::new(512)
    $stream.ReadExactly($tail)
    $offset=[long][BitConverter]::ToUInt32($tail,20)*512
    $length=[long][BitConverter]::ToUInt32($tail,24)
    if([BitConverter]::ToUInt32($tail,16) -ne 0x7cef -or $offset+$length -gt $stream.Length-512){throw 'Unexpected OPS layout'}
    $packageId=[Text.Encoding]::ASCII.GetString($tail,44,64).Split([char]0)[0]
    if($packageId -ne $before.BaseName){throw 'OPS identifier mismatch'}
    Write-Output "FU-FIELD-06 OPS identifier $packageId and bounds $offset + $length PASS"
} finally {$stream.Dispose()}
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class FieldOpsUi {
 [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr hwnd);
 [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr parent,int id);
 [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr w,IntPtr l);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr w,StringBuilder l);
}
"@
$exe = (Resolve-Path -LiteralPath $Executable).Path
$process = Start-Process -FilePath $exe -ArgumentList ('"{0}"' -f $sourcePath) -PassThru
try {
    $null = $process.WaitForInputIdle(10000)
    for($n=0;$n -lt 150;$n++){
        $process.Refresh()
        if($process.MainWindowHandle -ne [IntPtr]::Zero){break}
        Start-Sleep -Milliseconds 50
    }
    $window = $process.MainWindowHandle
    if($window -eq [IntPtr]::Zero){throw 'Native application did not launch.'}
    function Read-Control([int]$id){
        $buffer = [Text.StringBuilder]::new(65536)
        $null = [FieldOpsUi]::SendMessage([FieldOpsUi]::GetDlgItem($window,$id),0xD,[IntPtr]65536,$buffer)
        $buffer.ToString()
    }
    for($n=0;$n -lt 150;$n++){
        $status = Read-Control 111
        if($status -match 'OPS package identified'){break}
        Start-Sleep -Milliseconds 50
    }
    $rows = [FieldOpsUi]::SendMessage([FieldOpsUi]::GetDlgItem($window,107),0x1004,[IntPtr]::Zero,[IntPtr]::Zero).ToInt32()
    if($status -notmatch 'manifest is not readable XML' -or $rows -ne 0){throw "Unexpected field result: $status ($rows listed entries)"}
    $panel=Read-Control 112
    if(!$panel.Contains($packageId) -or !$panel.Contains("Manifest offset: $offset") -or !$panel.Contains("Manifest length: $length") -or !$panel.Contains("Partition table unavailable")){throw 'Incorrect firmware panel'}
    foreach($id in @(104,105)){
      if([FieldOpsUi]::IsWindowEnabled([FieldOpsUi]::GetDlgItem($window,$id))){throw 'Extraction enabled without a manifest'}
    }
    Write-Output 'FU-FIELD-07 Manifest bounds match and extraction disabled PASS'
    if((Read-Control 204) -notmatch 'manifest is not readable XML'){throw 'Native operation log did not show the authorization requirement.'}
    $process.CloseMainWindow() | Out-Null
    if(!$process.WaitForExit(10000) -or $process.ExitCode -ne 0){throw 'Native shutdown failed.'}
    $after = Get-Item -LiteralPath $sourcePath
    if($before.Length -ne $after.Length -or $before.LastWriteTimeUtc -ne $after.LastWriteTimeUtc){throw 'Source metadata changed.'}
    Write-Output "Actual packaged executable status: $status"
    Write-Output "Listed entries: $rows"
    Write-Output 'FU-FIELD-08 Native opaque OPS manifest handling and graceful shutdown PASS'
    Write-Output 'FU-FIELD-09 OPS extraction BLOCKED - no readable partition manifest or authorized plaintext package.'
    Write-Output 'Original source length and modification time unchanged. No firmware copy, output, or credential was created.'
} finally {
    if(!$process.HasExited){$process.CloseMainWindow() | Out-Null; $null = $process.WaitForExit(3000)}
}
