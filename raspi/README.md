# mallu Gateway auf dem Raspberry Pi

Der Pi wird zur festen Station für ein UV-K5 mit mallu Firmware. Er hängt per Programmierkabel am Funkgerät, und alles läuft über den Browser (Handy, Tablet, PC):

| Reiter | Was geht |
|---|---|
| **Übersicht** | Statusanzeige im Stil des Funkgerät-Displays, gehörte Stationen, Protokoll; Gateway und PC-Link-Modus an/aus; **Rufzeichen mit SSID und Alias des Nodes ändern** |
| **Gateway** | Internet-Gateway für Funkstationen (WX, NEWS, WIKI, BAHN …), alle Dienste ohne Funk testen, lange Texte in Teilen senden |
| **SMS** | SMS an andere Geräte mit mallu Firmware senden und empfangen, mit Zustellbestätigung |
| **Packet-Radio** | AX.25-Terminal: **Connect** zu FlexNet-/BPQ-Knoten, Mailboxen, DX-Cluster (auch über Digipeater), UI-Baken |
| **Funkgerät** | Alle Einstellungen, VFO A–D und die 200 Speicherkanäle über das Kabel lesen und schreiben (Firmware 1.8), mit **Kanaltyp** (Gateway, Packet, APRS, Relais, Simplex) |
| **Flashen** | Neue Firmware über dasselbe Kabel einspielen: die mitgelieferte oder eine eigene `.bin` |
| **Monitor** | alle empfangenen und gesendeten Rahmen, AX.25 dekodiert |
| **TNC** | Das Funkgerät als **KISS-TNC** für andere Programme: TCP-Port 8001 im ganzen Netz und `/run/mallu/kiss` für Linux (kissattach, linbpq) |
| **Einstellungen** | `k5gate.ini` im Browser bearbeiten (Telegram, E-Mail, Passwort …) |

## Installation

Du brauchst einen Raspberry Pi 3 (oder 4/5/Zero 2) mit **Raspberry Pi OS** (Lite reicht) und Internet. Dann:

1. Den Ordner `mallu-firmware` auf den Pi kopieren, z. B. per USB-Stick oder mit
   `scp -r mallu-firmware pi@raspberrypi.local:`
2. Auf dem Pi:
   ```
   cd mallu-firmware/raspi
   sudo bash install-raspi.sh --password MEINPASSWORT
   ```
3. Funkgerät per Programmierkabel an einen USB-Port des Pi. Am Funkgerät:
   - **Settings → SMS → My Call** = dein Rufzeichen
   - **Settings → Internet → PC Link = ON**
   - für Packet-Radio zusätzlich **TNC Mode = AX25** und die Packet-Frequenz einstellen
4. Im Browser **`http://raspberrypi.local:8080`** öffnen. Benutzername beliebig, Passwort wie oben.

Weitere Optionen:

| Befehl | Wirkung |
|---|---|
| `sudo bash install-raspi.sh` | installieren oder aktualisieren (Einstellungen bleiben) |
| `--password XYZ` | Passwort für die Weboberfläche |
| `--http 80` | Weboberfläche auf Port 80 (dann reicht `http://raspberrypi.local`) |
| `--ax25` | zusätzlich Linux-AX.25: Port `radio` per `kissattach` (für `call`, `axcall` …) |
| `--node DO5LC-7` | **Benutzereinstieg:** linbpq-Node mit Mailbox am Funkgerät (dazu `--alias MALLU`, `--locator JO62QM`) |
| `--link DB0XYZ-7@44.225.1.2` | HAMNET-Partnerknoten über AXUDP (Port 10093, `@ip:port` für andere), mehrfach möglich |
| `--sysop-password XYZ` | Sysop-Passwort des Nodes (Telnet, BPQ-Weboberfläche, `PASSWORD`-Befehl am Node) |
| `--node-user NAME:PW[:CALL]` | weiterer Telnet-Benutzer des Nodes, mehrfach möglich (z. B. `dl1abc:geheim:DL1ABC`) |
| `--no-mail` | Node ohne Mailbox starten |
| `--vpn hamnet.conf` | **HAMNET-VPN** einrichten: WireGuard-`.conf` oder OpenVPN-`.ovpn` von deinem HAMNET-Zugang |
| `--uninstall` | alles entfernen (Einstellungen in `/etc/mallu` bleiben) |

Das Skript macht Folgendes:
- installiert `python3-serial`;
- legt den Systembenutzer `mallu` an (Gruppe `dialout`);
- kopiert das Programm nach `/opt/mallu` und legt `/etc/mallu/k5gate.ini` an;
- richtet eine udev-Regel ein, damit das Kabel als `/dev/mallu-k5` erscheint (CH340, PL2303, CP210x, FTDI);
- richtet den Dienst `mallu-web` ein, der beim Booten startet und nach Fehlern oder abgezogenem Kabel neu startet.

