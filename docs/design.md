# Printer Wi-Fi: native Windows design

Why it was built this way, and what went wrong on the way. For how it works, with
diagrams, see [architecture.md](architecture.md).

Status: approved 2026-12-27, including both connection options.

## Goal

Make a USB Wi-Fi adapter (Realtek RTL8811AU, USB `0BDA:A811`) act as a small WPS
router, so a Canon iP8700 joins with its Wi-Fi button and prints from this PC.
Everything runs natively on Windows; Linux/WSL is not used.

Not goals: a general-purpose router, internet over the private network, 5 GHz,
WPA3, other adapters, private-network printing while the PC is off.

## Two ways to connect

The user picks one in the app. The Canon stays on one network at a time; running
setup again switches it.

| | Home Wi-Fi | Private "Canon-Print" |
|---|---|---|
| What the Canon gets by WPS | The home network's name and password | Canon-Print's name and password |
| Who can print | Anything on the home network | The host PC, and devices that join Canon-Print |
| Adapter | Only during setup | Always plugged in, host PC on |
| Needs from the app | A setup wizard | Service, DHCP, Wintun link, traffic between clients |

**Home Wi-Fi setup**
1. The adapter scans, and the app lists the networks. They are all 2.4 GHz, since
   that is all it scans. Networks the Canon cannot use (WPA3-only, enterprise,
   open) are shown as unsuitable; a hidden network can be typed in.
2. The user picks one and types its password.
3. The user presses the Canon's Wi-Fi button. The app answers by WPS with that
   network's details instead of its own (`reg_start()` gives
   hostapd that name and password to hand out).
4. The app looks for the Canon on the home network and reports whether it joined.
   If it did not, the likely causes are a wrong password or a refusal by the
   Canon. The app then offers to try again or to use the private network.

**Not proven:** hostapd can send another network's details, but whether the Canon
accepts them is unknown until M4.

**Private network:** devices join with the password shown in the app. The engine
passes traffic between clients, so phones reach the printer, and gives the host PC
its own address on that network.

## What was found

| Finding | Consequence |
|---|---|
| Windows Wi-Fi Direct hosted a network, but the Canon's WPS attempts failed and no request reached the PC | Windows' own hotspot is not enough |
| Linux 6.18 `rtw88` supports this chip, licensed GPL-2.0 OR BSD-3-Clause | Port it, using the BSD option |
| About 7,000 lines are chip/USB code (2,350 of them tables) and 11,500 shared core | The core is trimmed to what a 2.4 GHz AP needs |
| hostapd is BSD licensed and still has Windows files (`os_win32.c`, `eloop_win.c`) | Reuse its WPS, WPA2 and AP code |
| Canon needs 2.4 GHz b/g/n | Fixed 20 MHz channel, WPA2-PSK with CCMP |

## Approaches considered

| Approach | Trade-off |
|---|---|
| Linux router hidden behind a Windows app | Least new code; needs WSL and USB passthrough. Not chosen by the owner |
| New Windows kernel Wi-Fi driver | Needs driver signing and a rewrite to Windows' Wi-Fi driver model. Ruled out |
| **User-mode radio driver over WinUSB (chosen)** | Native, no custom kernel code; most of the work is the port |

## Architecture

```
PrinterWifi.App (WPF, .NET 8, tray)      as built, a child on a pipe: see app.md
        | named pipe: status, start/stop, open WPS window
printerwifi-engine (C, Windows service)
  ap/     hostapd: WPS registrar, WPA2, association; encryption in software,
          traffic between devices, power-save queue
  net/    DHCP + ARP for one subnet, Wintun link to Windows
  radio/  ported rtw88 (firmware load, calibration, channel, TX/RX, beacon)
  usb/    WinUSB transfers
        |
RTL8811AU adapter, bound to Microsoft's in-box WinUSB driver
```

- **USB driver:** bind the adapter to the in-box, Microsoft-signed `winusb.inf`.
  No self-signed certificate is added to the PC. The original Realtek package
  (`oem17.inf`) stays in the driver store, and `restore-driver` puts it back.
- **Windows link:** Wintun, a prebuilt signed virtual adapter. Windows sees the
  printer at a normal IP address on a private subnet, with no default gateway.
- **Firmware:** `rtw8821a_fw.bin` from linux-firmware, checked by SHA-256.

### Contract between the two halves

`engine/include/radio.h` is the only interface between `ap/` and `radio/`:

