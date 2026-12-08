"""mallu firmware 1.8 - settings and memory channels of the radio, as bytes <-> Python.

Layout = settings.h / radio.c of the firmware (offsets taken from the compiler, checked by size).
Used by k5web.py: 'G' reads the settings, 'E' writes them (the radio restarts and checks
every value), 'R'/'X' read/write the channel memory (EEPROM below 0x1D00), 'B' restarts.
"""

import struct

SETTINGS_SIZE, EXT_SIZE, VFOCD_SIZE = 124, 24, 56
VFO_FMT = "<IIBBBBBBBBB11s"     # Vfo_t, 28 bytes
assert struct.calcsize(VFO_FMT) == 28

STEPS = [250, 500, 625, 1000, 1250, 2000, 2500, 5000, 10000]   # 10 Hz units
STEP_TEXT = ["2,5 kHz", "5 kHz", "6,25 kHz", "10 kHz", "12,5 kHz", "20 kHz", "25 kHz", "50 kHz", "100 kHz"]
CTCSS = [670, 693, 719, 744, 770, 797, 825, 854, 885, 915, 948, 974, 1000, 1035, 1072, 1109, 1148, 1188,
         1230, 1273, 1318, 1365, 1413, 1462, 1514, 1567, 1598, 1622, 1655, 1679, 1713, 1738, 1773, 1799,
         1835, 1862, 1899, 1928, 1966, 1995, 2035, 2065, 2107, 2181, 2257, 2291, 2336, 2418, 2503, 2541]
CTCSS_TEXT = ["aus"] + ["%.1f Hz" % (t / 10) for t in CTCSS] + ["%.1f TX+RX" % (t / 10) for t in CTCSS]
F4HWN_STEPS = [250, 500, 625, 1000, 1250, 2500]
FREQ_MIN, FREQ_MAX = 1800000, 130000000

ONOFF = ["aus", "an"]
# key, block ('s' = settings, 'e' = more settings), offset, kind, label, group, choices or (min, max)
FIELDS = [
    ("call",       "s", 71, "call", "Eigenes Rufzeichen (My Call)", "SMS", 7),
    ("smsAck",     "s", 79, "u8", "Auto-Bestätigung", "SMS", ONOFF),
    ("smsRetry",   "s", 80, "u8", "Wiederholungen", "SMS", (0, 3)),
    ("smsDelay",   "s", 81, "u8", "TX-Vorlauf", "SMS", ["100 ms", "200 ms", "300 ms", "500 ms", "800 ms"]),
    ("rptDelay",   "s", 117, "u8", "Relais-Vorlauf", "SMS", ["300 ms", "500 ms", "800 ms", "1000 ms", "1500 ms"]),
    ("smsAll",     "s", 82, "u8", "Fremde SMS zeigen", "SMS", ONOFF),
    ("smsBeep",    "s", 83, "u8", "SMS-Ton", "SMS", ONOFF),
    ("digi",       "e", 18, "u8", "Digipeater", "SMS", ONOFF),
    ("rptData",    "e", 19, "u8", "Data Mode", "SMS", ["mallu FSK", "DTMF auf Relais", "DTMF überall"]),
    ("dtmfSpeed",  "e", 20, "u8", "DTMF-Tempo", "SMS", ["schnell", "normal", "langsam"]),
    ("gateway",    "s", 91, "call", "Gateway-Rufzeichen", "Internet", 7),
    ("pcLink",     "s", 99, "u8", "PC Link", "Internet", ONOFF),
    ("netParts",   "s", 116, "u8", "Max. Teile", "Internet", (1, 20)),
    ("tncMode",    "e", 22, "u8", "TNC Mode", "Internet", ["mallu FSK", "AX25 V1", "AX25 V2"]),
    ("afskTrim",   "e", 23, "u8", "AFSK Baud", "Internet", ["%d Bd" % (1080 + 12 * i) for i in range(21)]),
    ("dual",       "s", 87, "u8", "Gateway und Packet gleichzeitig (Dual Watch)", "Internet",
     ["aus", "Gateway VFO A, Packet VFO B", "Gateway VFO B, Packet VFO A", "Gateway VFO C, Packet VFO D",
      "Gateway VFO D, Packet VFO C"]),
    ("txLock",     "s", 68, "u8", "TX-Sperre", "Funk", ONOFF),
    ("busyLock",   "s", 69, "u8", "Busy Lock", "Funk", ONOFF),
    ("roger",      "s", 70, "u8", "Roger-Beep", "Funk", ["aus", "Piep", "2 Töne"]),
    ("dualVoice",  "s", 89, "u8", "Dual Watch (Sprache)", "Funk", ["aus", "VFO A + B", "VFO C + D"]),
    ("burst",      "s", 67, "u8", "1750-Hz-Ruf", "Funk", ["solange gedrückt", "0,5 s", "1 s", "2 s"]),
    ("txTimeout",  "s", 84, "u8", "TX-Timeout", "Funk", ["30 s", "60 s", "120 s", "180 s", "300 s"]),
    ("squelch",    "s", 57, "u8", "Squelch", "Audio", (0, 9)),
    ("volume",     "s", 58, "u8", "Lautstärke", "Audio", (1, 10)),
    ("mic",        "s", 59, "u8", "Mikrofon", "Audio", (1, 5)),
    ("vox",        "s", 118, "u8", "VOX", "Audio", ONOFF),
    ("voxLevel",   "s", 119, "u8", "VOX-Schwelle (1 = empfindlich)", "Audio", (1, 10)),
    ("keyBeep",    "s", 60, "u8", "Tastenton", "Audio", ONOFF),
    ("backlight",  "s", 61, "u8", "Helligkeit", "Anzeige", (1, 10)),
    ("blTimeout",  "s", 62, "u8", "Licht aus nach", "Anzeige", ["nie", "5 s", "10 s", "20 s", "30 s", "60 s"]),
    ("lightRx",    "s", 63, "u8", "Licht bei Empfang", "Anzeige", ONOFF),
    ("contrast",   "s", 64, "u8", "Kontrast", "Anzeige", (1, 20)),
    ("invert",     "s", 65, "u8", "Invertiert", "Anzeige", ONOFF),
    ("batPercent", "s", 66, "u8", "Akku in", "Anzeige", ["Volt", "Prozent"]),
    ("bootScreen", "s", 86, "u8", "Startbild mit Rufzeichen", "Anzeige", ONOFF),
    ("keyLock",    "s", 85, "u8", "Tastensperre automatisch", "System", ["nur von Hand", "15 s", "30 s", "60 s"]),
    ("fmFreq",     "s", 122, "u16", "UKW-Radio (0,1 MHz)", "System", (875, 1080)),
    ("pager",      "e", 16, "u8", "Pager-Empfang (439,9875)", "Pager", ONOFF),
    ("ric1",       "e", 0, "ric", "RIC 1", "Pager", 7),
    ("ric2",       "e", 8, "ric", "RIC 2", "Pager", 7),
    ("pagerVar",   "e", 17, "u8", "Pager-Variante", "Pager", (0, 3)),
    ("active",     "s", 56, "u8", "Aktiver VFO", "VFO", ["A", "B", "C", "D"]),
]
DIR_TEXT = ["aus", "+", "−"]
POWER_TEXT = ["LOW", "MID", "HIGH"]


