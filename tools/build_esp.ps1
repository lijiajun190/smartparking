param(
    [Parameter(Mandatory=$true)][string]$ProfilePath,
    [Parameter(Mandatory=$true)][string]$ProjectPath,
    [Parameter(Mandatory=$true)][string]$BuildPath,
    [Parameter(Mandatory=$true)][string]$ConfigPath
)
$ErrorActionPreference = 'Stop'
. $ProfilePath
$env:PYTHONUTF8 = '1'
Set-Location -LiteralPath $ProjectPath
idf.py -B $BuildPath -D "SDKCONFIG=$ConfigPath" build
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
