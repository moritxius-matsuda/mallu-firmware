# mallu Firmware – Ausführliche Referenz (Version 1.8)

Eigene Firmware für den Quansheng UV-K5 **V1** (DP32G030), von Grund auf aufgebaut.
**Größe:** 59,8 KB von 60 KB Flash, 13,1 KB von 16 KB RAM.

**Neu in 1.8:** **Alles über das Kabel einstellbar, Raspberry-Pi-Station mit Benutzereinstieg.**
- **CHIRP direkt:** Die Firmware versteht das Programmierprotokoll der Originalfirmware (`AB CD` … `DC BA`, 38400 Baud,
  auch bei PC Link = OFF; Kennung „1o11 mallu 1.8“, damit CHIRP den normalen UV-K5-Treiber nimmt). Lesen 0x0000–0x1FFF,
  Schreiben nur unter 0x1D00, die Kalibrierung wird nie geschrieben. Nach dem Upload startet das Gerät neu. In CHIRP nur
  Kanäle ändern, die Einstellungsseiten passen nicht zur mallu Firmware.
- **Kanaltyp im Namen:** `GW DB0ABC` = Gateway DB0ABC, `PKT …` = Packet, `APRS`, `RPT …` = Relais, `SX …` = Simplex
  (Typ groß, danach Leerzeichen, `-` oder `:`). **Internet:** die Anfrage geht auf den ersten GW-Kanal an das Rufzeichen
  dahinter (ohne Rufzeichen: Settings → Internet → Gateway); keine Bestätigung oder 90 s keine Antwort → nächster GW-Kanal,
  bis keiner mehr übrig ist; 30 s nach der Antwort zurück zur alten Frequenz. **Packet:** Pakete vom PC gehen auf dem ersten
  PKT-Kanal hinaus, 60 s nach dem letzten zurück. Eine Taste im Hauptbildschirm = sofort zurück auf den eigenen Kanal; nach der Internet-Antwort geht es nach 10 s von selbst zurück. Gespeichert wird
  immer die eigene Frequenz, nicht der GW-/PKT-Kanal. Bei Dual GW/PKT gilt nur die Gateway-Suche (auf dem Gateway-VFO).
- **Data Mode** (Settings → SMS, früher Rptr Data): **MALLU FSK** (Grundeinstellung) / DTMF / DTMF ALL. mallu FSK ist
  das eine Datenverfahren aller Geräte mit mallu Firmware (K5 und DM-1701, Ordner `dm1701/`): Manchester-FSK mit
  1200 Baud im Raw-Modus des Chips (gut 1 s pro Paket), das auch durch den FM-Audioweg anderer Geräte kommt. DTMF
  schickt SMS und ACKs auf Relaiskanälen als DTMF, DTMF ALL auf jedem Kanal. Gehört wird immer beides, mallu FSK und
  DTMF, auf jedem Kanal; die Einstellung wählt nur, wie gesendet wird. Das frühere FSK und FSK2 gibt es nicht mehr;
  beim ersten Start von 1.8 steht Data Mode auf MALLU FSK. Ein DTMF-Paket mit einer verlorenen oder falschen Ziffer
  wird repariert (alle Stellen und Werte durchprobiert, bis die CRC stimmt).
- **Snake entfernt** (2,4 KB Flash und 0,8 KB RAM frei). Das Startmenü hat jetzt drei Kacheln.
- **Neue Befehle am Programmierkabel** (KISS-Befehl 6, PC Link = ON):
  `G` liest alle Einstellungen (Settings 124 Byte, Zusatz 24 Byte, VFO C/D 56 Byte),
  `E` schreibt sie zurück (danach startet das Gerät neu und prüft jeden Wert),
  `R adr len` liest den Speicher (bis 128 Byte), `X adr daten` schreibt Kanäle (8-Byte-Blöcke, nur unter 0x1D00,
  die Kalibrierung ist gesperrt), `B` startet das Gerät neu.
- **Weboberfläche (`tools/k5web.py`)**, neuer Reiter **Funkgerät**: alle Einstellungen, VFO A–D und die
  200 Speicherkanäle lesen und schreiben.
- **Raspberry Pi** (`raspi/install-raspi.sh`): `--node DO5LC-7` richtet einen **linbpq-Node mit Mailbox** als
  Benutzereinstieg am Funkgerät ein, `--link CALL@IP` trägt HAMNET-Partner (AXUDP) ein, `--vpn datei` richtet
  das **HAMNET-VPN** ein (WireGuard oder OpenVPN). Die Mailbox startet automatisch (linbpq-Parameter `mail`,
  abschaltbar mit `--no-mail`), `--sysop-password` setzt das Sysop-Passwort des Nodes und `--node-user NAME:PW[:CALL]`
  legt weitere Telnet-Benutzer an. Bei einem Update bleiben Passwort und Benutzer erhalten.
- **Zuverlässigeres Packet (FSK und AX.25):** Wartende Pakete vom PC gehen jetzt gebündelt in **einem**
  Sendedurchgang raus (bis 7, wie das AX.25-Fenster), statt jedes einzeln mit eigenem Vorlauf. Vor dem Senden
  sammelt das Gerät 80 ms, was der PC zusammen schickt. Die Weboberfläche gibt **TXDELAY** (KISS-Befehl 1) von
  linbpq ans Gerät weiter. Der Installer stellt den Funk-Port von linbpq auf `FRACK=8000`, `RESPTIME=1000`,
  `MAXFRAME=3`, `PACLEN=120`. Wichtig: **Squelch geschlossen** halten, sonst gilt der Kanal als belegt und das
  Gerät wartet vor jedem Paket bis zu 3 s.
- **Flashen über die Weboberfläche** (Bereich *Flashen*) und mit `tools/k5flash.py`: Bootloader-Protokoll des UV-K5
  (38400 Bd, Blöcke zu 256 Byte), nimmt `firmware.packed.bin` oder eine rohe `firmware.bin`. Die Weboberfläche gibt das
  Kabel dafür frei und übernimmt es danach wieder.
- **Node im Web umbenennen:** Rufzeichen mit SSID und Alias des linbpq-Nodes in der Übersicht (Helfer `/opt/mallu/node-set`).
- **Weboberfläche neu gestaltet:** Seitenleiste nach Aufgaben, Statusanzeige im Stil des K5-Displays, Handy-Ansicht,
  dunkler Modus.
- **Dual Watch für Sprache:** Settings → Radio → **Dual Watch** = A + B oder C + D. Die zwei VFOs werden alle 120 ms
  gewechselt; öffnet der Squelch, bleibt das Gerät dort, bis 3 s Ruhe ist (Zeit zum Antworten, PTT sendet auf diesem VFO).
  Die Anzeige springt dabei **nicht** hin und her: Sie bleibt auf deinem VFO, unten steht **DW**, und „RX“ erscheint bei dem
  VFO, auf dem gerade empfangen wird. Tasten holen das Gerät zuerst auf deinen VFO zurück (3 s Pause). Gilt auch für
  Dual GW/PKT. Ist zusätzlich Dual GW/PKT an, gilt Dual GW/PKT.
- **Gateway und Packet gleichzeitig (Dual Watch):** Settings → Internet → **Dual GW/PKT** oder im Web. Das K5 hat nur
  einen Empfänger, deshalb wechselt es alle 120 ms zwischen Gateway-VFO (SMS, K5 FSK) und Packet-VFO (AX.25, unabhängig
  von TNC Mode). Ein Signal hält es 1,5 s auf der Frequenz, eine SMS im Versand oder ein Paket vom PC 3 s (die Antwort
  kommt dort). Gesendet wird immer nur auf einer Frequenz: SMS und Gateway-Antworten auf dem Gateway-VFO, alles vom
  KISS-Port (linbpq, Terminal) auf dem Packet-VFO. Pausiert im Menü, beim Suchlauf und beim UKW-Radio. Die Gegenstationen
  sollten mindestens 300 ms TX Delay haben, damit das Gerät den Anfang mitbekommt.
