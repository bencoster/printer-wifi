# User guide

From a USB stick in its box to a printer on Wi-Fi. No experience with networks
needed, but the programs have to be built first: only the tray app has
[an installer](app.md#install).

**You need**
- Windows 10 or 11, 64-bit
- A USB Wi-Fi adapter with the RTL8811AU chip and USB ID `0BDA:A811` ([how to check](hardware.md#is-my-adapter-the-right-one))
- A printer with a Wi-Fi (WPS) button

> [!IMPORTANT]
> While this project uses the adapter, Windows cannot use it for its own Wi-Fi. If it
> is your PC's only internet connection, use another adapter. You can
> [switch back](#give-the-adapter-back-to-windows) at any time.

## Which way should I connect?

![Home Wi-Fi needs the adapter once; the private network is run by the adapter](img/two-modes.svg)

| | Home Wi-Fi | Private Canon-Print |
|---|---|---|
| Choose it when | You have a router the printer can use | There is no router, or the printer should stay off it |
| Adapter | Only for the setup | Plugged in, with the program running |
| Who can reach the printer | Everything on your home network | Phones and laptops that join Canon-Print |
| Can this PC print? | Yes, over your home network | Not yet: the PC itself is not on the private network |

If in doubt, choose home Wi-Fi.

## 1. Get the programs

Install [LLVM](https://llvm.org), [CMake](https://cmake.org),
[Ninja](https://ninja-build.org) and the Windows SDK. Then, in PowerShell:

```powershell
git clone https://github.com/bencoster/printer-wifi
cd printer-wifi
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER="C:/Program Files/LLVM/bin/clang.exe" -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
```

Download the [firmware file](https://gitlab.com/kernel-firmware/linux-firmware/-/blob/main/rtw88/rtw8821a_fw.bin)
into the `firmware` folder. [Why it is not included](../firmware/README.md).

## 2. Lend the adapter to this project

Plug the adapter in. Open a terminal **as administrator** in the `printer-wifi` folder:

```powershell
build\driverctl.exe switch
```

This tells Windows to use its own general-purpose USB driver for this adapter. It is
needed once. Everything after this works without administrator rights.

Check that it hears something:

```powershell
build\radio_scan.exe firmware\rtw8821a_fw.bin
```

You should see networks nearby.

## 3a. Put the printer on your home Wi-Fi

```powershell
build\wps_setup.exe firmware\rtw8821a_fw.bin home
```

1. Pick your network from the list and type its password. Nothing appears as you
   type; that is intended.
2. When it says **Ready**, hold the printer's Wi-Fi button until its light flashes,
   then let go. You have 2 minutes.
3. Wait for **Done**. It names the printer that received the details.

You can now unplug the adapter and add the printer in Windows as usual.

**Not a Canon?** Name the maker, using one word of its name:

```powershell
build\wps_setup.exe firmware\rtw8821a_fw.bin home make=Epson
```

Your password goes only to a device that says it is of that make. If yours is
refused, the program shows what the printer calls itself; use a word from that. HP
printers, for example, may say `HP` or `Hewlett`.

## 3b. Or run the private network

**With the app:** build and start it as [described here](app.md#build-and-run). Choose
**Add a printer** and hold the printer's Wi-Fi button. Then point your phone's camera
at the code. The app's Help page shows this in motion.

**In a terminal:**

```powershell
mkdir state, logs
build\private_net.exe firmware\rtw8821a_fw.bin state\private_net.key logs\private_net.log
```

1. **Printer:** within 2 minutes, hold its Wi-Fi button until the light flashes.
   Any make is accepted.
2. **Phone or laptop:** choose **Canon-Print** and type the password from the screen.
   It uses only small letters and digits, and never `l`, `o`, `0` or `1`.
3. If the phone warns that there is no internet, choose to **stay connected**.

Ctrl+C stops the network. Next time, add `nowps` at the end: devices that joined
before come back by themselves.

### Find the printer on the phone

> [!NOTE]
> This is how it is meant to work. Finding the printer and printing over the private
> network are not tested yet.

With the phone on Canon-Print, open something to print and choose **Print**. The
phone asks the whole network for printers, and this program passes the question on.
The maker's own print app works the same way.

If the printer does not appear, add it by address where the app allows it. The
program shows the address next to `Address:` when the printer joins, for example
`192.168.77.11`.

## What the light means

| Light | Meaning |
|---|---|
| Slow blink | Waiting for a printer |
| Fast blink | A device is joining |
| Steady | Joined |
| Three flashes, then a pause | Problem |
| Off | Not running |

## When something goes wrong

| You see | Try this |
|---|---|
| `The adapter is missing, in use or failed` | Unplug it, plug it in, and run `build\driverctl.exe status`. The driver service should be `WINUSB`. Close any other program from this project |
| `firmware ... is missing or is not the expected file` | Download the [firmware file](../firmware/README.md) again, as a file and not as a web page |
| `Nobody took the details in time` | Stand next to the printer first, then start. Some printers need the button held for several seconds |
| `Two devices pressed their buttons at once` | Another WPS device was active nearby. Wait 2 minutes and try again |
| `Refused: ...` | The printer is of another make. See **Not a Canon?** above |
| Done, but the printer is not on the home network | Most often a mistyped password, or a network that is 5 GHz or WPA3 only. Run it again |
| `Wrong password` for a phone | Phones like to start with a capital letter. Use the eye symbol to check |
| The page comes out unfinished and the phone says the printer is blocked | The printer has stopped by itself: look at its lights, or at the app's Printers page. On a Canon, an empty ink tank does this. Replace the tank, then print again |
| A Canon ejects a blank page and stops with support code 2103 | It could not detect the paper size. Put the paper in straight, choose that size on the phone, press Resume/Cancel and print again. If it stays, turn off paper width detection in the Canon driver |
| Windows keeps a print waiting after the printer moved to Wi-Fi | Windows still sends it to the USB cable, or is set to print offline. The app's Printers page [shows and changes it](app.md#printing-from-windows) |
| The phone says the printer is offline | Canon-Print is there only while the app or `private_net` runs. Start it again; the printer comes back by itself. See [While it runs](app.md#while-it-runs) |
| A phone keeps leaving Canon-Print | It prefers a network with internet. Turn off "switch to mobile data" or "auto-reconnect" for its other networks while you print. The log says why it left |

## Give the adapter back to Windows

In a terminal as administrator:

```powershell
build\driverctl.exe restore
```

The adapter returns to the manufacturer's driver, if that is installed.

## Your privacy

- Your home password is never shown, saved or logged. It is sent once, encrypted, to
  one device, and you are told which.
- Nothing is sent over the internet, and there is no telemetry.
- `logs\private_net.log` lists hardware addresses and names of devices that joined.
  Remove those before sharing it.
- To change the private network's password, delete `state\private_net.key`. Every
  device then has to join again.
