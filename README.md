# Printer Wi-Fi

Makes a Realtek RTL8811AU USB adapter act as a small WPS router for a Canon
iP8700, natively on Windows. Design: [docs/design.md](docs/design.md).

## Status

| Milestone | State |
|---|---|
| M0 Talk to the chip | Passed 2026-12-27: MAC read over WinUSB matches Windows |
| M1 Receive | Passed 2026-12-27: firmware 42.4.0 runs, beacons decoded in 5 of 5 runs, 0 malformed |
| M2 Transmit | Passed 2026-12-27: a phone lists "Canon-Print"; nearby devices acknowledged 27 of 27 probe responses, a made-up address 0 of 20 |
| M3 WPS | Passed 2026-12-27: the iP8700 took the "Canon-Print" details on the first try and confirmed them. |
| M4 Home Wi-Fi | Joined 2026-12-27: the iP8700 took the home network's details, joined it and reports its status there over IPP while the adapter is off the air. The owner skipped the test page, so printing is not tested |
| M5 Private network | Built; passes with simulated devices and starts on the adapter. The 30 minutes with a phone and the iP8700 are still to do |
| M6 and later | Not started |

## Build and test

The build downloads nothing. Everything is in this repository, except that the
public copy leaves out the Realtek firmware file: see
[firmware/README.md](firmware/README.md).
Building needs LLVM clang, CMake, Ninja and the Windows 10/11 SDK. The finished
programs need only Windows itself and the firmware file in `firmware/`.

```powershell
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER="C:/Program Files/LLVM/bin/clang.exe" -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
ctest --test-dir build --output-on-failure
```

## Adapter driver

`driverctl` only touches USB `0BDA:A811`. `switch` and `restore` need an admin
terminal.

| Command | Effect |
|---|---|
| `build\driverctl.exe status` | Show the current driver |
| `build\driverctl.exe switch` | Use Microsoft's in-box WinUSB driver (needed by this app) |
| `build\driverctl.exe restore` | Go back to the Realtek driver, so Windows can use it for Wi-Fi |

`switch` also writes `DeviceInterfaceGUIDs` under the device's registry key, so
the app can find it. `restore` removes it.

`build\radio_probe.exe [aa:bb:cc:dd:ee:ff]` reads the adapter's MAC and compares it.

## Listen for networks

`build\radio_scan.exe firmware\rtw8821a_fw.bin [ms per channel] [log level]` loads
the firmware, listens on channels 1 to 13, lists the networks heard and powers
the radio down. It needs no admin rights and transmits nothing itself.

## Broadcast "Canon-Print"

`build\ap_beacon.exe firmware\rtw8821a_fw.bin [seconds] [channel] [name]` puts the
network on the air and answers devices that search for it. Nothing can join this
test network; use `private_net` for that.

## Give the printer Wi-Fi details

Run one of these, then hold the Canon's Wi-Fi button until its power light flashes.

| Command | The printer gets |
|---|---|
| `build\wps_setup.exe firmware\rtw8821a_fw.bin home` | Your home network: pick it, then type its password |
| `build\wps_setup.exe firmware\rtw8821a_fw.bin private` | A "Canon-Print" network with a throw-away password, to test WPS only |

The home password is not shown, saved or logged. It is sent, encrypted by WPS, to
the first device that says it is a Canon, and the program tells you which one.

## Run the private network

`build\private_net.exe firmware\rtw8821a_fw.bin state\private_net.key logs\private_net.log [wps | nowps] [seconds]`

It shows the network's name and password in the terminal, opens WPS for 2 minutes
(unless `nowps`), and runs until Ctrl+C or for the given seconds. Create the
folders `state` and `logs` first. A phone joins by typing the password; it will
say there is no internet, and should stay connected. Joining, addresses and
leaving are also written to the log file, which never holds the password.

Giving the Canon these details moves it off the home Wi-Fi. `wps_setup ... home`
moves it back.

## Status light

The adapter has one light, on or off only, so each state has its own rhythm.

| Light | Meaning |
|---|---|
| Slow blink | Waiting for the printer |
| Fast blink | Printer is joining |
| Steady | Joined |
| On, with a double wink | Printing |
| Three flashes, then a pause | Problem |
| Off | App is not running |

`build\led_demo.exe firmware\rtw8821a_fw.bin [seconds each]` shows them all.
`wps_setup` and `private_net` use waiting, joining, joined and problem. Printing needs a later
milestone.

## State outside this repository

- `state/private_net.key` (not in git) holds the private network's password,
  encrypted for this Windows user. Delete it to get a new password; every device
  must then be set up again.
- The adapter is bound to WinUSB. The Realtek package is `oem17.inf`
  (`netrtwlanu.inf` 1030.52.1216.2025) in the Windows driver store: keep it.
- `%USERPROFILE%\.printer-wifi\` and the WSL distribution `printer-wifi` are left
  over from the abandoned Linux approach. This app does not use them.

## Licence

BSD-3-Clause, see [LICENSE](LICENSE). Not made or endorsed by Canon or Realtek.

## Third-party code

- `third_party/rtw88/`: unmodified Linux 6.18 driver files (Realtek
  Corporation), used under their BSD-3-Clause option. Parts of `engine/radio/`
  are derived from the same driver.
- `third_party/hostap/`: unmodified hostapd files for WPS and WPA2 (Jouni Malinen and
  contributors), BSD licence.
- `firmware/`: Realtek firmware. Read [its note](firmware/README.md) before
  distributing this app.
