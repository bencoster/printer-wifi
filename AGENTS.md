# Instructions for coding agents

This project turns a USB Wi-Fi adapter into a small access point for printers, in
user mode on Windows. Read this file, then only the document your task needs.

| Task | Read |
|---|---|
| Support another adapter, chip or PCIe card | [docs/porting.md](docs/porting.md) |
| Change behaviour | [docs/architecture.md](docs/architecture.md) |
| Know why something is the way it is, or what went wrong before | [docs/design.md](docs/design.md) |
| Know what is proven on hardware | [docs/hardware.md](docs/hardware.md) |

## Commands

```powershell
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER="C:/Program Files/LLVM/bin/clang.exe" -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
ctest --test-dir build -j8 --output-on-failure
.\build-app.ps1                    # the tray app, into dist\PrinterWifi
dotnet run --project app-tests     # its tests
.\build-installer.ps1              # dist\PrinterWifi-Setup.exe
.\installer\test-installer.ps1     # its test, in a folder of its own
```

The tests need no adapter and take under half a minute. Run one group by hand with a
case number, for example `build\test_private_net.exe 1`.

## Where things go

| Path | Holds | May depend on |
|---|---|---|
| `engine/include/radio.h` | The contract between the two halves | nothing |
| `engine/ap/`, `engine/net/` | Access point and addresses | `radio.h`, hostapd |
| `engine/radio/`, `engine/usb/` | Chip and USB | rtw88, the shim |
| `engine/linux_shim/` | Linux functions the driver expects | Windows |
| `engine/tools/` | The programs | all of the above |
| `app/`, `app-tests/` | The [tray app](docs/app.md) and its tests | `printerwifi-engine`, over a pipe |
| `installer/` | [Setup and uninstaller](docs/app.md#install), C# 5 | `app/`, as a zip file |
| `third_party/` | Upstream files | - |

## Rules

1. **Never edit `third_party/`.** Put differences in `engine/linux_shim`,
   `engine/radio/rtw_glue.c` or `engine/ap/hostap_config.h`.
2. **No GPL-only code.** Check the licence line of every file you bring in.
3. **`engine/ap` and `engine/net` must not learn which chip is in use.** If they
   have to, the contract is wrong: propose a change to `radio.h` first.
4. **Treat every length from the air or the USB as hostile.** Add a test with a
   damaged input for each new parser.
5. **Never log, print or commit passwords or keys.** `private_net` and
   the app show their own network's password on screen for the user, and
   `printerwifi-engine` gives it to the app through a pipe. There is no other exception.
   Take pictures of the app only with `--picture`, which uses a made-up password. Tests
   search the log for keys; keep them passing.
6. **Only `may_send()` in `wps_reg.c` decides whether Wi-Fi details go out.** Do not
   add a second path. Push button only; no PIN.
7. **The home password is typed by the user.** Never ask for it, pass it as an
   argument or read it from a file.
8. **Only one thread touches the driver.** Callbacks copy and return.
9. No hardware addresses, serial numbers, network names or user paths in commits,
   documents or issues.

## Ask the user first

- Before `driverctl switch` or `restore`: they need administrator rights and take the
  adapter away from Windows.
- Before transmitting. `ap_beacon`, `wps_setup` and `private_net` are on the air for
  everyone nearby. `radio_scan` only listens.
- Before opening a WPS window. For 2 minutes, a device nearby could take the details.
- Before moving a printer to another network. It leaves the one it is on.

## Done means

- All tests pass, and a new behaviour has a test that fails without it.
- A bug fix adds a row to "Notable bugs" in `docs/design.md`: symptom, root cause, fix.
- Hardware claims name the rung of the
  [proof ladder](docs/porting.md#the-proof-ladder) they reached. "Compiles" and
  "passes with simulated devices" are not "works".
- Documents that describe the changed behaviour are updated in the same commit.