```c
int  radio_open(const char *firmware, const struct radio_cb *cb, void *ctx);
int  radio_get_mac(uint8_t mac[6]);
int  radio_set_channel(int ch);                            /* 1-13, 20 MHz */
int  radio_set_bssid(const uint8_t bssid[6]);
int  radio_set_beacon(const uint8_t *f, size_t len, int interval_tu);
int  radio_tx(const uint8_t *f, size_t len, uint32_t cookie); /* 802.11, no FCS */
void radio_close(void);
struct radio_cb {
  void (*rx)(void *ctx, const uint8_t *f, size_t len, int rssi_dbm);
  void (*tx_status)(void *ctx, uint32_t cookie, int acked);
};
```

## Security

- WPA2-PSK/CCMP only, with a random passphrase per PC, protected with DPAPI.
- WPS push-button only, PIN off, open for 2 minutes after a click in the app, and
  closed after the first device.
- Any device nearby could answer an open WPS window, so home Wi-Fi details go only
  to a device that identifies itself as the make the user named (Canon by default). That can be faked; the app says
  which device received them.
- The home password is typed by the user, kept in memory only for the setup, never
  logged or saved, and sent only inside WPS encryption.
- The private network has no route to the internet or the home LAN.
- The service runs with admin rights, so its pipe accepts only the installing
  user and validates every message.

## Milestones

Each one must pass before the next starts. M0 to M3 are where the project can fail.

| # | Milestone | Used by | Passes when |
|---|---|---|---|
| M0 | Talk to the chip | both | Passed |
| M1 | Receive | both | Passed |
| M2 | Transmit | both | Passed |
| M3 | WPS | both | The Canon takes Wi-Fi details after its button is pressed |
| M4 | Home Wi-Fi | home | The Canon joins the home network and prints a test page with the adapter unplugged |
| M5 | Private network | private | A phone and the Canon join by WPA2 and stay up for 30 minutes |
| M6 | Private printing | private | The host PC and a phone each print a test page |
| M7 | App | both | Setup wizard, tray app, service and installer; the private network returns after a restart |

If the Canon refuses another network's details at M4, the home option is dropped
from the app and the rest carries on unchanged.

## Testing

- `ap/` runs against a fake radio. `test_wps_ap` simulates printers with
  hostapd's own enrollee code: success, refusals, overlap, unplugging and 30,000
  damaged frames. `test_private_net` simulates phones with its own small WPA2
  client: joining, wrong password, replay, traffic, sleep, leaving and damaged frames.
- CCMP and WPS crypto use published test vectors.
- `radio/` is tested on the real adapter with the milestone checks.

## Risks

- **Radio port:** wrong calibration can look like "nothing received". The Linux
  driver is the reference.
- **Timing:** ACKs are expected to be handled by the chip. Slow replies from user
  mode could still upset the printer; M3 and M5 show this.
- **Canon network printing:** the exact port type is unknown until M4.

## Radio code as built (M2)

| Part | Job |
|---|---|
| `third_party/rtw88/` | Linux driver for the chip, compiled unmodified |
| `engine/linux_shim/` | The Linux functions and types it needs. Everything runs on one thread: locks do nothing, and queued work runs in `shim_run()` |
| `engine/radio/rtw_glue.c` | Register access, firmware upload, start-up and receive over WinUSB |
| `engine/radio/rtw_ap.c` | Sending frames, acknowledgement reports, and access point mode on the chip's port 0 |
| `engine/radio/rx_split.c` | Splits a USB read into packets. Checks every length before the driver sees the data |
| `engine/radio/radio.c` | `radio.h`: owns the radio thread, passes it commands and queues up to 64 outgoing frames |
| `engine/usb/usb_dev.c` | WinUSB, with 8 receive buffers of 32 KB always queued |

`radio.h` callbacks run on the radio thread. From one, call only `radio_tx()`,
`radio_set_led()` and `radio_get_mac()`; the others are refused. Other threads may
call anything at any time, also while the radio closes. After an unplug every
call returns `-ENODEV` until the radio is closed and opened again.

**Firmware messages:** the only one used is the delivery report, which
`rtw_ap.c` reads itself. The rest are dropped, because the driver trusts their
length and they serve features that are off (Bluetooth sharing, power saving).

**Beacon:** the driver uploads the frame to the chip, which repeats it on its own
timer. It must be 36 to 512 bytes and include a valid TIM element. The access point address is fixed while the beacon runs.

