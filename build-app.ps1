# Builds the engine and the tray app into dist\PrinterWifi, ready to run from there.
# Needs LLVM clang, CMake, Ninja, the Windows SDK and the .NET 8 SDK.
param([string]$Out = 'dist\PrinterWifi')
$ErrorActionPreference = 'Stop'
$env:DOTNET_CLI_TELEMETRY_OPTOUT = '1'
Set-Location $PSScriptRoot
cmake -S . -B build-app -G Ninja '-DCMAKE_C_COMPILER=C:/Program Files/LLVM/bin/clang.exe' -DCMAKE_BUILD_TYPE=RelWithDebInfo
if ($LASTEXITCODE) { throw 'CMake failed.' }
cmake --build build-app --target printerwifi-engine driverctl
if ($LASTEXITCODE) { throw 'The engine did not build. If the app is running from here, exit it first.' }
dotnet publish app -c Release -o $out --nologo -v quiet
if ($LASTEXITCODE) { throw 'The app did not build. If it is running from here, exit it first.' }
Copy-Item build-app\printerwifi-engine.exe, build-app\driverctl.exe $out
New-Item -ItemType Directory -Force "$out\firmware" | Out-Null
if (Test-Path firmware\rtw8821a_fw.bin) { Copy-Item firmware\rtw8821a_fw.bin "$out\firmware" }
else { Write-Warning 'The firmware file is missing. See firmware\README.md.' }
Write-Host "Done: $Out\PrinterWifi.exe"
