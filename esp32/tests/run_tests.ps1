param([string]$CompilerPath = 'tcc')
$ErrorActionPreference = 'Stop'
$espRoot = Split-Path $PSScriptRoot -Parent
$commonRoot = Join-Path (Split-Path $espRoot -Parent) 'common'
$out = Join-Path $PSScriptRoot 'build'
New-Item -ItemType Directory -Force -Path $out | Out-Null
foreach ($commands in 1, 0) {
    $executable = Join-Path $out "command_service_$commands.exe"
    & $CompilerPath "-DCONFIG_PARKING_ENABLE_COMMANDS=$commands" "-I$PSScriptRoot/mocks" `
        "-I$espRoot/components/gateway_app/include" "-I$espRoot/components/gateway_app/private" `
        "-I$espRoot/components/gateway_platform/include" "-I$commonRoot" `
        "$PSScriptRoot/test_gateway_commands.c" "$espRoot/components/gateway_app/gateway_commands.c" `
        "$commonRoot/gateway_protocol.c" "$commonRoot/gateway_monitor.c" "$commonRoot/gateway_command.c" `
        "$espRoot/components/gateway_platform/gateway_diagnostics.c" `
        -o $executable
    if ($LASTEXITCODE -ne 0) { throw 'ESP32 command service compilation failed' }
    & $executable
    if ($LASTEXITCODE -ne 0) { throw 'ESP32 command service tests failed' }
}
$platformExe = Join-Path $out 'platform_tests.exe'
& $CompilerPath "-I$espRoot/components/gateway_platform/include" `
    "$PSScriptRoot/test_gateway_platform.c" "$espRoot/components/gateway_platform/gateway_settings.c" `
    "$espRoot/components/gateway_platform/gateway_health_state.c" -o $platformExe
if ($LASTEXITCODE -ne 0) { throw 'ESP32 platform compilation failed' }
& $platformExe
if ($LASTEXITCODE -ne 0) { throw 'ESP32 platform tests failed' }
$supervisorExe = Join-Path $out 'supervisor_tests.exe'
& $CompilerPath "-I$PSScriptRoot/mocks" "-I$espRoot/components/gateway_platform/include" `
    "$PSScriptRoot/test_gateway_supervisor.c" "$espRoot/components/gateway_platform/gateway_health.c" `
    "$espRoot/components/gateway_platform/gateway_health_state.c" `
    "$espRoot/components/gateway_platform/gateway_diagnostics.c" -o $supervisorExe
if ($LASTEXITCODE -ne 0) { throw 'ESP32 supervisor compilation failed' }
& $supervisorExe
if ($LASTEXITCODE -ne 0) { throw 'ESP32 supervisor tests failed' }
$diagnosticsExe = Join-Path $out 'diagnostics_tests.exe'
& $CompilerPath "-I$PSScriptRoot/mocks" "-I$espRoot/components/gateway_platform/include" `
    "$PSScriptRoot/test_gateway_diagnostics.c" "$espRoot/components/gateway_platform/gateway_diagnostics.c" -o $diagnosticsExe
if ($LASTEXITCODE -ne 0) { throw 'ESP32 diagnostics compilation failed' }
& $diagnosticsExe
if ($LASTEXITCODE -ne 0) { throw 'ESP32 diagnostics tests failed' }
$uartExe = Join-Path $out 'uart_diagnostic_tests.exe'
& $CompilerPath "-I$PSScriptRoot/mocks" "-I$espRoot/components/gateway_platform/include" `
    "$PSScriptRoot/test_uart_diagnostics.c" "$espRoot/components/gateway_platform/uart_port.c" `
    "$espRoot/components/gateway_platform/gateway_diagnostics.c" -o $uartExe
if ($LASTEXITCODE -ne 0) { throw 'UART diagnostic compilation failed' }
& $uartExe
if ($LASTEXITCODE -ne 0) { throw 'UART diagnostic tests failed' }
$telemetryExe = Join-Path $out 'telemetry_tests.exe'
& $CompilerPath "-I$PSScriptRoot/mocks" "-I$espRoot/components/gateway_app/include" `
    "-I$espRoot/components/gateway_app/private" "-I$espRoot/components/gateway_platform/include" "-I$commonRoot" `
    "$PSScriptRoot/test_gateway_telemetry.c" "$espRoot/components/gateway_app/gateway_telemetry.c" `
    "$espRoot/components/gateway_platform/gateway_diagnostics.c" "$commonRoot/gateway_protocol.c" `
    "$commonRoot/gateway_monitor.c" "$commonRoot/gateway_json.c" "$commonRoot/gateway_command.c" -o $telemetryExe
if ($LASTEXITCODE -ne 0) { throw 'Telemetry integration compilation failed' }
& $telemetryExe
if ($LASTEXITCODE -ne 0) { throw 'Telemetry integration tests failed' }