**Sending:** management frames go at 1 Mbit/s and data frames at 11 Mbit/s, with
no per-device rate control yet. Each accepted frame gets exactly one `tx_status`:
the chip's report, or "not acknowledged" after 1 second without one, on unplug
and on close. A report number is not reused for 3 seconds if its report was lost.

**Status light:** `engine/radio/led_pattern.c` turns a state and a time into on or
off, and the radio thread writes the chip only when that changes. `ap/` sets
waiting, joining, joined and error; for the home option, joined means the Canon
was found on the home network, after which the radio stops. the print path (M6) sets printing while print data moves.

## WPS as built (M3)

```
wps_setup -> ap/wps_ap.c -> radio.h -> adapter
               |-- mlme.c      search, authenticate, associate, EAPOL frames
               |-- wps_reg.c   joins hostapd's WPS and EAP code to our stations
               `-- beacon.c    builds and reads beacons
```

`wps_ap_run()` opens the radio, opens the push-button window, hands the details to
one device, and closes the radio. hostapd's code runs on the caller's thread; the
radio's thread only fills a queue. hostapd's files are unmodified, and
`engine/ap/hostap_config.h` chooses which parts are built.

| Rule | Where |
|---|---|
| Push button only: a PIN, or a device that wants to configure us, is refused | `on_get_user()`, no PIN is ever registered |
| One place decides whether the details (WPS message M8) go out: window open, not stopped, accepted device, and nobody else has them | `may_send()` |
| At most 2 minutes by a clock the user cannot set back; ends once a device confirms | `ap_closed()`, `hostap_time.c`, `on_success()` |
| If a device was sent the details but never confirmed, the result names it, and only that device may retry | `may_send()`, `wps_ap_run()` |
| Two buttons pressed at once: nobody gets anything | hostapd's overlap check |
| Home details go only to a device whose first WPS message says it is of the make the user named (`home_maker`, compared as a whole word, so `Epson` fits "SEIKO EPSON CORPORATION"). It must arrive in one piece, or the device is refused. The approval holds only for the exchange with that message's nonce | `check_device()`, `may_send()` |
| Passwords are never logged | hostapd hides keys; test `wps_ap_5` searches the log |

Tried with the real iP8700 on 2026-12-27, `private`: it names itself "CANON INC."
and "iP8700 series", and the exchange ran from M1 to its confirmation (WSC_Done)
without a retry. `home` worked the same day: the Canon accepts the
details of another network than the one it is talking to, and joined it.

To find it afterwards, note that the Wi-Fi may be another IP range than the PC's:
broadcasts and hardware addresses do not reach it there. What worked was Canon's
discovery message (BJNP, UDP 8611) sent to each address of the Wi-Fi's range; the
answer holds the printer's hardware address. It then answers IPP on port 631 at
`/ipp/print`. Adding it to Windows needs administrator rights.

**Try it:** `build/wps_setup.exe firmware/rtw8821a_fw.bin private` or `home`. Add
`log` for the protocol log. `home` must run in a terminal, because it asks for the
password without showing it. On an iP8700, hold the Wi-Fi button until the power
light flashes, then let go.

## Private network as built (M5)

```
private_net -> ap/wps_ap.c (stay = 1) -> radio.h -> adapter
                |-- mlme.c   a device with an RSN element goes to WPA2, others to WPS
                |-- wpa.c    joins hostapd's WPA2 code to our stations
                |-- data.c   encryption, sleeping devices, traffic between devices
                `-- net/net.c  DHCP, ARP, ping and DNS refusal for our own address
```

With `stay`, a finished or expired WPS window only raises an event; the network
runs until `wps_ap_stop()`. It is refused together with home network details.

