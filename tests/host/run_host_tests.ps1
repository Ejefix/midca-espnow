# Build and run the host unit tests (no ESP-IDF / hardware required).
# Usage: powershell -ExecutionPolicy Bypass -File tests\host\run_host_tests.ps1
$ErrorActionPreference = 'Stop'

$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$repo = Split-Path -Parent (Split-Path -Parent $here)

$gxx = Get-Command g++ -ErrorAction SilentlyContinue
if ($gxx) {
    $compiler = $gxx.Source
} elseif (Test-Path 'D:\QT\Tools\mingw1310_64\bin\g++.exe') {
    $compiler = 'D:\QT\Tools\mingw1310_64\bin\g++.exe'
} else {
    throw 'g++ not found in PATH (install MinGW-w64 or add it to PATH).'
}

$buildDir = Join-Path $here 'build'
New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
$exe = Join-Path $buildDir 'espnow_host_tests.exe'

$sources = @(
    (Join-Path $here 'test_main.cpp'),
    (Join-Path $here 'test_manager_channel_scan.cpp'),
    (Join-Path $here 'test_network_command_builder.cpp'),
    (Join-Path $here 'stubs\ed25519_stub.cpp'),
    (Join-Path $repo 'components\espnow\src\network_command_builder.cpp'),
    (Join-Path $repo 'components\espnow\src\manager_channel_scan.cpp')
)

Write-Host "[host] compiler: $compiler"
& $compiler -std=c++17 -Wall -Wextra `
    -I (Join-Path $repo 'components\espnow\include') `
    -I (Join-Path $repo 'components\espnow\private_include') `
    -I $here `
    -I (Join-Path $here 'stubs') `
    $sources -o $exe
if ($LASTEXITCODE -ne 0) {
    throw "host test build failed (exit $LASTEXITCODE)"
}

& $exe
$rc = $LASTEXITCODE
if ($rc -eq 0) {
    Write-Host '[host] PASSED'
} else {
    Write-Host "[host] FAILED (exit $rc)"
}
exit $rc
