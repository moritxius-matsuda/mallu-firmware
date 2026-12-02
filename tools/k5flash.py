#!/usr/bin/env python3
"""Flash a firmware into the Quansheng UV-K5 over the programming cable (bootloader mode).

Bootloader mode: radio off, hold PTT, switch on (the LED lights up / the screen stays dark).
Same protocol as the web flasher (egzumer/uvtools): 38400 Baud, packets AB CD len data crc DC BA.

    python k5flash.py --port /dev/ttyUSB0 firmware.packed.bin
"""
import argparse
import sys
import time

MAX_SIZE = 0xEFFF   # the bootloader takes at most 0xF000 bytes

PKT_XOR = bytes([0x16, 0x6C, 0x14, 0xE6, 0x2E, 0x91, 0x0D, 0x40,
                 0x21, 0x35, 0xD5, 0x40, 0x13, 0x03, 0xE9, 0x80])

FW_XOR = bytes([
    0x47, 0x22, 0xC0, 0x52, 0x5D, 0x57, 0x48, 0x94, 0xB1, 0x60, 0x60, 0xDB, 0x6F, 0xE3, 0x4C, 0x7C,
    0xD8, 0x4A, 0xD6, 0x8B, 0x30, 0xEC, 0x25, 0xE0, 0x4C, 0xD9, 0x00, 0x7F, 0xBF, 0xE3, 0x54, 0x05,
    0xE9, 0x3A, 0x97, 0x6B, 0xB0, 0x6E, 0x0C, 0xFB, 0xB1, 0x1A, 0xE2, 0xC9, 0xC1, 0x56, 0x47, 0xE9,
    0xBA, 0xF1, 0x42, 0xB6, 0x67, 0x5F, 0x0F, 0x96, 0xF7, 0xC9, 0x3C, 0x84, 0x1B, 0x26, 0xE1, 0x4E,
    0x3B, 0x6F, 0x66, 0xE6, 0xA0, 0x6A, 0xB0, 0xBF, 0xC6, 0xA5, 0x70, 0x3A, 0xBA, 0x18, 0x9E, 0x27,
    0x1A, 0x53, 0x5B, 0x71, 0xB1, 0x94, 0x1E, 0x18, 0xF2, 0xD6, 0x81, 0x02, 0x22, 0xFD, 0x5A, 0x28,
    0x91, 0xDB, 0xBA, 0x5D, 0x64, 0xC6, 0xFE, 0x86, 0x83, 0x9C, 0x50, 0x1C, 0x73, 0x03, 0x11, 0xD6,
    0xAF, 0x30, 0xF4, 0x2C, 0x77, 0xB2, 0x7D, 0xBB, 0x3F, 0x29, 0x28, 0x57, 0x22, 0xD6, 0x92, 0x8B])


class FlashError(Exception):
    pass


def crc16(data):   # CRC-16/XMODEM
    crc = 0
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def _xor(data, key):
    return bytes(b ^ key[i % len(key)] for i, b in enumerate(data))


def load_firmware(data):
    """-> (firmware for the flash, 16-byte version, text). Takes .packed.bin (from make / releases) or a raw .bin."""
    data = bytes(data)
    if len(data) > 0x2012 and crc16(data[:-2]) == data[-2] | data[-1] << 8:
        plain = _xor(data[:-2], FW_XOR)
        version = plain[0x2000:0x2010]
        fw = plain[:0x2000] + plain[0x2010:]
        kind = "gepackt"
    else:
        fw, version, kind = data, b"*".ljust(16, b"\0"), "roh"
    if len(fw) < 0x1000 or len(fw) > MAX_SIZE:
        raise FlashError("Datei passt nicht: %d Bytes (Firmware hat 4 KB bis 60 KB)" % len(fw))
    sp = int.from_bytes(fw[0:4], "little")
    reset = int.from_bytes(fw[4:8], "little")
    if not (0x20000000 <= sp <= 0x20004000) or not (reset & 1) or reset >= 0xF000:
        raise FlashError("Das ist keine UV-K5-Firmware (Vektortabelle passt nicht)")
    text = version.split(b"\0")[0].decode("ascii", "replace").lstrip("*").strip()
    return fw, version, "%s, %d Bytes%s" % (kind, len(fw), (", Version " + text) if text else "")


