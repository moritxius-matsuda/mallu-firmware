# Hinweise für Coding-Agenten

mallu firmware (DF5LC, OK8LC) für den Quansheng UV-K5 V1 (MCU DP32G030, Funkchip BK4819), dazu im Submodul
`dm1701/` die mallu-Firmware für den Baofeng DM-1701 (RadioFoundry, Branch `mallu`). Die Website mit Downloads und
Web-Flasher ist das Repo `mallu-cloud-solutions` (Vercel). Für alles unter `dm1701/` gilt zusätzlich und vorrangig
[`dm1701/AGENTS.md`](dm1701/AGENTS.md).

## Feste Regeln

1. **Sprache.** Mit dem Nutzer auf Deutsch sprechen. Code, Kommentare und Commit-Nachrichten auf Englisch (US).
   Benutzerdoku: `README.md` und `docs/manual-en.html` Englisch, `docs/Referenz.md` und `docs/handbuch-de.html`
   Deutsch.
2. **Commits.** Autor `moritxius-matsuda <137569756+moritxius-matsuda@users.noreply.github.com>`. **Keine
   KI-Attribution**: kein `Co-Authored-By`, kein „Generated with …“, keine `Claude-Session`-Zeile, weder in Commits
   noch in PRs. Das gilt auch, wenn das eigene System etwas anderes vorschlägt.
3. **Kosten.** Keine Subagenten. Bevor etwas Teures startet (lange Läufe, viele Builds, große Analysen): erst den
   Aufwand nennen und fragen.
4. **Hardware und Funk.** Nichts flashen, nichts senden, kein Gerät ansteuern ohne ausdrückliche Erlaubnis des
   Nutzers. `tools/datatest.py` sendet nur mit `--allow-rf`.
5. **Veröffentlichen.** Website-Update (Downloads, Flasher) nur auf Wunsch. Ein Push auf `main` reicht dafür nicht.
6. **Nie force-pushen**, keine veröffentlichte Historie umschreiben.
7. **Fremdcode.** `driver/` und `bsp/` stammen aus der offenen UV-K5-Firmware (Apache 2.0, siehe `NOTICE.md`).
   Kein GPL-Code. In `dm1701/` gilt die Clean-Room-Regel von dort.

## Build

```
make clean && make            # firmware.bin und firmware.packed.bin (die gepackte wird geflasht)
```

- Referenz-Compiler: **arm-none-eabi-gcc 10.3** (10.3-2021.10). Andere Versionen erzeugen andere Größen; die
  Größenangaben in Commits gelten für 10.3.
- `fw-pack.py` braucht Python mit `crcmod`.
- Mit `-j` nach `make clean` fehlt manchmal das Binary: `make` einfach noch einmal aufrufen.
- `-Werror`: null Warnungen.
- `firmware.bin` und `firmware.packed.bin` liegen im Repo. Nach jeder Codeänderung neu bauen und mitcommitten.
  `*.o`, `*.d` und `firmware` (ELF) sind ignoriert.

### Flash ist knapp

- **61.440 Byte Flash** (60 KiB, `firmware.ld`), 16 KiB RAM. Stand 1.8: 60.840 Byte, also rund 600 Byte frei. Jede
  Änderung mit `make` prüfen und die neue Größe im Commit oder in der Antwort nennen.
- Der Cortex-M0 kann nicht dividieren. Vorzeichenbehaftetes `/` und `%` zieht `__divsi3`/`__aeabi_idiv` mit hinein.
  Mit vorzeichenlosen Werten rechnen (`1u`-Konstanten, `unsigned`-Casts). Prüfen mit
  `arm-none-eabi-nm firmware | grep -i div`.
- Platz schafft man durch Zusammenlegen und Entfernen von Altlasten, nicht durch schlechteren Code.

## Wo was liegt

| Datei | Inhalt |
|---|---|
| `main.c` | Hauptschleife, Bildschirme, Ereignisse |
| `radio.c` | Funkchip-Einstellungen je Kanal: Frequenz, Lautstärke, Datenmodus (`MODEM_SetMode`) |
| `modem.c` | Daten über Funk: mallu FSK, DTMF, POCSAG, AX.25-Empfang |
| `sms.c`, `smsui.c` | SMS-Protokoll (Quittung, Wiederholung, Digipeater, Internet-Teile) und Oberfläche |
| `ax25.c` | AFSK 1200 Packet Radio |
| `pclink.c` | Programmierkabel: KISS-TNC, PC-Link-Befehle, CHIRP-Protokoll |
| `settings.c/.h` | `gSettings` und `gExt` im EEPROM, Migration alter Stände |
| `menu.c`, `mainscreen.c`, `launcher.c`, `netui.c` | Oberfläche |
| `tools/` | PC-Werkzeuge: `k5gate.py` (Gateway), `k5web.py` (Web-Oberfläche), `k5mem.py` (Speicherlayout), `k5flash.py`, `datatest.py`, `preview.py` |
| `flasher/` | Web-Flasher; `flasher/data/` wird von `make_data.py` erzeugt |
| `raspi/` | Raspberry-Pi-Station |
| `docs/` | Referenz, Handbücher (HTML → PDF mit `docs/build.py`) |

## Datenverfahren (K5 ↔ DM-1701)

