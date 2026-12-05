# mallu Firmware

**Eigene Firmware für das Quansheng UV-K5 (V1) – von DF5LC und OK8LC.**
Version **1.8** · Deutsch · [English summary below](#english)

![Startbild](vorschau_start.png)

Die mallu Firmware ist von Grund auf neu geschrieben (keine Abwandlung der Originalfirmware) und macht
aus dem UV-K5 ein kleines Daten-Funkgerät: **SMS zwischen Geräten, Internet über ein Gateway,
Packet-Radio (AX.25), POCSAG-Pager, Digipeater** – und natürlich ganz normales FM-Funken mit
4 VFOs, 200 Speicherkanälen, Scan, UKW-Radio und VOX.

> ⚠️ **Status:** Vieles ist auf dem Gerät noch nicht erprobt (besonders AX.25-Empfang, DTMF-Daten,
> Kanal-Speichern). Vor dem Flashen **mit CHIRP eine Sicherung** ziehen.

---

## Inhalt

- [Funktionen](#funktionen)
- [Handbücher](#handbücher)
- [Schnellstart](#schnellstart)
- [Flashen](#flashen)
- [Raspberry Pi mit Weboberfläche](#raspberry-pi-mit-weboberfläche)
- [DM-1701 (DMR)](#dm-1701-dmr)
- [Tasten auf einen Blick](#tasten-auf-einen-blick)
- [Bildschirme](#bildschirme)
- [Selbst bauen](#selbst-bauen)
- [Projektaufbau](#projektaufbau)
- [Versionen](#versionen)
- [Credits](#credits)
- [Recht und Haftung](#recht-und-haftung)
- [English](#english)

---

## Funktionen

| Bereich | Was geht |
|---|---|
| **Funken** | FM/AM-Empfang 18–1300 MHz, Senden nur 144–146 und 430–440 MHz (FM). 4 VFOs (A–D), Relais-Shift, Reverse, CTCSS (TX und RX), 1750-Hz-Ruf, Roger-Beep, VOX, Busy Lock |
| **Kanäle** | 200 Speicherkanäle, **CHIRP liest und schreibt sie direkt** (Quansheng UV-K5). **Seitentaste 2** speichert die aktuelle Frequenz, Name (Rufzeichen) dazu; ändern unter Settings → Channel. **Kanaltyp im Namen:** `GW DB0ABC` (Gateway), `PKT` (Packet), `APRS`, `RPT` (Relais), `SX` (Simplex) |
| **Scan** | Band- und Kanal-Scan, **Quad-Scan** über alle 4 VFOs, Frequenzsuche (FC) mit CTCSS-Erkennung |
| **SMS** | bis 49 Zeichen zwischen Geräten mit mallu Firmware, mit Zustellbestätigung, Wiederholung, Eingang/Ausgang, über bis zu 2 Digipeater (VIA1/VIA2) |
| **Über Relais** | Daten auf Relais-Kanälen automatisch als **DTMF** – geht durch jedes FM-Relais |
| **Internet** | über ein Gateway-K5 am PC (`tools/k5gate.py`): Wetter, News, Wikipedia, Bahn, Ping, Traceroute, DNS, DX-Cluster, Rufzeichen, Rechner, Telegram, E-Mail … (25 Dienste). Mit `GW`-Kanälen wechselt das Gerät für die Anfrage automatisch auf den Gateway-Kanal und probiert ohne Antwort die nächsten |
| **Packet-Radio** | **AX.25 AFSK 1200** senden und empfangen (experimentell, Sendetempo einstellbar), KISS/SMACK-TNC am Programmierkabel – für FlexNet32, PaxOn, APRS |
| **Pager** | **POCSAG** empfangen (DAPNET, 2 RICs) und senden |
| **Digipeater** | gibt SMS und AX.25-Rahmen mit dem eigenen Rufzeichen im Pfad weiter |
| **Raspberry Pi** | Fertige Station mit **Weboberfläche** (`raspi/install-raspi.sh`): Gateway, SMS, Packet-Radio-Terminal, Monitor, KISS-TNC im Netz, **alle Einstellungen und Kanäle** des Funkgeräts – über das Kabel, im Browser. Optional **Benutzereinstieg** (linbpq-Node + Mailbox) und **HAMNET per VPN** |
| **Extras** | UKW-Radio 87,5–108 MHz, Wartungsmodus mit Tests und EEPROM-Ansicht, Pop-ups für neue Nachrichten |

## Handbücher

| Datei | Inhalt |
|---|---|
| [`docs/mallu-handbuch-de.pdf`](docs/mallu-handbuch-de.pdf) | **Benutzerhandbuch Deutsch** (A5, zum Ausdrucken) |
| [`docs/mallu-manual-en.pdf`](docs/mallu-manual-en.pdf) | **User manual English** (A5, printable) |
| [`docs/Referenz.md`](docs/Referenz.md) | ausführliche technische Referenz mit allen Änderungen seit 0.3 |

Die HTML-Quellen liegen daneben (`docs/*.html`, `manual.css`, Zeichnungen `radio.svg`/`display.svg`). `python docs/build.py` erzeugt beide PDFs mit Edge/Chrome (Inhaltsverzeichnis und Seitenverweise automatisch, braucht `pip install pymupdf`).

## Schnellstart

1. **Sichern:** Mit CHIRP das Original-EEPROM auslesen und speichern.
2. **Flashen** (siehe unten), Gerät startet mit „MALLU FIRMWARE 1.8 – DF5LC OK8LC“.
3. **MENU → 2 SETTINGS → SMS → My Call** = dein Rufzeichen.
4. Leistung **LOW** (`6` halten), freie Simplex-Frequenz eintippen (`433500`), sprechen testen.
5. Zweites Gerät gleich einrichten, **MENU → 1 SMS → Write** – erste SMS schicken.
6. Frequenz behalten: **Seitentaste 2** kurz → Kanal wählen → MENU → Name → MENU.

## Flashen

1. Gerät ausschalten, **PTT gedrückt halten** und einschalten (Bootloader, Licht an, Display leer).
2. Programmierkabel an PC und Gerät.
3. Im Browser (Chrome/Edge) den Web-Flasher öffnen: <https://egzumer.github.io/uvtools/>
4. Datei **`firmware.packed.bin`** auswählen und flashen. Danach startet das Gerät neu.

**Ohne Browser-Flasher:** über die Weboberfläche am Raspberry Pi (Bereich **Flashen**, die passende Firmware
liegt schon bei) oder am PC mit `python tools/k5flash.py --port COM5 firmware.packed.bin`. In beiden Fällen
erst starten, dann das Gerät mit gedrückter PTT einschalten.

Zurück zur Originalfirmware geht genauso mit deren Datei. Kanäle bleiben erhalten; die mallu Firmware
überschreibt nur die DTMF-Kontakte und Teile der FM-Senderliste der Originalfirmware.

## Raspberry Pi mit Weboberfläche

Ein Raspberry Pi 3 mit dem Gateway-K5 am Programmierkabel wird zur festen Station. Bedient wird sie im Browser:
- Internet-Gateway, SMS
- **Packet-Radio-Terminal** (Connect zu FlexNet-/BPQ-Knoten)
- Monitor
- **KISS-TNC** über das Netzwerk (Port 8001) und für Linux-AX.25

```
cd mallu-firmware/raspi
sudo bash install-raspi.sh --password MEINPASSWORT
```

Danach `http://raspberrypi.local:8080` öffnen. Im Reiter **Funkgerät** lassen sich alle Einstellungen,
VFOs und die 200 Speicherkanäle über das Kabel lesen und schreiben (ab Firmware 1.8).

Benutzereinstieg und HAMNET: `--node DO5LC-7 --link DB0XYZ-7@44.x.x.x --vpn hamnet.conf` installiert
einen **linbpq-Node mit Mailbox** am Funkgerät. Andere Funkamateure connecten per Packet-Radio darauf und kommen über das
**HAMNET-VPN** weiter zu anderen Knoten. Details: [`raspi/README.md`](raspi/README.md).
Unter Windows geht dieselbe Oberfläche mit `python tools/k5web.py --port COM5`.

## DM-1701 (DMR)

Im Ordner [`dm1701/`](dm1701) liegt die mallu Firmware für das **Baofeng DM-1701** (Submodul, Branch `mallu` von
[moritxius-matsuda/RadioFoundry](https://github.com/moritxius-matsuda/RadioFoundry/tree/mallu)). Grundlage ist die
freie DMR-Firmware **RadioFoundry** (MIT-Lizenz); die mallu-Teile stehen in [`dm1701/MALLU.md`](dm1701/MALLU.md).

| Funktion | Wo |
|---|---|
| **K5-SMS** (DTMF, dasselbe Paket wie beim K5) | Nachricht schreiben → Senden als: K5 SMS. Empfang: Einstellungen → APRS → Receive K5 SMS |
| **BrandMeister-SMS** (DMR-Text) | Nachricht an eine DMR-ID, BrandMeister-Dienste über 262993 |
| **DMR-ID-Profile** (6 Plätze, ID + Rufzeichen) | Einstellungen → My radio: OK = verwenden, OK lang = speichern |
| **mallu-LCD-Design** | Einstellungen → Display → Theme |

Auf dem K5 dafür **Settings → SMS → Data Mode = DTMF ALL**, beide Geräte auf demselben FM-Kanal.

```
git clone --recurse-submodules https://github.com/moritxius-matsuda/mallu-firmware.git
```

Gebaut wird in GitHub Actions (Workflow `mallu`, Artefakt `mallu-dm1701`) oder lokal mit `make BOARD=dm1701` im
Ordner `dm1701/`. **Noch nicht auf echter Hardware getestet.**

## Tasten auf einen Blick

**Kurz** = Ziffer (Frequenz eintippen) · **halten** oder **F (#) + Taste** = Funktion auf der Taste

| Taste | halten / F + Taste | | Taste | halten / F + Taste |
|---|---|---|---|---|
| 1 | Band wechseln | | 7 | VOX an/aus |
| 2 | VFO A → B → C → D | | 8 | Shift aus/−/+ (F+8 = Reverse) |
| 3 | VFO ↔ Kanal | | 9 | schnelle SMS |
| 4 | Frequenzsuche FC | | 0 | UKW-Radio |
| 5 | Internet | | \* | Scan (halten = Quad-Scan) |
| 6 | Leistung L/M/H | | # | halten = Tastensperre |

| Taste | Funktion |
|---|---|
| ▲ / ▼ | Frequenz ± Schritt oder Kanal ± 1 |
| MENU | Startmenü (SMS · Settings · Internet) |
| EXIT | A ↔ B (bzw. C ↔ D), Eingabe abbrechen |
| PTT | Senden |
| Seitentaste 1 | 1750-Hz-Rufton |
| Seitentaste 2 | kurz = **Kanal speichern**, halten = Taschenlampe |
| Seitentaste 1 beim Einschalten | **Wartungsmodus** |

## Bildschirme

| | |
|---|---|
| ![Hauptbildschirm](vorschau_main.png) | ![Startmenü](vorschau_menu.png) |
| Hauptbildschirm: zwei VFOs, S-Meter, Akku | Startmenü |
| ![Kanal speichern](vorschau_kanal_speichern.png) | ![Kanal bearbeiten](vorschau_settings_kanal.png) |
| Seitentaste 2: Kanal speichern | Settings → Channel |
| ![SMS lesen](vorschau_sms_lesen.png) | ![Internet](vorschau_net_antwort.png) |
| SMS lesen | Internet-Antwort |

Alle Bilder entstehen ohne Funkgerät mit `python tools/preview.py` (gleiche Schriften und Positionen wie im C-Code).

## Selbst bauen

Benötigt: `arm-none-eabi-gcc` (getestet mit 10.3), GNU `make`, Python 3 mit `crcmod`.

```
make            # -> firmware.packed.bin
make clean
python tools/preview.py   # Vorschaubilder
```

Der Flash des K5 hat 60 KB, die Firmware nutzt **61 144 von 61 440 Bytes** (LTO, eigenes printf,
`-Os`). Es sind nur noch knapp 300 Bytes frei.

## Projektaufbau

```
main.c          Hauptschleife: Tasten, Bildschirme, Senden/Empfang, Kanal speichern
mainscreen.c    Hauptbildschirm, Startbild, Speichern-Ansicht
launcher.c      Startmenü
menu.c          Settings (Gruppen, Werte, Kanal-Editor)
sms.c smsui.c   SMS: Pakete, Bestätigung, Digipeater, Bildschirme
netui.c         Internet-Bildschirme
modem.c         Datenmodem: FSK 1200, POCSAG, DTMF
ax25.c          AX.25 / AFSK 1200 (HDLC, NRZI, FCS)
pclink.c        KISS/SMACK über das Programmierkabel, Digipeater
radio.c         Empfang, Senden, Kanäle, Akku, Töne
settings.c      Einstellungen im EEPROM
diag.c          Wartungsmodus
gfx.c font.c    Grafik und Schriften
driver/         BK4819, Display, Tasten, EEPROM, UART, ADC …
tools/k5gate.py Gateway-Programm für den PC (Internet, KISS-TCP 127.0.0.1:8001)
tools/k5web.py  Weboberfläche: Gateway, SMS, AX.25-Terminal, Monitor, KISS-TNC, Funkgerät (tools/web/)
tools/k5mem.py  Einstellungen und Kanäle als Bytes (für die Kabel-Befehle G/E/R/X/B)
tools/k5flash.py Firmware über das Kabel flashen (Bootloader-Protokoll, auch aus der Weboberfläche)
raspi/          Install-Skript für den Raspberry Pi (Dienst mallu-web, linbpq-Node, HAMNET-VPN)
tools/preview.py Vorschaubilder
docs/           Handbücher (PDF/HTML) und Referenz
```

## Versionen

| Version | Neu |
|---|---|
| **1.8** | **Alles über das Kabel einstellbar** (Einstellungen, VFOs, 200 Kanäle) und im Web; Raspberry Pi: Benutzereinstieg mit linbpq, HAMNET per VPN; Snake entfernt (2,4 KB frei); Packet zuverlässiger: alle wartenden Pakete in **einem** Sendedurchgang (FSK und AX.25), TXDELAY von linbpq wird beachtet; **Flashen über die Weboberfläche**, Node-Rufzeichen und Alias im Web änderbar, Weboberfläche neu gestaltet; **Gateway und Packet gleichzeitig** auf zwei Frequenzen (Settings → Internet → Dual GW/PKT); **Dual Watch** für Sprache (VFO A + B oder C + D, die Anzeige bleibt ruhig, unten steht DW); **Quad-Scan zeigt alle 4 Frequenzen** mit Pfeil; **CHIRP** liest und schreibt die Kanäle direkt; **Kanaltyp im Namen** (`GW`, `PKT`, `APRS`, `RPT`, `SX`): Internet-Anfragen gehen automatisch auf den Gateway-Kanal (an das Rufzeichen hinter `GW`) und probieren ohne Antwort die nächsten, Packet sendet auf dem `PKT`-Kanal (im eingestellten TNC-Modus, auch bei Dual GW/PKT) und kehrt danach von selbst zurück; **CTCSS RX** (Rauschsperre öffnet nur mit dem Ton); **Data Mode = DTMF ALL** (SMS auf jedem Kanal als DTMF, für das DM-1701) |
| 1.7 | AX.25: Einstellung **AFSK Baud** (1080–1320, Standard 1200), Testpaket mit Data Test, Bits werden nie verkürzt; Handbücher im Stil klassischer Gerätehandbücher; **Raspberry-Pi-Station mit Weboberfläche** (Packet-Terminal, KISS-TNC im Netz) |
| 1.6 | Kanäle speichern (Seitentaste 2) und bearbeiten (Settings → Channel); Name **mallu Firmware** |
| 1.5 | AX.25 AFSK 1200 senden und empfangen (experimentell), AX25 Heard |
| 1.4.1 | Daten über Relais per DTMF, 2,4 KB kleiner (LTO, eigenes printf) |
| 1.4 | 4 VFOs, Quad-Scan, POCSAG senden, KISS/SMACK-TNC, Digipeater für AX.25 |
| 1.3 | SMS über 2 Digipeater, POCSAG-Empfang |
| 1.1 | alle Tastenfunktionen (F + Taste), UKW-Radio, VOX, FC, Scan |
| 1.0 | SMS über Gateway (VIA) |
| 0.4–0.9 | Internet-Gateway, PC-Link, Burst-Übertragung, Wartungsmodus |
| 0.3 | Startmenü, SMS, Settings, Snake (bis 1.7) |

Ausführlich: [`docs/Referenz.md`](docs/Referenz.md).

## Warum kein FM-Repeater?

Gewünscht war ein Sprach-Relais (Papagei: aufnehmen und wieder aussenden), standalone auf dem Gerät. Das geht beim UV-K5
**nicht**. Der Prozessor hat keine Leitung, um empfangene Sprache abzutasten, und keine, um sie ins Senden einzuspeisen;
die Sprache läuft nur im Funkchip BK4819. Außerdem bleiben nur ~3 KB RAM, das reicht für etwa eine Sekunde Sprache.
Beim Digipeater geht es, weil Datenpakete nur Bytes sind. Auch der Pi kann es ohne Soundkarte nicht: Das Programmierkabel
überträgt nur Daten, und der Pi 3 hat keinen Audio-Eingang. Möglich wären ein Repeater aus **zwei Geräten** (Audiokabel,
VOX) oder ein Papagei über den Pi mit einem **Kabel mit eingebauter Soundkarte** (z. B. AIOC).

## Credits

| Projekt | Lizenz | Was davon in der mallu Firmware steckt |
|---|---|---|
| [DualTachyon](https://github.com/DualTachyon/uv-k5-firmware), [egzumer](https://github.com/egzumer/uv-k5-firmware-custom) | Apache-2.0 | UV-K5: Teile der Treiber (`driver/`, BK4819) und `bsp/` |
| [F4HWN (armel)](https://github.com/armel/uv-k5-firmware-custom) | Apache-2.0 | UV-K5: Teile der Treiber (`driver/`, `bsp/`). Seine AX.25-Arbeit für UV-K1/K5 V3 wurde gelesen, aber nicht übernommen (braucht die NF am ADC, die nur V3/K1 haben) |
| [RadioFoundry](https://github.com/RadioFoundry/RadioFoundry) | MIT | DM-1701: die ganze Firmware-Grundlage (`dm1701/`), LICENSE und AUTHORS bleiben dort erhalten |
| [OpenGD77](https://www.opengd77.com/) | eigene, nicht kommerziell | **nichts übernommen**; die DM-1701-Firmware basiert stattdessen auf RadioFoundry |
| Arm CMSIS, printf (Marco Paland) | Apache-2.0, MIT | UV-K5: `external/` |

Details: [`NOTICE.md`](NOTICE.md).

## Recht und Haftung

- Nur für **Funkamateure** mit gültigem Rufzeichen. Senden nur in den freigegebenen Bändern.
- Nachrichten an Nicht-Funkamateure (Telegram, E-Mail) und automatisch arbeitende Stationen
  (Gateway, Digipeater) unterliegen in Deutschland Einschränkungen – bitte selbst prüfen (BNetzA, DARC).
- Daten werden nicht verschlüsselt. Keine Passwörter funken.
- Benutzung auf eigene Gefahr. Keine Garantie, dass das Gerät danach so funktioniert wie vorher.

**Autoren:** DF5LC · OK8LC

---

## English

**mallu firmware** is a from-scratch firmware for the Quansheng UV-K5 (V1) by **DF5LC** and **OK8LC**.
It turns the radio into a small data transceiver: **SMS between radios, Internet through a gateway,
AX.25 packet radio (AFSK 1200, experimental RX), POCSAG pager RX/TX, digipeater** – plus normal FM
operation with 4 VFOs, 200 memory channels, scan, quad scan, FM broadcast radio and VOX.

- **Manual:** [`docs/mallu-manual-en.pdf`](docs/mallu-manual-en.pdf) (A5, printable)
- **Flash:** power off, hold **PTT**, power on, flash `firmware.packed.bin` with
  <https://egzumer.github.io/uvtools/>. Back up your EEPROM with CHIRP first.
- **Build:** `make` (arm-none-eabi-gcc, make, Python 3 + crcmod).
- **Save a channel:** side key 2 (short) → pick a channel with ▲/▼ → MENU → type a name → MENU.
- **Raspberry Pi:** `sudo bash raspi/install-raspi.sh` turns a Pi 3 with the gateway K5 into a station with a
  web interface (gateway, SMS, AX.25 terminal, monitor, KISS TNC on TCP 8001, all radio settings and memory
  channels over the cable, flashing new firmware, renaming the node). Optional: linbpq user access node (`--node`)
  and HAMNET VPN (`--vpn`). Without a Pi: `python tools/k5flash.py --port COM5 firmware.packed.bin`.
- **New in 1.8:** everything adjustable over the cable and in the web UI, redesigned web UI, frames from the PC
  sent together in one transmission, **dual watch** for voice (VFO A + B or C + D) and **gateway + packet on two
  frequencies** (Settings → Internet → Dual GW/PKT, heard in turn, one transmits at a time). **CHIRP** reads and
  writes the channels directly (Quansheng UV-K5). **Channel type in the name:** `GW DB0ABC` = gateway DB0ABC (Internet
  requests tune there automatically and try the next GW channel when no answer comes), `PKT` = packet (frames from the
  PC go out there), `APRS`, `RPT`, `SX`. Snake was removed.
- **Status:** many features are not yet tested on real hardware. Use at your own risk.
  Transmit only where your licence allows it.

**DM-1701:** `dm1701/` (submodule) is the mallu firmware for the Baofeng DM-1701, built on RadioFoundry (MIT): K5 SMS
over DTMF (set *Data Mode = DTMF ALL* on the K5), BrandMeister SMS, DMR ID profiles, mallu LCD theme. Untested on
hardware. **Credits:** DualTachyon, egzumer, F4HWN (Apache-2.0, K5 drivers), RadioFoundry (MIT, DM-1701 base).
Nothing was taken from OpenGD77. See [`NOTICE.md`](NOTICE.md).