- **FM-Repeater/Papagei:** nicht möglich. Das UV-K5 hat keinen Weg, Sprache abzutasten oder wieder
  einzuspeisen (siehe README).

**Neu in 1.6:** **Kanäle speichern und bearbeiten.**
- **Seitentaste 2 kurz** (Hauptbildschirm) = aktuelle Frequenz in einen Speicherkanal legen. Links steht der
  VFO, rechts der Zielkanal – vorgeschlagen wird der **erste freie** (z. B. CH006, wenn 1–5 belegt sind).
  **▲/▼** = anderen Kanal wählen (belegte zeigen Name/Frequenz und „OVERWRITE“), **MENU** = weiter,
  **EXIT** = abbrechen. Dann **Name** (Rufzeichen) tippen wie bei SMS (`*` löscht): **MENU** = mit Name
  speichern, **EXIT** = ohne Name speichern. Beim Überschreiben steht der alte Name schon drin.
  Gespeichert wird alles vom VFO: Frequenz, Ablage/Richtung, CTCSS, Leistung, Bandbreite, AM/FM, Reverse.
- **Seitentaste 2 halten** = Taschenlampe (in den anderen Bildschirmen wie bisher kurz drücken).
- **Settings → Channel:** jeden Kanal nachträglich ändern: Channel (▲/▼ = 1–200), Name, Frequency
  (6 Ziffern tippen, `439175` = 439,175 MHz, oder ▲/▼), TX Offset, Offset Dir, CTCSS, TX Power,
  Bandwidth, Modulation, Delete (MENU zweimal). Jede Änderung wird sofort gespeichert; steht das Gerät auf
  dem Kanal, gilt sie sofort.
- Die Kanäle liegen im Format der Originalfirmware/CHIRP (CHIRP liest sie). **Vorher mit CHIRP sichern.**

**Neu in 1.5 (experimentell):** **Echtes Packet-Radio, AX.25 mit AFSK 1200 Baud (Bell 202), senden und
empfangen** – für FlexNet32, PaxOn, APRS. Settings → Internet → **TNC Mode = AX.25 V1** (oder V2). Unten
rechts steht dann **AX25**. Der Empfang nutzt einen Trick (siehe „Packet-Radio mit FlexNet/PaxOn“) und ist
auf dem Gerät noch nicht erprobt – bitte zuerst den **APRS-Test auf 144,800 MHz** machen.

**Neu in 1.4.1:**
- **Daten über Relais per DTMF:** Auf Kanälen mit Shift (Relais) laufen SMS, ACKs und KISS-Pakete jetzt als
  **DTMF-Töne** – die gehen durch jedes FM-Relais. Der Funkchip erzeugt und erkennt sie selbst. Unten rechts
  steht dann **DTMF**. Settings → SMS → **Rptr Data** = DTMF (Standard) / FSK, **DTMF Speed** = FAST /
  NORMAL / SLOW. Simplex bleibt FSK. Siehe „Über ein Relais“.
- Firmware 2,4 KB kleiner (Link-Time-Optimierung, eigenes schlankes printf).

**Neu in 1.4:** AFSK ist komplett entfernt – alle Daten laufen nur noch als **FSK** (1200 Baud, direkt
vom Funkchip). Achtung: FSK geht **nicht über normale FM-Sprachrelais**, nur simplex oder über K5-Digipeater.
- **POCSAG senden:** SMS → Write, bei **TO** eine **RIC als Ziffern** eintragen (z. B. `1234567`). Der Text
  (max. 40 Zeichen) geht als Alphanumerik-Pager-Ruf mit 1200 Baud auf dem **aktuellen Kanal** raus
  (z. B. VFO D = 439,9875 MHz). Pager Var gilt auch beim Senden (Bitlage/Polarität).
- **4 VFOs A, B, C, D:** **2 halten** (oder F + 2) = A → B → C → D. Angezeigt wird das Paar A/B bzw. C/D,
  **EXIT** wechselt innerhalb des Paars. Standard: C = 144,800, D = 439,9875 MHz.
- **Quad-Scan:** **\* halten** = Scan über A, B, C, D (z. B. 2× VHF, 2× UHF). Bei Signal bleibt er 3 s stehen.
  **▲/▼** = auf dem VFO stehen bleiben, auf dem **zuletzt etwas gehört** wurde. Jede andere Taste = Stopp,
  zurück zum VFO vom Start. (* kurz = normaler Scan wie bisher.) Ab 1.8 zeigt das Display dabei **alle vier Frequenzen**
  untereinander, ein **Pfeil** steht vor dem VFO, der gerade abgehört wird; bei Signal ist der Buchstabe invertiert.
- **Große Schrift** (Namen im Hauptbildschirm) zeigt Kleinbuchstaben ab 1.8 als Großbuchstaben (420 Bytes gespart).
- **FSK-Digipeater (VIA):** Settings → SMS → **Digi = ON**: gibt SMS mit diesem Gerät als VIA1/VIA2 weiter
  **und** AX.25-Pakete aus dem KISS-Netz, die dein Rufzeichen (auch mit SSID, z. B. `DO5LC-1`) als
  nächsten Digipeater im Pfad haben.
- **Kompletter Digipeater/TNC für PC/FlexNet32:** PC Link = ON, dann ist der K5 am COM-Port ein KISS-TNC
  (38400 Baud). Neu: **SMACK** (KISS mit CRC, wie FlexNet es nutzt) wird automatisch erkannt, KISS-
  **TXDELAY** vom PC wird beachtet. Siehe „FlexNet32 / Digipeater am PC“.
- Entfernt: Data Simplx/Rptr, AFSK Level, AFSK Var, Data Dev, TNC Mode. **Alle Geräte auf 1.4 bringen.**

**Neu in 1.3:**
- **SMS über bis zu 2 Digipeater:** beim Schreiben **TO**, **VIA1**, **VIA2** (z. B. DB0ABC = Einstieg,
  DB0DEF = Ausstieg). Jeder Abschnitt wird einzeln bestätigt. Die Digipeater brauchen diese Firmware und
  **Settings → SMS → Digi = ON**. Simplex oder über Relais, je nach eingestelltem Kanal.
- **POCSAG-Empfang (Pager, experimentell):** Settings → **Pager**: Pager ON, **RIC 1/RIC 2** eintragen.
  Auf **439,9875 MHz** (DAPNET) dekodiert das Gerät Pager-Nachrichten für deine RICs, sie landen im SMS-Eingang.
- Hauptbildschirm unten rechts: **POC** = Pager-Empfang auf diesem Kanal.
- Im PC-Link-Modus geht jetzt auch **Taste 8 (Shift)**.

**Neu in 1.2:**
- Datenverfahren AFSK (in 1.4 wieder entfernt).
- Taste 8 getauscht: **8 halten = Relais-Shift**, **F + 8 = Reverse**.

