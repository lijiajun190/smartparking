param([string]$CompilerPath = 'tcc')
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path $PSScriptRoot -Parent
$out = Join-Path $PSScriptRoot 'build'
New-Item -ItemType Directory -Force -Path $out | Out-Null
foreach ($driver in 'rc522', 'oled') {
    $extraSources = @()
    if ($driver -eq 'oled') { $extraSources += "$projectRoot/BSP/oled_font.c" }
    $exe = Join-Path $out "$($driver)_driver_tests.exe"
    & $CompilerPath "-I$PSScriptRoot/driver_mocks" "-I$projectRoot/BSP" `
        "$PSScriptRoot/test_$($driver)_driver.c" "$projectRoot/BSP/bsp_$driver.c" @extraSources -o $exe
    if ($LASTEXITCODE -ne 0) { throw "$driver driver compilation failed" }
    & $exe
    if ($LASTEXITCODE -ne 0) { throw "$driver driver tests failed" }
}
$serviceExe = Join-Path $out 'peripheral_service_tests.exe'
& $CompilerPath "-I$PSScriptRoot/driver_mocks" "-I$projectRoot/BSP" "-I$projectRoot/App" "-I$projectRoot/Services" `
    "$PSScriptRoot/test_peripheral_services.c" "$projectRoot/App/parking_ui.c" "$projectRoot/Services/rfid_service.c" -o $serviceExe
if ($LASTEXITCODE -ne 0) { throw 'Peripheral service compilation failed' }
& $serviceExe
if ($LASTEXITCODE -ne 0) { throw 'Peripheral service tests failed' }