def _cstr(b):
    return b.split(b"\0", 1)[0].decode("ascii", "replace")


def vfo_decode(b):
    f = struct.unpack(VFO_FMT, b)
    return {"freq": f[0], "offset": f[1], "dir": f[2], "power": f[3], "bw": f[4], "step": f[5],
            "ctcss": f[6], "mod": f[7], "reverse": f[8], "isChannel": f[9], "channel": f[10],
            "name": _cstr(f[11])}


def vfo_encode(v):
    name = str(v.get("name", ""))[:10].encode("ascii", "replace")
    return struct.pack(VFO_FMT, int(v["freq"]), int(v["offset"]), int(v["dir"]), int(v["power"]),
                       int(v["bw"]), int(v["step"]), int(v["ctcss"]), int(v["mod"]), int(v["reverse"]),
                       int(v["isChannel"]), int(v["channel"]), name)


class Settings:
    """The three blocks the radio sends for 'G'."""

    def __init__(self, s, e, vcd):
        if len(s) != SETTINGS_SIZE or len(e) != EXT_SIZE or len(vcd) != VFOCD_SIZE:
            raise ValueError("Firmware passt nicht zu k5web (Groessen %d/%d/%d)" % (len(s), len(e), len(vcd)))
        self.s, self.e, self.vcd = bytearray(s), bytearray(e), bytearray(vcd)

    def _blk(self, b):
        return self.s if b == "s" else self.e

    def to_dict(self):
        out = {}
        for key, blk, off, kind, *_ in FIELDS:
            buf = self._blk(blk)
            if kind == "u8":
                out[key] = buf[off]
            elif kind == "u16":
                out[key] = struct.unpack_from("<H", buf, off)[0]
            else:
                out[key] = _cstr(bytes(buf[off:off + 8]))
        out["vfo"] = [vfo_decode(bytes(self.s[i * 28:(i + 1) * 28])) for i in range(2)] + \
                     [vfo_decode(bytes(self.vcd[i * 28:(i + 1) * 28])) for i in range(2)]
        return out

    def update(self, d):
        now = self.to_dict()
        for key, blk, off, kind, label, _g, rng in FIELDS:
            if key not in d or d[key] == now[key]:
                continue   # unchanged: the radio checks it anyway when it starts
            buf, v = self._blk(blk), d[key]
            if kind in ("u8", "u16"):
                v = int(v)
                lo, hi = (0, len(rng) - 1) if isinstance(rng, list) else rng
                if not lo <= v <= hi:
                    raise ValueError("%s: %s liegt nicht zwischen %d und %d" % (label, v, lo, hi))
                if kind == "u8":
                    buf[off] = v
                else:
                    struct.pack_into("<H", buf, off, v)
            else:
                v = str(v).strip().upper()
                if kind == "call" and v and not all(c.isalnum() or c == "/" for c in v):
                    raise ValueError("%s: nur A-Z, 0-9 und /" % label)
                if kind == "ric" and v and not v.isdigit():
                    raise ValueError("%s: nur Ziffern" % label)
                if len(v) > rng:
                    raise ValueError("%s: hoechstens %d Zeichen" % (label, rng))
                buf[off:off + 8] = v.encode("ascii").ljust(8, b"\0")
        for i, v in enumerate(d.get("vfo", [])[:4]):
            freq = int(v["freq"])
            if not FREQ_MIN <= freq <= FREQ_MAX:
                raise ValueError("VFO %s: Frequenz ausserhalb 18-1300 MHz" % "ABCD"[i])
            b = vfo_encode(v)
            if i < 2:
                self.s[i * 28:(i + 1) * 28] = b
            else:
                self.vcd[(i - 2) * 28:(i - 1) * 28] = b

    def payload(self):
        return bytes(self.s + self.e + self.vcd)


