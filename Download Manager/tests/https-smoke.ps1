param([string]$Executable=(Join-Path $PSScriptRoot '..\build\Release\PhonewayDownloadManager.exe'))
$ErrorActionPreference='Stop'
$build=(Resolve-Path "$PSScriptRoot/../build").Path
$destination=Join-Path $build ('https-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $destination | Out-Null
# A fixed upstream text file; the reference is the LICENSE from the pinned zlib 1.4 source tarball.
$expected='E32FF4E00D9D94930537635291DA39E7E612703334BF6FDE8C7F1686FE8A45A2'
$arguments='--destination "{0}" --url "https://raw.githubusercontent.com/madler/zlib/v1.4/LICENSE" --sha256 {1}' -f $destination,$expected
$previousHistory=$env:PHONEWAY_DM_HISTORY_FILE
$env:PHONEWAY_DM_HISTORY_FILE=Join-Path $destination "https-history.pth"
$process=Start-Process -FilePath (Resolve-Path -LiteralPath $Executable).Path -ArgumentList $arguments -PassThru
try {
    $file=Join-Path $destination 'LICENSE'
    for($attempt=0;$attempt -lt 200;$attempt++){if(Test-Path -LiteralPath $file){break};Start-Sleep -Milliseconds 100}
    if(!(Test-Path -LiteralPath $file) -or (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -ne $expected){throw 'HTTPS download failed or its SHA-256 did not match the pinned reference.'}
    Write-Output "DM-HTTPS-01 actual HTTPS transfer and SHA-256 PASS ($expected)"
    $process.Refresh();$process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(10000) -or $process.ExitCode -ne 0){throw 'HTTPS test shutdown failed.'}
    Write-Output 'DM-HTTPS-02 graceful shutdown PASS'
}finally{
    $env:PHONEWAY_DM_HISTORY_FILE=$previousHistory
    if(!$process.HasExited){$process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(3000)){Stop-Process -Id $process.Id -ErrorAction Stop;$null=$process.WaitForExit(3000)}}
}
