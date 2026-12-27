# Porting guide

For modders and AI agents who want this to run on another USB adapter or a PCI
Express card. Read [architecture.md](architecture.md) first. Agents: the working rules
are in [AGENTS.md](../AGENTS.md).

![Four tracks: same chip, other Realtek USB chip, other maker, PCI Express](img/porting-tracks.svg)

- [Pick a track](#pick-a-track)
- [The contract](#the-contract)
- [Can this chip do it at all?](#can-this-chip-do-it-at-all)
- [Track A: same chip, another USB ID](#track-a-same-chip-another-usb-id)
- [Track B: another Realtek USB chip](#track-b-another-realtek-usb-chip)
- [Track C: a chip from another maker](#track-c-a-chip-from-another-maker)
- [Track D: PCI Express](#track-d-pci-express)
- [The proof ladder](#the-proof-ladder)
- [Traps we fell into](#traps-we-fell-into)

## Pick a track

```mermaid
flowchart TD
    q1{"USB or<br/>PCI Express?"} -- "PCI Express, M.2" --> d["Track D"]
    q1 -- "USB" --> q2{"USB ID in the<br/>hardware.md list?"}
    q2 -- "yes" --> a["Track A"]
    q2 -- "no" --> q3{"Chip in Linux<br/>rtw88 with USB?"}
    q3 -- "yes" --> b["Track B"]
    q3 -- "no" --> c["Track C"]
```

Find the chip by USB ID, never by product name. Search the ID in the Linux source
under `drivers/net/wireless`; the file that contains it names the chip.

## The contract

[`engine/include/radio.h`](../engine/include/radio.h) is all the rest of the program
knows about hardware. A backend that keeps these promises needs no change above it.

| Function | Promise |
|---|---|
| `radio_open(firmware, cb, ctx)` | Radio on and receiving, or an error with everything undone |
| `radio_get_mac(mac)` | The adapter's own address. Fails once it is unplugged: this is how the program notices |
| `radio_set_channel(1..13)` | 20 MHz, usable on return |
| `radio_set_bssid(bssid)` | Before the beacon. The chip then acknowledges frames sent to this address |
| `radio_set_beacon(frame, len, tu)` | The chip repeats it unaided. Called again with changed content while running |
| `radio_tx(frame, len, cookie)` | Queues one 802.11 frame. If it returns 0, `tx_status` follows **exactly once** |
| `radio_set_led(state)` | Returns at once. May do nothing if there is no light |
| `radio_close()` | Transmits nothing more, answers every waiting frame, frees everything |

| Callback | Promise |
|---|---|
| `rx(frame, len, rssi)` | Whole frames with a good checksum, checksum removed. Encrypted frames arrive **still encrypted**, with their CCMP header and MIC |
| `tx_status(cookie, acked)` | `acked` is the truth from the air, not "handed to the chip" |

Errors are negative. After an unplug everything returns `-ENODEV` until it is closed
and opened again.

## Can this chip do it at all?

Answer these from the Linux driver before writing code. One "no" ends the port.

| Question | Where to look |
|---|---|
| Does it acknowledge frames to its own address in hardware as an access point? No program is fast enough | `NL80211_IFTYPE_AP` in the driver's `interface_modes` |
| Does it repeat a beacon by itself? | How the driver's `BSS_CHANGED_BEACON` is handled |
| Does it report whether a frame was acknowledged? | `IEEE80211_TX_STAT_ACK` |
| Can it leave encryption to software? | Keys are optional: look for `set_key` returning `-EOPNOTSUPP` |
| Does it pass on null-data and PS-Poll frames? | The receive filter. Without them, sleeping devices are lost |
| May its firmware and code be used here? | The licence line of **every** file. GPL-only code cannot be copied into this BSD project. Files marked `GPL-2.0 OR BSD-3-Clause`, `BSD` or `ISC` can |

## Track A: same chip, another USB ID

Only one file knows the USB ID: [`driverctl.c`](../engine/tools/driverctl.c). The rest
finds the adapter by the interface ID that `driverctl switch` registers.

1. Change `TARGET_ID` to your `USB\VID_xxxx&PID_yyyy`. If you want to support several,
   compare against a list, and keep the "exactly one adapter" check.
2. **RTL8821AU has Bluetooth as well.** Windows then lists several functions of one
   device, with `&MI_00` and so on in the ID. Bind WinUSB to the Wi-Fi function only.
   Linux matches it by class, subclass and protocol `FF/FF/FF`.
3. Run `driverctl switch`, then climb the [proof ladder](#the-proof-ladder).

The code, settings tables and firmware stay the same.

## Track B: another Realtek USB chip

Values read from Linux 6.18. "Report" is the format of the message that says whether a
frame was acknowledged.

| Chip | USB IDs in Linux | Shares code with ours | Processor | Send descriptor | Firmware |
|---|---|---|---|---|---|
| **RTL8811AU / 8821AU** (works) | 26 | - | 8051 | 40 bytes | `rtw8821a_fw.bin` |
| RTL8812AU | 34 | yes, `rtw88xxa.c` | 8051 | 40 bytes | `rtw8812a_fw.bin` |
| RTL8814AU | 14 | partly | 3081 | 40 bytes | `rtw8814a_fw.bin` |
| RTL8723DU | 2 | no | 8051 | 40 bytes | `rtw8723d_fw.bin` |
| RTL8811CU / 8821CU | 14 | no | 3081 | 48 bytes | `rtw8821c_fw.bin` |
| RTL8812BU / 8822BU | 35 | no | 3081 | 48 bytes | `rtw8822b_fw.bin` |
| RTL8812CU / 8822CU | 6 | no | 3081 | 48 bytes | `rtw8822c_fw.bin` |

**Start with the RTL8812AU.** It has the most in common with the chip that works.

| Step | File | What to do |
|---|---|---|
| 1 | `third_party/rtw88/` | Add the chip's `rtw8xxx.c`, `.h`, `_table.c`, `_table.h` from the **same Linux version**, unmodified. CMake picks up new `.c` files |
| 2 | `engine/linux_shim/` | Build. Add any missing Linux function here, never in the driver file |
| 3 | `engine/radio/rtw_glue.c` | `bring_up()` sets `rtwdev->chip = &rtw8821a_hw_spec`. Use the new chip's |
| 4 | `engine/radio/firmware.c` | Replace the SHA-256, and the 64 KB limit if the file is larger |
| 5 | `rtw_glue.c`: `op_interface_cfg`, `op_rx_agg` | Compare with `rtw_usb_interface_cfg()` and `rtw_usb_dynamic_rx_agg()` in Linux `usb.c`. The 8814A, 8821C, 8822B and 8822C use variant 1; the 8723D uses none |
| 6 | `rtw_glue.c`: `op_firmware_page` | Used by chips with the 8051 processor. Those with the 3081 load through `write_data_rsvd_page` |
| 7 | `engine/radio/rtw_ap.c`: `queue_to_pipe` | Follows the chip's `rqpn_table`. Check it against the number of USB endpoints |
| 8 | `rtw_ap.c`: `ap_tx_report`, and `on_item` in `rtw_glue.c` | Ours reads report format V0 in message `C2H_CCX_TX_RPT`. Others send `C2H_CCX_RPT` in format V1 |
| 9 | `rtw_ap.c`: `port0`, `ap_start` | Compare the register addresses with `rtw_vif_port[0]` and the access point start in Linux `mac80211.c` |
| 10 | `engine/radio/rx_split.c` | The receive descriptor is 24 bytes on all of these. Check the length and shift bits all the same |
| 11 | `driverctl.c` | The USB ID, as in track A |
| 12 | `engine/tests/radio/` | `test_rtw_tables` and `test_radio_tx` name our chip. Run them for the new one too |

To support two chips in one program, choose the chip, firmware hash and variants from
the USB ID in one table. Do not scatter `if (chip == ...)`.

## Track C: a chip from another maker

Keep `radio.h`, `radio.c`'s threading and `usb_dev.c`. Write a sibling to
`rtw_glue.c` that offers the functions in [`rtw_glue.h`](../engine/radio/rtw_glue.h):
start, stop, MAC, channel, BSSID, beacon, transmit, poll and light.

Two ways to fill it:

| Way | Choose it when |
|---|---|
| Compile the Linux driver unmodified against `engine/linux_shim`, as we do | Its licence allows it and it is separate from the rest of Linux |
| Write a small driver from public documentation | The driver is GPL-only, or drags in much more than the radio |

Do not translate GPL-only code line by line; the result is still under the GPL.

## Track D: PCI Express

**This cannot be done the way the USB adapter is done.** Windows has a ready-made,
signed driver that lets a program talk to a USB device (WinUSB). It has none for PCI
Express, and for good reason: such a card reads and writes the PC's memory by itself.

```mermaid
flowchart LR
    subgraph usb["USB, today"]
        e1["engine"] --> w["WinUSB<br/>ships with Windows"] --> s["USB adapter"]
    end
    subgraph pcie["PCI Express, to be built"]
        e2["engine"] --> k["your kernel driver<br/>signed, with IOMMU limits"] --> c["card"]
    end
```

| Needed | Why |
|---|---|
| A kernel driver (KMDF) that maps the card's registers, allocates memory it may access and passes on interrupts | A program may do none of these |
| Signing through Microsoft's hardware program | 64-bit Windows refuses unsigned kernel drivers |
| Strict limits on what programs may ask of it, and DMA remapping | A mistake here hands out the whole PC's memory |
| A PCI version of the glue | Linux `pci.c` is about 1,900 lines: descriptor rings instead of USB transfers. The hooks are the same `struct rtw_hci_ops` |

What stays: all of `engine/ap` and `engine/net`, the shim, and for Realtek cards most of
`rtw88`.

**Consider these first**

| Alternative | Trade-off |
|---|---|
| Use a supported USB adapter next to the card | A small stick, and nothing to build |
| Windows' own Mobile hotspot, with the card's normal driver | No code at all. Whether a printer's WPS button works depends on Windows: with our Canon it did not |

## The proof ladder

Climb in order. Each rung is a command with a result you can see, and a failure tells
you which part is wrong.

| # | Rung | Command | Passes when | If not |
|---|---|---|---|---|
| 0 | Nothing broke | `ctest --test-dir build -j8` | All pass, with no adapter plugged in | Fix before touching hardware |
| 1 | USB works | `radio_scan` starts | It prints the adapter's correct address | Endpoints, driver binding |
| 2 | Firmware runs | same | "radio up", no register errors | Firmware file, step 6, byte order |
| 3 | Receive | same | Known networks on their right channels, 0 malformed | Settings tables, calibration, `rx_split` |
| 4 | Beacon | `ap_beacon` | A phone lists "Canon-Print" within 10 seconds | Step 9 |
| 5 | Truthful reports | `ap_beacon` | Nearby devices acknowledge; an invented address never does | Step 8 |
| 6 | WPS | `wps_setup ... private` | A printer confirms the details | Reports, timing |
| 7 | Join | `private_net` | Phone and printer join and get addresses | Protected frames cut short, see the contract |
| 8 | Stay | `private_net`, 30 minutes | No `Left:` line in the log | Sleeping devices, beacon updates |
| 9 | Unplug | pull the adapter while it runs | The program ends with a clear message | `-ENODEV` handling |

Then add your results to [hardware.md](hardware.md), including what did not work.

## Traps we fell into

| Symptom | Cause |
|---|---|
| Firmware "loads", registers read `0xEA`, nothing is received | `__LITTLE_ENDIAN` was not defined, so the settings tables were read with the wrong bit order and switched the radio off |
| Crash far away from the cause | The driver trusts lengths from the USB. Check them first, in `rx_split.c` |
| hostapd's key exchange fails only on Windows | `long` has 32 bits on 64-bit Windows, not 64 |
| A frame is reported as delivered that was not | Reports are matched by a 6-bit number that repeats. Do not reuse one while a late report may arrive |
| A device sleeps and is lost | PS-Poll frames are 16 bytes, shorter than every other frame, and are easily filtered out as damaged |
| Two devices are offered one address after a restart | A phone may keep its old address without asking again. Learn addresses from traffic too |
| An Android phone joins, then leaves after about 3 minutes | The DHCP answer named no router or no DNS server |
| A command returns at once, but the radio thread hangs | A wake-up event was consumed by the wrong waiter. Use a manual-reset event |