def schema():
    out = []
    for key, blk, off, kind, label, group, rng in FIELDS:
        f = {"key": key, "label": label, "group": group, "kind": kind}
        if isinstance(rng, list):
            f["choices"] = rng
        elif isinstance(rng, tuple):
            f["min"], f["max"] = rng
        else:
            f["maxlen"] = rng
        out.append(f)
    return {"fields": out, "dir": DIR_TEXT, "power": POWER_TEXT, "steps": STEP_TEXT, "ctcss": CTCSS_TEXT}


# ---------------------------------------------------------------- memory channels (CHIRP layout)
CH_ADDR, ATTR_ADDR, NAME_ADDR, CHANNELS = 0x0000, 0x0D60, 0x0F50, 200
CHAN_FMT = "<IIBBBBBBBB"
BAND_LIM = [10800000, 13700000, 17400000, 35000000, 40000000, 47000000]


def channels_decode(data, attrs, names):
    """data = 200*16 bytes, attrs = 200 bytes, names = 200*16 bytes -> list of dicts / None."""
    out = []
    for ch in range(CHANNELS):
        if attrs[ch] & 7 > 6:
            out.append(None)
            continue
        f = struct.unpack_from(CHAN_FMT, data, ch * 16)
        freq, offset, rx, tx, ctypes, dirmod, flags, _dtmf, step, _scr = f
        if not FREQ_MIN <= freq <= FREQ_MAX:
            out.append(None)
            continue
        if flags == 0xFF:
            rev, bw, power = 0, 0, 0
        else:
            p = (flags >> 2) & 7
            rev, bw, power = flags & 1, (flags >> 1) & 1, 2 if p >= 7 else 1 if p == 6 else 0
        sv = F4HWN_STEPS[step] if step < 6 else 1250
        nm = bytes(names[ch * 16:ch * 16 + 10]).split(b"\0", 1)[0].split(b"\xff", 1)[0]
        out.append({
            "freq": freq, "offset": offset if offset < 10000000 else 0,
            "dir": dirmod & 0x0F if dirmod & 0x0F <= 2 else 0, "mod": 1 if dirmod >> 4 == 1 else 0,
            "ctcss": tx + 1 + 50 * ((ctypes & 15) == 1 and rx == tx) if (ctypes >> 4) == 1 and tx < 50 else 0,
            "reverse": rev, "bw": bw, "power": power,
            "step": STEPS.index(sv) if sv in STEPS else 4,
            "name": "".join(chr(c) for c in nm if 32 <= c < 127).rstrip(),
        })
    return out


def channel_encode(c, old_attr):
    """-> (16 bytes data, 16 bytes name, attribute byte); c None = delete."""
    if c is None:
        return b"\xff" * 16, b"\xff" * 16, 0xFF
    freq = int(c["freq"])
    if not FREQ_MIN <= freq <= FREQ_MAX:
        raise ValueError("Frequenz ausserhalb 18-1300 MHz")
    ctcss = int(c.get("ctcss", 0))
    power = int(c.get("power", 0))
    sv = STEPS[int(c.get("step", 4))]
    tone = (ctcss - 1) % 50 if ctcss else 0
    data = struct.pack(CHAN_FMT, freq, int(c.get("offset", 0)), tone if ctcss > 50 else 0, tone,
                       (0x10 if ctcss else 0) | (ctcss > 50), int(c.get("dir", 0)) | (0x10 if int(c.get("mod", 0)) else 0),
                       int(c.get("reverse", 0)) | int(c.get("bw", 0)) << 1 | (7 if power == 2 else 6 if power == 1 else 5) << 2,
                       0, F4HWN_STEPS.index(sv) if sv in F4HWN_STEPS else 4, 0)
    name = str(c.get("name", ""))[:10].encode("ascii", "replace").ljust(16, b"\0")
    band = sum(1 for lim in BAND_LIM if freq >= lim)
    attr = ((old_attr & 0xF8) if (old_attr & 7) <= 6 else 0) | band
    return data, name, attr
