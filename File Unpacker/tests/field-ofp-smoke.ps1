param(
    [Parameter(Mandatory)][string]$Source,
    [string]$Executable = (Join-Path $PSScriptRoot '..\..\releases\Phoneway-File-Unpacker\PhonewayFileUnpacker.exe')
)
$ErrorActionPreference = 'Stop'
$sourcePath = (Resolve-Path -LiteralPath $Source).Path
$before = Get-Item -LiteralPath $sourcePath
if($before.Extension -ne '.ofp' -or $before.Length -lt 4096){throw 'Expected a native OFP source.'}
$stream = [IO.File]::Open($sourcePath,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
try {
    $header = [byte[]]::new(4)
    $stream.ReadExactly($header)
    if([BitConverter]::ToUInt32($header) -in @(0x04034b50,0x06054b50)){throw 'Expected a native Qualcomm OFP, not a ZIP wrapper.'}
    $trailer = [byte[]]::new(4096)
    $tailOffset = $stream.Length - 4096
    $stream.Position = $tailOffset
    $stream.ReadExactly($trailer)
    if([BitConverter]::ToUInt32($trailer,16) -ne 0x7cef){throw 'Expected the 4096-byte Qualcomm trailer.'}
    $offset = [long][BitConverter]::ToUInt32($trailer,20)*4096
    $length = [long][BitConverter]::ToUInt32($trailer,24)
    if($length -lt 200 -or $length -gt 8MB -or $offset -ge $tailOffset -or $length -gt $tailOffset-$offset){throw 'Invalid manifest bounds for the tested layout.'}
    $stream.Position = $offset
    $prefix = [byte[]]::new([int][Math]::Min($length,64))
    $stream.ReadExactly($prefix)
    if([Text.Encoding]::UTF8.GetString($prefix).TrimStart([char]0xfeff).TrimStart().StartsWith('<?xml')){throw 'Expected a non-plaintext manifest.'}
} finally {
    $stream.Dispose()
}
Write-Output 'FU-FIELD-01 Real CPH1937 OFP identification PASS'
Write-Output "Source: $($before.Name)"
Write-Output "Source bytes: $($before.Length)"
Write-Output "ZIP signature absent; 4096-byte Qualcomm trailer signature 0x7CEF; manifest offset $offset; manifest length $length; valid bounds; no plaintext XML header."
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class FieldOfpUi {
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
        $null = [FieldOfpUi]::SendMessage([FieldOfpUi]::GetDlgItem($window,$id),0xD,[IntPtr]65536,$buffer)
        $buffer.ToString()
    }
    for($n=0;$n -lt 200;$n++){
        $status = Read-Control 111
        if($status -match 'entries listed'){break}
        Start-Sleep -Milliseconds 50
    }
    $rows = [FieldOfpUi]::SendMessage([FieldOfpUi]::GetDlgItem($window,107),0x1004,[IntPtr]::Zero,[IntPtr]::Zero).ToInt32()
    if($status -notmatch 'entries listed' -or $rows -lt 1){throw "Unexpected field result: $status ($rows listed entries)"}
    $panel=Read-Control 112
    if(!$panel.Contains("Manifest offset: $offset") -or !$panel.Contains("Manifest length: $length") -or $panel.Contains("Partition table unavailable")){throw 'Incorrect firmware panel'}
    foreach($id in @(104,105)){
      if(-not [FieldOfpUi]::IsWindowEnabled([FieldOfpUi]::GetDlgItem($window,$id))){throw 'Extraction stayed disabled after the partition table loaded'}
    }
    Write-Output 'FU-FIELD-05 Manifest bounds match and partition table listed PASS'
    if((Read-Control 204) -notmatch 'entries listed'){throw 'Native operation log did not show the listed partition count.'}
    $null = [FieldOfpUi]::SendMessage([FieldOfpUi]::GetDlgItem($window,213),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    $deadline = [DateTime]::UtcNow.AddMinutes(5)
    while ((Read-Control 111) -ne 'Source SHA-256 calculated.') {
        if ([DateTime]::UtcNow -gt $deadline){throw 'Source hash timeout'}
        Start-Sleep -Milliseconds 200
    }
    $expected = (Get-FileHash -LiteralPath $sourcePath -Algorithm SHA256).Hash
    if (!(Read-Control 112).Contains($expected)){throw 'Source SHA-256 mismatch'}
    Write-Output 'FU-FIELD-04 Native full source SHA-256 matches independent hash PASS'
    $process.CloseMainWindow() | Out-Null
    if(!$process.WaitForExit(10000) -or $process.ExitCode -ne 0){throw 'Native shutdown failed.'}
    $after = Get-Item -LiteralPath $sourcePath
    if($before.Length -ne $after.Length -or $before.LastWriteTimeUtc -ne $after.LastWriteTimeUtc){throw 'Source metadata changed.'}
    Write-Output "Actual packaged executable status: $status"
    Write-Output "Listed entries: $rows"
    Write-Output 'FU-FIELD-02 Native encrypted manifest listing and graceful shutdown PASS'
    Write-Output 'FU-FIELD-03 Field OFP partition table opened without a manual credential.'
    Write-Output 'Original source length and modification time unchanged.'
} finally {
    if(!$process.HasExited){$process.CloseMainWindow() | Out-Null; $null = $process.WaitForExit(3000)}
}
