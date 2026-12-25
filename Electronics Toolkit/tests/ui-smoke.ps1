param([string]$Executable = (Join-Path $PSScriptRoot '..\build\Release\PhonewayElectronicsToolkit.exe'))
$ErrorActionPreference = 'Stop'
Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class ToolkitUi {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowEx(IntPtr parent, IntPtr after, string name, string text);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr parent, int id);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr hwnd, uint msg, IntPtr w, string l);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr hwnd, uint msg, IntPtr w, StringBuilder l);
    [DllImport("user32.dll")] public static extern int GetWindowLong(IntPtr hwnd, int index);
}
'@

$previousHistory=$env:PHONEWAY_ET_HISTORY_FILE
$env:PHONEWAY_ET_HISTORY_FILE=Join-Path (Resolve-Path "$PSScriptRoot/../build") ("ui-history-"+[Guid]::NewGuid().ToString("N")+".pth")
$process = Start-Process -FilePath (Resolve-Path -LiteralPath $Executable).Path -PassThru
$passed = 0
try {
    $null = $process.WaitForInputIdle(10000)
    $process.Refresh()
    $window = $process.MainWindowHandle
    if ($window -eq [IntPtr]::Zero -or $process.MainWindowTitle -ne 'Phoneway Electronics Toolkit') { throw 'Main window did not start.' }
    $nav = [ToolkitUi]::GetDlgItem($window,100)
    function Read-Result {
        $child = [IntPtr]::Zero
        do {
            $child = [ToolkitUi]::FindWindowEx($window,$child,'Edit',$null)
            if ($child -ne [IntPtr]::Zero -and ([ToolkitUi]::GetWindowLong($child,-16) -band 0x800)) {
                $buffer = New-Object Text.StringBuilder 2048
                $null = [ToolkitUi]::SendMessage($child,0xD,[IntPtr]2048,$buffer)
                return $buffer.ToString()
            }
        } while ($child -ne [IntPtr]::Zero)
        throw 'Result control not found.'
    }
    function Check-Result([string]$id,[string]$expected) {
        $actual = Read-Result
        if ($actual -notmatch $expected) { throw "$id expected '$expected', actual '$actual'" }
        Write-Output "$id PASS - $($actual -replace '\r?\n','; ')"
        $script:passed++
    }
    function Select-Calculator([int]$index) {
        $null = [ToolkitUi]::SendMessage($nav,0x186,[IntPtr]$index,[IntPtr]::Zero)
        $null = [ToolkitUi]::SendMessage($window,0x111,[IntPtr]0x10064,$nav)
    }
    Check-Result 'ET-UI-01 launch and default Ohm' 'Current\s+5 mA'
    Select-Calculator 1
    Check-Result 'ET-UI-02 resistor bands' '4\.7 k'
    Select-Calculator 2
    Check-Result 'ET-UI-03 divider' '8 V'
    Select-Calculator 3
    Check-Result 'ET-UI-04 LED' '30 mW'
    Select-Calculator 4
    Check-Result 'ET-UI-05 resistor networks' '68\.75'
    Select-Calculator 5
    Check-Result 'ET-UI-06 electrical power' '24 W'
    Select-Calculator 6
    Check-Result 'ET-UI-07 capacitor networks' '320'
    Select-Calculator 7
    Check-Result 'ET-UI-08 battery' '6 h'
    Select-Calculator 2
    $voltage = [ToolkitUi]::GetDlgItem($window,200)
    $null = [ToolkitUi]::SendMessage($voltage,0xC,[IntPtr]::Zero,'0')
    Check-Result 'ET-UI-09 invalid entry' 'Enter positive values'
    $null = [ToolkitUi]::SendMessage($voltage,0xC,[IntPtr]::Zero,'6')
    Check-Result 'ET-UI-10 live recalculation' '4 V'
    Select-Calculator 0
    $resistanceUnit=[ToolkitUi]::GetDlgItem($window,302)
    $null=[ToolkitUi]::SendMessage($resistanceUnit,0x14E,[IntPtr]1,[IntPtr]::Zero)
    $null=[ToolkitUi]::SendMessage($window,0x111,[IntPtr](0x10000+302),$resistanceUnit)
    Check-Result 'ET-UI-12 engineering unit selection' 'Resistance\s+1 M'
    Select-Calculator 1
    $multiplier=[ToolkitUi]::GetDlgItem($window,202)
    $null=[ToolkitUi]::SendMessage($multiplier,0x14E,[IntPtr]10,[IntPtr]::Zero)
    $null=[ToolkitUi]::SendMessage($window,0x111,[IntPtr](0x10000+202),$multiplier)
    Check-Result 'ET-UI-13 live resistor band selection' 'Resistance\s+4\.7'
    $search=[ToolkitUi]::GetDlgItem($window,101)
    $null=[ToolkitUi]::SendMessage($search,0xC,[IntPtr]::Zero,'EIA-96')
    if([ToolkitUi]::SendMessage($nav,0x18B,[IntPtr]::Zero,[IntPtr]::Zero).ToInt32() -ne 1){throw 'Search did not filter to EIA-96'}
    Select-Calculator 0
    Check-Result 'ET-UI-14 search and EIA-96' '49\.9 k'
    $null=[ToolkitUi]::SendMessage($search,0xC,[IntPtr]::Zero,'SMD Resistor Code')
    Select-Calculator 0
    $marking=[ToolkitUi]::GetDlgItem($window,200)
    $null=[ToolkitUi]::SendMessage($marking,0xC,[IntPtr]::Zero,'4R7')
    Check-Result 'ET-UI-15 SMD text code' 'Resistance\s+4\.7'
    $null=[ToolkitUi]::SendMessage([ToolkitUi]::GetDlgItem($window,111),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    Check-Result 'ET-UI-16 reset' 'Resistance\s+10 k'
    $null=[ToolkitUi]::SendMessage([ToolkitUi]::GetDlgItem($window,112),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    Check-Result 'ET-UI-17 recent calculation history' 'Recent calculations'
    $null=[ToolkitUi]::SendMessage([ToolkitUi]::GetDlgItem($window,112),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    Check-Result 'ET-UI-18 return to live result' 'Resistance\s+10 k'
    $null=[ToolkitUi]::SendMessage($search,0xC,[IntPtr]::Zero,'')
    $category=[ToolkitUi]::GetDlgItem($window,102)
    $null=[ToolkitUi]::SendMessage($category,0x14E,[IntPtr]5,[IntPtr]::Zero)
    $null=[ToolkitUi]::SendMessage($window,0x111,[IntPtr](0x10000+102),$category)
    if([ToolkitUi]::SendMessage($nav,0x18B,[IntPtr]::Zero,[IntPtr]::Zero).ToInt32() -ne 10){throw 'Semiconductor category filter mismatch'}
    Select-Calculator 1
    Check-Result 'ET-UI-19 category and Zener calculation' '460'
    Select-Calculator 6;Check-Result 'ET-UI-21 measured BJT gain' 'Measured DC gain\s+50'
    Select-Calculator 7;Check-Result 'ET-UI-22 Shockley diode thermal voltage' 'Thermal voltage\s+25\.852 mV'
    Select-Calculator 8;Check-Result 'ET-UI-23 MOSFET switching losses' 'Combined loss\s+1\.45 W'
    Select-Calculator 9;Check-Result 'ET-UI-24 rectifier ripple frequency' 'Ripple frequency\s+100 Hz'
    $null=[ToolkitUi]::SendMessage($category,0x14E,[IntPtr]0,[IntPtr]::Zero)
    $null=[ToolkitUi]::SendMessage($window,0x111,[IntPtr](0x10000+102),$category)
    $null=[ToolkitUi]::SendMessage($search,0xC,[IntPtr]::Zero,'PCB Thermal Trace Estimate')
    Select-Calculator 0;Check-Result 'ET-UI-25 thermal trace current estimate' 'Estimated current at existing width\s+2\.39156 A'
    $null=[ToolkitUi]::SendMessage($search,0xC,[IntPtr]::Zero,'Battery Calibration Interpolation')
    Select-Calculator 0;Check-Result 'ET-UI-26 battery calibration interpolation' 'Interpolated capacity\s+50 %'
    $null=[ToolkitUi]::SendMessage($search,0xC,[IntPtr]::Zero,'Loaded Voltage Divider')
    Select-Calculator 0;Check-Result 'ET-UI-27 loaded divider' 'Loaded voltage\s+6 V'

    $null=[ToolkitUi]::SendMessage($search,0xC,[IntPtr]::Zero,'Battery Load Test')
    Select-Calculator 0;Check-Result 'ET-UI-28 battery load test' 'Voltage sag\s+200 mV'
    $null=[ToolkitUi]::SendMessage($search,0xC,[IntPtr]::Zero,'Current Sense Shunt')
    Select-Calculator 0;Check-Result 'ET-UI-29 shunt amplifier' 'Amplifier output\s+1 V'
    $null=[ToolkitUi]::SendMessage($search,0xC,[IntPtr]::Zero,'DC Rail Leakage')
    Select-Calculator 0;Check-Result 'ET-UI-30 rail leakage' 'Leakage current\s+2 mA'
    $null=[ToolkitUi]::SendMessage($search,0xC,[IntPtr]::Zero,'USB Cable Load Test')
    Select-Calculator 0;Check-Result 'ET-UI-31 cable loss' 'Delivered power\s+9\.6 W'
    $process.CloseMainWindow() | Out-Null
    if (-not $process.WaitForExit(10000) -or $process.ExitCode -ne 0) { throw 'Application did not shut down normally.' }
    $passed++
    Write-Output 'ET-UI-11 graceful shutdown PASS'
    $process=Start-Process -FilePath (Resolve-Path -LiteralPath $Executable).Path -PassThru
    $null=$process.WaitForInputIdle(10000);$process.Refresh();$window=$process.MainWindowHandle
    $null=[ToolkitUi]::SendMessage([ToolkitUi]::GetDlgItem($window,112),0xF5,[IntPtr]::Zero,[IntPtr]::Zero)
    $history=[ToolkitUi]::FindWindowEx($window,[IntPtr]::Zero,'Edit',$null)
    $buffer=New-Object Text.StringBuilder 32768
    do {
      $history=[ToolkitUi]::FindWindowEx($window,$history,'Edit',$null)
      if($history -ne [IntPtr]::Zero -and ([ToolkitUi]::GetWindowLong($history,-16) -band 0x800)){break}
    }while($history -ne [IntPtr]::Zero)
    $null=[ToolkitUi]::SendMessage($history,0xD,[IntPtr]32768,$buffer)
    if($buffer.ToString() -notmatch 'Zener'){throw 'History from previous launch was not restored.'}
    $process.CloseMainWindow()|Out-Null;if(!$process.WaitForExit(10000)){throw 'Persistent history test shutdown failed'}
    $passed++;Write-Output 'ET-UI-20 persistent history across actual launches PASS'
    Write-Output "$passed UI cases passed."
} finally {
    $env:PHONEWAY_ET_HISTORY_FILE=$previousHistory
    if (-not $process.HasExited) { $process.CloseMainWindow() | Out-Null; $null = $process.WaitForExit(3000) }
}
