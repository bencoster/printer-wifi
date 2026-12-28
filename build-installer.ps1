# Builds dist\PrinterWifi-Setup.exe. Needs what build-app.ps1 needs; the compiler for the
# installer itself is part of Windows.
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$stage = 'build-app\setup'
$app = "$stage\app"
if (Test-Path $stage) { Remove-Item -Recurse $stage }
New-Item -ItemType Directory $app | Out-Null
& .\build-app.ps1 -Out $app
if ((Get-FileHash "$app\firmware\rtw8821a_fw.bin").Hash -ne '4693ece655044d96f81bd3f3e8db14dc352b493219c4fd0a75788a6fbd9eac3c') {
    throw 'This is not the expected firmware file. See firmware\README.md.'
}
New-Item -ItemType Directory "$app\licenses" | Out-Null
Copy-Item LICENSE "$app\licenses\printer-wifi-LICENSE.txt"
Copy-Item third_party\hostap\COPYING "$app\licenses\hostap-COPYING.txt"
Copy-Item third_party\hostap\README.upstream "$app\licenses\hostap-README.txt"
Copy-Item third_party\rtw88\LICENSE.BSD-3-Clause "$app\licenses\rtw88-LICENSE.txt"
Copy-Item firmware\README.md, firmware\LICENCE.rtlwifi-firmware.txt "$app\firmware"
# Settings and passwords must never be in here.
if ((Test-Path "$app\data") -or (Get-ChildItem $app -Recurse -Include *.key, *.pdb, log.txt, settings.json)) {
    throw 'A file is there that must not be given away.'
}
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory((Resolve-Path $app), "$PSScriptRoot\$stage\app.zip")
$version = (Get-Item "$app\PrinterWifi.dll").VersionInfo.FileVersion
@"
using System.Reflection;
[assembly: AssemblyTitle("Printer Wi-Fi Setup")]
[assembly: AssemblyProduct("Printer Wi-Fi")]
[assembly: AssemblyVersion("$version")]
[assembly: AssemblyInformationalVersion("$($version -replace '\.0$')")]
"@ | Set-Content "$stage\Version.cs"
$net = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319"
& "$net\csc.exe" /nologo /target:winexe /platform:x64 /optimize /warnaserror /out:dist\PrinterWifi-Setup.exe `
    /win32icon:app\app.ico /win32manifest:app\app.manifest "/resource:$stage\app.zip,app.zip" `
    /r:System.Windows.Forms.dll /r:System.Drawing.dll /r:Microsoft.CSharp.dll `
    /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll `
    installer\Setup.cs installer\Install.cs "$stage\Version.cs"
if ($LASTEXITCODE) { throw 'The installer did not build.' }
Write-Host "Done. dist\PrinterWifi-Setup.exe $version, SHA-256 $((Get-FileHash dist\PrinterWifi-Setup.exe).Hash.ToLower())"
