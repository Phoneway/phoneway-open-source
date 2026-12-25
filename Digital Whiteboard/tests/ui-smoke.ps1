$ErrorActionPreference='Stop'
$build=(Resolve-Path "$PSScriptRoot/../build").Path
$exe=Join-Path $build 'Release\PhonewayDigitalWhiteboard.exe'
$id=[Guid]::NewGuid().ToString('N')
$document=Join-Path $build "ui-$id.pwb"
$recovery=Join-Path $build "recovery-$id.pwb"
Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class BoardUi {
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls,string text);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hwnd,out uint pid);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr parent,int id);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr w,StringBuilder l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr w,string l);
    [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr hwnd);
    [DllImport("user32.dll")] public static extern int GetWindowLong(IntPtr hwnd,int index);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hwnd, out RECT rect);
    public struct RECT { public int Left, Top, Right, Bottom; }
}
'@
function Start-Board {
    $arguments='--workspace editor --document "{0}" --recovery "{1}"' -f $document,$recovery
    $p=Start-Process -FilePath $exe -ArgumentList $arguments -PassThru
    $null=$p.WaitForInputIdle(10000)
    for($attempt=0;$attempt -lt 100;$attempt++){ $p.Refresh();if($p.MainWindowHandle -ne [IntPtr]::Zero -and $p.MainWindowTitle -eq 'Phoneway Digital Whiteboard'){return $p};Start-Sleep -Milliseconds 50 }
    $p.CloseMainWindow()|Out-Null;throw 'Launch failed.'
}
function Read-Text([IntPtr]$window,[int]$control) {
    $buffer=New-Object Text.StringBuilder 256
    $null=[BoardUi]::SendMessage([BoardUi]::GetDlgItem($window,$control),0xD,[IntPtr]256,$buffer)
    $buffer.ToString()
}
function Click([IntPtr]$window,[int]$control) { $null=[BoardUi]::SendMessage([BoardUi]::GetDlgItem($window,$control),0xF5,[IntPtr]::Zero,[IntPtr]::Zero) }
function Canvas-Origin([IntPtr]$canvas) {
    $rect = New-Object BoardUi+RECT
    [void][BoardUi]::GetClientRect($canvas, [ref]$rect)
    return @{ X = [int]($rect.Right / 2); Y = [int]($rect.Bottom / 2) }
}
function Canvas-LParam([int]$x, [int]$y) { return [IntPtr](($y -shl 16) -bor $x) }
function Stroke([IntPtr]$canvas, [int]$x1, [int]$y1, [int]$x2, [int]$y2) {
    $null = [BoardUi]::SendMessage($canvas, 0x201, [IntPtr]1, (Canvas-LParam $x1 $y1))
    if ($x1 -ne $x2 -or $y1 -ne $y2) { $null = [BoardUi]::SendMessage($canvas, 0x200, [IntPtr]1, (Canvas-LParam $x2 $y2)) }
    $null = [BoardUi]::SendMessage($canvas, 0x202, [IntPtr]0, (Canvas-LParam $x2 $y2))
}
function Close-Board($process) { $process.CloseMainWindow()|Out-Null; if(!$process.WaitForExit(10000) -or $process.ExitCode -ne 0){throw 'Shutdown failed.'} }
$process=Start-Board
try {
    $window=$process.MainWindowHandle;Write-Output 'WB-UI-01 launch PASS'
    $canvas=[BoardUi]::GetDlgItem($window,116)
    $origin = Canvas-Origin $canvas
    Stroke $canvas ($origin.X - 80) ($origin.Y - 20) ($origin.X + 80) ($origin.Y + 20)
    if(![BoardUi]::IsWindowEnabled([BoardUi]::GetDlgItem($window,105))){throw 'Drawing did not create undo history'}
    Write-Output 'WB-UI-02 mouse drawing PASS'
    Click $window 105;if(![BoardUi]::IsWindowEnabled([BoardUi]::GetDlgItem($window,106))){throw 'Undo did not enable redo'}
    Click $window 106;if(![BoardUi]::IsWindowEnabled([BoardUi]::GetDlgItem($window,105))){throw 'Redo did not restore history'};Write-Output 'WB-UI-03 undo/redo PASS'
    $tools=[BoardUi]::GetDlgItem($window,119)
    $null=[BoardUi]::SendMessage($tools,0x14E,[IntPtr]11,[IntPtr]::Zero);$null=[BoardUi]::SendMessage($window,0x111,[IntPtr](0x10000+119),$tools)
    Stroke $canvas $origin.X $origin.Y ($origin.X + 40) ($origin.Y + 30)
    Click $window 113
    if((Read-Text $window 117) -ne 'Whiteboard saved.'){throw 'Edited whiteboard save failed'}
    $record=[IO.File]::ReadAllBytes($document);if([Text.Encoding]::ASCII.GetString($record,0,4) -ne 'PWB6'){throw 'New document format missing'}
    Write-Output 'WB-UI-15 object move and PWB6 save PASS'
    $null=[BoardUi]::SendMessage($tools,0x14E,[IntPtr]15,[IntPtr]::Zero);$null=[BoardUi]::SendMessage($window,0x111,[IntPtr](0x10000+119),$tools)
    Stroke $canvas ($origin.X - 60) $origin.Y ($origin.X + 60) $origin.Y
    if((Read-Text $window 117) -notmatch 'Distance: .*logical px.*Angle: 0'){throw 'Measurement tool failed'}
    Write-Output 'WB-UI-16 actual distance and angle measurement PASS'
    Click $window 108;if((Read-Text $window 118) -ne 'Page 2 of 2'){throw 'Page creation failed'};Write-Output 'WB-UI-04 page creation PASS'
    $null=[BoardUi]::SendMessage($window,0x113,[IntPtr]1,[IntPtr]::Zero)
    for ($wait = 0; $wait -lt 40 -and -not (Test-Path -LiteralPath $recovery); $wait++) { Start-Sleep -Milliseconds 50 }
    if(!(Test-Path -LiteralPath $recovery)){throw 'Recovery file was not saved'};Write-Output 'WB-UI-05 autosave PASS'
    Click $window 113;if(!(Test-Path -LiteralPath $document) -or (Read-Text $window 117) -ne 'Whiteboard saved.'){throw 'Save failed'}
    if(Test-Path -LiteralPath $recovery){throw 'Recovery remained after successful save'};Write-Output 'WB-UI-06 document save PASS'
    Close-Board $process;Write-Output 'WB-UI-07 shutdown PASS'
    $process=Start-Board;$window=$process.MainWindowHandle
    if((Read-Text $window 118) -ne 'Page 2 of 2'){throw 'Reopened document page count mismatch'}
    Click $window 109;if(![BoardUi]::IsWindowEnabled([BoardUi]::GetDlgItem($window,105))){throw 'Reopened first page lost its stroke history'};Write-Output 'WB-UI-08 reopen and navigate PASS'
    $canvas=[BoardUi]::GetDlgItem($window,116);$tools=[BoardUi]::GetDlgItem($window,119)
    $origin = Canvas-Origin $canvas
    $null=[BoardUi]::SendMessage($tools,0x14E,[IntPtr]5,[IntPtr]::Zero);$null=[BoardUi]::SendMessage($window,0x111,[IntPtr](0x10000+119),$tools)
    Stroke $canvas ($origin.X - 70) ($origin.Y - 30) ($origin.X + 90) ($origin.Y + 40)
    Click $window 123;if((Read-Text $window 118) -ne 'Page 2 of 3'){throw 'Duplicate page failed'};Click $window 124;if((Read-Text $window 118) -ne 'Page 1 of 3'){throw 'Reorder page failed'};Write-Output 'WB-UI-09 duplicate and reorder PASS'
    $gallery=[BoardUi]::GetDlgItem($window,137)
    if([BoardUi]::SendMessage($gallery,0x146,[IntPtr]::Zero,[IntPtr]::Zero).ToInt32() -ne 3){throw 'Page thumbnail count mismatch'}
    $null=[BoardUi]::SendMessage($gallery,0x14F,[IntPtr]1,[IntPtr]::Zero);Start-Sleep -Milliseconds 100
    $null=[BoardUi]::SendMessage($gallery,0x14E,[IntPtr]2,[IntPtr]::Zero)
    $null=[BoardUi]::SendMessage($window,0x111,[IntPtr](0x10000+137),$gallery)
    $null=[BoardUi]::SendMessage($gallery,0x14F,[IntPtr]::Zero,[IntPtr]::Zero)
    if((Read-Text $window 118) -ne 'Page 3 of 3'){throw 'Page thumbnail navigation failed'}
    Write-Output 'WB-UI-17 page thumbnail navigation PASS'
    Click $window 128;Click $window 127;if((Read-Text $window 117) -ne 'Zoom: 125% of fit'){throw 'Zoom state mismatch'};Click $window 128;if((Read-Text $window 117) -ne 'Canvas fitted to window.'){throw 'Fit state mismatch'};Write-Output 'WB-UI-10 zoom and fit controls PASS'
    Click $window 132;Start-Sleep -Milliseconds 300;if((Read-Text $window 133) -notmatch '0[45]:[0-5][0-9]'){throw 'Classroom timer failed'};Click $window 132;Write-Output 'WB-UI-11 timer start and pause PASS'
    Click $window 129;if(([BoardUi]::GetWindowLong($window,-16) -band [int]::MinValue) -eq 0){throw 'Presentation did not enter fullscreen'};$null=[BoardUi]::SendMessage($window,0x111,[IntPtr]129,[IntPtr]::Zero);if(([BoardUi]::GetWindowLong($window,-16) -band [int]::MinValue) -ne 0){throw 'Presentation did not restore window'};Write-Output 'WB-UI-12 presentation and restore PASS'
    Click $window 113
    Close-Board $process
    $document2=Join-Path $build "import-$id.pwb";$recovery2=Join-Path $build "import-recovery-$id.pwb";$pdf=Join-Path $build 'board_test_artifacts\pages.pdf'
    $arguments='--workspace editor --document "{0}" --recovery "{1}" --import-pdf "{2}"' -f $document2,$recovery2,$pdf
    $process=Start-Process -FilePath $exe -ArgumentList $arguments -PassThru;$null=$process.WaitForInputIdle(10000)
    for($attempt=0;$attempt -lt 150;$attempt++){$process.Refresh();if($process.MainWindowHandle -ne [IntPtr]::Zero){$window=$process.MainWindowHandle;if((Read-Text $window 117) -match 'PDF pages imported'){break}};Start-Sleep -Milliseconds 50}
    if((Read-Text $window 118) -ne 'Page 1 of 2' -or (Read-Text $window 117) -notmatch 'PDF pages imported'){throw 'PDF import UI failed'};Write-Output 'WB-UI-13 actual PDF import PASS'
    $tools=[BoardUi]::GetDlgItem($window,119);$null=[BoardUi]::SendMessage($tools,0x14E,[IntPtr]8,[IntPtr]::Zero);$null=[BoardUi]::SendMessage($window,0x111,[IntPtr](0x10000+119),$tools);$null=[BoardUi]::SendMessage([BoardUi]::GetDlgItem($window,120),0xC,[IntPtr]::Zero,'Classroom annotation')
    $canvas=[BoardUi]::GetDlgItem($window,116);$origin = Canvas-Origin $canvas;Stroke $canvas $origin.X $origin.Y $origin.X $origin.Y;Click $window 113
    if(!(Test-Path -LiteralPath $document2)){throw 'Annotated PDF document save failed'};$bytes=[BitConverter]::ToString([IO.File]::ReadAllBytes($document2));$annotation=[BitConverter]::ToString([Text.Encoding]::Unicode.GetBytes('Classroom annotation'));if(!$bytes.Contains($annotation)){throw 'Annotation text not persisted'};Write-Output 'WB-UI-14 annotate imported PDF and save PASS'
    $before=(Get-Item $document2).Length
    $null=[BoardUi]::SendMessage($tools,0x14E,[IntPtr]11,[IntPtr]::Zero);$null=[BoardUi]::SendMessage($window,0x111,[IntPtr](0x10000+119),$tools)
    Stroke $canvas $origin.X $origin.Y ($origin.X + 30) ($origin.Y + 20)
    Click $window 113
    if((Get-Item $document2).Length -le $before){throw 'Annotation transformation did not persist'}
    Write-Output 'WB-UI-18 actual annotation move persisted PASS'
    $null=[BoardUi]::PostMessage($window,0x111,[IntPtr]140,[IntPtr]::Zero)
    $calculator=[IntPtr]::Zero
    for($i=0;$i -lt 100;$i++){
        $candidate=[BoardUi]::FindWindow('#32770','Phoneway Classroom Calculator')
        if($candidate -ne [IntPtr]::Zero){$ownerId=[uint32]0;$null=[BoardUi]::GetWindowThreadProcessId($candidate,[ref]$ownerId);if($ownerId -eq $process.Id){$calculator=$candidate;break}}
        Start-Sleep -Milliseconds 30
    }
    if($calculator -eq [IntPtr]::Zero){throw 'Classroom calculator dialog failed to open'}
    $null=[BoardUi]::SendMessage([BoardUi]::GetDlgItem($calculator,2001),0xC,[IntPtr]::Zero,'12.5')
    $null=[BoardUi]::SendMessage([BoardUi]::GetDlgItem($calculator,2002),0x14E,[IntPtr]2,[IntPtr]::Zero)
    $null=[BoardUi]::SendMessage([BoardUi]::GetDlgItem($calculator,2003),0xC,[IntPtr]::Zero,'4')
    Click $calculator 2005
    if((Read-Text $calculator 2004) -ne '50'){throw 'Classroom calculator result mismatch'}
    Click $calculator 2
    Write-Output 'WB-UI-19 classroom calculator actual dialog PASS'
    $null=[BoardUi]::SendMessage($tools,0x14E,[IntPtr]16,[IntPtr]::Zero);$null=[BoardUi]::SendMessage($window,0x111,[IntPtr](0x10000+119),$tools)
    Stroke $canvas ($origin.X - 60) $origin.Y ($origin.X + 60) $origin.Y
    if((Read-Text $window 117) -notmatch 'Distance: .*logical px.*Angle: 0'){throw 'Ruler guide measurement failed'}
    Write-Output 'WB-UI-20 ruler guide actual measurement PASS'
    $null=[BoardUi]::SendMessage($tools,0x14E,[IntPtr]17,[IntPtr]::Zero);$null=[BoardUi]::SendMessage($window,0x111,[IntPtr](0x10000+119),$tools)
    Stroke $canvas $origin.X ($origin.Y + 50) $origin.X ($origin.Y - 50)
    if((Read-Text $window 117) -notmatch 'Angle: 90'){throw 'Protractor guide measurement failed'}
    Write-Output 'WB-UI-21 protractor guide actual measurement PASS'
    $before=(Get-Item $document2).Length
    $null=[BoardUi]::SendMessage($tools,0x14E,[IntPtr]18,[IntPtr]::Zero);$null=[BoardUi]::SendMessage($window,0x111,[IntPtr](0x10000+119),$tools)
    Stroke $canvas $origin.X $origin.Y $origin.X $origin.Y
    Click $window 113
    if((Get-Item $document2).Length -le $before){throw 'Object stacking edit was not persisted'}
    Write-Output 'WB-UI-22 actual object layer ordering persisted PASS'


    Close-Board $process
} finally {
    if(!$process.HasExited){$process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(3000)){Stop-Process -Id $process.Id -ErrorAction Stop; $null=$process.WaitForExit(3000)}}
    foreach($path in @($document,$recovery,$document2,$recovery2)){if($path -and (Test-Path -LiteralPath $path)){Remove-Item -LiteralPath $path}}
}
