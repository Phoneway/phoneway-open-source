param([string]$Executable = (Join-Path $PSScriptRoot '..\build\Release\PhonewayShopManagement.exe'))
$ErrorActionPreference = 'Stop'
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class ShopUi {
  [DllImport("user32.dll")] public static extern IntPtr FindWindow(string cls, string title);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
}
"@
$data = Join-Path $env:TEMP 'phoneway-shop-ui.json'
if (Test-Path $data) { Remove-Item $data -Force }
$env:PHONEWAY_SHOP_FILE = $data
$process = Start-Process -FilePath $Executable -PassThru
try {
  $window = [IntPtr]::Zero
  for ($i = 0; $i -lt 40 -and $window -eq [IntPtr]::Zero; $i++) {
    Start-Sleep -Milliseconds 150
    $window = [ShopUi]::FindWindow('PhonewayShopManagement', 'Phoneway Shop Management')
  }
  if ($window -eq [IntPtr]::Zero) { throw 'Shop Management window did not open.' }
  Write-Output 'SM-UI-01 launch PASS - Shop Management window opened.'
} finally {
  if ($process -and -not $process.HasExited) {
    $window = [ShopUi]::FindWindow('PhonewayShopManagement', 'Phoneway Shop Management')
    if ($window -ne [IntPtr]::Zero) { [ShopUi]::PostMessage($window, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null }
    Start-Sleep -Milliseconds 400
    if (-not $process.HasExited) { Stop-Process -Id $process.Id -Force }
  }
  Remove-Item Env:PHONEWAY_SHOP_FILE -ErrorAction SilentlyContinue
}