class Flasher:
    def __init__(self, ser, progress=None, cancelled=None):
        self.ser = ser
        self.buf = bytearray()
        self.progress = progress or (lambda pct, text: None)
        self.cancelled = cancelled or (lambda: False)

    def send(self, payload):
        c = crc16(payload)
        body = _xor(payload + bytes([c & 0xFF, c >> 8]), PKT_XOR)
        self.ser.write(b"\xAB\xCD" + len(payload).to_bytes(2, "little") + body + b"\xDC\xBA")

    def read(self, kind, timeout):
        """Next packet whose first byte is kind (0x18 info, 0x1A write answer), or None."""
        end = time.time() + timeout
        while time.time() < end:
            if self.cancelled():
                raise FlashError("abgebrochen")
            pkt = self._packet()
            if pkt is not None:
                if pkt[:1] == bytes([kind]):
                    return pkt
                continue
            data = self.ser.read(256)
            if data:
                self.buf += data
        return None

    def _packet(self):
        b = self.buf
        while True:
            i = b.find(b"\xAB\xCD")
            if i < 0:
                del b[:max(0, len(b) - 1)]
                return None
            del b[:i]
            if len(b) < 4:
                return None
            n = b[2] | b[3] << 8
            if n > 512:
                del b[:2]
                continue
            if len(b) < n + 8:
                return None
            if b[n + 6] != 0xDC or b[n + 7] != 0xBA:
                del b[:2]
                continue
            pkt = _xor(bytes(b[4:n + 6]), PKT_XOR)[:n]
            del b[:n + 8]
            return pkt

    def wait_bootloader(self, timeout):
        pkt = self.read(0x18, timeout)
        if pkt is None:
            raise FlashError("Kein Funkgeraet im Flash-Modus gefunden (aus, PTT halten, einschalten)")
        return pkt[0x14:0x14 + 7].split(b"\0")[0].decode("ascii", "replace")

    def flash(self, fw, version, wait=60):
        self.progress(0, "Warte auf das Funkgeraet im Flash-Modus ...")
        bl = self.wait_bootloader(wait)
        self.progress(0, "Bootloader %s gefunden" % bl)
        self.send(bytes([0x30, 0x05, len(version), 0x00]) + version)
        if self.read(0x18, 2) is None:
            raise FlashError("Bootloader antwortet nicht")
        if version[0:1] != b"*" and bl[:1].encode() != version[0:1]:
            raise FlashError("Firmware passt nicht zum Bootloader %s" % bl)
        final = (len(fw) + 0xFF) & ~0xFF
        for addr in range(0, len(fw), 0x100):
            block = fw[addr:addr + 0x100].ljust(0x100, b"\0")
            cmd = bytes([0x19, 0x05, 0x0C, 0x01, 0x8A, 0x8D, 0x9F, 0x1D,
                         addr >> 8, addr & 0xFF, final >> 8, final & 0xFF, 0x01, 0x00, 0x00, 0x00]) + block
            last = addr + 0x100 >= len(fw)
            for attempt in range(3):
                self.send(cmd)
                try:
                    if self.read(0x1A, 1.5) is not None:
                        break
                except FlashError:
                    raise
                except Exception:   # cable gone
                    if last:        # the radio restarts right after the last block
                        break
                    raise
            else:
                if last:
                    break
                raise FlashError("Funkgeraet nimmt Block 0x%04X nicht an - nochmal versuchen" % addr)
            self.progress(int((addr + 0x100) * 100 / final), "Schreibe 0x%04X von 0x%04X" % (addr + 0x100, final))
        self.progress(100, "Fertig - das Funkgeraet startet neu (sonst aus- und einschalten)")
        return bl


def main():
    ap = argparse.ArgumentParser(description="UV-K5 flashen (Bootloader-Modus: aus, PTT halten, einschalten)")
    ap.add_argument("--port", required=True, help="z. B. /dev/ttyUSB0 oder COM5")
    ap.add_argument("file", help="firmware.packed.bin oder firmware.bin")
    a = ap.parse_args()
    import serial
    with open(a.file, "rb") as f:
        fw, version, text = load_firmware(f.read())
    print("Firmware:", text)
    ser = serial.serial_for_url(a.port, 38400, timeout=0.05)
    try:
        Flasher(ser, lambda p, t: print("%3d%%  %s" % (p, t))).flash(fw, version)
    except FlashError as e:
        sys.exit("Fehler: %s" % e)
    finally:
        ser.close()


if __name__ == "__main__":
    main()
