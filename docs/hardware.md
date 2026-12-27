# Hardware: what is proven

This page separates what was seen working on real hardware from what should work.
Please keep it that way when you add yours.

## The reference adapter

| | |
|---|---|
| Chip | Realtek RTL8811AU |
| USB ID | `0BDA:A811` |
| Used as | 2.4 GHz access point, channels 1 to 11 or 13, 20 MHz, WPA2 with AES |
| Not used | 5 GHz, 802.11n and ac speeds, WPA3 |
| Firmware | `rtw8821a_fw.bin` 42.4.0 |
| PC | Windows 11, 64-bit |

This is a small, inexpensive, common type of USB stick. Prices were not compared, so
no claim is made that it is the cheapest one.

## Evidence

| Claim | Result on the reference adapter |
|---|---|
| Runs without a custom kernel driver | Yes: Microsoft's own WinUSB |
| Firmware loads, nearby networks are received | Yes: 5 of 5 runs, no malformed beacons |
| Other devices see the network | Yes: listed by an Android phone |
| Sent frames are acknowledged, and reports are truthful | Yes: 27 of 27 to devices nearby, 0 of 20 to an address that does not exist |
| A printer takes Wi-Fi details by its button | Yes: Canon iP8700 series, own network and home network |
| The printer joins the home network with them | Yes, and reports its status there |
| A phone joins the private network with the password | Yes: Android |
| The printer joins the private network | Yes, about 6 seconds after taking the details |
| Both come back by themselves after a restart | Yes, within 11 seconds |
| Both stay for 30 minutes | Yes, in one run of 30 minutes. The phone left by itself after 36 minutes (802.11 reason 3), cause unknown; the printer was still there. Nothing was printed meanwhile |
| The printer announces itself on the private network | Yes: IPP and AirPrint (`_universal._sub._ipp`), heard by the engine |
| A photo sent from a phone to the iP8700 over the private network | Yes: 1.95 MB in 9 s, nothing lost or resent |
| A full page printed over the private network | Not yet: the first try stopped after 2 cm, cause not recorded; the second was stopped by the printer, whose cyan tank was empty |
| A page printed over the home network | **Not confirmed:** one photo was started and stopped by a printer error, probably an empty ink tank |

## Printers

| Printer | Home Wi-Fi | Private network |
|---|---|---|
| Canon iP8700 series | Joined | Joined |
| Any other with a WPS button and 2.4 GHz | Should work, name its make with `make=` | Should work |

Not possible: printers that are 5 GHz only, accept WPA3 only, or have neither a WPS
button nor a way to type a password.

Tried another one? Please [open an issue](https://github.com/bencoster/printer-wifi/issues)
with the model, what worked and what the program said the printer calls itself.
**Leave out** passwords, serial numbers and hardware addresses.

## Is my adapter the right one?

The name on the box is no help: one product name is often sold with different chips.
Look at the USB ID instead. In PowerShell:

```powershell
Get-PnpDevice -PresentOnly | Where-Object InstanceId -like 'USB\VID_*' | Format-Table FriendlyName, InstanceId
```

| You see | Meaning |
|---|---|
| `USB\VID_0BDA&PID_A811` | The reference adapter |
| An ID in the list below | Same chip family. Needs [porting track A](porting.md#track-a-same-chip-another-usb-id) |
| Anything else | See the [porting guide](porting.md) |

**IDs that Linux 6.18 lists for the same chip family** (RTL8811AU and RTL8821AU).
None but the reference has been tried here.

| Maker in the Linux list | USB IDs |
|---|---|
| Realtek | `0BDA:0811` `0BDA:0820` `0BDA:0821` `0BDA:0823` `0BDA:8822` **`0BDA:A811`** |
| Buffalo | `0411:0242` `0411:029B` |
| D-Link | `2001:3314` `2001:3318` |
| Edimax | `7392:A811` `7392:A812` `7392:A813` `7392:B611` |
| ELECOM | `056E:4007` `056E:400E` `056E:400F` |
| Hawking | `0E66:0023` |
| I-O DATA | `04BB:0953` |
| Netgear | `0846:9052` |
| Obihai | `3823:6249` |
| Planex | `2019:AB32` |
| TP-Link | `2357:011E` `2357:011F` `2357:0120` |
| TRENDnet | `20F4:804B` |

> [!CAUTION]
> RTL8811**AU** and RTL8811**CU** differ by one letter and are different chips. The
> CU needs [track B](porting.md#track-b-another-realtek-usb-chip).
