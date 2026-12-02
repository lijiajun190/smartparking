param([string]$CompilerPath = 'tcc')
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$common = Join-Path $root 'common'
$out = Join-Path $PSScriptRoot 'build'
$keyHeader = Join-Path $out 'ota_test_public.h'
if (!(Test-Path -LiteralPath $keyHeader)) { throw 'Run prepare_ota_fixtures.py first' }
$sources = @("$PSScriptRoot/test_ota.c", "$common/gateway_protocol.c", "$common/ota_crc.c", "$common/ota_store.c", "$common/ota_image.c", "$common/ota_boot_engine.c", "$common/vendor/micro-ecc/uECC.c", "$common/vendor/tinycrypt/src/sha256.c", "$common/ota_crypto_utils.c")
$flags = @("-I$common", "-I$common/vendor/micro-ecc", "-I$common/vendor/tinycrypt/include", "-I$out", '-DOTA_PUBLIC_KEY_HEADER="ota_test_public.h"', '-DuECC_PLATFORM=0', '-DuECC_WORD_SIZE=4', '-DuECC_SUPPORTS_secp160r1=0', '-DuECC_SUPPORTS_secp192r1=0', '-DuECC_SUPPORTS_secp224r1=0', '-DuECC_SUPPORTS_secp256k1=0', '-DuECC_SUPPORT_COMPRESSED_POINT=0', '-U_WIN32', '-U_WIN64')
$exe = Join-Path $out 'ota_tests.exe'
& $CompilerPath @flags @sources -o $exe
if ($LASTEXITCODE -ne 0) { throw 'OTA host compilation failed' }
& $exe $out
if ($LASTEXITCODE -ne 0) { throw 'OTA host tests failed' }
$appExe = Join-Path $out 'ota_app_tests.exe'
& $CompilerPath '-DAPP_ENABLE_OTA=1' '-DAPP_FIRMWARE_VERSION=0x10801' "-I$common" "-I$PSScriptRoot/io_mocks" "-I$root/SmartParking/App" "-I$root/SmartParking/BSP" `
    "$PSScriptRoot/test_ota_app.c" "$root/SmartParking/App/ota_app.c" "$common/ota_crc.c" "$common/ota_store.c" "$common/gateway_protocol.c" -o $appExe
if ($LASTEXITCODE -ne 0) { throw 'OTA application compilation failed' }
foreach ($scenario in 1..7) {
    & $appExe (Join-Path $out 'ota_good.pkg') $scenario
    if ($LASTEXITCODE -ne 0) { throw "OTA application scenario $scenario failed" }
}
$gatewayExe = Join-Path $out 'ota_gateway_tests.exe'
& $CompilerPath @flags "-I$PSScriptRoot/ota_mocks" "-I$root/esp32/components/gateway_app/include" "-I$root/esp32/components/gateway_platform/include" `
    "$PSScriptRoot/test_ota_gateway.c" "$root/esp32/components/gateway_app/gateway_ota.c" `
    "$root/esp32/components/gateway_platform/https_download.c" "$root/esp32/components/gateway_platform/firmware_store.c" `
    "$root/esp32/components/gateway_platform/gateway_diagnostics.c" `
    "$common/gateway_protocol.c" "$common/ota_crc.c" "$common/ota_store.c" "$common/ota_image.c" "$common/ota_boot_engine.c" `
    "$common/vendor/micro-ecc/uECC.c" "$common/vendor/tinycrypt/src/sha256.c" "$common/ota_crypto_utils.c" -o $gatewayExe
if ($LASTEXITCODE -ne 0) { throw 'OTA gateway compilation failed' }
& $gatewayExe $out
if ($LASTEXITCODE -ne 0) { throw 'OTA gateway tests failed' }
$noKeyFlags = @($flags | Where-Object { $_ -notlike '-DOTA_PUBLIC_KEY_HEADER=*' })
$noKeyExe = Join-Path $out 'ota_no_key_tests.exe'
& $CompilerPath @noKeyFlags "$PSScriptRoot/test_ota_nokey.c" "$common/gateway_protocol.c" "$common/ota_crc.c" "$common/ota_image.c" `
    "$common/vendor/micro-ecc/uECC.c" "$common/vendor/tinycrypt/src/sha256.c" "$common/ota_crypto_utils.c" -o $noKeyExe
if ($LASTEXITCODE -ne 0) { throw 'Unconfigured-key test compilation failed' }
& $noKeyExe (Join-Path $out 'ota_good.pkg')
if ($LASTEXITCODE -ne 0) { throw 'Unconfigured-key test failed' }
