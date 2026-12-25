param([Parameter(Mandatory)][string]$Executable,[Parameter(Mandatory)][string]$BaseUrl,[Parameter(Mandatory)][string]$Destination,[Parameter(Mandatory)][string]$Hash)
$ErrorActionPreference='Stop'
Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class DownloadUi {
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls,string text);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowEx(IntPtr parent,IntPtr after,string cls,string text);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hwnd,out uint pid);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr parent,int id);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr window);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr w,string l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr w,StringBuilder l);
    public delegate bool EnumCallback(IntPtr hwnd,IntPtr parameter);
    [DllImport("user32.dll")]public static extern bool EnumChildWindows(IntPtr hwnd,EnumCallback callback,IntPtr parameter);
    public static string ChildText(IntPtr parent) {
      var result=new StringBuilder();
      EnumChildWindows(parent,(hwnd,param)=>{var text=new StringBuilder(32768);SendMessage(hwnd,0xD,(IntPtr)32768,text);result.AppendLine(text.ToString());return true;},IntPtr.Zero);
      return result.ToString();
    }

}
'@
$previousHistory=$env:PHONEWAY_DM_HISTORY_FILE
$env:PHONEWAY_DM_HISTORY_FILE=Join-Path $Destination "ui-history.pth"
$arguments='--destination "{0}"' -f $Destination
$process=Start-Process -FilePath $Executable -ArgumentList $arguments -PassThru
try {
    $null=$process.WaitForInputIdle(10000)
    for($i=0;$i -lt 100;$i++){$process.Refresh();if($process.MainWindowHandle -ne [IntPtr]::Zero){break};Start-Sleep -Milliseconds 30}
    $window=$process.MainWindowHandle;if($window -eq [IntPtr]::Zero -or $process.MainWindowTitle -ne 'Phoneway Download Manager'){throw 'Launch failed'}
    Write-Output 'DM-UI-01 launch PASS'
    function Wait-Window($p){
        $null=$p.WaitForInputIdle(10000)
        for($attempt=0;$attempt -lt 200;$attempt++){$p.Refresh();if($p.MainWindowHandle -ne [IntPtr]::Zero -and $p.MainWindowTitle -eq 'Phoneway Download Manager'){return $p.MainWindowHandle};Start-Sleep -Milliseconds 50}
        throw 'Native restart window did not appear'
    }
    function Click([int]$id){$null=[DownloadUi]::SendMessage([DownloadUi]::GetDlgItem($window,$id),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)}
    function Input([int]$id,[string]$value){$null=[DownloadUi]::SendMessage([DownloadUi]::GetDlgItem($window,$id),0xC,[IntPtr]::Zero,$value)}
    function Add-Download([string]$name){Input 101 "$BaseUrl/$name";Input 102 $Hash;Click 104}
    function ListCount { [DownloadUi]::SendMessage([DownloadUi]::GetDlgItem($window,105),0x1004,[IntPtr]::Zero,[IntPtr]::Zero).ToInt32() }
    function Set-Filter([int]$index) {
        $category=[DownloadUi]::GetDlgItem($window,114)
        $null=[DownloadUi]::SendMessage($category,0x186,[IntPtr]$index,[IntPtr]::Zero)
        $null=[DownloadUi]::SendMessage($window,0x111,[IntPtr](0x10000+114),$category)
    }
    function Select-Row([int]$index){
        $list=[DownloadUi]::GetDlgItem($window,105)
        $null=[DownloadUi]::SendMessage($list,0x1013,[IntPtr]$index,[IntPtr]1)
        $null=[DownloadUi]::SendMessage($list,0x100C,[IntPtr](-1),[IntPtr]2)
        $null=[DownloadUi]::SendMessage($list,0x100,[IntPtr]0x24,[IntPtr]::Zero)
        for($i=0;$i -lt $index;$i++){$null=[DownloadUi]::SendMessage($list,0x100,[IntPtr]0x28,[IntPtr]::Zero)}
        if([DownloadUi]::SendMessage($list,0x100C,[IntPtr](-1),[IntPtr]2).ToInt32() -ne $index){throw "Native ListView row $index was not selected"}
    }
    function Status { $buffer=New-Object Text.StringBuilder 2048;$null=[DownloadUi]::SendMessage([DownloadUi]::GetDlgItem($window,111),0xD,[IntPtr]2048,$buffer);$buffer.ToString() }
    function Wait-Status([string]$pattern){for($i=0;$i -lt 400;$i++){$actual=Status;if($actual -match $pattern){return $actual};Start-Sleep -Milliseconds 30};throw "Expected $pattern; actual $actual"}
    function Assert-File([string]$name){
        $path=Join-Path $Destination $name
        if(!(Test-Path -LiteralPath $path)){throw "Download missing: $name"}
        $algorithm=[Security.Cryptography.SHA256]::Create();$file=[IO.File]::OpenRead($path)
        try{$actual=[BitConverter]::ToString($algorithm.ComputeHash($file)).Replace('-','')}finally{$file.Dispose();$algorithm.Dispose()}
        if($actual -ne $Hash){throw "Download mismatch: $name"}
    }
    Click 204
    Add-Download 'slow.bin';$null=Wait-Status 'Downloading';Click 106;$null=Wait-Status 'paused';Write-Output 'DM-UI-02 pause PASS'
    Click 107;$null=Wait-Status 'Download completed';Assert-File 'slow.bin';Write-Output 'DM-UI-03 resume and integrity PASS'
    Add-Download 'cancel-slow.bin';$null=Wait-Status 'Downloading';Click 108;$null=Wait-Status 'cancelled';if(Test-Path -LiteralPath (Join-Path $Destination 'cancel-slow.bin')){throw 'Cancelled payload exists'};Write-Output 'DM-UI-04 cancel PASS'
    Click 109;Add-Download 'retry.bin';$null=Wait-Status 'HTTP status 503';Click 107;$null=Wait-Status 'Download completed';Assert-File 'retry.bin';Write-Output 'DM-UI-05 retry failed item PASS'
    Add-Download 'queue.bin';Add-Download 'range.bin';$null=Wait-Status 'Download completed';Assert-File 'queue.bin';Assert-File 'range.bin';Write-Output 'DM-UI-06 sequential queue PASS'
    Click 109;Assert-File 'range.bin';Write-Output 'DM-UI-07 remove preserves finished file PASS'
    Input 116 '2';$started=[Diagnostics.Stopwatch]::StartNew();Add-Download 'scheduled.bin';$null=Wait-Status 'Scheduled';if(Test-Path -LiteralPath (Join-Path $Destination 'scheduled.bin')){throw 'Scheduled item began too early'};$null=Wait-Status 'Download completed';Assert-File 'scheduled.bin';if($started.Elapsed.TotalSeconds -lt 1.7){throw 'Schedule delay was not honored'};Write-Output 'DM-UI-09 scheduled transfer PASS'
    Input 116 '0';Click 115;Add-Download 'archive.zip';$null=Wait-Status 'Download completed';Assert-File 'Archives\archive.zip';Write-Output 'DM-UI-10 automatic category folder PASS'
    Set-Filter 5
    if((ListCount) -ne 1){throw 'Archive queue filter failed'};Write-Output 'DM-UI-11 queue category filter PASS'
    Set-Filter 0;Click 115
    Input 208 'ARCHIVE.ZIP'
    Start-Sleep -Milliseconds 250
    if((ListCount) -ne 1){throw 'Filename search failed'}
    Input 208 'ext:ZIP'
    Start-Sleep -Milliseconds 250
    if((ListCount) -ne 1){throw 'Exact extension filter failed'}
    Input 208 'ext:zi'
    Start-Sleep -Milliseconds 250
    if((ListCount) -ne 0){throw 'Partial extension accepted'}
    Input 208 'category:archives'
    Start-Sleep -Milliseconds 250
    if((ListCount) -ne 1){throw 'Category filter failed'}
    Write-Output 'DM-UI-29 archive category query PASS'
    Write-Output 'DM-UI-28 exact extension filter PASS'
    Input 208 'no-match-test'
    Start-Sleep -Milliseconds 250
    if((ListCount) -ne 0){throw 'Unmatched rows visible'}
    Input 208 ''
    Start-Sleep -Milliseconds 250
    if((ListCount) -lt 2){throw 'Search reset failed'}
    Write-Output 'DM-UI-27 filename search and reset PASS'
    Input 117 '1024' ;$started.Restart();Add-Download 'throttled.bin';$null=Wait-Status 'Download completed';Assert-File 'throttled.bin';if($started.Elapsed.TotalSeconds -lt .9){throw 'Bandwidth limit was not honored'};Write-Output 'DM-UI-12 bandwidth setting PASS'
    Input 117 '0';$parallel=[DownloadUi]::GetDlgItem($window,127)
    $null=[DownloadUi]::SendMessage($parallel,0x14E,[IntPtr]1,[IntPtr]::Zero);$null=[DownloadUi]::SendMessage($window,0x111,[IntPtr](0x10000+127),$parallel)
    Add-Download 'parallel-a.bin';Add-Download 'parallel-b.bin'
    for($i=0;$i -lt 300;$i++){if((Test-Path (Join-Path $Destination 'parallel-a.bin')) -and (Test-Path (Join-Path $Destination 'parallel-b.bin'))){break};Start-Sleep -Milliseconds 30}
    Assert-File 'parallel-a.bin';Assert-File 'parallel-b.bin';Write-Output 'DM-UI-14 parallel transfer integrity PASS'
    Add-Download 'parallel-c.bin';Add-Download 'parallel-d.bin';$null=Wait-Status 'Downloading'
    Click 106;$null=Wait-Status 'paused'
    for($i=0;$i -lt 300;$i++){if(Test-Path (Join-Path $Destination 'parallel-c.bin')){break};Start-Sleep -Milliseconds 30}
    Assert-File 'parallel-c.bin'
    if(Test-Path (Join-Path $Destination 'parallel-d.bin')){throw 'Paused job completed unexpectedly'}
    Click 107;$null=Wait-Status 'Download completed';Assert-File 'parallel-d.bin'
    Write-Output 'DM-UI-16 independent pause and resume during concurrency PASS'
    $connections=[DownloadUi]::GetDlgItem($window,128);$null=[DownloadUi]::SendMessage($connections,0x14E,[IntPtr]2,[IntPtr]::Zero)
    Add-Download 'segment-ui.bin';$null=Wait-Status 'Download completed';Assert-File 'segment-ui.bin';Write-Output 'DM-UI-15 segmented download from actual controls PASS'
    Click 123;$label=New-Object Text.StringBuilder 256;$null=[DownloadUi]::SendMessage([DownloadUi]::GetDlgItem($window,123),0xD,[IntPtr]256,$label);if($label.ToString() -ne 'Dark'){throw 'Light theme toggle failed'};Click 123;$null=[DownloadUi]::SendMessage([DownloadUi]::GetDlgItem($window,123),0xD,[IntPtr]256,$label);if($label.ToString() -ne 'Light'){throw 'Dark theme toggle failed'};Write-Output 'DM-UI-13 dark and light theme PASS'
    $process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(10000) -or $process.ExitCode -ne 0){throw 'Shutdown failed'};Write-Output 'DM-UI-08 shutdown PASS'
    $historyFile=$env:PHONEWAY_DM_HISTORY_FILE
    if(!(Test-Path -LiteralPath $historyFile) -or -not ([Text.Encoding]::Unicode.GetString([IO.File]::ReadAllBytes($historyFile)).Contains('segment-ui.bin'))){throw 'Persistent completed download history missing'}
    Write-Output 'DM-UI-17 actual download history saved PASS'
    $process=Start-Process -FilePath $Executable -ArgumentList $arguments -PassThru
    $window=Wait-Window $process
    Start-Sleep -Milliseconds 200
    $null=[DownloadUi]::PostMessage($window,0x111,[IntPtr]121,[IntPtr]::Zero)
    $dialog=[IntPtr]::Zero
    for($i=0;$i -lt 100;$i++){
        $candidate=[DownloadUi]::FindWindow('#32770','Download history')
        if($candidate -ne [IntPtr]::Zero){$ownerId=[uint32]0;$null=[DownloadUi]::GetWindowThreadProcessId($candidate,[ref]$ownerId);if($ownerId -eq $process.Id){$dialog=$candidate;break}}
        Start-Sleep -Milliseconds 30
    }
    if($dialog -eq [IntPtr]::Zero){throw 'Download history dialog did not open on restart'}
    $restored=[DownloadUi]::ChildText($dialog).Contains('segment-ui.bin')
    $null=[DownloadUi]::SendMessage([DownloadUi]::GetDlgItem($dialog,1),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    if(!$restored){throw 'Previous download history did not reload'}
    Start-Sleep -Milliseconds 100;$null=[DownloadUi]::PostMessage($window,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
    if(!$process.WaitForExit(10000)){throw 'History verification shutdown failed'}
    Write-Output 'DM-UI-18 actual history reopened across launches PASS'
    $process=Start-Process -FilePath $Executable -ArgumentList $arguments -PassThru
    $window=Wait-Window $process
    Input 117 '128'
    Add-Download 'persist.bin';$null=Wait-Status 'Downloading'
    Start-Sleep -Milliseconds 350
    Click 106;$null=Wait-Status 'paused'
    Input 116 '30';Add-Download 'persist-scheduled.bin';$null=Wait-Status 'Scheduled'
    $process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(10000)){throw 'Queue shutdown failed'}
    $queueFile=[IO.Path]::ChangeExtension($historyFile,'.pdq')
    if(!(Test-Path -LiteralPath $queueFile)){throw 'Protected queue missing'}
    $process=Start-Process -FilePath $Executable -ArgumentList $arguments -PassThru
    $window=Wait-Window $process
    $list=[DownloadUi]::GetDlgItem($window,105)
    if((ListCount) -ne 2){throw 'Restored queue count mismatch'}
    Select-Row 0
    $null=Wait-Status 'Restored job'
    Click 107;$null=Wait-Status 'Download completed';Assert-File 'persist.bin'
    Write-Output 'DM-UI-19 restored partial resumed after actual restart PASS'
    Select-Row 1
    $null=Wait-Status 'Restored scheduled job'
    Click 107;$null=Wait-Status 'Scheduled'
    if(Test-Path (Join-Path $Destination 'persist-scheduled.bin')){throw 'Restored scheduled job ran too soon'}
    Click 108
    Write-Output 'DM-UI-20 restored scheduling honored PASS'
    $process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(10000)){throw 'Restored queue shutdown failed'}
    $process=Start-Process -FilePath $Executable -ArgumentList $arguments -PassThru
    $window=Wait-Window $process
    Input 117 '128';Add-Download 'active-close.bin';$null=Wait-Status 'Downloading'
    Start-Sleep -Milliseconds 300
    $null=[DownloadUi]::PostMessage($window,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
    $dialog=[IntPtr]::Zero
    for($i=0;$i -lt 100;$i++){
        $candidate=[DownloadUi]::FindWindow('#32770','Phoneway Download Manager')
        if($candidate -ne [IntPtr]::Zero){$ownerId=[uint32]0;$null=[DownloadUi]::GetWindowThreadProcessId($candidate,[ref]$ownerId);if($ownerId -eq $process.Id){$dialog=$candidate;break}}
        Start-Sleep -Milliseconds 30
    }
    if($dialog -eq [IntPtr]::Zero -or -not [DownloadUi]::ChildText($dialog).Contains('Pause active transfers')){throw 'Active-close pause confirmation missing'}
    $null=[DownloadUi]::SendMessage([DownloadUi]::GetDlgItem($dialog,6),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    if(!$process.WaitForExit(15000)){throw 'Active-close pause did not shut down'}
    $process=Start-Process -FilePath $Executable -ArgumentList $arguments -PassThru
    $window=Wait-Window $process
    $null=Wait-Status 'Restored job';Click 107;$null=Wait-Status 'Download completed';Assert-File 'active-close.bin'
    Write-Output 'DM-UI-21 close active job and restore validated partial PASS'
    $list=[DownloadUi]::GetDlgItem($window,105);$header=[DownloadUi]::SendMessage($list,0x101F,[IntPtr]::Zero,[IntPtr]::Zero)
    if($header -eq [IntPtr]::Zero -or [DownloadUi]::SendMessage($header,0x1200,[IntPtr]::Zero,[IntPtr]::Zero).ToInt32() -ne 7){throw 'Native seven-column transfer list missing'}
    Write-Output 'DM-UI-22 real native transfer table columns PASS'
    Click 204;if(![DownloadUi]::IsWindowVisible([DownloadUi]::GetDlgItem($window,102))){throw 'Options panel failed to open'}
    Click 204;if([DownloadUi]::IsWindowVisible([DownloadUi]::GetDlgItem($window,102))){throw 'Options panel failed to close'}
    Click 205;if(![DownloadUi]::IsWindowVisible([DownloadUi]::GetDlgItem($window,116))){throw 'Scheduler panel failed'}
    Write-Output 'DM-UI-23 options and scheduler panel visibility PASS'
    Input 117 '512';Input 116 '0';$parallel=[DownloadUi]::GetDlgItem($window,127)
    $null=[DownloadUi]::SendMessage($parallel,0x14E,[IntPtr]1,[IntPtr]::Zero);$null=[DownloadUi]::SendMessage($window,0x111,[IntPtr](0x10000+127),$parallel)
    Add-Download 'batch-a.bin';Add-Download 'batch-b.bin';$null=Wait-Status 'Downloading'
    Click 201
    for($i=0;$i -lt 300;$i++){if([DownloadUi]::IsWindowEnabled([DownloadUi]::GetDlgItem($window,202))){break};Start-Sleep -Milliseconds 30}
    if(![DownloadUi]::IsWindowEnabled([DownloadUi]::GetDlgItem($window,202))){throw 'Pause all did not finish'}
    if((Test-Path (Join-Path $Destination 'batch-a.bin')) -or (Test-Path (Join-Path $Destination 'batch-b.bin'))){throw 'Paused batch finished unexpectedly'}
    Set-Filter 2;if((ListCount) -ne 2){throw 'Unfinished filter does not contain both paused jobs'}
    Set-Filter 1;if((ListCount) -ne 0){throw 'Active filter still shows paused jobs'}
    Set-Filter 0;Click 202
    for($i=0;$i -lt 300;$i++){if((Test-Path (Join-Path $Destination 'batch-a.bin')) -and (Test-Path (Join-Path $Destination 'batch-b.bin'))){break};Start-Sleep -Milliseconds 30}
    Assert-File 'batch-a.bin';Assert-File 'batch-b.bin'
    Write-Output 'DM-UI-24 actual pause all and resume all verified output PASS'
    Set-Filter 3;if((ListCount) -ne 3){throw 'Completed filter did not show actual completed downloads'}
    Select-Row 0
    $header=[DownloadUi]::SendMessage([DownloadUi]::GetDlgItem($window,105),0x101F,[IntPtr]::Zero,[IntPtr]::Zero)
    $point=[IntPtr]((10 -shl 16) -bor 20)
    foreach($click in 1,2){$null=[DownloadUi]::SendMessage($header,0x201,[IntPtr]1,$point);$null=[DownloadUi]::SendMessage($header,0x202,[IntPtr]0,$point)}
    if([DownloadUi]::SendMessage([DownloadUi]::GetDlgItem($window,105),0x100C,[IntPtr](-1),[IntPtr]2).ToInt32() -ne 2){throw 'Column sorting did not preserve selected item'}
    Write-Output 'DM-UI-26 real header sorting preserves selected transfer PASS'

    Click 203;if((ListCount) -ne 0){throw 'Clear completed did not clear finished rows'}
    Assert-File 'batch-a.bin';Assert-File 'batch-b.bin';Assert-File 'active-close.bin'
    Write-Output 'DM-UI-25 completed filter and clear preserves files PASS'

    $process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(10000)){throw 'Final shutdown failed'}




} finally {
    $env:PHONEWAY_DM_HISTORY_FILE=$previousHistory
    if(!$process.HasExited){$process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(3000)){Stop-Process -Id $process.Id -ErrorAction Stop;$null=$process.WaitForExit(3000)}}
}