| Choice | Reason |
|---|---|
| Nothing is sent to the group. Each device gets its own encrypted copy of a broadcast | Group frames are not acknowledged, and for sleeping devices they need exact timing by the chip |
| Encryption in software (hostapd's CCMP code) | The chip's key memory stays unused, so there is less to get wrong; 11 Mbit/s is well within reach |
| We name ourselves as router and DNS server, and refuse every lookup | Android wants both before it calls a network connected. The first version left them out, to say honestly that there is no way out |
| Addresses 192.168.77.10 to .41; ours is .1. They are remembered only while it runs, but a device that asks for its old one gets it | |
| At most 8 devices. A joined device is never pushed out by a newcomer | |
| A silent device is asked whether it is there after 60 s, and dropped after 4 unanswered questions | The questions are also the proof of being connected in the 30-minute check |
| Packets for a sleeping device wait (the newest 64), and the beacon says so | |

**Rules in `data.c`:** unencrypted data is accepted only for the handshake; every
packet counter must rise; data moves only after the password was proven; address
requests are not passed on to other devices.

**While it runs:** `wps_ap_open_window()` opens the push-button window again, so a
printer can be added without disconnecting anyone. Joined devices are asked by mDNS
whether they are printers (`net/mdns.c`).

**Not there yet:** the host PC itself is not on this network (Wintun, M6).

Other adapters: see [hardware.md](hardware.md) and [porting.md](porting.md).

## Notable bugs

| Symptom | Root cause | Fix |
|---|---|---|
| All data stood still for up to a second whenever a phone nearby searched for networks | The chip tried each search reply 48 times (0.1 s) although the phone had already changed channel, and everything else waited behind it | Search replies get 4 tries (`rtw_ap.c`); longest failed reply 16 ms instead of 1016 ms; test `radio_tx` |
| The iP8700 answered "are you a printer?" but was not recognised | Its answer gives the name only as a reference to an earlier place in the packet, and `mdns.c` expected it written out | `follow()`; test `net` has the same form of packet |
| The hand and the printed page stood still in the app's help | A storyboard does not reach a named transform | Animate it through the element that has it (`HelpPage.xaml.cs`) |
| An Android phone left by itself a little over 3 minutes after joining, twice (802.11 reason 3) | The DHCP answer had no router and no DNS server. `LinkProperties.isIpv4Provisioned()` in Android requires both | `dhcp_reply()` names us as both, `dns()` refuses lookups; test `net`. With it the phone stayed 36 minutes in one run, then left with the same reason; why is not known |
| After a restart the printer was offered the address the phone was still using, and had to ask for another | Addresses are remembered only while the program runs, and a phone may keep its own without asking again | `learn()` in `net.c` notes addresses seen in ARP and IP traffic; test `net` |
| "Left" in the log did not say why, so a phone that left could not be told from one we dropped | The event had only the address | The reason is part of the event: goodbye with its 802.11 reason, or no answer and whether it was asleep |
| The home password could reach a second device if the first took it but never confirmed (found in review) | hostapd reports success only after the confirmation | `may_send()` reserves the details for one device before sending |
| A discarded M1 saying "Canon" vouched for another M1 | Approval belonged to the device, not to the exchange | Approval is tied to the nonce in M1 and checked again at M8 |
| Constant traffic kept the window open | hostapd's Windows event loop serves a signalled event before its timers | Frames are handled in batches from a timer |
| Firmware loaded but "failed to send h2c command", registers read `0xea`, nothing received | The shim did not define `__LITTLE_ENDIAN`, so the driver used big-endian bit layouts. It took condition markers in its settings tables for settings and wrote 0 to register 0, which cut the radio core's power | Define it in `kernel.h`; test `rtw_tables` |
| `radio_set_channel` never returned | The receive wait used up the auto-reset wake event before the command loop saw it | Manual-reset event, reset only by the command loop |
| hostapd's key agreement aborted or gave wrong secrets | Its big-number code uses 60-bit digits in a `long` on x86-64, but a Windows `long` has 32 bits | `engine/ap/hostap_bignum.c` builds it with 28-bit digits; test `hostap_crypto` |
| Frames could lose their result or get another frame's; the radio thread could spin or be used after closing | Reports were matched by the driver's own list, which drops frames silently; close and unplug did not answer waiting frames; locks were destroyed while in use. Found in review by Astra 6.3 | Reports matched by number in `rtw_ap.c`, permanent locks and bounded sending in `radio.c`; tests `radio_tx`, `radio_thread` |

## Known gaps

| Gap | When it matters |
|---|---|
| The beacon is uploaded again whenever the list of sleeping devices with waiting data changes. Not yet seen on the air | The 30-minute check, if a sleeping device answers late or leaves |
| No limit on wrong password attempts | The password has about 100 bits, so guessing is hopeless |
| `driverctl` replaces any other `DeviceInterfaceGUIDs` value on the adapter. There was none here | M7, with the installer |
| Unplugging during use is tested only against a fake adapter | M7 |
| A send report that arrives more than 3 seconds late could be credited to a newer frame (suspected in review, never seen) | If joins become unreliable |
