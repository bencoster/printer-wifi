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

## Build and run

Needs the .NET 8 SDK besides the tools in the [README](../README.md#build-and-test). No packages
are downloaded.

```powershell
.\build-app.ps1
dist\PrinterWifi\PrinterWifi.exe
```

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
| Only private addresses, port 631, reading only | The search must not touch anything else |

The password reaches the app through the pipe. It is not in the settings or the log, and
Copy asks Windows to leave it out of the clipboard history.

## Tests

```powershell
dotnet run --project app-tests          # logic; no adapter needed
dotnet run --project app-tests -- find  # searches your networks, as the app does
```

`PrinterWifi.exe --picture network file.png` draws a page with made-up data and a
made-up password. The pictures here come from it.

## Not there yet

- An installer, and setup for the home network (use `wps_setup`)
- Printing from this PC over the private network
- Ink levels of printers on the private network that are not made by Canon
