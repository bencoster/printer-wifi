# Printer Wi-Fi

**Press the Wi-Fi button on your printer. A USB stick in your PC does the rest.**

This project turns a small Realtek USB Wi-Fi adapter into an access point with
push-button setup (WPS), as an ordinary Windows program. No router needed, no custom
kernel driver, no Linux underneath.

![Home Wi-Fi: the adapter is needed once. Private network: the adapter is the network](docs/img/two-modes.svg)

> [!NOTE]
> **Early, but real.** A Canon iP8700 and an Android phone have joined over the air.
> No full page printed over the private network is confirmed yet.
> [What exactly is proven](docs/hardware.md#evidence).

## Start here

| I want to | Read |
|---|---|
| Connect my printer | [User guide](docs/user-guide.md) |
| Use the tray app | [The tray app](docs/app.md) |
| Know if my adapter or printer works | [Hardware](docs/hardware.md) |
| Understand how it works | [Architecture](docs/architecture.md) |
| Make it run on another USB adapter or a PCIe card | [Porting guide](docs/porting.md) |
| Let an AI agent work on it | [AGENTS.md](AGENTS.md) |
| Know why it was built this way | [Design notes](docs/design.md) |

## The app

Runs the private network from an icon by the clock. Scan the code to join with a phone,
see which printers are there, and follow the animated help.

![The app's Network page: a Wi-Fi code comes out of a drawn printer](docs/img/app-network.png)

**[Download the installer](https://github.com/bencoster/printer-wifi/releases)** for Windows 10 or 11, 64-bit, or [build it yourself](docs/app.md#build-and-run).
It needs an RTL8811AU adapter and no administrator, except once to lend the adapter to the app.

## Home Wi-Fi in a minute

With an RTL8811AU adapter (USB ID `0BDA:A811`), the
[firmware file](firmware/README.md) in `firmware`, and the programs
[built](#build-and-test):

```powershell
build\driverctl.exe switch                                     # once, as administrator
build\wps_setup.exe firmware\rtw8821a_fw.bin home              # Canon
build\wps_setup.exe firmware\rtw8821a_fw.bin home make=Epson   # another make
```

Choose your network, type its password, hold the printer's Wi-Fi button. Then unplug
the adapter.

## Inside

![Layers from the programs, through the access point and the radio.h line, to the radio code, WinUSB and the adapter](docs/img/building-blocks.svg)

- **The Linux driver runs unmodified inside a Windows program,** on a layer of about
  900 lines that provides the parts of Linux it expects.
- **One header separates the network from the chip.** Everything above `radio.h`
  stays the same on other hardware.
- **Broadcasts become private copies.** Every device gets its own acknowledged,
  separately encrypted copy, so sleeping printers do not miss any.
- **One function decides whether a password goes out,** and checks every condition
  right before sending.
- **22 automated tests need no adapter.** Simulated printers and phones join, sleep,
  mistype, replay and send tens of thousands of damaged frames.

## Status

| Milestone | State |
|---|---|
| M0 Talk to the chip | Passed: the address read over WinUSB matches Windows |
| M1 Receive | Passed: beacons decoded in 5 of 5 runs, none malformed |
| M2 Transmit | Passed: a phone lists the network; nearby devices acknowledged 27 of 27 frames, a made-up address 0 of 20 |
| M3 Push button | Passed: the iP8700 took the details on the first try |
| M4 Home Wi-Fi | Joined, and reports its status there. A finished print is not confirmed |
| M5 Private network | Passed: an Android phone and the iP8700 stayed joined together for 30 minutes. The phone left by itself after 36 |
| M6 Private printing | Started: a phone sent a whole photo (1.95 MB in 9 s, nothing lost) to the iP8700, which then stopped with an empty ink tank. No full page yet |
| M7 App and installer | The tray app runs the network, and an installer adds, updates and removes it. No home Wi-Fi setup in it yet |

## Build and test

Needs LLVM clang, CMake, Ninja and the Windows 10 or 11 SDK. The build downloads
nothing, and the finished programs need only Windows and the firmware file.

```powershell
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER="C:/Program Files/LLVM/bin/clang.exe" -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
ctest --test-dir build -j8 --output-on-failure
```

<details>
<summary><b>All programs</b></summary>

| Program | Does |
|---|---|
| `driverctl status`, `switch`, `restore` | Shows or changes the adapter's Windows driver. `switch` and `restore` need administrator rights |
| `radio_probe [aa:bb:cc:dd:ee:ff]` | Reads the adapter's address and compares it |
| `radio_scan <firmware> [ms per channel] [log level]` | Lists nearby networks. Only listens |
| `ap_beacon <firmware> [seconds] [channel] [name]` | Shows a network name that nobody can join, to test sending |
| `wps_setup <firmware> home [log] [make=Canon]` | Gives a printer your home Wi-Fi details |
| `wps_setup <firmware> private [log]` | Gives out throw-away details, to test WPS only |
| `PrinterWifi` | [The tray app](docs/app.md). Starts `printerwifi-engine` |
| `private_net <firmware> <password file> <event log> [wps \| nowps] [seconds]` | Runs the private network |
| `led_demo <firmware> [seconds each]` | Shows all light patterns |

</details>

<details>
<summary><b>What it changes on your PC</b></summary>

- The adapter uses Microsoft's WinUSB driver until you run `driverctl restore`. The
  manufacturer's driver stays installed. `switch` also writes `DeviceInterfaceGUIDs`
  under the adapter's registry key; `restore` removes it.
- `state/private_net.key` holds the private network's password, encrypted for your
  Windows account. Neither it nor `logs/` is part of the repository.

</details>

## Contributing

The most useful things are small: try another adapter or printer and
[report what happened](https://github.com/bencoster/printer-wifi/issues). Leave out
passwords, serial numbers and hardware addresses.

## Licence and credits

[BSD-3-Clause](LICENSE). Not made or endorsed by Canon or Realtek; names are used
only to say what works with what.

Built on the work of others, included unmodified:
[rtw88](third_party/rtw88/README.md) from Linux 6.18 (Realtek Corporation, used under
its BSD-3-Clause option) and [hostapd](third_party/hostap/README.md) (Jouni Malinen and
contributors, BSD). Parts of `engine/radio/` are derived from rtw88. The firmware is
Realtek's and has [its own terms](firmware/README.md).
