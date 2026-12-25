$ErrorActionPreference='Stop'
$build=Join-Path $PSScriptRoot 'build'
cmake -S $PSScriptRoot -B $build -A x64
if($LASTEXITCODE){throw 'Configuration failed.'}
cmake --build $build --config Release --parallel
if($LASTEXITCODE){throw 'Release build failed.'}
ctest --test-dir $build -C Release --output-on-failure
if($LASTEXITCODE){throw 'Tests failed.'}
