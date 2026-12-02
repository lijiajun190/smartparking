param([string]$CompilerPath = 'tcc')
$ErrorActionPreference = 'Stop'
$projectDir = Split-Path $PSScriptRoot -Parent
$commonDir = Join-Path (Split-Path $projectDir -Parent) 'common'
$outputDir = Join-Path $PSScriptRoot 'build'
New-Item -ItemType Directory -Force -Path $outputDir | Out-Null
$protocolExe = Join-Path $outputDir 'gateway_tests.exe'
& $CompilerPath "-I$commonDir" "$PSScriptRoot/test_gateway.c" `
    "$commonDir/gateway_protocol.c" "$commonDir/gateway_monitor.c" "$commonDir/gateway_json.c" -o $protocolExe
if ($LASTEXITCODE -ne 0) { throw 'Gateway protocol compilation failed' }
& $protocolExe
if ($LASTEXITCODE -ne 0) { throw 'Gateway protocol tests failed' }
$linkExe = Join-Path $outputDir 'gateway_link_tests.exe'
& $CompilerPath '-DAPP_ENABLE_GSM=0' '-DAPP_ENABLE_GATEWAY=1' `
    "-I$commonDir" "-I$PSScriptRoot/io_mocks" "-I$projectDir/BSP" "-I$projectDir/App" "-I$projectDir/Services" `
    "$PSScriptRoot/test_gateway_link.c" "$projectDir/Services/gateway_link.c" `
    "$projectDir/BSP/bsp_uart_dispatch.c" "$commonDir/gateway_protocol.c" `
    "$commonDir/gateway_command.c" "$projectDir/App/parking_maintenance.c" -o $linkExe
if ($LASTEXITCODE -ne 0) { throw 'Gateway UART integration compilation failed' }
& $linkExe
if ($LASTEXITCODE -ne 0) { throw 'Gateway UART integration tests failed' }
$healthExe = Join-Path $outputDir 'recovery_gateway_tests.exe'
& $CompilerPath '-DAPP_ENABLE_GSM=0' '-DAPP_ENABLE_GATEWAY=1' "-I$projectDir/BSP" "-I$projectDir/App" `
    "$PSScriptRoot/test_recovery.c" "$projectDir/App/parking_store.c" "$projectDir/App/health_watch.c" -o $healthExe
if ($LASTEXITCODE -ne 0) { throw 'Gateway health supervision compilation failed' }
& $healthExe
if ($LASTEXITCODE -ne 0) { throw 'Gateway health supervision tests failed' }
$commandExe = Join-Path $outputDir 'command_tests.exe'
& $CompilerPath "-I$commonDir" "$PSScriptRoot/test_commands.c" `
    "$commonDir/gateway_protocol.c" "$commonDir/gateway_command.c" -o $commandExe
if ($LASTEXITCODE -ne 0) { throw 'Command protocol compilation failed' }
& $commandExe
if ($LASTEXITCODE -ne 0) { throw 'Command protocol tests failed' }
$maintenanceExe = Join-Path $outputDir 'maintenance_tests.exe'
& $CompilerPath "-I$PSScriptRoot/mocks" "-I$projectDir/BSP" "-I$projectDir/App" "-I$commonDir" `
    "$PSScriptRoot/test_maintenance.c" "$projectDir/App/parking_maintenance.c" `
    "$projectDir/App/parking_fsm.c" "$projectDir/App/slot_inputs.c" "$projectDir/App/billing.c" -o $maintenanceExe
if ($LASTEXITCODE -ne 0) { throw 'Maintenance compilation failed' }
& $maintenanceExe
if ($LASTEXITCODE -ne 0) { throw 'Maintenance tests failed' }
