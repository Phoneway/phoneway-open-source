param([string]$Executable=(Join-Path $PSScriptRoot '..\build\Release\PhonewayDigitalWhiteboard.exe'),
      [string]$ScreenshotDirectory=(Join-Path $PSScriptRoot '..\..\verification\screenshots'))
$ErrorActionPreference='Stop'
$build=(Resolve-Path "$PSScriptRoot/../build").Path
$fixture=Join-Path $build ('classroom-ui-'+[Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $fixture | Out-Null
$document=Join-Path $fixture 'classroom.pwb'
$recovery=Join-Path $fixture 'recovery.pwb'
$exe=(Resolve-Path $Executable).Path
$screenRoot=(Resolve-Path $ScreenshotDirectory).Path
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class ClassroomUi {
  [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left,Top,Right,Bottom; }
  [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr parent,int id);
  [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr window);
  [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr window);
  [DllImport("user32.dll")] public static extern int GetWindowLong(IntPtr window,int index);
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr window,out Rect rect);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr window,out Rect rect);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr window,IntPtr dc,uint flags);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd,uint msg,IntPtr w,IntPtr l);
  [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr window,uint msg,IntPtr w,IntPtr l);
  [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr window,uint msg,IntPtr w,StringBuilder text);
}
"@
function Start-Board {
  $p=Start-Process -FilePath $exe -ArgumentList ('--document "{0}" --recovery "{1}"' -f $document,$recovery) -PassThru
  $null=$p.WaitForInputIdle(10000)
  for($i=0;$i -lt 150;$i++){$p.Refresh();if($p.MainWindowHandle -ne [IntPtr]::Zero){return $p};Start-Sleep -Milliseconds 50}
  throw 'Whiteboard did not launch'
}
function Control([int]$id){[ClassroomUi]::GetDlgItem($window,$id)}
function Visible([int]$id){[ClassroomUi]::IsWindowVisible((Control $id))}
function Text([int]$id){$buffer=[Text.StringBuilder]::new(1024);$null=[ClassroomUi]::SendMessage((Control $id),0xD,[IntPtr]1024,$buffer);$buffer.ToString()}
function Click([int]$id){if(!(Visible $id)){throw "Classroom control $id is not visible"};$null=[ClassroomUi]::SendMessage((Control $id),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)}
function Save-Board {$null=[ClassroomUi]::SendMessage($window,0x111,[IntPtr]113,[IntPtr]::Zero);if((Text 117) -ne 'Whiteboard saved.'){throw 'Save failed'}}
function Capture([string]$name) {
  Start-Sleep -Milliseconds 180
  $r=New-Object ClassroomUi+Rect
  if(![ClassroomUi]::GetWindowRect($window,[ref]$r)){throw 'Unable to find the native window'}
  $image=[Drawing.Bitmap]::new(($r.Right-$r.Left),($r.Bottom-$r.Top));$graphics=[Drawing.Graphics]::FromImage($image);$dc=$graphics.GetHdc()
  try {if(![ClassroomUi]::PrintWindow($window,$dc,2)){throw 'Native screenshot failed'}}
  finally {$graphics.ReleaseHdc($dc);$graphics.Dispose()}
  try {
    $button=New-Object ClassroomUi+Rect;$null=[ClassroomUi]::GetWindowRect((Control 202),[ref]$button)
    $px=[Math]::Max(0,$button.Left-$r.Left+[int](($button.Right-$button.Left)/2))
    $py=[Math]::Max(0,$button.Top-$r.Top+8)
    $pixel=$image.GetPixel($px,$py)
    if($pixel.R -lt 30 -or $pixel.B -lt 50){throw "Dock pixels were missing from $name"}
    $image.Save((Join-Path $screenRoot "$name.png"),[Drawing.Imaging.ImageFormat]::Png)
  }
  finally {$image.Dispose()}
}
function Close-Board {$process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(10000) -or $process.ExitCode -ne 0){throw 'Shutdown failed'}}
$null=[ClassroomUi]::SetThreadDpiAwarenessContext([IntPtr](-4))
$process=Start-Board
try {
  $window=$process.MainWindowHandle
  Start-Sleep -Milliseconds 400; if(([ClassroomUi]::GetWindowLong($window,-16) -band [int]::MinValue) -eq 0 -or !(Visible 202) -or (Visible 101)){throw "Fullscreen classroom workspace not active (style=$([ClassroomUi]::GetWindowLong($window,-16)), pen=$(Visible 202), editor=$(Visible 101))"}
  for($i=200;$i -le 216;$i++){if(!(Visible $i)){throw "Missing visible dock control: $i"}}
  Capture 'digital-whiteboard-classroom'
  Write-Output 'WB-UI-23 default fullscreen canvas and native dock PASS'
  Click 202
  if(!(Visible 240) -or !(Visible 260) -or !(Visible 275) -or !(Visible 254) -or !(Visible 218)){throw 'Pen palette missing controls'}
  if(!(Visible 307)){throw 'Extended ink row missing'}
  Click 306
  Click 263;Click 252
  if([ClassroomUi]::SendMessage((Control 104),0x400,[IntPtr]::Zero,[IntPtr]::Zero).ToInt32() -ne 12){throw 'Width selection failed'}
  Capture 'digital-whiteboard-pen-palette'
  Click 202
  $canvas=Control 116;$r=New-Object ClassroomUi+Rect;$null=[ClassroomUi]::GetClientRect($canvas,[ref]$r)
  $x=[int]($r.Right*.3);$y=[int]($r.Bottom*.3);$x2=$x+80;$y2=$y+40
  $null=[ClassroomUi]::SendMessage($canvas,0x201,[IntPtr]1,[IntPtr](($y -shl 16) -bor $x))
  $null=[ClassroomUi]::SendMessage($canvas,0x200,[IntPtr]1,[IntPtr](($y2 -shl 16) -bor $x2))
  $null=[ClassroomUi]::SendMessage($canvas,0x202,[IntPtr]0,[IntPtr](($y2 -shl 16) -bor $x2))
  if(![ClassroomUi]::IsWindowEnabled((Control 208))){throw 'Dock undo not enabled after drawing'}
  Save-Board;$data=[IO.File]::ReadAllBytes($document)
  if([BitConverter]::ToUInt32($data,22) -ne 0xfb755b -or [BitConverter]::ToSingle($data,26) -ne 12){throw 'Saved pen color or thickness did not match palette'}
  Write-Output 'WB-UI-24 pen palette selected color and thickness persisted PASS'
  Click 208;if(![ClassroomUi]::IsWindowEnabled((Control 209))){throw 'Dock undo failed'}
  Click 209;if(![ClassroomUi]::IsWindowEnabled((Control 208))){throw 'Dock redo failed'}
  Write-Output 'WB-UI-25 dock undo and redo PASS'
  Click 210;if(!(Visible 280) -or !(Visible 295)){throw 'Background panel missing controls'}
  if(!(Visible 283) -or !(Visible 284)){throw 'Extra papers missing'}
  Click 283
  Click 284
  Click 292;Click 281
  Capture 'digital-whiteboard-background-panel'
  Save-Board;$data=[IO.File]::ReadAllBytes($document)
  if([BitConverter]::ToUInt32($data,12) -ne 0x263b37 -or $data[16] -ne 1){throw 'Page background selection not saved'}
  Write-Output 'WB-UI-26 background palette and grid persisted PASS'
  Click 210;Click 214
  if((Text 212) -ne '2 / 2'){throw 'New page failed'}
  Click 211;if((Text 212) -ne '1 / 2'){throw 'Previous failed'}
  Click 213;if((Text 212) -ne '2 / 2'){throw 'Next failed'}
  foreach($key in @(33,33,34,34)){
    $null=[ClassroomUi]::PostMessage($window,0x100,[IntPtr]$key,[IntPtr]1)
    Start-Sleep -Milliseconds 160
    $expected=if($key -eq 33){'1 / 2'}else{'2 / 2'}
    if((Text 212) -ne $expected){throw 'Classroom page shortcut failed'}
  }
  Write-Output 'WB-UI-30 Page Up and Page Down with boundary checks PASS'
  Click 212;if(!(Visible 137) -or !(Visible 123)){throw 'Page gallery missing'}
  Click 212;Save-Board
  Write-Output 'WB-UI-27 classroom page navigation and thumbnail controls PASS'
  Click 215;if(([ClassroomUi]::GetWindowLong($window,-16) -band [int]::MinValue) -ne 0 -or !(Visible 202)){throw 'Windowed classroom failed'}
  Capture 'digital-whiteboard-classroom-windowed'
  Click 216;if(!(Visible 101) -or (Visible 202)){throw 'Editor switch failed'}
  $null=[ClassroomUi]::SendMessage($window,0x111,[IntPtr]216,[IntPtr]::Zero)
  if(!(Visible 202) -or (Visible 101)){throw 'Return to classroom failed'}
  Write-Output 'WB-UI-28 fullscreen and existing editor switching PASS'
  Close-Board
  $process=Start-Board;$window=$process.MainWindowHandle
  if((Text 212) -ne '2 / 2' -or !(Visible 202)){throw 'Reopen in classroom failed'}
  Click 211;if(![ClassroomUi]::IsWindowEnabled((Control 208))){throw 'Persisted drawing missing'}
  Close-Board;Write-Output 'WB-UI-29 saved classroom reopened and closed PASS'
}finally{
  if(!$process.HasExited){$process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(3000)){Stop-Process -Id $process.Id;$null=$process.WaitForExit(3000)}}
}
