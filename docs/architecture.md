# Architecture

How a USB Wi-Fi stick becomes an access point inside an ordinary Windows program,
without a custom kernel driver. For the reasons behind the choices, see
[design.md](design.md). To move this to other hardware, see [porting.md](porting.md).

- [Building blocks](#building-blocks)
- [What runs where](#what-runs-where)
- [A printer gets its details (WPS)](#a-printer-gets-its-details-wps)
- [A device joins (WPA2)](#a-device-joins-wpa2)
- [A packet crosses the network](#a-packet-crosses-the-network)
- [Sleeping devices](#sleeping-devices)
- [Life of a session](#life-of-a-session)
- [What is trusted](#what-is-trusted)
- [Where the tests cut in](#where-the-tests-cut-in)

The [tray app](app.md) sits on top of all this and has its own page.

## Building blocks

![Layers from the programs, through the access point and the radio.h line, to the radio code, WinUSB and the adapter](img/building-blocks.svg)

The dashed green line is the most important thing in the project.
[`radio.h`](../engine/include/radio.h) is eight functions and two callbacks. Above it,
nothing knows which chip is in use. Below it, nothing knows what WPS or a password is.

| Block | Job | Size |
|---|---|---|
| `engine/ap`, `engine/net` | The access point: joining, passwords, encryption, addresses | about 2,300 lines |
| `engine/radio`, `engine/usb` | Runs the chip over WinUSB | about 1,700 lines |
| `engine/linux_shim` | Just enough of Linux for the driver to compile and run | about 900 lines |
| `third_party/rtw88` | The Linux 6.18 driver for the chip, unmodified | about 28,000 lines, mostly tables and code for other chips |
| `third_party/hostap` | hostapd's WPS and WPA2 code, unmodified | about 110,000 lines with headers; the build leaves out much of it |

Upstream files are never edited. Differences live in `engine/`, so an update is a
file copy followed by the tests.

## What runs where

One process, two threads that matter. Neither ever waits for the other while
holding a frame.

```mermaid
flowchart LR
    subgraph main["Caller's thread"]
        loop["hostapd event loop<br/>wps_ap.c"] --> logic["mlme, wps_reg,<br/>wpa, data, net"]
    end
    subgraph radio["Radio thread, owned by radio.c"]
        drv["rtw88 driver<br/>+ linux_shim"]
    end
    adapter(["USB adapter"])

    adapter -- "bulk reads, 8 queued" --> drv
    drv -- "rx, tx_status:<br/>copied into a queue" --> loop
    logic -- "radio_tx:<br/>at most 64 waiting" --> drv
    drv -- "bulk writes" --> adapter
```

| Rule | Why |
|---|---|
| The Linux driver is touched by one thread only | It is not thread safe here: the shim's locks do nothing |
| Callbacks only copy and return | A slow callback would stall the radio |
| Frames are handled in batches from a timer | Otherwise steady traffic could starve the timers that close the WPS window |
| Every accepted frame gets exactly one `tx_status` | Handshakes and "are you still there?" checks depend on it |

The chip itself does what is too fast for a program: it acknowledges frames and
repeats the beacon about ten times a second.

## A printer gets its details (WPS)

```mermaid
sequenceDiagram
    autonumber
    actor U as You
    participant P as Printer
    participant A as mlme.c
    participant R as wps_reg.c + hostapd

    U->>R: start: window opens for 2 minutes
    A-->>P: beacon: "push button active"
    U->>P: hold the Wi-Fi button
    P->>A: authenticate, associate
    A->>R: new WPS device
    P->>R: M1: maker, model, one-time number
    Note over R: Home network: the maker must match<br/>what you named, or it is refused here
    R->>P: M2
    P->>R: M3 ... M7: both sides prove the button method
    Note over R: may_send(): window open? same exchange?<br/>nobody else has the details?
    R->>P: M8: network name and password, encrypted
    P->>R: Done
    R-->>U: names the device that got them
```

`may_send()` is the single place that decides whether a password leaves the
program. Every condition is checked there, immediately before sending.

## A device joins (WPA2)

```mermaid
sequenceDiagram
    autonumber
    participant D as Printer or phone
    participant W as wpa.c + hostapd
    participant T as data.c
    participant N as net.c

    D->>W: associate, with WPA2 details
    W->>D: 1 of 4: our one-time number
    D->>W: 2 of 4: its number, proof of the password
    alt proof is wrong
        W-->>D: tries again, then turned away
    else proof is right
        W->>D: 3 of 4: proof, group key
        D->>W: 4 of 4
        W->>T: install the device's own key
        Note over T: only now may data pass
        D->>N: DHCP: may I have an address?
        N->>D: 192.168.77.10 to .41
    end
```

The DHCP answer names this program as router and DNS server, although the network
leads nowhere: Android treats a network without them as not connected, and leaves
it. Name lookups are refused at once, so apps do not wait.

## A packet crosses the network

```mermaid
flowchart TD
    rx["Frame from a joined device"] --> enc{"Encrypted?"}
    enc -- "no" --> hs{"Handshake<br/>message?"}
    hs -- "no" --> drop1["dropped"]
    hs -- "yes" --> wpa["wpa.c or wps_reg.c"]
    enc -- "yes" --> replay{"Counter higher<br/>than the last?"}
    replay -- "no" --> drop2["dropped: replay"]
    replay -- "yes" --> mic{"Decrypts and<br/>checks out?"}
    mic -- "no" --> drop3["dropped: forged<br/>or damaged"]
    mic -- "yes" --> to{"For whom?"}
    to -- "us" --> net["net.c: DHCP, ARP,<br/>ping, DNS refusal<br/>mdns.c: is it a printer?<br/>canon.c: state and ink"]
    to -- "one device" --> one["encrypt with<br/>its key"]
    to -- "everyone" --> all["one copy for each other<br/>device, each with its own key"]
    all --> net
    one --> tx["send, or hold<br/>while it sleeps"]
    all --> tx
```

**The unusual part is "everyone".** A normal access point sends one group frame,
timed exactly to when sleeping devices listen, and never learns who missed it. Here
each device gets its own acknowledged copy. With at most 8 devices the extra
airtime is small, and it removes a whole class of timing problems.

## Sleeping devices

Printers and phones switch their radio off between beacons to save power.

```mermaid
stateDiagram-v2
    direction LR
    [*] --> Awake
    Awake --> Asleep: power-save<br/>bit set
    Asleep --> Awake: bit cleared,<br/>held packets sent
    Asleep --> Asleep: PS-Poll,<br/>one packet sent
    Awake --> Asked: silent for 60 s
    Asleep --> Asked: silent for 60 s
    Asked --> Awake: answers
    Asked --> [*]: 4 questions, 15 s apart,<br/>without an answer
```

While a device sleeps, up to 64 packets wait for it, and its bit is set in the
beacon's traffic map (TIM). The beacon is uploaded again only when that map changes.

## Life of a session

```mermaid
stateDiagram-v2
    [*] --> Waiting: radio on, beacon running
    Waiting --> Joining: printer's button pressed
    Joining --> Waiting: attempt failed
    Joining --> Joined: details confirmed<br/>or password proven
    Joined --> Waiting: last device left
    Waiting --> Problem: adapter unplugged
    Joined --> Problem: adapter unplugged
    Problem --> [*]
```

The adapter's light shows the same states: slow blink, fast blink, steady, and three
flashes with a pause.

## What is trusted

| Input | Treated as | Guard |
|---|---|---|
| Every byte from the air | Hostile | Lengths checked before use; tests replay tens of thousands of damaged frames against an unreadable memory page |
| Lengths in USB reads | Untrusted | `rx_split.c` checks them before the Linux driver sees the data |
| A printer's claim about its maker | A hint, can be faked | The program tells you who received the details |
| The firmware file | Untrusted until checked | SHA-256 must match, or it is not loaded |
| Your home password | Secret | Typed without echo, kept in memory only, wiped, sent only inside WPS encryption |
| The private network's password | Secret | About 100 random bits, stored encrypted for your Windows account (DPAPI) |

Not protected against: someone who can already run programs as you on this PC, and
someone who answers with a faked printer in the 2 minutes a WPS window is open.

## Where the tests cut in

```mermaid
flowchart LR
    t1["test_wps_ap<br/>simulated printers"] --> ap["engine/ap"]
    t2["test_private_net<br/>simulated phones"] --> ap
    t3["test_net"] --> net["engine/net"]
    ap --> h{{"radio.h"}}
    t4["test_radio_thread"] --> r["radio.c"]
    t5["test_radio_tx"] --> g["rtw_ap.c, rtw_glue.c"]
    h --> r --> g --> u["usb_dev.c"] --> hw(["adapter"])
    t6["radio_scan, private_net<br/>on real hardware"] -.-> hw
```

All 22 automated tests run without an adapter, in under half a minute. They include
the published IEEE and RFC test vectors for the encryption.
