param([string]$Executable)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../build").Path
$exe = if($Executable){(Resolve-Path -LiteralPath $Executable).Path}else{Join-Path $root 'Release\PhonewayFileUnpacker.exe'}
$source = Join-Path $root 'archive_test_artifacts\source.zip'
$destination = Join-Path $root ('ui-extract-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $destination | Out-Null
Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class UnpackerUi {
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr parent,int id);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr w,StringBuilder l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr w,string l);
}
'@
$process = Start-Process -FilePath $exe -ArgumentList @('"'+$source+'"','"'+$destination+'"') -PassThru
try {
    $null = $process.WaitForInputIdle(10000); $process.Refresh(); $window=$process.MainWindowHandle
    if ($window -eq [IntPtr]::Zero -or $process.MainWindowTitle -ne 'Phoneway File Unpacker') { throw 'Launch failed.' }
    function Click([int]$id){$null=[UnpackerUi]::SendMessage([UnpackerUi]::GetDlgItem($window,$id),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)}
    function Input([int]$id,[string]$value){$null=[UnpackerUi]::SendMessage([UnpackerUi]::GetDlgItem($window,$id),0xC,[IntPtr]::Zero,$value)}
    function Wait-Window($p){
        $null=$p.WaitForInputIdle(10000)
        for($n=0;$n -lt 150;$n++){$p.Refresh();if($p.MainWindowHandle -ne [IntPtr]::Zero -and $p.MainWindowTitle -eq 'Phoneway File Unpacker'){return $p.MainWindowHandle};Start-Sleep -Milliseconds 30}
        throw 'Native restart window did not appear'
    }
    function Count-Rows{[UnpackerUi]::SendMessage([UnpackerUi]::GetDlgItem($window,107),0x1004,[IntPtr]::Zero,[IntPtr]::Zero).ToInt32()}
    function Read-Text([int]$id) {
        $buffer=New-Object Text.StringBuilder 65536
        $null=[UnpackerUi]::SendMessage([UnpackerUi]::GetDlgItem($window,$id),0xD,[IntPtr]65536,$buffer)
        $buffer.ToString()
    }
    function Wait-Status([string]$expected) {
        for($i=0;$i -lt 100;$i++){ $actual=Read-Text 111; if($actual -match $expected){return $actual}; Start-Sleep -Milliseconds 50 }
        throw "Expected $expected; got $actual"
    }
    Write-Output "FU-UI-01 launch and list PASS - $(Wait-Status '2 entries listed')"
    $list=[UnpackerUi]::GetDlgItem($window,107)
    $header=[UnpackerUi]::SendMessage($list,0x101F,[IntPtr]::Zero,[IntPtr]::Zero)
    if($header -eq [IntPtr]::Zero -or [UnpackerUi]::SendMessage($header,0x1200,[IntPtr]::Zero,[IntPtr]::Zero).ToInt32() -ne 5 -or (Read-Text 206) -ne '2 checked / 2 extractable'){throw 'Firmware table or default checks missing'}
    Click 201;Input 113 'hello'
    Start-Sleep -Milliseconds 250
    if((Count-Rows) -ne 1 -or (Read-Text 206) -ne '0 checked / 2 extractable'){throw 'Filter/clear checks failed'}
    Click 200;Input 113 ''
    Start-Sleep -Milliseconds 250
    if((Count-Rows) -ne 2 -or (Read-Text 206) -ne '1 checked / 2 extractable'){throw 'Check selection not preserved across filtering'}
    $null=[UnpackerUi]::SendMessage($list,0x100,[IntPtr]0x24,[IntPtr]::Zero)
    Write-Output 'FU-UI-11 actual report columns and persistent checkbox filtering PASS' 
    $null=[UnpackerUi]::SendMessage($list,0x100,[IntPtr]0x20,[IntPtr]::Zero)
    $null=[UnpackerUi]::SendMessage($list,0x101,[IntPtr]0x20,[IntPtr]::Zero)
    if((Read-Text 206) -ne '0 checked / 2 extractable'){throw 'Individual checkbox toggle off failed'}
    $null=[UnpackerUi]::SendMessage($list,0x100,[IntPtr]0x20,[IntPtr]::Zero)
    $null=[UnpackerUi]::SendMessage($list,0x101,[IntPtr]0x20,[IntPtr]::Zero)
    if((Read-Text 206) -ne '1 checked / 2 extractable'){throw 'Individual checkbox toggle on failed'}
    Write-Output 'FU-UI-14 individual native checkbox keyboard operation PASS'

    $null=[UnpackerUi]::SendMessage([UnpackerUi]::GetDlgItem($window,103),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    $null=Wait-Status 'Preview loaded'
    if((Read-Text 112) -notmatch '48 65 6c 6c 6f 20 50 68.*Hello Ph' -or (Read-Text 112) -notmatch '6f 6e 65 77 61 79.*oneway'){throw 'Preview mismatch'}
    Write-Output 'FU-UI-02 preview PASS'
    $null=[UnpackerUi]::SendMessage([UnpackerUi]::GetDlgItem($window,120),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    $null=Wait-Status '2 files verified successfully'
    if((Read-Text 112) -notmatch 'INTEGRITY REPORT' -or (Get-ChildItem $destination -Force).Count){throw 'Integrity action wrote output or report missing'}
    Write-Output 'FU-UI-06 integrity report without extraction PASS'
    
    $null=[UnpackerUi]::SendMessage([UnpackerUi]::GetDlgItem($window,104),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    $null=Wait-Status '1 file extracted successfully'
    if((Get-Content -LiteralPath (Join-Path $destination 'folder\hello.txt') -Raw) -ne 'Hello Phoneway' -or (Test-Path (Join-Path $destination 'second.bin'))){throw 'Checked-only extraction hierarchy mismatch'}
    if((Read-Text 204) -notmatch '2 entries listed' -or (Read-Text 204) -notmatch 'Preview loaded' -or (Read-Text 204) -notmatch '2 files verified successfully' -or (Read-Text 204) -notmatch 'Extracted: folder/hello.txt' -or (Read-Text 204) -notmatch '1 file extracted successfully' -or (Read-Text 205) -notmatch '100%'){throw 'Actual operation log or final progress missing'}
    Write-Output 'FU-UI-12 actual operation log and completed progress PASS'
    Click 202;if(![UnpackerUi]::IsWindowVisible([UnpackerUi]::GetDlgItem($window,118))){throw 'Folder tree not shown'}
    Click 202;if([UnpackerUi]::IsWindowVisible([UnpackerUi]::GetDlgItem($window,118))){throw 'Folder tree not hidden'}
    Click 207;if((Read-Text 207) -ne 'Dark'){throw 'Light theme failed'};Click 207;if((Read-Text 207) -ne 'Light'){throw 'Dark theme failed'}
    Click 203;if((Read-Text 204) -ne ''){throw 'Log clear failed'}
    Write-Output 'FU-UI-13 folder tree toggle, themes and clear log PASS'
    Write-Output 'FU-UI-03 extract selected PASS'
    $process.CloseMainWindow()|Out-Null; if(!$process.WaitForExit(10000) -or $process.ExitCode -ne 0){throw "Shutdown failed, exit code $($process.ExitCode)"}
    Write-Output 'FU-UI-04 shutdown PASS'
    $locked=Join-Path $root 'archive_test_artifacts\locked.zip'
    $process=Start-Process -FilePath $exe -ArgumentList ('"{0}" "{1}"' -f $locked,$destination) -PassThru
    $null=$process.WaitForInputIdle(10000)
    for($attempt=0;$attempt -lt 100;$attempt++){$process.Refresh();if($process.MainWindowHandle -ne [IntPtr]::Zero){break};Start-Sleep -Milliseconds 20}
    $window=$process.MainWindowHandle
    $null=Wait-Status '1 entries listed'
    $null=[UnpackerUi]::SendMessage([UnpackerUi]::GetDlgItem($window,108),0xC,[IntPtr]::Zero,'phoneway-test')
    $null=[UnpackerUi]::SendMessage([UnpackerUi]::GetDlgItem($window,105),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    $null=Wait-Status '1 file extracted successfully'
    if((Get-Content -LiteralPath (Join-Path $destination 'locked.txt') -Raw) -ne 'secret fixture'){throw 'Password extraction mismatch'}
    Write-Output 'FU-UI-05 password and extract all PASS'
    $process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(10000) -or $process.ExitCode -ne 0){throw 'Second shutdown failed'}
    $super=Join-Path $root 'archive_test_artifacts/test-super.img'
    $process=Start-Process -FilePath $exe -ArgumentList ('"{0}" "{1}"' -f $super,$destination) -PassThru
    $window=Wait-Window $process
    $null=Wait-Status '2 entries listed'
    $null=[UnpackerUi]::SendMessage([UnpackerUi]::GetDlgItem($window,105),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    $null=Wait-Status '2 files extracted successfully'
    if((Get-FileHash (Join-Path $destination 'system_a.img')).Hash -ne (Get-FileHash (Join-Path $root 'archive_test_artifacts/super-system-reference.bin')).Hash){throw 'Super UI output mismatch'}
    Write-Output 'FU-UI-07 verified raw super extraction from actual UI PASS'
    $process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(10000) -or $process.ExitCode -ne 0){throw 'Super shutdown failed'}
    $large=Join-Path $root 'archive_test_artifacts/large.txt.gz'
    $process=Start-Process -FilePath $exe -ArgumentList ('"{0}" "{1}"' -f $large,$destination) -PassThru
    $window=Wait-Window $process
    $null=Wait-Status '1 entries listed'
    $null=[UnpackerUi]::SendMessage([UnpackerUi]::GetDlgItem($window,105),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    $null=[UnpackerUi]::SendMessage([UnpackerUi]::GetDlgItem($window,119),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    $null=Wait-Status 'Paused'
    Start-Sleep -Milliseconds 120
    if((Read-Text 111) -notmatch 'Paused' -or (Test-Path (Join-Path $destination 'large.txt'))){throw 'Pause did not prevent output finalization'}
    Write-Output 'FU-UI-08 pause live extraction PASS'
    $null=[UnpackerUi]::SendMessage([UnpackerUi]::GetDlgItem($window,119),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    $null=Wait-Status '1 file extracted successfully'
    if((Get-Item (Join-Path $destination 'large.txt')).Length -ne 110MB){throw 'Resumed extraction length mismatch'}
    Write-Output 'FU-UI-09 resume actual large extraction PASS'
    $process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(10000) -or $process.ExitCode -ne 0){throw 'Resume shutdown failed'}
    $ota=Join-Path $root 'archive_test_artifacts/payload.bin'
    $process=Start-Process -FilePath $exe -ArgumentList ('"{0}" "{1}"' -f $ota,$destination) -PassThru
    $window=Wait-Window $process
    $null=Wait-Status '1 entries listed'
    $null=[UnpackerUi]::SendMessage([UnpackerUi]::GetDlgItem($window,120),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    $null=Wait-Status '1 file verified successfully'
    $null=[UnpackerUi]::SendMessage([UnpackerUi]::GetDlgItem($window,105),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    $null=Wait-Status '1 file extracted successfully'
    if((Get-FileHash (Join-Path $destination 'system.img')).Hash -ne (Get-FileHash (Join-Path $root 'archive_test_artifacts/payload-system-reference.bin')).Hash){throw 'OTA UI partition mismatch'}
    Write-Output 'FU-UI-10 actual full OTA verification and extraction PASS'
    $process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(10000) -or $process.ExitCode -ne 0){throw 'OTA shutdown failed'}
    $unsupported=Join-Path $root 'archive_test_artifacts/mislabeled-super.ofp'
    $process=Start-Process -FilePath $exe -ArgumentList ('"{0}" "{1}"' -f $unsupported,$destination) -PassThru
    $window=Wait-Window $process
    $null=Wait-Status 'no supported Qualcomm trailer'
    if((Count-Rows) -ne 0 -or (Read-Text 204) -notmatch 'MediaTek or proprietary variants require a dedicated parser'){throw 'Unsupported format warning or empty table missing'}
    Click 213
    $null=Wait-Status 'Source SHA-256 calculated'
    if(!(Read-Text 112).Contains((Get-FileHash -LiteralPath $unsupported).Hash)){throw 'Source digest differs from independent reference'}
    Write-Output 'FU-UI-19 hash unavailable container PASS'
    Write-Output 'FU-UI-15 actual OFP refusal and operation log PASS'
    $process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(10000) -or $process.ExitCode -ne 0){throw 'Unsupported format shutdown failed'}

    $ofp=Join-Path $root 'archive_test_artifacts/synthetic-qc.ofp'
    $process=Start-Process -FilePath $exe -ArgumentList ('"{0}" "{1}"' -f $ofp,$destination) -PassThru
    $window=Wait-Window $process
    $null=Wait-Status 'encrypted manifest detected'
    if((Count-Rows) -ne 0){throw 'Encrypted manifest should require a credential'}
    $credential=[IO.File]::ReadAllText((Join-Path $root 'archive_test_artifacts/ofp-qc-test-credential.txt'))
    Input 108 $credential
    Click 212
    $null=Wait-Status '2 entries listed'
    if((Count-Rows) -ne 2 -or (Read-Text 204).Contains($credential)){throw 'OFP reload failed or credential was logged'}
    Input 113 'system_a'
    Start-Sleep -Milliseconds 250
    if((Count-Rows) -ne 1){throw 'Partition label filter failed'}
    Input 113 '0x100000000'
    Start-Sleep -Milliseconds 250
    if((Count-Rows) -ne 1){throw 'Device address filter failed'}
    Input 113 ''
    Start-Sleep -Milliseconds 250
    Write-Output 'FU-UI-20 automatic partition table, label and device address filters PASS'
    Write-Output 'FU-UI-16 authorized native QC reload and credential privacy PASS'
    Click 120
    $null=Wait-Status '2 files verified successfully'
    Click 105
    $null=Wait-Status '2 files extracted successfully'
    foreach($pair in @(@('ofp-system.img','ofp-system-reference.bin'),@('ofp-raw.bin','ofp-raw-reference.bin'))){
        if((Get-FileHash (Join-Path $destination $pair[0])).Hash -ne (Get-FileHash (Join-Path $root ('archive_test_artifacts/'+$pair[1]))).Hash){throw 'QC output mismatch'}
    }
    Write-Output 'FU-UI-17 actual native QC SHA-256 and extraction PASS'
    $process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(10000) -or $process.ExitCode -ne 0){throw 'QC shutdown failed'}
    $ops=Join-Path $root 'archive_test_artifacts/test-plain.ops'
    $process=Start-Process -FilePath $exe -ArgumentList ('"{0}" "{1}"' -f $ops,$destination) -PassThru
    $window=Wait-Window $process
    $null=Wait-Status '1 entries listed'
    if((Count-Rows) -ne 1 -or (Read-Text 112) -notmatch 'TEST_01'){throw 'OPS auto listing failed'}
    Click 104
    $null=Wait-Status '1 file extracted successfully'
    if([IO.File]::ReadAllText((Join-Path $destination 'boot-test.bin')) -ne 'Phoneway partition reference'){throw 'OPS output mismatch'}
    $process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(10000) -or $process.ExitCode -ne 0){throw 'OPS shutdown failed'}
    Write-Output 'FU-UI-21 compatible plaintext OPS auto listing and selected extraction PASS'
    $wrapper=Join-Path $root 'archive_test_artifacts/ofp-wrapper.ofp'
    $process=Start-Process -FilePath $exe -ArgumentList ('"{0}" "{1}"' -f $wrapper,$destination) -PassThru
    $window=Wait-Window $process
    $null=Wait-Status '1 entries listed'
    if((Read-Text 204) -notmatch 'OFP ZIP wrapper detected'){throw 'ZIP wrapper identification missing'}
    Click 105
    $null=Wait-Status '1 file extracted successfully'
    if([IO.File]::ReadAllText((Join-Path $destination 'ofp-wrapper.txt')) -ne 'Independent OFP ZIP wrapper'){throw 'OFP ZIP wrapper output mismatch'}
    Write-Output 'FU-UI-18 actual OFP ZIP wrapper extraction PASS'
    $process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(10000) -or $process.ExitCode -ne 0){throw 'ZIP wrapper shutdown failed'}

} finally {
    if(!$process.HasExited){$process.CloseMainWindow()|Out-Null;$null=$process.WaitForExit(3000)}
    foreach($name in @('boot-test.bin','folder\hello.txt','locked.txt','system_a.img','vendor_a.img','large.txt','system.img','ofp-system.img','ofp-raw.bin','ofp-wrapper.txt')){$file=Join-Path $destination $name;if(Test-Path -LiteralPath $file){Remove-Item -LiteralPath $file}}
    $folder=Join-Path $destination 'folder';if((Test-Path -LiteralPath $folder) -and (Get-ChildItem -LiteralPath $folder -Force).Count -eq 0){Remove-Item -LiteralPath $folder}
    if((Get-ChildItem -LiteralPath $destination -Force).Count -eq 0){Remove-Item -LiteralPath $destination}
}
