$ErrorActionPreference = 'Stop'
$source = $PSScriptRoot
$build = Join-Path $source 'build'

cmake -S $source -B $build -A x64
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
cmake --build $build --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw 'Release build failed.' }
ctest --test-dir $build -C Release --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'Calculation tests failed.' }

$executable = Join-Path $build 'Release\PhonewayElectronicsToolkit.exe'
Get-Item -LiteralPath $executable | Select-Object FullName, Length
Get-FileHash -LiteralPath $executable -Algorithm SHA256
Get-AuthenticodeSignature -LiteralPath $executable | Select-Object Status, StatusMessage
