# mallu firmware

Custom firmware for two handhelds: the **Quansheng UV-K5** (V1) and the **Baofeng DM-1701**.
Written by DF5LC and OK8LC.

![Start screen](vorschau_start.png)

We wanted our cheap handhelds to do more than voice. On the UV-K5 that meant writing a firmware from scratch
that can send text messages between radios, query the internet through a gateway station, do AX.25 packet and
receive pagers. Later we added the DM-1701 so we could take part from DMR as well. Both radios speak the same
SMS format, so a K5 and a DM-1701 can message each other on an FM channel.

> **Heads up:** a lot of this hasn't been tried on real hardware yet, especially AX.25 receive on the K5 and
> everything on the DM-1701. Back up your radio before flashing and don't be surprised if something breaks.

## Contents

- [Which radio does what](#which-radio-does-what)
- [Web flasher](#web-flasher)
- [UV-K5](#uv-k5)
- [DM-1701](#dm-1701)
- [K5 and DM-1701 talking to each other](#k5-and-dm-1701-talking-to-each-other)
- [Raspberry Pi station](#raspberry-pi-station)
- [Building](#building)
- [Repository layout](#repository-layout)
- [Credits](#credits)
- [License and legal](#license-and-legal)

## Which radio does what

| | UV-K5 | DM-1701 |
|---|---|---|
| FM voice | yes, 4 VFOs, 200 channels | yes, 4 VFOs with quad scan |
| DMR voice | no | yes (needs the codec from Baofeng's firmware file) |
| SMS between radios | yes, with delivery receipts and up to 2 digipeaters | yes, K5-compatible over DTMF, receipts and up to 2 digipeaters |
| BrandMeister SMS | no | yes |
| Internet via gateway | yes (weather, news, Wikipedia, DX cluster, e-mail, Telegram, ...) | yes, through a K5 gateway (answers land in the message list) |
| AX.25 packet | AFSK 1200 TX, experimental RX, KISS TNC over the cable | APRS |
| POCSAG pager | send and receive | receive |
| Digipeater | SMS and AX.25 | SMS and APRS |
| Several DMR IDs | no | 6 profiles (ID + callsign), switch in two key presses |
| Status | firmware 1.8 | first version, untested |

## Web flasher

**<https://mal.lu/firmware/flasher>** flashes both radios from Chrome or Edge, nothing to
install. The UV-K5 goes over the programming cable (Web Serial), the DM-1701 over its USB bootloader (WebUSB).
For the DM-1701 you need Baofeng's firmware file once, it provides the DMR voice codec and the bootloader key.
Whatever the radio runs before (original firmware, OpenGD77, mallu) doesn't matter. The page always offers the
latest firmware, or you pick your own file. Its source is in [`flasher/`](flasher).

## Downloads

Firmware, the full package and the manuals are on **<https://mal.lu/firmware#download>** only. There are no
GitHub releases.

## UV-K5

The K5 firmware is our own code, not a modified Quansheng firmware. Only a few low-level drivers come from other
open source projects (see [Credits](#credits)). It fills almost the whole 60 KB flash: about 100 bytes are left.

### Features

- FM and AM receive from 18 to 1300 MHz, transmit on 144-146 and 430-440 MHz only
- 4 VFOs (A to D), quad scan over all four, dual watch, repeater shift, reverse, CTCSS on TX and RX, 1750 Hz tone
- 200 memory channels. CHIRP reads and writes them with the normal Quansheng UV-K5 driver
- Channel type in the name: `GW DB0ABC` is a gateway, `PKT` a packet channel, plus `APRS`, `RPT` and `SX`. Internet
  requests and packet frames switch to the right channel on their own and come back afterwards
- SMS up to 49 characters with receipts and retries. On repeater channels data goes out as DTMF tones, so it
  passes any FM repeater
- Internet through a second K5 on a PC or Pi running `tools/k5gate.py` (25 services)
- AX.25 AFSK 1200 and a KISS/SMACK TNC on the programming cable, works with FlexNet32, PaxOn and APRS software
- POCSAG receive (DAPNET, 2 RICs) and transmit
- FM broadcast radio, VOX, a maintenance mode with hardware tests

### Flashing

Easiest is the [web flasher](#web-flasher). By hand:

1. Back up the EEPROM with CHIRP.
2. Turn the radio off, hold **PTT** and turn it on. The display stays blank, the flashlight is on.
3. Connect the programming cable.
4. Open <https://egzumer.github.io/uvtools/> in Chrome or Edge and flash `firmware.packed.bin` from the
   [downloads](https://mal.lu/firmware#download).

Without a browser: `python tools/k5flash.py --port COM5 firmware.packed.bin`, then put the radio in bootloader mode.
Going back to the stock firmware works the same way with Quansheng's file. Your channels survive.

### First steps

1. **MENU > 2 Settings > SMS > My Call**: enter your callsign.
2. Hold `6` for low power, type a simplex frequency like `433500`.
3. Set up a second radio the same way and send an SMS from **MENU > 1 SMS > Write**.
4. To keep a frequency, press side key 2, pick a channel, MENU, type a name, MENU.

### Keys

Short press types a digit. Hold the key (or press F, then the key) for its function.

| Key | Hold | | Key | Hold |
|---|---|---|---|---|
| 1 | band | | 7 | VOX |
| 2 | VFO A > B > C > D | | 8 | shift off / - / + (F+8 reverse) |
| 3 | VFO / channel mode | | 9 | quick SMS |
| 4 | frequency counter | | 0 | FM radio |
| 5 | internet | | * | scan (hold: quad scan) |
| 6 | power L/M/H | | # | key lock |

Side key 1 sends the 1750 Hz tone, side key 2 saves a channel (hold: flashlight). Holding side key 1 while
turning on starts the maintenance mode.

### Screens

| | |
|---|---|
| ![Main screen](vorschau_main.png) | ![Menu](vorschau_menu.png) |
| ![Saving a channel](vorschau_kanal_speichern.png) | ![Reading an SMS](vorschau_sms_lesen.png) |
| ![Quad scan](vorschau_quad.png) | ![Internet answer](vorschau_net_antwort.png) |

These are rendered on the PC by `tools/preview.py`, with the same fonts and positions as the firmware.

### Manuals

- [English manual (PDF, A5)](docs/mallu-manual-en.pdf)
- [German manual (PDF, A5)](docs/mallu-handbuch-de.pdf)
- [Technical reference (German)](docs/Referenz.md) with the full change history

## DM-1701

The DM-1701 firmware lives in [`dm1701/`](dm1701), a submodule pointing at the `mallu` branch of
[our RadioFoundry fork](https://github.com/moritxius-matsuda/RadioFoundry/tree/mallu). RadioFoundry is an MIT
licensed open firmware for DMR radios. We didn't want to write a DMR stack ourselves, so we kept its radio side
(DMR, FM, APRS, codeplug, scanning) and threw out its menus. On top sits our own front end that looks and works
like mallu on the K5, plus the DMR bits the K5 doesn't have.

**The screen.** Greenish LCD, dark text, split into two panes side by side like the K5's VFO A and B. The
selected pane has a double frame and an inverted letter; each shows the channel number (or VFO), the name or
frequency in big letters, the offset, mode, timeslot and color code, the talkgroup or tones, the last DMR caller and
the power. Below them sit the S-meter with dBm, the battery (volts or percent) and a status line. When dual watch is
on, the radio listens to both panes and switches to the one that becomes active.

**The keys** work like on the K5: `#` is the F key.

| Key | What it does |
|---|---|
| Digits | Channel number (3 digits), a frequency in VFO mode (7 digits), or a talkgroup in DMR VFO mode |
| `#` then a digit, or a digit held | F functions as on the K5: 0 FM/DMR, 1 band, 2 A/B pane, 3 VFO/channel, 4 frequency search, 5 Internet, 6 power, 7 VOX, 8 reverse (held: shift +/-/off), 9 SMS |
| `#` then `*` | Call back the last DMR caller |
| `#` long | Contacts |
| `#` twice | Key lock (on and off) |
| `*` long | Quad scan over VFO A to D |
| Green | Apps (SMS, settings, contacts, zones, channels, frequency search, pager, internet, packet); long press goes straight to the settings |
| Red | Back, or drop a temporary talk target |
| Left / right | Switch between pane A and B |
| SK2 | 1750 Hz burst in FM, timeslot in DMR; long press saves the VFO or channel in FM, hear all in DMR |
| SK3 | TX power |

**Settings** use the K5's three columns (group, setting, value): Repeater (offset, shift, reverse, 1750 Hz length),
Channel (save, delete), Radio (incl. TX lock, busy lock, roger beep, dual watch), Audio (incl. VOX), DMR, Display
(incl. battery in percent, boot text), SMS, APRS, Pager and System (auto key lock, RX signal, data RX counters,
reset all, version). Deleting and resetting ask for a second press of Green.

**SMS** has one inbox for DMR messages and one for K5 and APRS messages, and you type with multi-tap like
on the K5. Who you write to decides how it goes out: a number is a private DMR message, `TG123` goes to a
talkgroup, a callsign goes out as a K5 SMS (or APRS, if you switch that on).

What we added on the radio side:

- **K5 SMS.** Send and receive messages in the K5 format, as DTMF on the current FM channel.
  Turn on *SMS > K5 receive*. Replies go back the same way they came in. Start the text with `[DB0ABC] ` or
  `[DB0ABC,DB0XYZ] ` to send it over one or two digipeaters, and turn on *Digipeater* to be one yourself.
  *K5 speed* matches the K5's DTMF Speed (Normal, Fast, Slow).
- **Internet through a K5 gateway.** The *Internet* app has the K5's services in groups: weather, news, Wikipedia,
  train times, ping, DNS, whois, DX cluster, callsign lookup, calculator, currency, Telegram, e-mail and more. Pick
  one, type the place or host, and the radio sends the request to the gateway of the zone's `GW <call>` channel
  (switching there and back on its own). The answer parts `(1/4) ...` are put together and shown as one text.
- **Packet radio.** Native AX.25 connected mode at 1200 baud, with a terminal on the radio: the *Packet* app takes
  a callsign and up to two digipeaters, connects, and you type lines to the node or mailbox. Leaving the app keeps
  the connection. A KISS program on the PC (FlexNet, ...) can use the same channel too. The radio's own signal can
  knock out the USB connection while it transmits, most on VHF with high power and the antenna near the cable. The
  radio notices and restarts its USB port about a second later; the PC program has to open the port again. Low power,
  the antenna away from the cable or a ferrite on it avoid it.
- **BrandMeister SMS.** Normal DMR text messages to any ID. BrandMeister services are reached through ID 262993.
- **DMR ID profiles.** Six slots, each an ID and a callsign, under *DMR > ID profile*. Handy if you have a
  personal and a club ID.
- **Four VFOs.** A to D, each with its own frequency, kept across power cycles. Long `*` scans all four. The
  arrow stops on the VFO where something was heard last, and any key leaves the scan on that VFO.
- **Frequency search.** Looks for the strongest signal on 2 m or 70 cm (`1` and `2` switch the band), and finds the
  CTCSS tone if there is one. Green takes the frequency and tone into the VFO.
- **Pager.** Receives POCSAG 1200 (DAPNET) on the current FM channel for up to two RICs, set under *Pager*. A page
  pops up with a beep, the last six stay in the pager app. Sending pages isn't possible on this radio.
- **Gateway and packet channels.** Name a channel in the zone `GW <call>` (e.g. `GW DB0ABC`) or `PKT`. A K5 SMS to
  that gateway, or anything sent via APRS, then switches to that channel, goes out there, waits for the answer
  (2 minutes on a gateway, 1 on packet) and goes back to the channel or VFO you were on. Packet radio does the
  same: the radio sits on `PKT` while the terminal is open, a connection runs or the PC sends packet frames, and
  goes back a minute after the last activity.

The menus are English only, like on the K5. Nothing of this has been tested on a real radio yet.

### Flashing

Easiest is the [web flasher](#web-flasher). By hand: the image is `mallu-dm1701.bin` from the [downloads](https://mal.lu/firmware#download).
It doesn't contain the AMBE voice codec, which comes from Baofeng's own firmware file
(`DM-1701(CSV)-V02.06.bin` or similar). Flash with RadioFoundry's `rfoundry` tool:

```
rfoundry flash mallu-dm1701.bin --board dm1701 --stock DM-1701(CSV)-V02.06.bin
```

For the bootloader, hold **PTT** and **SK1** while turning the radio on. Back up your codeplug with the Baofeng CPS
first, the layout is different. The RadioFoundry
[install guide](https://github.com/moritxius-matsuda/RadioFoundry/blob/mallu/docs/user/02-installing.md) has the
details, including the Windows driver.

## K5 and DM-1701 talking to each other

Every radio with the mallu firmware uses the same data format: **mallu FSK** (about a second per packet). It is a
Manchester-coded FSK that gets through the FM audio path of any radio, so K5 to K5, K5 to DM-1701, DM-1701 to K5 and
DM-1701 to DM-1701 all work alike. DTMF (about 10 seconds per packet) stays as a choice for FM repeaters.

1. On the K5: **Settings > SMS > Data Mode = MALLU FSK** (the default). *DTMF* sends DTMF on repeater channels only,
   *DTMF ALL* on every channel.
2. On the DM-1701: turn on *Receive K5 SMS* and set your APRS callsign. Your SMS callsign is that callsign without
   the SSID. *Settings > SMS > Data mode* is MALLU FSK (the default) or DTMF.
3. Both radios on the same FM channel (with the same CTCSS, if you use one).

Every radio hears mallu FSK and DTMF, whatever it is set to send; the setting only picks how it sends. The plain
FSK and FSK2 of earlier versions are gone: on the first start of 1.8 the K5 switches to mallu FSK.

DTMF Speed Normal or Slow is more robust than Fast. A packet with one DTMF digit lost or wrong is repaired on both
radios. The DM-1701 finds by itself how the K5's chip puts mallu FSK on the air: it takes the byte and bit order from
the first packet it hears, and a message without a receipt goes out in the next variant (polarity, then order) until
one gets a receipt.
To test both radios against each other from a PC (both on the same FM simplex channel, low power), run
`python tools/datatest.py --allow-rf` with the K5 on its programming cable (PC Link = ON) and the DM-1701 on USB.
It sends in every direction and data mode, tries all eight mallu FSK variants and DTMF speeds, checks the DM-1701's
USB link while it transmits, prints a table and saves the raw data. Without `--allow-rf` it only checks the setup.

Messages to a callsign get a receipt, messages to `ALL`
don't. The packet format is described in
[`dm1701/docs/spec/k5sms.md`](https://github.com/moritxius-matsuda/RadioFoundry/blob/mallu/docs/spec/k5sms.md).

## Raspberry Pi station

A Raspberry Pi 3 with a K5 on the programming cable makes a fixed station with a web interface: internet gateway,
SMS, a packet terminal for FlexNet and BPQ nodes, a monitor, a KISS TNC on port 8001, all radio settings and
channels, and firmware flashing.

```
cd mallu-firmware/raspi
sudo bash install-raspi.sh --password YOURPASSWORD
```

Then open `http://raspberrypi.local:8080`. With `--node`, `--link` and `--vpn` it also sets up a linbpq node with a
mailbox and a HAMNET VPN link. `--sysop-password` sets the node's sysop password and `--node-user` adds
more Telnet logins, see [`raspi/README.md`](raspi/README.md). On Windows the same interface runs with
`python tools/k5web.py --port COM5`.

## Building

Clone with the submodule:

```
git clone --recurse-submodules https://github.com/moritxius-matsuda/mallu-firmware.git
```

**UV-K5:** needs `arm-none-eabi-gcc` (tested with 10.3), GNU make and Python 3 with `crcmod`.

```
make
```

gives `firmware.packed.bin`.

**DM-1701:** RadioFoundry pulls in its own submodules, see
[its build docs](https://github.com/moritxius-matsuda/RadioFoundry/blob/mallu/docs/dev/building.md). Then

```
cd dm1701
make BOARD=dm1701
```

The fork also builds the image in GitHub Actions on every push (workflow `mallu`, artifact `mallu-dm1701`).

## Repository layout

```
*.c, *.h          UV-K5 firmware (main loop, screens, SMS, modem, AX.25, radio, settings)
driver/, bsp/     UV-K5 low-level drivers and chip headers
external/         CMSIS and printf
tools/            gateway, web interface, cable flasher, memory tool, screen previews
flasher/          web flasher for both radios (GitHub Pages)
raspi/            Raspberry Pi installer
docs/             manuals and technical reference
dm1701/           DM-1701 firmware (submodule)
```

## Credits

Code from these projects is in this repository:

| Project | License | Used for |
|---|---|---|
| [DualTachyon's UV-K5 firmware](https://github.com/DualTachyon/uv-k5-firmware) | Apache-2.0 | K5 drivers in `driver/` and the chip headers in `bsp/` |
| Manuel Jinger | Apache-2.0 | K5 keyboard driver (`driver/keyboard.c`) |
| [egzumer](https://github.com/egzumer/uv-k5-firmware-custom) and [F4HWN](https://github.com/armel/uv-k5-firmware-custom) | Apache-2.0 | parts of the BK4819 and display drivers |
| [RadioFoundry](https://github.com/RadioFoundry/RadioFoundry) | MIT | the base of the DM-1701 firmware, and the DM-1701 code of the web flasher (`flasher/vendor/radiofoundry`) |
| [Arm CMSIS](https://github.com/ARM-software/CMSIS_5) | Apache-2.0 | `external/CMSIS_5` |
| [printf by Marco Paland](https://github.com/mpaland/printf) | MIT | `external/printf` |

More in [`NOTICE.md`](NOTICE.md).

## License and legal

Our K5 code is under Creative Commons Attribution-NonCommercial 4.0 ([LICENSE](LICENSE)). The third-party parts keep
their own licenses (Apache-2.0, MIT, see [Credits](#credits)). The DM-1701 firmware keeps RadioFoundry's MIT license,
see `dm1701/LICENSE`.

- For licensed radio amateurs only. Transmit only where your license allows it.
- Messages to non-hams (e-mail, Telegram) and unattended stations like gateways and digipeaters may be restricted
  in your country. Check your local rules.
- Nothing is encrypted. Don't send passwords over the air.
- Use at your own risk. We can't promise your radio works the same afterwards.

73 de DF5LC and OK8LC

![Alt](https://repobeats.axiom.co/api/embed/5946d1c6331d16e5c137c48739f0f17f25cb6717.svg "Repobeats analytics image")
