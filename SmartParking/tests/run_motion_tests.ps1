param([string]$CompilerPath = 'tcc')
$ErrorActionPreference = 'Stop'
$projectDir = Split-Path $PSScriptRoot -Parent
$outputDir = Join-Path $PSScriptRoot 'build'
New-Item -ItemType Directory -Force -Path $outputDir | Out-Null
$executable = Join-Path $outputDir 'motion_tests.exe'
& $CompilerPath "-I$PSScriptRoot/mocks" "-I$projectDir/BSP" "-I$projectDir/App" `
    "$PSScriptRoot/test_motion.c" "$projectDir/BSP/bsp_stepper.c" "$projectDir/App/slot_inputs.c" `
    "$projectDir/App/safety.c" "$projectDir/App/parking_fsm.c" "$projectDir/App/billing.c" "$projectDir/App/health_watch.c" -o $executable
if ($LASTEXITCODE -ne 0) { throw 'Test compilation failed' }
& $executable
if ($LASTEXITCODE -ne 0) { throw 'Motion tests failed' }
$recoveryExecutable = Join-Path $outputDir 'recovery_tests.exe'
& $CompilerPath "-I$projectDir/BSP" "-I$projectDir/App" `
    "$PSScriptRoot/test_recovery.c" "$projectDir/App/parking_store.c" `
    "$projectDir/App/health_watch.c" -o $recoveryExecutable
if ($LASTEXITCODE -ne 0) { throw 'Recovery test compilation failed' }
& $recoveryExecutable
if ($LASTEXITCODE -ne 0) { throw 'Recovery tests failed' }
$applicationExecutable = Join-Path $outputDir 'application_tests.exe'
& $CompilerPath "-I$projectDir/App" "$PSScriptRoot/test_application.c" `
    "$projectDir/App/billing.c" "$projectDir/App/console_command.c" -o $applicationExecutable
if ($LASTEXITCODE -ne 0) { throw 'Application test compilation failed' }
& $applicationExecutable
if ($LASTEXITCODE -ne 0) { throw 'Application tests failed' }
$ioExecutable = Join-Path $outputDir 'io_tests.exe'
& $CompilerPath "-I$PSScriptRoot/io_mocks" "-I$projectDir/BSP" "-I$projectDir/App" `
    "$PSScriptRoot/test_io.c" "$projectDir/BSP/bsp_console.c" "$projectDir/BSP/bsp_sim800.c" `
    "$projectDir/BSP/bsp_uart_dispatch.c" "$projectDir/App/parking_status.c" "$projectDir/App/slot_inputs.c" `
    "$projectDir/App/parking_service.c" "$projectDir/App/parking_fsm.c" `
    "$projectDir/App/console_command.c" "$projectDir/App/billing.c" -o $ioExecutable
if ($LASTEXITCODE -ne 0) { throw 'IO integration test compilation failed' }
& $ioExecutable
if ($LASTEXITCODE -ne 0) { throw 'IO integration tests failed' }
$ioOffExecutable = Join-Path $outputDir 'io_gsm_off_tests.exe'
& $CompilerPath '-DAPP_ENABLE_GSM=0' "-I$PSScriptRoot/io_mocks" "-I$projectDir/BSP" "-I$projectDir/App" `
    "$PSScriptRoot/test_io.c" "$projectDir/BSP/bsp_console.c" "$projectDir/BSP/bsp_sim800.c" `
    "$projectDir/BSP/bsp_uart_dispatch.c" "$projectDir/App/parking_status.c" "$projectDir/App/slot_inputs.c" `
    "$projectDir/App/parking_service.c" "$projectDir/App/parking_fsm.c" `
    "$projectDir/App/console_command.c" "$projectDir/App/billing.c" -o $ioOffExecutable
if ($LASTEXITCODE -ne 0) { throw 'GSM-disabled IO test compilation failed' }
& $ioOffExecutable
if ($LASTEXITCODE -ne 0) { throw 'GSM-disabled IO tests failed' }
$recoveryOffExecutable = Join-Path $outputDir 'recovery_gsm_off_tests.exe'
& $CompilerPath '-DAPP_ENABLE_GSM=0' "-I$projectDir/BSP" "-I$projectDir/App" `
    "$PSScriptRoot/test_recovery.c" "$projectDir/App/parking_store.c" `
    "$projectDir/App/health_watch.c" -o $recoveryOffExecutable
if ($LASTEXITCODE -ne 0) { throw 'GSM-disabled recovery compilation failed' }
& $recoveryOffExecutable
if ($LASTEXITCODE -ne 0) { throw 'GSM-disabled recovery tests failed' }
$m1Executable = Join-Path $outputDir 'm1_tests.exe'
& $CompilerPath "-I$PSScriptRoot/io_mocks" "-I$projectDir/BSP" "-I$projectDir/App" `
    "$PSScriptRoot/test_m1.c" "$projectDir/BSP/bsp_buzzer.c" `
    "$projectDir/BSP/bsp_watchdog.c" "$projectDir/App/parking_status.c" "$projectDir/App/slot_inputs.c" -o $m1Executable
if ($LASTEXITCODE -ne 0) { throw 'M1 service test compilation failed' }
& $m1Executable
if ($LASTEXITCODE -ne 0) { throw 'M1 service tests failed' }
$timerExecutable = Join-Path $outputDir 'stepper_timer_tests.exe'
& $CompilerPath "-I$PSScriptRoot/timer_mocks" "-I$projectDir/BSP" `
    "$PSScriptRoot/test_stepper_timer.c" "$projectDir/BSP/bsp_stepper_timer.c" -o $timerExecutable
if ($LASTEXITCODE -ne 0) { throw 'Timer adapter test compilation failed' }
& $timerExecutable
if ($LASTEXITCODE -ne 0) { throw 'Timer adapter tests failed' }
$slotExecutable = Join-Path $outputDir 'slot_inputs_tests.exe'
& $CompilerPath "-I$PSScriptRoot/mocks" "-I$projectDir/BSP" "-I$projectDir/App" `
    "$PSScriptRoot/test_slot_inputs.c" "$projectDir/App/slot_inputs.c" `
    "$projectDir/App/parking_fsm.c" "$projectDir/App/billing.c" -o $slotExecutable
if ($LASTEXITCODE -ne 0) { throw 'Slot input test compilation failed' }
& $slotExecutable
if ($LASTEXITCODE -ne 0) { throw 'Slot input tests failed' }