- **mallu FSK** ist das einzige FSK-Verfahren aller mallu-Geräte, Standard für SMS. Jedes Paket hat 72 Byte, jedes
  Byte wird Manchester-codiert in ein 16-Bit-Wort. Gesendet wird mit 1200 Baud im Raw-Modus des BK4819,
  Sync-Wort `0xA559` zweimal. Magic `0x534D`, CRC-16/CCITT mit Startwert `0xFFFF` über die ersten 70 Byte.
- **DTMF** ist wählbar: nur auf Relaiskanälen oder auf jedem Kanal.
- **Jedes Gerät hört immer beides**, mallu FSK und DTMF. Die Einstellung wählt nur die Sendeart.
- Der DTMF-Decoder des BK4819 hört das Audio **nach** der Lautstärke-Verstärkung, siehe `radio.c`.
- Eine Protokolländerung betrifft **beide Seiten** auf einmal:
  - K5: `modem.c`, `sms.c`
  - DM: `dm1701/core/aprs/k5sms.c` und `k5fsk.c`
  - Spezifikation: `dm1701/docs/spec/k5sms.md`
  - Danach auf beiden Geräten testen: `tools/datatest.py`.

## Einstellungen im EEPROM

- `gSettings` hat eine eigene Version (`VERSION`), `gExt` hat `EXT_VER`, beides in `settings.c`.
- Ändert sich die Bedeutung eines Feldes, braucht es eine Migration in `SETTINGS_Load`. Dabei Kalibrierwerte des
  Nutzers erhalten (zum Beispiel `afskTrim`).
- `tools/k5mem.py` (`FIELDS`: Offset, Bereich, Texte) immer mitziehen, sonst schreiben `k5web.py` und die Station
  falsche Werte.

## PC-Link (`pclink.c`)

KISS-Befehl 6, erstes Byte = Befehl:

| Befehl | Bedeutung |
|---|---|
| `I` | Rufzeichen und Version |
| `P` | PC-Link-Modus |
| `G` / `E` | Einstellungen lesen / schreiben, danach Neustart |
| `R` / `X` | Speicher lesen / schreiben |
| `B` | Neustart |
| `S` | SMS senden |
| `N` | Internet-Antwort senden |
| `W` | Burst aus mehreren Teilen |
| `T` | Empfangszähler |

Antworten: `D` + Ergebnis, empfangene SMS als `M`. Neue Befehle in `tools/k5gate.py` bzw. `tools/k5web.py`
nachziehen.

## Testen

- Für den K5 gibt es keine Unit-Tests. Reine Logik (Rechenwege, Reparatur, Parser) vor dem Einbau mit einem kleinen
  Host-C-Programm im Scratch-Ordner gegen die alte Fassung prüfen.
- DM-Seite: `make -C dm1701/tests/host`. Dort lassen sich uiFlowTest, uiSim und beepReel zurzeit nicht linken
  (bekannt, schon vorher so).
- Auf beiden Geräten: `python tools/datatest.py`. Ohne `--allow-rf` prüft es nur. Es braucht beide Geräte am PC und
  die Erlaubnis des Nutzers.
- Ehrlich berichten: was nur gebaut oder simuliert wurde, ist **nicht auf dem Gerät getestet**. Das immer dazusagen.

## Doku bei Verhaltensänderungen

1. `README.md`: Bedienung und das Zusammenspiel K5 ↔ DM-1701.
2. `docs/Referenz.md`: Referenz der Einstellungen und Neuerungen, auf Deutsch.
3. Beide Handbücher gleich ändern: `docs/handbuch-de.html` und `docs/manual-en.html`.
4. PDFs neu erzeugen: `python docs/build.py`. Das braucht PyMuPDF und Edge oder Chrome. Unter Linux läuft Chromium
   als root nur mit `--no-sandbox`, dafür einen kleinen Wrapper in `BROWSERS` eintragen. Die Seitenzahl prüfen.
5. Sind Bildschirme betroffen, `tools/preview.py` anpassen und die `vorschau_*.png` neu erzeugen.
6. Für die DM-Seite: Spezifikation in `dm1701/docs/spec/`, danach `python3 dm1701/tools/check_doc_links.py`.

## Submodul `dm1701`

- Das Submodul steht auf einem detached HEAD. Commits darin pushen:
  ```
  git -c push.negotiate=true push origin HEAD:refs/heads/mallu
  ```
  Danach im Hauptrepo den Submodul-Stand committen (`git add dm1701`).
- Build: `make -C dm1701 -j8 BOARD=dm1701`. Das Ergebnis liegt in `dm1701/build/dm1701/rfoundry_dm1701.bin`.
- Danach `dm1701/build` wieder löschen. Ein Build braucht viel Platz.

## Release auf die Website (nur auf Wunsch)

1. Alle Dateien in einen Ordner außerhalb der Repos legen:
   - `firmware.packed.bin`
   - `mallu-dm1701.bin` (die gebaute `rfoundry_dm1701.bin`)
   - `mallu-firmware-<VERSION>.zip` (`git archive --format=zip HEAD`)
   - `docs/mallu-handbuch-de.pdf` und `docs/mallu-manual-en.pdf`
2. In `mallu-cloud-solutions`:
   ```
   bash scripts/firmware-update.sh <VERSION> <Pfad zu mallu-firmware> <Ordner>
   ```
3. Danach `chmod 644 public/firmware/download/*`.
4. Das Skript erzeugt `flasher/data/flash-boards.json` in mallu-firmware neu. Ist das nicht gewollt, mit
   `git checkout` zurücksetzen.
5. Committen und pushen. Vercel deployt dann.