## Im Betrieb

```
journalctl -u mallu-web -f          # Protokoll live
sudo systemctl restart mallu-web    # Neustart
sudo nano /etc/mallu/k5gate.ini     # Einstellungen (oder im Browser)
```

**Andere Programme als TNC:**
- APRS-Programme (Xastir, YAAC, APRSIS32) und Direwolf-Clients (Pat, QtTermTCP): KISS über TCP, Host = Pi, Port 8001.
- Linux: `sudo kissattach /run/mallu/kiss radio` (macht `--ax25` automatisch), dann `axcall radio DB0XYZ`.
- Weboberfläche und Programme laufen gleichzeitig. Alle bekommen alles, was das Funkgerät empfängt.

**Packet-Radio-Terminal:** Im Reiter *Packet-Radio* trägst du das Rufzeichen des Knotens ein (z. B. `DB0XYZ`, optional Digipeater) und klickst **Connect**. Danach tippst du Befehle wie am Knoten (`H`, `MH`, `C DB0ABC`, `Q`). Eingehende Connects auf dein Rufzeichen nimmt das Terminal ebenfalls an.

Im Abschnitt `[web]` der ini kannst du außerdem einstellen:
- `mycall`: Rufzeichen mit SSID, z. B. `DO5LC-7`;
- `paclen`, `maxframe`, `t1`, `retries`: das AX.25-Verhalten.

## Benutzereinstieg und HAMNET

```
sudo bash install-raspi.sh --node DO5LC-7 --alias MALLU --locator JO62QM \
     --link DB0XYZ-7@44.225.1.2 --vpn ~/hamnet.conf
```

- **VPN:** Den HAMNET-Zugang (WireGuard- oder OpenVPN-Datei) bekommst du bei einem HAMNET-Sysop bzw. VPN-Anbieter in deiner
  Gegend, das Rufzeichen wird dort geprüft. Der Installer richtet ihn als Dienst `wg-quick@hamnet` bzw.
  `openvpn-client@hamnet` ein. Im Status-Reiter siehst du die HAMNET-Adresse (44.x.x.x).
- **Node:** linbpq kommt aus dem Hibbian-Paketarchiv (Raspberry Pi OS bullseye/bookworm/trixie) und hängt per KISS-TCP
  an der Weboberfläche. Andere Funkamateure connecten per Funk auf `DO5LC-7`, bekommen den Node-Prompt und erreichen
  von dort Mailbox (`BBS`), Nachbarknoten (`N`) und über die AXUDP-Links Knoten im HAMNET (`C DB0XYZ-7`).
- **Verwaltung:** BPQ-Weboberfläche `http://raspberrypi.local:8008`, Telnet Port 8010, Benutzer `sysop`. Passwort: das aus
  `--sysop-password`, sonst das der Weboberfläche, sonst ein beim Installieren erzeugtes (wird angezeigt). Bei einem
  Update bleiben Sysop-Passwort und weitere Benutzer (`--node-user`) erhalten. Konfiguration: `/etc/bpq32.cfg`, danach
  `sudo systemctl restart linbpq`.
- **Telnet-Benutzer:** linbpq lässt per Telnet nur Benutzer aus `/etc/bpq32.cfg` herein, auch für einen Connect ins HAMNET.
  Wer kein Sysop sein soll, bekommt mit `--node-user` ein eigenes Login ohne Sysop-Rechte.
- **Mailbox:** Der Installer startet linbpq mit dem Parameter `mail` (Datei `/etc/systemd/system/linbpq.service.d/mallu.conf`,
  die Startzeile des Pakets bleibt sonst gleich). Startet linbpq damit nicht, nimmt der Installer den Parameter wieder heraus
  und warnt. Beim ersten Start die Mailbox in der BPQ-Weboberfläche unter *Mail Mgmt* einrichten (Rufzeichen `DO5LC-1`).
- Node (`DO5LC-7`) und das Packet-Terminal der Weboberfläche (`DO5LC`) nutzen verschiedene SSIDs und stören sich nicht.

## Firmware flashen im Browser

Im Bereich **Flashen** die mitgelieferte Firmware (aus diesem Paket) oder eine eigene Datei wählen und **Flashen starten**
drücken. Dann das Funkgerät aus- und mit **gedrückter PTT** wieder einschalten. Die Station wartet bis zu 90 Sekunden,
schreibt die Firmware (etwa 20 Sekunden, mit Fortschrittsbalken) und übernimmt danach das Kabel wieder. Vorher mit CHIRP
sichern. Am PC geht dasselbe mit `python tools/k5flash.py --port COM5 firmware.packed.bin`.

## Gateway und Packet auf zwei Frequenzen