**Neu in 1.1:**
- **Alle Tasten machen, was draufsteht**: **F (#) und dann die Taste**, oder die Taste **halten**.
  Kurz gedrückt bleiben die Ziffern zum Frequenz-Eintippen. Neu dabei: **Scan** (*),
  **VOX** (7), **UKW-Radio** (0), **Frequenzsuche FC** (4), **Bandwechsel** (1), **Shift/Reverse** (8),
  **Internet** (5), **schnelle SMS** (9). Liste: „Tasten (Hauptbildschirm)“.
- Settings → Audio → **VOX** (OFF, Stufe 1–10).
- Einstellungen von 0.8–1.0 bleiben erhalten.

**Neu in 1.0:**
- **SMS über ein Relais-Gateway** (z. B. DK0ZZ, ein Gerät mit PC Link und `k5gate.py`): beim Schreiben
  im Feld **VIA** das Gateway eintragen. Die SMS geht an das Gateway, das schickt sie an den Empfänger.
  Der sieht dich als Absender und `[DK0ZZ]` vor dem Text; „Antworten“ geht automatisch wieder über DK0ZZ.
- Über ein Relais sind 40 statt 49 Zeichen möglich (das Rufzeichen muss mit in die SMS).

**Neu in 0.9:**
- **Auf Relais-Kanälen (Ablage +/−) wird automatisch FFSK gesendet**: zwei Töne 1200/1800 Hz mitten im
  Sprachbereich, wie bei Packet Radio. Das alte Verfahren (direktes FSK wie AirCopy) wird von den
  Filtern eines Sprach-Relais zerstört – man hört es, aber es dekodiert nicht.
  Simplex-Kanäle senden wie bisher.
- Firmware 0.9 auf **beiden** Geräten nötig (0.8 und 0.9 verstehen sich auf Relais nicht).

**Neu in 0.8:**
- **Internet über Relais**: wird automatisch erkannt (Kanal mit Ablage +/−, ohne Reverse).
  Längere Wartezeit vor dem Senden (Relais muss erst aufmachen), Relais-Nachlauf wird nicht als
  „belegt“ gewertet, längere Wartezeit auf die Quittung.
- **Burst-Sendung**: das Gateway schickt bis zu 4 Antwort-Teile mit *einer* Tastung, das Handgerät
  quittiert einmal mit der Liste der angekommenen Teile, nur fehlende Teile werden nochmal gesendet.
  Über ein Relais ist eine lange Antwort so etwa 3-mal schneller.
- **Fehler behoben: der letzte Teil wurde abgeschnitten.** Das Skript hat beim Aufteilen an Leerzeichen
  Platz verschenkt, darum passte der Text nie ganz rein und endete mitten im letzten Teil mit „...“.
  Jetzt werden die Teile voll genutzt (das Funkgerät bricht die Zeilen selbst um).
- Piepton erst, wenn keine Teile mehr kommen (ein Piepton mitten drin hat den nächsten Teil verpasst).
- Firmware 0.8 auf **beiden** Geräten und `k5gate.py` 0.8 nötig. Einstellungen bleiben erhalten.

**Neu in 0.7:**
- **Internet-Menü in Gruppen** (Info, Network, Ham Radio, Tools, Messages) und viele neue Dienste:
  Ping, Traceroute, DNS, Whois, Website- und Port-Check, Gateway-IP, Bandbedingungen, DX-Cluster,
  Rufzeichen-Suche, QTH-Locator, Sonne/Mond, Bahn-Abfahrten, Feiertage, Rechner, Währungen, Krypto.
- Neues `k5gate.py` 0.7 nötig (die Firmware schickt die neuen Befehle, das alte Skript kennt sie nicht).

**Neu in 0.6:**
- **Längere Internet-Antworten:** Settings → Internet → **Max Parts** = 1–20 Teile à 49 Zeichen
  (bis 980 Zeichen). Das Gateway schickt nie mehr Teile als eingestellt, und hört früher auf, wenn der
  Inhalt zu Ende ist. Mehr Teile = mehr Inhalt: Wikipedia liefert mehr vom Artikel, Wetter bis zu 7 Tage,
  News mehr Schlagzeilen. Jeder Teil dauert etwa 2 s Funkzeit.
- Neues Antwort-Format: **beide Geräte auf 0.6 und das neue k5gate.py** verwenden.

**Neu in 0.5:**
- **Rauschsperre wie im Original:** öffnet nur bei Signal **und** wenig Rauschen (Werkskalibrierung).
  Vorher reichte ein hoher Störpegel (PC, USB-Kabel, Gerät daneben), dann rauschte es dauernd,
  und das Gerät hielt den Kanal für belegt und wartete bis zu 15 s mit dem Senden.
- **Pop-up überall:** neue SMS und Internet-Antworten erscheinen in jedem Menü (auch Settings).
- **Internet: Warten ist Pflicht.** Während auf die Antwort gewartet wird, geht nichts anderes (auch kein PTT).
  EXIT fragt „Cancel request?“ – mit MENU abbrechen, dann wird die Antwort **abgelehnt** statt zugestellt.
- Mehr Wiederholungen bei Internet-Anfragen, Antwort erst wenn alle Teile da sind, Settings → System → **RX Signal**.
- **PC-Link-Modus:** Solange `k5gate.py` läuft, lässt sich am Gateway nur Frequenz und Sendeleistung ändern, SMS werden nicht gespeichert.
- **Wartungsmodus:** obere Seitentaste beim Einschalten halten (Tests, EEPROM ansehen, Löschen/Zurücksetzen).

**Neu in 0.4:** Internet-Modus über ein Gateway (Wetter, Nachrichten, Wikipedia, Uhrzeit,
Telegram, E-Mail), PC-Link (Gateway und PC-Modem über das Programmierkabel).
**Behoben:** Sprache wurde nach SMS-Empfang nicht mehr moduliert (FSK blieb an).

Neu in 0.3: Startmenü, SMS zwischen Geräten mit dieser Firmware, eigenes Rufzeichen,
viele neue Einstellungen, Tastensperre, Roger-Beep, Snake.

Vorschau ohne Funkgerät: `vorschau_*.png` (erzeugt mit `python tools/preview.py`,
gleiche Schriften und Positionen wie im C-Code).

> ⚠️ **Noch nicht auf echter Hardware getestet.** Bitte zuerst den Abschnitt „Erster Test“ lesen.

## Hauptbildschirm

```
┌──────────────────┬──────────────────┐
│[A] CH012     [RX]│ B  CH013         │   aktiver Kanal: Buchstabe invertiert
│    DB0SAG        │    DB0DTR        │   aktiv = große Schrift
│ 439.175 -7.6     │ 439.375 -7.6     │   Frequenz und Ablage
│ TX HIGH 25K      │ TX HIGH 25K      │   Leistung, Bandbreite (oder RX ONLY)
├──────────────────┴──────────────────┤
│ 1  2  3  4  5  6  7  8  9  +20 +40  │   S-Meter
│ -87 dBm  S9+6    PC ✉2 🔒   7.92V   │   Signal, PC-Link an, neue SMS, Tastensperre, Akku
│ SQ 3  TX 431.575  T 67.0  REV       │   Rauschsperre, Sendefrequenz, Ton, Reverse
└─────────────────────────────────────┘
```

## Tasten (Hauptbildschirm)

**Kurz drücken** = Ziffer (Frequenz eintippen). **F (#), dann die Taste** oder **Taste halten** (~1 s)
= das, was auf der Taste steht. Nach F steht unten „F – PRESS A KEY“; EXIT bricht ab.

| Taste | kurz | F + Taste / halten |
|---|---|---|
| 1 Band | Ziffer 1 | nächstes Band (18–50, 50–76, 76–108, Flugfunk AM, 2 m, 174–350, 350–400, 70 cm, 470–1300 MHz); jedes Band merkt sich seine Frequenz |
| 2 A/B | Ziffer 2 | VFO A → B → C → D |
| 3 VFO/MR | Ziffer 3 | VFO ↔ Speicherkanal |
| 4 FC | Ziffer 4 | **Frequenzsuche**: das andere Gerät ganz nah (unter 1 m) senden lassen → Frequenz und CTCSS-Ton werden erkannt, MENU übernimmt sie |
| 5 | Ziffer 5 | **Internet**-Menü |
| 6 H/M/L | Ziffer 6 | Sendeleistung High → Mid → Low |
| 7 VOX | Ziffer 7 | VOX an/aus (Stufe unter Settings → Audio → VOX) |
| 8 R | Ziffer 8 | **8 halten** = Relais-Shift: aus → minus → plus → aus (ohne eingestellte Ablage: 2 m 600 kHz, 70 cm 7,6 MHz). **F + 8** = Reverse an/aus |
| 9 Call | Ziffer 9 | **schnell eine SMS** schreiben (EXIT/Senden = zurück) |
| 0 FM | Ziffer 0 | **UKW-Radio** 87,5–108 MHz |
| * Scan | – | **Scan** starten: VFO = durch das aktuelle Band, Kanalmodus = durch die Kanäle. Hält bei Signal, 3 s danach geht es weiter. ▲/▼ = Richtung, jede andere Taste = Stopp. **\* halten** = **Quad-Scan** A–D, ▲/▼ = auf dem zuletzt gehörten VFO bleiben |
| # (F) | Funktion | **halten** = Tastensperre an/aus |

| Taste | Funktion |
|---|---|
| ▲ / ▼ | Frequenz ± Schritt (VFO) oder nächster/vorheriger Kanal (halten = schnell) |
| 0–9 | Frequenz eintippen, 6 Ziffern: `439175` = 439,175 MHz. Im Kanalmodus 3 Ziffern: `012` |
| EXIT | Innerhalb des Paars wechseln (A↔B, C↔D), oder Eingabe abbrechen |
| MENU | **Startmenü** |
| PTT | Senden (funktioniert auch bei Tastensperre) |
| Seitentaste 1 | 1750-Hz-Rufton (Dauer siehe „1750 Burst“) |
| Seitentaste 2 | **kurz** = Frequenz als Kanal speichern, **halten** = Taschenlampe (andere Bildschirme: kurz = Taschenlampe) |

### UKW-Radio (0)

▲/▼ = 0,1 MHz (halten = schnell), `*` = nächsten Sender suchen, Ziffern = Frequenz (`995` = 99,5,
`1027` = 102,7), EXIT = zurück. Kommt auf dem Amateurfunk-Kanal ein Signal, pausiert das Radio
und du hörst die Station; SMS kommen weiter an. PTT beendet das Radio.

### VOX (7)

Senden mit der Stimme, ohne PTT. 1 s nach dem Sprechen hört es auf. Nicht während Empfang, Scan,
UKW-Radio oder wenn eine SMS rausgeht. Stufe unter Settings → Audio → VOX (1 = am empfindlichsten,
Werte aus der Kalibrierung des Geräts). Mit Headset am besten.

## Startmenü

MENU öffnet drei Kacheln: **1 SMS**, **2 SETTINGS**, **3 INTERNET** (Snake gibt es seit 1.8 nicht mehr).
Drei sind zu sehen, die Reihe läuft mit (`<` / `>` oben zeigen, dass es weitergeht).
▲/▼ wählt, MENU öffnet, oder direkt 1–4 drücken. EXIT = zurück.
Auf der SMS-Kachel steht die Zahl der ungelesenen Nachrichten.

## SMS

SMS funktionieren **nur zwischen Geräten mit dieser Firmware** (z. B. deinen beiden K5).
Übertragen wird per FSK mit 1200 Baud auf der aktuellen Frequenz, eine SMS dauert etwa 0,5 s.

**Zuerst dein Rufzeichen eintragen:** Settings → SMS → My Call. Ohne Rufzeichen kann man nicht senden.

### SMS-Menü
- **Write SMS** – neue Nachricht
- **Inbox** – empfangene Nachrichten
- **Sent** – gesendete Nachrichten mit Status
- **Delete All** – alles löschen (MENU zweimal drücken)

In den Listen: `*` ungelesen, `>` wird gesendet, `+` zugestellt, `!` nicht zugestellt.

### Schreiben
1. **An:** Rufzeichen tippen, oder mit ▲/▼ auswählen: `ALL` (an alle) und die zuletzt benutzten Rufzeichen. MENU = weiter.
2. **Text:** Tippen wie beim alten Handy – Taste mehrmals drücken (2 = A B C 2), nach 1 s steht der Buchstabe fest.
   - `#` wechselt ABC / abc / 123 (oben rechts angezeigt)
   - `*` löscht das letzte Zeichen
   - `0` = Leerzeichen, `1` = Satzzeichen `. , ? ! - : / @ '`
   - ▲/▼ fügt fertige Texte ein: „QRV?“, „QSL, 73!“, „Bin auf dem Relais“, „Bin QRT, 73“ …
   - bis zu 49 Zeichen
3. **MENU = senden.** EXIT = zurück.

### Lesen
Absender oben, Text darunter. ▲/▼ = nächste Nachricht, **MENU = antworten**
(bei einer nicht zugestellten eigenen SMS: erneut senden), **`*` zweimal = löschen**.

### Zustellung
- Ist eine SMS an dein Rufzeichen gerichtet, schickt dein Gerät automatisch eine Bestätigung (Auto ACK).
- Der Absender wartet 3 s auf die Bestätigung und sendet sonst noch einmal (Settings → Retries, Standard 2).
  Danach steht „SMS NOT DELIVERED“ da.
- Ist der Kanal belegt, wartet das Gerät bis zu 15 s.
- An `ALL` gibt es keine Bestätigung.
- Eine neue SMS piept (zwei Töne) und wird auf dem Hauptbildschirm und im Startmenü sofort angezeigt.
  In allen anderen Menüs (Settings, SMS, Internet) erscheint ein Pop-up: MENU = lesen, EXIT = später.

### Speicher
Die letzten **20** SMS stehen im RAM, die letzten **6** bleiben auch nach dem Ausschalten im EEPROM.

> **Hinweis:** Die SMS liegen im EEPROM bei 0x1C00–0x1CFF und 0x1D80–0x1DFF. Bei 0x1C00 speichert die
> normale Quansheng-Firmware ihre **DTMF-Kontakte** – die werden überschrieben. Kanäle bleiben unberührt.

## Settings

Drei Spalten: **Groups | Setting | Config**.
▲/▼ wählt aus, **MENU** geht eine Spalte nach rechts, **EXIT** eine nach links (aus „Groups“ raus = speichern und zurück).
In „Config“ ändert ▲/▼ den Wert sofort. Sind mehr als 6 Einträge da, wird gescrollt (`^`/`v` oben).

| Gruppe | Einstellung | Werte |
|---|---|---|
| **Repeater** | TX Offset | 0–99,999 MHz (▲/▼ = 100 kHz, oder 6 Ziffern eintippen: `007600`) |
| | Offset Dir | OFF / + / − |
| | Reverse | OFF / ON |
| | CTCSS | OFF, 67.0 … 254.1 Hz (nur TX), danach dieselben Töne als TX+RX (Rauschsperre öffnet nur mit dem Ton) |
| | 1750 Burst | HOLD (solange gedrückt) / 0,5 / 1 / 2 s |
| **Radio** | TX Power | LOW / MID / HIGH |
| | Bandwidth | WIDE 25K / NARR 12.5K |
| | Step | 2.5K … 100K |
| | Modulation | FM / AM (AM nur Empfang) |
| | TX Lock | OFF / ON (Senden komplett gesperrt) |
| | Busy Lock | OFF / ON (nicht senden, wenn der Kanal belegt ist) |
| | Roger Beep | OFF / BEEP / 2 TONES (am Ende jeder Sendung) |
| **Audio** | Squelch | OPEN, 1–9 (wie im Original: Signal + Rauschen + Störimpulse, Werkskalibrierung) |
| | Volume | 1–10 |
| | Mic Gain | 1–5 |
| | Key Beep | OFF / ON |
| **Display** | Brightness | 1–10 |
| | Light Off | NEVER, 5–60 s |
| | Light on RX | OFF / ON (Licht an, wenn ein Signal kommt) |
| | Contrast | 1–20 |
| | Invert | OFF / ON (helle Schrift auf dunklem Grund) |
| | Battery In | VOLT / PERCENT |
| **SMS** | My Call | dein Rufzeichen, bis 7 Zeichen (MENU = bearbeiten, Tippen wie bei SMS) |
| | Auto ACK | OFF / ON |
| | Retries | 0–3 |
| | TX Delay | 100–800 ms (Wartezeit nach dem Einschalten des Senders) |
| | Show All | OFF / ON (auch SMS an andere Rufzeichen mitlesen, mit `>RUFZEICHEN` davor) |
| | Rptr Delay | 300–1500 ms (Wartezeit auf Relais-Kanälen) |
| | SMS Beep | OFF / ON |
| | Digi | OFF / ON: SMS (VIA1/VIA2) und AX.25-Pakete mit diesem Rufzeichen im Pfad weitergeben |
| | Data Mode | DTMF (Standard) / FSK / DTMF ALL / FSK2: Datenverfahren auf Relais-Kanälen (Shift an, Reverse aus). DTMF ALL sendet SMS auf jedem Kanal als DTMF, auch simplex; FSK2 auf jedem Kanal als Manchester-FSK (schnell) – beides für SMS mit dem DM-1701 (mallu auf RadioFoundry) |
| | DTMF Speed | FAST (50/40 ms) / NORMAL (70/60 ms) / SLOW (100/100 ms) Ton/Pause je Ziffer. Beide Geräte gleich ist nicht nötig, aber FAST nur bei gutem Signal |
| **Internet** | Gateway | Rufzeichen des Gateway-Geräts (siehe Internet-Modus) |
| | TNC Mode | K5 FSK (eigene Pakete, nur K5 untereinander) / **AX.25 V1** / **AX.25 V2** (echtes Packet-Radio AFSK 1200, V1/V2 = Polarität beim Empfang). Bei AX.25 empfängt der K5 keine SMS |
| | PC Link | OFF / ON – nur am Gateway-Gerät einschalten |
| | Max Parts | 1–20 (Standard 8): so viele Teile à 49 Zeichen darf eine Internet-Antwort höchstens haben |
| | AFSK Baud | 1080–1320 (Standard 1200): Sendetempo bei AX.25. Data Test sendet bei AX.25 ein UI-Testpaket an TEST |
| | Dual Watch | (Gruppe Radio) OFF / A + B / C + D: zwei VFOs abwechselnd hören (Sprache), bei Signal 3 s Halt, PTT sendet auf dem gerade gehörten VFO, Anzeige **DW** |
| | Dual GW/PKT | OFF / A / B / B / A / C / D / D / C: Gateway (SMS, K5 FSK) auf dem ersten, Packet (AX.25) auf dem zweiten VFO, abwechselnd gehört (siehe „Gateway und Packet gleichzeitig“) |
| **Pager** | Pager | OFF / ON (POCSAG-Empfang auf 439,9875 MHz) |
| | RIC 1 / RIC 2 | Pager-Adresse, Ziffern tippen, `*` löscht |
| | Pager Var | 1–4: Bitlage/Polarität für Empfang und Senden (ausprobieren, siehe Pager) |
| **System** | TX Timeout | 30–300 s |
| | Key Lock | HOLD # / AUTO 15 / 30 / 60 s |
| | Boot Screen | OFF / ON (Rufzeichen beim Einschalten) |
| | Reset All | MENU zweimal: alles auf Standard, SMS gelöscht |
| | Battery | Anzeige, z. B. „7.92V 85%“ |
| | AX25 Heard | Letzte AX.25-Station und gute/fehlerhafte Rahmen, z. B. „DB0ABC-1 12/3“. MENU = zurücksetzen |
| | Data RX | Empfangsdiagnose, z. B. `S2P2C0`: `S` Sync gefunden, `P` Pakete, `C` davon mit richtiger Prüfsumme. ▲/▼ = auf 0 |
| | Data Test | ▲/▼ = Testpaket senden. Der Empfänger zeigt `Anzahl:E<falsche Bits>@<erstes falsches Byte>`, z. B. `3:E0@0` = 3 Tests fehlerfrei, ein `!` am Ende = Prüfsumme falsch |
| | RX Signal | live: Signal dBm / Rauschen / Störimpulse, z. B. `-121/78/12` (siehe „Störpegel“) |
| | Firmware | Version |

Die Werte unter Repeater und Radio (außer TX Lock, Busy Lock, Roger) gelten für den aktiven Kanal (A oder B).

> Die Einstellungen der Versionen 0.3 bis 0.5 werden übernommen (Rufzeichen, Werte, Highscore bleiben).

## Internet-Modus

Der K5 hat kein Internet. Darum gibt es ein **Gateway**: ein zweites Gerät mit dieser Firmware,
das per Programmierkabel am PC hängt. Auf dem PC läuft `tools/k5gate.py`. Das Handfunkgerät
schickt eine Anfrage als SMS an das Gateway, der PC holt die Antwort aus dem Internet und
funkt sie zurück.

```
 Handgerät  ──Funk──►  Gateway-K5  ──Kabel──►  PC (k5gate.py)  ──►  Internet
 (dein Rufzeichen)     (z. B. DB0GW, PC Link ON)
```

### Gateway einrichten (einmal)

1. Gateway-Gerät: **My Call** eintragen (ein eigenes Rufzeichen, anders als das Handgerät),
   **Settings → Internet → PC Link = ON**. Unten links auf dem Hauptbildschirm steht dann „PC“.
2. Gleiche Frequenz wie das Handgerät, Programmierkabel an PC und Gateway.
3. Auf dem PC (Python 3):
   ```
   pip install pyserial
   python tools/k5gate.py COM5
   ```
   COM5 durch den Port des Kabels ersetzen (Geräte-Manager → Anschlüsse).
   Beim ersten Start wird `tools/k5gate.ini` angelegt. Darin:
   - `allowed` – Rufzeichen, die das Gateway benutzen dürfen (leer = alle)
   - `home` – Wetter-Ort, wenn keiner angegeben ist
   - `[telegram]` – Bot-Token und chat_id (Bot bei @BotFather anlegen)
   - `[mail]` – SMTP zum Senden, IMAP (optional) für Antworten, `[names]` = Adressbuch
   - `[hamqth]` – optional Login von hamqth.com, dann findet CALL Rufzeichen aus allen Ländern
4. Ohne Funkgerät testen: `python tools/k5gate.py --test "WX Berlin"`

### PC-Link-Modus (Gateway)

Sobald `k5gate.py` läuft, schaltet es das Gateway-Gerät in den **PC-Link-Modus** (unten steht
„PC LINK MODE“, „PC“ ist invertiert):
- Nur noch **Frequenz** (▲/▼, Ziffern, `*` VFO/Kanal) und **Sendeleistung** (`#` = LOW → MID → HIGH).
- MENU und EXIT sind gesperrt, es öffnen sich keine Menüs und keine Pop-ups.
- Empfangene und gesendete SMS werden **nicht gespeichert**, sie gehen nur an den PC.
- Skript mit Strg+C beenden → Gerät sofort wieder normal. Stürzt das Skript ab oder wird das Kabel
  gezogen, ist das Gerät nach 15 s von selbst wieder normal.

### Handgerät

**Settings → Internet → Gateway** = Rufzeichen des Gateway-Geräts. Dann **MENU → 3 INTERNET**:

Das Internet-Menü ist in **Gruppen** sortiert: erst Gruppe wählen (1–7), dann den Dienst (1–9).
▲/▼ wählt, MENU öffnet, EXIT = eine Ebene zurück.

| Gruppe | Dienst | Eingabe | Befehl | Antwort |
|---|---|---|---|---|
| **1 Info** | Weather | Ort | `WX` | Wetter jetzt, dann bis 7 Tage (je nach Max Parts) |
| | News | – | `NEWS` | Schlagzeilen (tagesschau) |
| | Wikipedia | Suchwort | `WIKI` | Artikel, je nach Max Parts länger |
| | Time | – | `TIME` | Datum und Uhrzeit des Gateways |
| | Sun + Moon | Ort | `SUN` | Sonnenauf-/untergang heute und morgen, Mondphase |
| | Train Times | Bahnhof | `BAHN` | Abfahrten mit Zug, Ziel, Gleis, Verspätung, Ausfall |
| | Holidays | – | `FEIERTAG` | nächste Feiertage in Deutschland |
| **2 Network** | Ping | Host/IP | `PING` | 4 Pings: Antworten, min/mittel/max ms |
| | Traceroute | Host/IP | `TRACE` | Hops mit IP und Zeit (bis 20 Hops, dauert bis ~40 s) |
| | DNS Lookup | Host oder IP | `DNS` | A, AAAA, MX, NS – bei IP der Name |
| | Whois | Domain | `WHOIS` | Status, Datum, Registrar, Nameserver; „FREI“ wenn nicht registriert |
| | Website Check | Adresse | `WEB` | erreichbar?, HTTP-Code, Ladezeit, Größe, Titel |
| | Port Check | Host Port | `PORT` | z. B. `example.com 443`: offen / zu / gefiltert |
| | Gateway IP | – | `IP` | öffentliche IP des Gateways, Ort, Provider |
| **3 Ham Radio** | Band Cond. | – | `SOLAR` | SFI, Sonnenflecken, A/K, Bänder Tag/Nacht (hamqsl.com) |
| | DX Cluster | – | `DXC` | neueste Spots: Zeit, kHz, Rufzeichen, Kommentar |
| | Callsign | Rufzeichen | `CALL` | Name, QTH, Locator (alle Länder mit HamQTH-Login, sonst nur US) |
| | QTH Locator | Ort | `LOC` | Maidenhead-Locator und Koordinaten |
| **4 Tools** | Calculator | Rechnung | `CALC` | Ziffern tippen, **▲/▼ = + − × ÷ ( ) .** |
| | Currency | `100 USD EUR` | `FX` | Umrechnung mit EZB-Kurs |
| | Crypto | Coin, z. B. BTC | `CRYPTO` | Kurs in EUR/USD, 24-h-Änderung |
| **5 Messages** | Telegram | Text | `TG` | geht an deinen Telegram-Chat |
| | E-Mail | Name + Text | `MAIL` | geht als Mail raus |
| **6 Help** | | – | `HELP` | alle Befehle |
| **7 Last Answer** | | – | – | letzte Antwort nochmal ansehen |

Ablauf: Anfrage senden → „GATEWAY GOT IT“ (das Gateway hat bestätigt) → „RECEIVING PART 2 OF 5“ →
die Antwort öffnet sich, sobald alle Teile da sind. Eine Antwort hat höchstens so viele Teile à 49 Zeichen, wie unter **Max Parts** eingestellt (1–20).
Kommt 25 s lang kein Teil mehr, wird angezeigt, was da ist (fehlende Teile = `[...]`).
Kommt nach 90 s gar nichts, steht „NO ANSWER FROM INTERNET“ da. In der Antwort scrollt ▲/▼, EXIT = zurück.

**Während des Wartens** geht nichts anderes, auch PTT ist gesperrt (sonst würdest du die Antwort überdecken).
**EXIT** → „CANCEL REQUEST?“ → **MENU = ja**: Die Anfrage wird abgebrochen, Teile, die danach noch kommen,
beantwortet dein Gerät mit „abgelehnt“ (statt „zugestellt“). Das Gateway hört dann auf zu senden und
schreibt „ABGELEHNT (Anfrage abgebrochen)“ ins PC-Fenster. Auf dem Gerät steht „CANCELLED - ANSWER REJECTED“.
EXIT im Abfrage-Fenster = doch weiter warten.

Kommt eine Antwort (z. B. aus Telegram), während du in einem anderen Menü bist, erscheint ein **Pop-up**:
MENU = öffnen, EXIT = später (unter „Last Answer“).

**Antworten aus Telegram oder per Mail** gehen an das Rufzeichen, das zuletzt etwas geschickt hat:
kurze (bis 49 Zeichen) als normale SMS, längere als Internet-Antwort.

Das Gerät setzt die Teile-Zahl selbst vor die Anfrage (`#12 WIKI Funk`). Ohne `#zahl` gelten 8 Teile.
Man kann die Befehle auch als normale SMS an das Gateway schicken, z. B. `WX Hamburg`, `PING darc.de`,
`TRACE 1.1.1.1`, `BAHN Trier Hbf`, `CALC 2*(3+4)`, `FX 50 EUR CHF`, `MAIL mama Bin gleich da`, `HELP`.

Ping und Traceroute laufen mit den Programmen des Gateway-PCs (Windows: `ping`/`tracert`).
Als Host gehen nur Namen und IP-Adressen (Buchstaben, Ziffern, Punkt, Minus), sonst nichts.
Die Dienste sind kostenlos und ohne Anmeldung: open-meteo, tagesschau, Wikipedia, dns.google, rdap.org/whois,
ipify/ipinfo, hamqsl.com, hamqth.com, callook.info, DBF (dbf.finalrewind.org), date.nager.at, frankfurter.app, coingecko.
Fällt einer aus, kommt „Fehler beim Abruf“, die anderen gehen weiter.

### PC-Modem (KISS)

Solange `k5gate.py` läuft, gibt es auf dem PC einen **KISS-TCP-Server auf 127.0.0.1:8001**.
Programme, die KISS können (z. B. Direwolf-Clients, APRS-Programme, eigene Skripte), schicken darüber
Datenpakete bis 512 Byte über Funk. Gegenstelle: ein zweites Gateway mit PC Link oder ein Gerät mit
der Data-Link-Firmware (gleiches Paketformat). Ohne Gateway-Programm geht auch direkt KISS über den
COM-Port (38400 Baud).

### SMS über ein Gateway weiterleiten (VIA)

Wenn der Empfänger dich direkt nicht hört, aber das Gateway schon:

1. SMS → Write: **TO** = Empfänger, MENU → **VIA** = Rufzeichen des Gateways (▲/▼ bietet dein
   eingestelltes Gateway an, `*` löscht = direkt senden), MENU → Text, MENU = senden.
2. „DELIVERED“ heißt: beim Gateway angekommen. Das Gateway schickt sie dann weiter.
3. Kommt sie beim Empfänger nicht an, schickt das Gateway dir „DL1ABC nicht erreicht: …“.
   In `k5gate.ini`: `relay_report = fehler` (Standard), `alle` (auch bei Erfolg) oder `nie`;
   `relay = nein` schaltet die Weiterleitung ab. `allowed` gilt auch hier.
4. Das Gateway-Funkgerät braucht **Auto ACK = ON**, sonst sieht dein Gerät „NOT DELIVERED“.
5. Geht auch mit jedem anderen Gerät: einfach eine SMS `>DL1ABC text` an das Gateway schicken.
   Ein Empfänger mit alter Firmware sieht `<DO5LC text` vom Gateway.

### Datentest (Funkstrecke prüfen)

Beide Geräte auf Settings → System → **Data Test**. Am einen ▲ drücken (sendet ein Testpaket), am anderen
ablesen: `1:E0@0` = fehlerfrei, `1:E37@24` = 37 falsche Bits ab Byte 24.

### SMS über Digipeater (VIA1, VIA2)

Zwei Geräte hören sich nicht direkt? Andere K5 mit dieser Firmware können die SMS weitergeben:

    du → VIA1 (Einstieg, z. B. DB0ABC) → VIA2 (Ausstieg, z. B. DB0DEF) → Empfänger

1. Auf jedem Digipeater: Settings → SMS → **Digi = ON** und ein eigenes Rufzeichen (My Call).
2. SMS → Write: **TO** = Empfänger, MENU → **VIA1** (▲/▼ = Vorschläge, `*` löscht = direkt), MENU →
   **VIA2** (leer lassen = nur ein Digipeater), MENU → Text, MENU = senden.
3. Jeder Abschnitt wird einzeln bestätigt. „DELIVERED“ heißt: beim **ersten** Digipeater angekommen.
4. Text: 36 Zeichen mit einem, 31 mit zwei Digipeatern. Der Empfänger sieht `[DB0ABC,DB0DEF] text`,
   **Antworten** läuft automatisch denselben Weg zurück.
5. Jeder Abschnitt läuft auf dem Kanal, auf dem der Digipeater steht: simplex als FSK, auf Relais-Kanälen
   als DTMF (Data Mode).
6. Nur das Gateway als VIA1 (ohne VIA2) = die alte Weiterleitung über `k5gate.py` (siehe oben).

### Pager (POCSAG) – experimentell

1. Settings → **Pager**: Pager = ON, **RIC 1** (und ggf. RIC 2) = deine Pager-Adresse (z. B. von DAPNET).
2. Kanal auf **439.98750 MHz** stellen (Narrow). Unten rechts steht dann **POC**.
3. Pager-Nachrichten an deine RIC kommen als SMS rein (Absender = RIC).
4. Kommt nichts an, obwohl der Sender zu hören ist: **Pager Var** 1 → 2 → 3 → 4 durchprobieren. Wie der
   Funkchip die Bits ablegt, ließ sich ohne Gerät nicht prüfen. Fehler werden nicht korrigiert, defekte
   Stellen erscheinen als `?`.
5. Auf 439,9875 wird nur POCSAG empfangen, keine SMS-Pakete.

### Pager (POCSAG) senden – experimentell

1. Kanal einstellen, auf dem gesendet werden soll (z. B. VFO D = 439,9875 MHz, Narrow). Senden muss dort
   erlaubt sein, sonst kommt „TX NOT ALLOWED HERE“.
2. SMS → Write: **TO** = RIC als Ziffern (1–7 Stellen). VIA wird dann übersprungen. Text max. 40 Zeichen.
3. MENU = senden: „PAGING...“, dann „PAGE SENT“. Der Ruf steht im Ordner Sent.
4. Gesendet wird Alphanumerik (Funktion 3) mit 1200 Baud: 576 Bit Präambel, dann Batches mit Sync-Wort.
5. Piept der Pager nicht: **Pager Var** 1 → 4 durchprobieren (vertauschte Bitlage/Polarität).
   Bitte DAPNET-Regeln beachten: auf 439,9875 nur senden, wenn das bei euch erlaubt ist.

### Packet-Radio mit FlexNet/PaxOn (AX.25, AFSK 1200) – experimentell

Mit **TNC Mode = AX.25** ist der K5 am Programmierkabel ein **KISS-TNC für echtes Packet-Radio**
(1200 Baud, Bell 202: 1200/2200 Hz) – kompatibel mit normalen Packet- und APRS-Stationen.

**So funktioniert der Empfang:** Der Funkchip hat einen AFSK-Empfänger für 1200/2400 Hz; 2200 Hz nimmt er als
hohen Ton. Sein Sync-Wort wird auf das Tonmuster der HDLC-Flags gesetzt, die jede Station am Anfang sendet
(TXDELAY). Danach liest die Firmware die rohen Bits und dekodiert selbst (NRZI, Bitstuffing, FCS). Vier
Dekoder probieren die vier möglichen Bitreihenfolgen des Chips, der erste mit gültiger Prüfsumme gilt dann.

**Schritt 1 – APRS-Test (ohne zweite Station):**
1. VFO auf **144.800 MHz** (APRS, da senden in DL ständig Stationen), Shift aus, Squelch normal.
2. Settings → Internet → **TNC Mode = AX.25 V1**.
3. Ein paar Minuten warten, dann Settings → System → **AX25 Heard** ansehen, z. B. `DB0ABC-10 5/2`
   (letzte Station, gute/fehlerhafte Rahmen). **Data RX**: S = wie oft der Chip Flags erkannt hat.
4. Auswertung:
   - S zählt hoch, gute Rahmen > 0: **Empfang geht.**
   - S bleibt 0: **TNC Mode = AX.25 V2** probieren (andere Polarität). Bleibt S auch dann 0, rastet der Chip
     auf Flags nicht ein – dann geht Empfang nur mit Soundkarte oder Hardware-Umbau.
   - S zählt, aber nur fehlerhafte Rahmen: Signal zu schwach/zu stark, näher an eine Station oder
     die andere Variante probieren. Bitte mir die Zahlen schicken.

**Schritt 2 – FlexNet32 / PaxOn:**
1. TNC Mode = AX.25 (die Variante aus Schritt 1), **PC Link = ON**, k5gate.py beenden.
2. FlexNet32: KISS-Port auf dem COM-Port des Kabels, **38400 Baud**, KISS oder **SMACK** (wird erkannt).
   **TxDelay** ≈ 30 (300 ms, wird übernommen), **MaxFrame 1–2**, **PacLen ≤ 200** (Rahmen über 298 Bytes
   werden nicht empfangen). PaxOn läuft auf FlexNet auf.
3. Monitor in FlexNet/PaxOn öffnen: auf 144,800 sollten APRS-Pakete erscheinen. Dann auf der Packet-Frequenz
   eures Knotens connecten.
4. Senden geht immer (Tongenerator). Wird der K5 vom Knoten nicht verstanden: Hub prüfen (Bandwidth Wide),
   TxDelay größer.

**Digipeater:** Settings → SMS → **Digi = ON** + My Call (z. B. `DO5LC-1`): Der K5 wiederholt AX.25-Rahmen,
deren nächster unbenutzter Digipeater im Pfad sein Rufzeichen ist – auch ohne PC. (WIDE1-1/APRS-Aliasse
noch nicht.)

**Einschränkungen:** Bei TNC Mode = AX.25 empfängt der K5 **keine SMS** (SMS senden geht). Rahmen bis
298 Bytes. Kanäle mit Shift funktionieren auch (Packet über Relais). Mit **TNC Mode = K5 FSK** bleibt alles
wie in 1.4 (eigene FSK-Pakete nur zwischen K5).

### Über ein Relais

1. Den Relais-Kanal normal einstellen: Frequenz, Ablage (z. B. −0,6 MHz bzw. −7,6 MHz), und wenn das
   Relais es braucht, den CTCSS-Ton. Beide Geräte auf demselben Relais-Kanal.
2. **Auf Relais-Kanälen laufen die Daten als DTMF** (Settings → SMS → Data Mode = DTMF, Standard). Jedes
   Byte = 2 DTMF-Ziffern, leere Bytes am Paketende werden weggelassen, eine Pause beendet das Paket, die
   Prüfsumme entscheidet. Unten rechts im Hauptbildschirm steht **DTMF**. **Dauer** bei NORMAL (130 ms je
   Ziffer): SMS mit 20 Zeichen ≈ 11 s, ACK ≈ 6 s. Auf das ACK wird bis 15 s gewartet.
   Kommt nichts an: **DTMF Speed = SLOW**. Mit Data Test (System) zeigt **Data RX** S = erkannte Ziffern,
   P = Pakete, C = Pakete mit fehlender Ziffer. Internet über Relais geht, ist aber langsam (Max Parts klein halten).
3. Settings → SMS → **Rptr Delay**: wie lange nach dem Tasten gewartet wird, bevor die Daten kommen
   (300 / 500 / 800 / 1000 / 1500 ms, Standard 500). Kommen über das Relais Teile nicht an:
   größer stellen. Gilt nur auf Relais-Kanälen, sonst zählt TX Delay.
4. In `k5gate.ini` unter `[gateway]`: `burst = 4` (Teile pro Sendung, 1 = wie früher jeder Teil
   einzeln, bis 6). Bei schlechter Verbindung 2 nehmen.
5. Bitte die Regeln des Relais beachten – viele Relais möchten keine Daten-Aussendungen.

### Wichtig: Recht

Das ist Amateurfunk. Bitte selbst prüfen (z. B. bei der Bundesnetzagentur / im DARC):
- Nachrichten an und von Nicht-Funkamateuren (Telegram, E-Mail) sind im Amateurfunk nur eingeschränkt erlaubt.
- Eine automatisch arbeitende Station braucht in Deutschland eine Genehmigung – das Gateway darum
  nur betreiben, wenn du dabei bist.
- Die Pakete sind nicht verschlüsselt (das „Whitening“ ist nur eine Bit-Mischung). Keine Passwörter funken.
- `allowed` in der k5gate.ini setzen, damit nicht jeder dein Gateway benutzt.

### Internet testen

1. `python tools/k5gate.py --test "TIME"` – kommt eine Antwort? Dann geht das Internet am PC.
2. Gateway-Gerät an den PC, PC Link ON, `python tools/k5gate.py COM5` → es muss „Funkgeraet: Rufzeichen …, Firmware 1.0“ erscheinen.
3. Handgerät: Gateway eintragen, MENU → 3 → Time. Erwartet: „GATEWAY GOT IT“, dann die Uhrzeit.
4. Geht das nicht: zuerst eine normale SMS zwischen den Geräten testen und mir sagen, was im PC-Fenster steht.

## Störpegel / Rauschen prüfen

Settings → System → **RX Signal** zeigt live drei Zahlen: `dBm / Rauschen / Störimpulse`.
- Ohne Signal normal: etwa **-125 bis -115 dBm**, Rauschen **60–127**, Störimpulse hoch.
- Ein echtes FM-Signal: dBm steigt **und** Rauschen fällt deutlich (unter ~40).
- Steht dBm ohne Signal bei -100 oder höher, kommt Störung von außen: USB-Kabel/PC (am Gateway: anderes
  USB-Kabel, Ferritkern, Laptop im Akkubetrieb testen), Ladegerät, oder das zweite Gerät direkt daneben.
- Zwei Geräte **direkt nebeneinander** übersteuern sich beim Senden, auch auf LOW. Für SMS/Internet
  **1–2 m Abstand** und **LOW**, sonst gehen Pakete verloren.
Schreib mir die drei Zahlen von beiden Geräten (mit und ohne PC-Kabel), wenn es weiter rauscht.

## Wartungsmodus

**Obere Seitentaste gedrückt halten und einschalten.**
(PTT geht dafür nicht: PTT beim Einschalten startet den Bootloader zum Flashen, noch bevor die Firmware läuft.)

▲/▼ oder 1–9 wählt, MENU öffnet, EXIT = zurück, EXIT in der Liste = Neustart.

| Punkt | Was |
|---|---|
| 1 Info | Firmware, Rufzeichen, Gateway, Akku, SMS, Squelch-Kalibrierung, PC Link |
| 2 RX Signal | dBm, Rauschen, Störimpulse live, Squelch offen/zu, Kanal frei/belegt |
| 3 Key Test | zeigt jede gedrückte Taste (EXIT zweimal = zurück) |
| 4 Display Test | jede Taste: alles an, alles aus, Schachbrett |
| 5 LED Test | 1 grün, 2 rot, 3 Taschenlampe, ▲/▼ Hintergrundlicht |
| 6 EEPROM View | Hex-Anzeige, ▲/▼ = 32 Byte, 1/7 = 1 KB zurück/vor (nur lesen) |
| 7 Reset Settings | Einstellungen auf Standard (Kanäle, SMS bleiben) |
| 8 Delete SMS | alle gespeicherten SMS löschen |
| 9 Erase FW Data | EEPROM 0x1C00–0x1DFF und 0x0E40–0x0E5F auf FF: Einstellungen, SMS, Highscore – wie ein neues Gerät |
| 10 Erase Channels | alle 200 Kanäle samt Namen löschen – **nicht rückgängig zu machen** |
| 11 Restart | Neustart |

Gefährliche Punkte brauchen **MENU zweimal** („SURE? MENU AGAIN“). Die **Kalibrierung (0x1E00–0x1FFF)
wird nie beschrieben**. Vor „Erase Channels“ am besten mit CHIRP eine Sicherung ziehen.

## Speicher (EEPROM)

- **Kanäle** (0x0000, Attribute 0x0D60, Namen 0x0F50) im Format von CHIRP/Originalfirmware. Ab 1.6 schreibt die Firmware sie beim Speichern/Ändern (Seitentaste 2, Settings → Channel).
- **Einstellungen** liegen bei **0x1D00**, die neuen ab 1.3 (Pager, Digi) bei **0x0E40** (FM-Kanalliste der Originalfirmware, wird hier nicht benutzt). **VFO C und D** (ab 1.4) bei **0x0EB0** (Begrüßungstext der Originalfirmware). Gespeichert wird 3 s nach einer Änderung und beim Verlassen der Settings.
- **SMS** siehe oben (überschreibt die DTMF-Kontakte der Originalfirmware).
- Kalibrierung (ab 0x1E00) wird nur gelesen. Über das Kabel (`X`, ab 1.8) lässt sich nur unterhalb von 0x1D00 schreiben.

## Erster Test – bitte lesen

- Gesendet wird **nur auf 144–146 MHz und 430–440 MHz** und nur in FM.
- Der Sendeablauf ist aus der Originalfirmware übernommen. Nach dem TX Timeout hört das Gerät von selbst auf.

1. Beide K5 flashen, Leistung auf **LOW**, gleiche freie Simplex-Frequenz (z. B. 433,500), Geräte nicht direkt nebeneinander (1–2 m Abstand).
2. Sprechen testen: Kommt der Ton sauber an? Stimmt die Frequenz?
3. Auf beiden Geräten **My Call** eintragen (verschiedene Rufzeichen).
4. Von Gerät 1 eine SMS an das Rufzeichen von Gerät 2 schicken. Erwartet: Gerät 2 piept und zeigt die Nachricht,
   Gerät 1 zeigt „SMS DELIVERED“.
5. Klappt das nicht: TX Delay erhöhen (300–500 ms), Squelch auf OPEN testen, und mir sagen, was auf beiden Geräten steht.
6. Nach einer empfangenen SMS nochmal sprechen: Die Modulation muss weiter gehen (Fehler aus 0.3).
7. Erst danach MID/HIGH und Relais, dann den Internet-Modus.

## Aufbau

```
main.c          Hauptschleife: Tasten, Bildschirme, Senden, Empfang, SMS, Speichern
mainscreen.c    Hauptbildschirm und Startbild
launcher.c      Startmenü (SMS / Settings / Internet)
menu.c          Settings (neue Einstellung: ID, Name, Gruppe, Value(), Change())
sms.c           SMS: Pakete, Senden, Bestätigung, Wiederholen, Speichern
smsui.c         SMS-Bildschirme: Menü, Listen, Lesen, Schreiben
netui.c         Internet-Bildschirme: Menü, Eingabe, Warten, Abbrechen, Antwort
diag.c          Wartungsmodus (obere Seitentaste beim Einschalten)
pclink.c        PC-Link: KISS über das Programmierkabel (Gateway und PC-Modem)
textin.c        Texteingabe wie beim Handy (Mehrfachtippen)
modem.c         FSK 1200 Baud über den BK4819
radio.c         Empfang/Senden, Leistung, Kanäle lesen, Akku, Töne
settings.c      Einstellungen laden/speichern (EEPROM 0x1D00)
gfx.c           Zeichnen: Pixel, Rechtecke, Rahmen, Icons, 3 Schriftgrößen
board.c         Pins, Licht, Lautsprecher, Taschenlampe, PTT, Akku-ADC
font.c          Schriften: 3x5, 6x8, 7x13
driver/         Funkchip BK4819, Display, Tastatur, EEPROM, UART, ADC ...
tools/preview.py  Vorschaubilder der Bildschirme
tools/k5gate.py   Gateway-Programm für den PC (Internet-Modus, PC-Modem)
```

## Bauen und flashen

`make` (braucht arm-none-eabi-gcc, make, Python mit crcmod) → `firmware.packed.bin`.
Flashen: Gerät aus, **PTT halten**, einschalten, im Web-Flasher <https://egzumer.github.io/uvtools/> die Datei flashen.

## Ideen für später

Scannen, Dual Watch, DCS, Kanäle bearbeiten und speichern, SMS-Adressbuch,
APRS-Positionen über das Gateway.
