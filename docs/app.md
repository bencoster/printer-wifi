# The tray app

`PrinterWifi.exe` runs the private network from an icon by the clock. It is a .NET 8
WPF program that starts the native engine as a hidden child.

![The Network page with a Wi-Fi code to scan](img/app-network.png)

| Page | Shows |
|---|---|
| Network | Whether it runs, who is connected, a code that joins a phone, the password, and Add a printer |
| Printers | Printers on the private network, and those this PC can reach on other networks, with state and ink |
| Help | Three animated steps, and what to do when something fails |
| Settings | Start with Windows, network name and channel, new password, search range, adapter driver, log |

The icon's sheet is blue when the network runs, yellow while it starts or waits for a
printer's button, magenta after a problem and grey when off. Closing the window leaves
the app running; Exit in the icon's menu ends it.

## Install

![The installer: one page, asking how the printer is connected](img/setup.png)

1. Download `PrinterWifi-Setup.exe` from [Releases](https://github.com/bencoster/printer-wifi/releases) and open it.
2. Windows may warn about an unknown publisher, because the program is not signed.
   Compare its SHA-256 with the one on the release page, then choose **More info** and
   **Run anyway**.
3. If setup says that the .NET 8 Desktop Runtime (x64) is missing, follow its link.
4. Plug the adapter in. In the app, open Settings and set up the adapter driver. This
   is needed once and asks for an administrator.

| | |
|---|---|
| Where it goes | `%LOCALAPPDATA%\Programs\PrinterWifi`, for this user only |
| First time | Setup asks whether the printer is connected by Wi-Fi, USB cable or both. Settings can change the answer |
| Update | Open a newer installer. It closes the app and keeps the password and settings |
| Remove | Windows Settings, Installed apps. The password and settings stay unless you tick the box |
| Without questions | `PrinterWifi-Setup.exe /quiet`, with `/startup` to start with Windows, `/connection:wifi`, `usb` or `both`, and `"/dir:C:\folder"` for another place |

The firmware file is included, unmodified, with [Realtek's licence](../firmware/README.md).

## Build and run

Needs the .NET 8 SDK besides the tools in the [README](../README.md#build-and-test). No packages
are downloaded.

```powershell
.\build-app.ps1
dist\PrinterWifi\PrinterWifi.exe
```

`.\build-installer.ps1` makes `dist\PrinterWifi-Setup.exe` from the same parts, with the C#
compiler that is part of Windows. It stops if a password, a setting or a wrong firmware
file is among them.

The folder `dist\PrinterWifi` can be moved. It needs the .NET 8 Desktop Runtime.
Settings, password and log are in its `data` folder. To keep the password of
`private_net`, copy `state\private_net.key` there before the first start.

## While it runs

Canon-Print exists only while the app runs. When the app ends, every printer and phone
loses the network, and the phone reports the printer as offline. Start the app again:
devices that joined before come back by themselves.

- **Start it by double-click**, or switch on Start with Windows. An app started from a
  terminal may end when that terminal closes.
- **One program at a time can use the adapter.** Choose Exit in the icon's menu before
  you run `wps_setup` or `private_net`.
- **A printer has one Wi-Fi network at a time.** Once `wps_setup` has put it on the home
  Wi-Fi, it no longer joins Canon-Print, and needs neither the app nor the adapter to
  print. To bring it back, choose Add a printer and press its Wi-Fi button.

The log (Settings, or `data\log.txt`) tells why a printer went away:

| Line | Meaning |
|---|---|
| `app started`, `app closed` | The app was started, or ended by Exit or by Windows signing out |
| `app started` with no `app closed` before it | Something else ended the app the last time |
| `on-air` | The network is up |
| `joined`, `left` | A device came or went, with the reason it left |
| `printer`, `status` | A printer was recognised; its state, warnings, ink levels and support code |

## Printing from Windows

![The Printers page: Windows still sends prints to the USB cable, with a button to change it](img/app-printers.png)

Windows keeps sending prints where the printer was when it was set up. After a move from
USB to Wi-Fi, or a new address from the router, they wait for ever. The app compares
Windows' printers with where each printer really answers (`PrintQueues.cs`):

| The app finds | Its button |
|---|---|
| Windows still uses the USB port | **Print over Wi-Fi** changes the port. With *Both ways* it is **Add it over Wi-Fi**, which adds a second printer and leaves the USB one |
| Windows uses an address where nothing answers any more | **Use the new address** |
| *Use Printer Offline* is on, as Windows leaves it after a cable is unplugged | **Print again** switches it off |

It checks after each search on the Printers page. While it runs, it also asks the
printers it found before every 10 minutes, and shows one note by the clock for each new problem.
With *By USB cable* in Settings it does not check. Each button needs an administrator's
approval, because the change is for the whole PC. Prints go to port 9100 if the printer
takes them there, else by LPR, as the iP8700 does. The printer's driver must be
installed already.

Tried live: **Print again** on an iP8700. The change from USB was made on the same printer
with the same Windows commands by hand, and a photo then went through. The other buttons are
covered by tests of the decision and the commands only.

To keep the address from changing, reserve it for the printer in your router.

## Ink and errors

For a Canon on the private network, the Printers page shows its state, a bar for each
ink, and what is wrong, such as "Cyan ink is empty. Replace the tank." A note by the
clock appears once for each new problem. Point at a bar for its exact level.

All 74 support codes that [Canon lists for the iP8700](https://ij.manual.canon/ij/webmanual/ErrorCode/iP8700%20series/EN/ERR/err_contents0100.html)
are explained with what to do (`CanonCodes.cs`). Any other code is shown as its number.

The printer does not say which paper is loaded: its status, read in full
with A3 photo paper in the tray, has no size or type in it. It notices the wrong paper
only while feeding it, as code 2100 to 2103.

Tested with an iP8700: ready, printing and ink levels live, and recorded answers from an
empty tank and from code 2103. The texts of the other codes are not tried on a printer.

## How it is built

```mermaid
flowchart LR
    subgraph app["PrinterWifi.exe"]
        ui["Window and tray icon"] --> c["Controller"]
        c --> n["Network<br/>state in words"]
        f["PrinterFinder, Ipp"]
        ui --> f
    end
    c -- "stdin: wps, stop" --> e["printerwifi-engine.exe"]
    e -- "stdout: one JSON<br/>event a line" --> c
    e --> hw(["USB adapter"])
    f -- "mDNS, IPP" --> lan(["Other networks"])
    ui -- "asks for approval" --> d["driverctl.exe"]
```

| Choice | Reason |
|---|---|
| A child process on a pipe, not the Windows service and named pipe first planned | No administrator rights, and no other program can send it commands. The engine ends when its input closes, so it never outlives the app |
| The code follows the usual `WIFI:T:WPA;S:...;P:...;;` form | Phone cameras join from it |
| Own QR code and IPP readers | Small, tested, and no packages |
| Printers on the private network are asked by the engine (mDNS, `_ipp._tcp`) every 10 s until they answer | The PC itself is not on that network |
| A Canon on the private network is asked for its state and ink every 15 s (`net/canon.c`: BJNP status on UDP 8611, read only). The app hears of changes only | It tells about an empty tank, which otherwise shows only as a blocked job on the phone |
| On other networks, the app asks by mDNS, then tries addresses near printers Windows knows, and the range in Settings | A Wi-Fi with its own address range is not reached by mDNS |
| Own installer (`installer/`), one small .NET Framework program | Nothing to download to build it, and it runs before .NET 8 is there. It removes only files it put there |
| Only private addresses, port 631, reading only | The search must not touch anything else |

The password reaches the app through the pipe. It is not in the settings or the log, and
Copy asks Windows to leave it out of the clipboard history.

## Tests

```powershell
dotnet run --project app-tests          # logic; no adapter needed
dotnet run --project app-tests -- find  # searches your networks, as the app does
.\installer\test-installer.ps1           # installs, updates and removes a test copy
```

`PrinterWifi.exe --picture network file.png` draws a page with made-up data and a
made-up password. The pictures here come from it.

## Not there yet

- Setup for the home network (use `wps_setup`)
- A signed installer
- Printing from this PC over the private network
- Ink levels of printers on the private network that are not made by Canon