Im Reiter **Funkgerät** bei *Gateway und Packet gleichzeitig* z. B. „Gateway VFO A, Packet VFO B“ wählen und in der VFO-Tabelle
die beiden Frequenzen eintragen (am Gerät: Settings → Internet → **Dual GW/PKT**). Das Funkgerät hört dann abwechselnd auf
beiden (alle 120 ms), bleibt bei einem Signal auf der Frequenz und sendet immer nur auf einer: SMS und Gateway-Antworten auf
dem Gateway-VFO, alles von linbpq und dem Packet-Terminal auf dem Packet-VFO (AX.25). Gegenstationen brauchen mindestens
300 ms TX Delay. Die Zuverlässigkeit ist etwas geringer als auf einer einzigen Frequenz. Für Sprache gibt es getrennt davon **Dual Watch**
(Reiter Funkgerät, Gruppe Funk: VFO A + B oder C + D); ist beides an, gilt Gateway/Packet.

## Kanaltypen: Gateway- und Packet-Kanal

Im Reiter **Funkgerät** hat jeder Speicherkanal einen **Typ**. Er steht vorn im Namen und lässt sich deshalb auch mit CHIRP
eintragen: `GW DB0ABC` = Gateway DB0ABC, `PKT DB0FHN` = Packet, `APRS`, `RPT` = Relais, `SX` = Simplex.
- **Packet:** Gibt es einen PKT-Kanal, sendet das Funkgerät alles von linbpq und dem Packet-Terminal dort und bleibt nach dem
  letzten Paket 60 s auf dem Kanal. Für einen Node, der dauerhaft auf einer Frequenz hören soll, stellt man das Funkgerät am
  besten gleich auf den PKT-Kanal.
- **Internet am Handgerät:** Gibt es GW-Kanäle, geht die Anfrage auf den ersten an das Rufzeichen dahinter. Ohne Antwort
  probiert das Gerät die nächsten GW-Kanäle.
- **CHIRP** braucht das Kabel für sich: vorher `sudo systemctl stop mallu-web`, danach `start`.

## Node umbenennen

In der **Übersicht** unter *Node und HAMNET* lassen sich Rufzeichen mit SSID und Alias des Nodes ändern. Die Weboberfläche ruft
dafür als einziges Recht `/opt/mallu/node-set` mit sudo auf (Regel in `/etc/sudoers.d/mallu`). Das Skript ändert
`NODECALL`, `NODEALIAS`, Begrüßungstexte, das Mailbox-Rufzeichen (SSID 1) und den Sysop-Eintrag in `/etc/bpq32.cfg`, legt
`/etc/bpq32.cfg.bak` an und startet linbpq neu. Die Node-SSID muss sich von der des Packet-Terminals unterscheiden.

## Node zuverlässig machen

- **Squelch** so einstellen, dass er ohne Signal geschlossen ist. Bei offenem Squelch hält das Funkgerät den Kanal
  für belegt und wartet vor jedem Paket bis zu 3 s.
- **AFSK Baud** (Reiter Funkgerät) so wählen, dass die Gegenstation deine Pakete sauber dekodiert. **TX Delay** nur so hoch,
  wie nötig, linbpq stellt ihn über `TXDELAY=` in `/etc/bpq32.cfg` ein (300 = 300 ms).
- Die Firmware sendet ab 1.8 alle wartenden Pakete in **einem** Durchgang (TNC Mode mallu FSK und AX.25). Die Werte im Funk-Port von `/etc/bpq32.cfg`
  (`FRACK=8000`, `RESPTIME=1000`, `MAXFRAME=3`, `PACLEN=120`) passen dazu. Bei sehr schlechter Verbindung `MAXFRAME=1`
  und `PACLEN=80`.
- Im Monitor sieht man Wiederholungen (gleiche N(S) mehrfach, `REJ`). Viele davon heißen: Pegel, Antenne oder AFSK prüfen.

## Gut zu wissen

- **Sicherheit:** Ohne Passwort kann jeder im Netz über dein Funkgerät senden. Bitte ein Passwort setzen. Den Pi nicht ohne VPN ins Internet freigeben, denn die Weboberfläche ist nicht verschlüsselt (HTTP).
- **PC-Link-Modus:** Solange er an ist, kannst du am Funkgerät nur Frequenz und Leistung ändern, und das Gerät speichert keine SMS selbst, weil der Pi alles annimmt. Im Status-Reiter kannst du ihn ausschalten.
- **Automatische Stationen** (Gateway, Digipeater, Mailbox-Zugang) unterliegen in Deutschland Regeln. Bitte selbst prüfen (BNetzA, DARC).
- **Ohne Raspberry Pi** läuft die Weboberfläche auch unter Windows: `python tools/k5web.py --port COM5`, dann `http://localhost:8080`. Den seriellen KISS-Port gibt es dort nicht, KISS über TCP schon.
