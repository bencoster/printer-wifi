# Installs, updates and removes the app in a folder of its own, under another name.
# A real installation and a running app are left alone. Takes a few seconds.
param([string]$Setup = "$PSScriptRoot\..\dist\PrinterWifi-Setup.exe")
$ErrorActionPreference = 'Stop'
$id = 'PrinterWifiTest'
$root = Join-Path ([IO.Path]::GetTempPath()) "printer wifi test $PID"
$dir = "$root\app"
$key = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\$id"
$link = Join-Path ([Environment]::GetFolderPath('Programs')) "$id.lnk"
$run = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$failed = 0
function Test-That($what, $ok) { if (-not $ok) { Write-Host "FAIL $what"; $script:failed++ } }
function Invoke-Setup($exe, $more) {
    (Start-Process $exe -ArgumentList (@('/quiet', "/id:$id", "`"/dir:$dir`"") + $more) -Wait -PassThru -WindowStyle Hidden).ExitCode
}
function Get-RunValue { (Get-ItemProperty $run).$id }

New-Item -ItemType Directory $root | Out-Null
$exe = "$root\Setup.exe"
Copy-Item $Setup $exe
try {
    Test-That 'refuses an unknown answer' ((Invoke-Setup $exe '/connection:pigeon') -eq 1)
    Test-That 'installs' ((Invoke-Setup $exe '/connection:both') -eq 0)
    Test-That 'hands over the answer' ((Get-Content "$dir\data\connection.txt") -eq 'both')
    foreach ($f in 'PrinterWifi.exe', 'PrinterWifi.dll', 'printerwifi-engine.exe', 'driverctl.exe', 'Uninstall.exe',
        'firmware\LICENCE.rtlwifi-firmware.txt', 'licenses\hostap-COPYING.txt', 'licenses\rtw88-LICENSE.txt') { Test-That "has $f" (Test-Path "$dir\$f") }
    Test-That 'has the right firmware' ((Get-FileHash "$dir\firmware\rtw8821a_fw.bin").Hash -eq '4693ece655044d96f81bd3f3e8db14dc352b493219c4fd0a75788a6fbd9eac3c')
    Test-That 'is in the list of apps' ((Get-ItemProperty $key).DisplayName -eq 'Printer Wi-Fi')
    Test-That 'is in the Start menu' (Test-Path $link)
    Test-That 'does not start with Windows unasked' ($null -eq (Get-RunValue))

    'secret' | Set-Content "$dir\data\private_net.key"
    'mine' | Set-Content "$dir\own.txt"
    Test-That 'updates' ((Invoke-Setup $exe '/startup') -eq 0)
    Test-That 'keeps the password' ((Get-Content "$dir\data\private_net.key") -eq 'secret')
    Test-That 'starts with Windows' ((Get-RunValue) -eq "`"$dir\PrinterWifi.exe`" --tray")

    Test-That 'removes' ((Invoke-Setup "$dir\Uninstall.exe" '/uninstall') -eq 0)
    Start-Sleep 4
    Test-That 'program is gone' (-not (Test-Path "$dir\PrinterWifi.exe") -and -not (Test-Path "$dir\Uninstall.exe") -and -not (Test-Path "$dir\licenses"))
    Test-That 'password and own files stay' ((Test-Path "$dir\data\private_net.key") -and (Test-Path "$dir\own.txt"))
    Test-That 'entries are gone' (-not (Test-Path $key) -and -not (Test-Path $link) -and $null -eq (Get-RunValue))
    Test-That 'a second removal says no' ((Invoke-Setup $exe '/uninstall') -eq 1)
    Test-That 'refuses a folder with other files' ((Invoke-Setup $exe) -eq 1)

    Remove-Item -Recurse $dir
    Test-That 'installs again' ((Invoke-Setup $exe) -eq 0)
    New-Item -ItemType Directory "$dir\data" | Out-Null
    'secret' | Set-Content "$dir\data\private_net.key"
    Test-That 'removes all' ((Invoke-Setup "$dir\Uninstall.exe" '/uninstall', '/removedata') -eq 0)
    Start-Sleep 4
    Test-That 'folder is gone' (-not (Test-Path $dir))
}
finally {
    Remove-Item $key, $link, $root -Recurse -ErrorAction SilentlyContinue
    Remove-ItemProperty $run $id -ErrorAction SilentlyContinue
}
if ($failed) { throw "$failed checks failed." }
Write-Host 'installer: all passed'
