#!/usr/bin/env python3
"""mallu firmware - Funktest der SMS-Datenverfahren zwischen UV-K5 und DM-1701, beide am PC.

    python tools/datatest.py                          # nur pruefen, nichts senden
    python tools/datatest.py --allow-rf               # alle Tests (etwa 25 Minuten)
    python tools/datatest.py --allow-rf --quick       # jeder Punkt einmal (etwa 10 Minuten)
    python tools/datatest.py --k5 COM5 --dm COM7 --allow-rf --only fsk

Vorbereitung:
  - K5 mit Programmierkabel am PC, Settings > Internet > PC Link = ON, Rufzeichen gesetzt. Firmware 1.8 (mit 'T').
  - DM-1701 per USB am PC, APRS-Rufzeichen gesetzt, mallu Firmware mit den K5-SMS-Debug-Befehlen.
  - Beide auf DERSELBEN FM-Simplex-Frequenz (gleicher CTCSS oder keiner), kleine Leistung,
    Antennen (oder Dummy-Loads) mit Abstand zum PC und zu den Kabeln.
  - pip install pyserial

Was gemessen wird (Text jeder Nachricht = Testpunkt, an ALL: ein Durchgang, keine Wiederholung):
  fsk    K5 -> DM mallu FSK; DM -> K5 in jeder der 8 FSK-Varianten; danach der echte Ablauf mit Quittung
         in beide Richtungen (DM findet die Variante selbst)
  dtmf   DTMF in beide Richtungen, Tempo Normal / Fast / Slow, K5-Lautstaerke 1 / 3 / 5
  mixed  K5 sendet DTMF, DM mallu FSK: jeder hoert beides?
Zusaetzlich: ob der USB-Debug-Link des DM beim Senden abreisst (USB-Neustarts).

Am Ende: Tabelle, Empfehlung und datatest-<Zeit>.json mit allen Rohdaten. Die Einstellungen beider Geraete
werden danach wiederhergestellt.
"""
import argparse
import json
import os
import random
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "dm1701", "tools"))

import k5web            # noqa: E402  (K5 over the programming cable: settings, SMS)
import rfoundry_debug   # noqa: E402  (DM-1701 debug link)

# K5 settings (tools/k5mem.py FIELDS): rptData 0 MALLU FSK, 1 DTMF on repeaters, 2 DTMF ALL; dtmfSpeed 0 fast,
# 1 normal, 2 slow. DM: k5_flags bits 0-1 speed 0 normal, 1 fast, 2 slow; 0x10 = DTMF instead of mallu FSK.
K5_FSK, K5_DTMF_ALL = 0, 2
SPEEDS = {"normal": (1, 0), "fast": (0, 1), "slow": (2, 2)}   # name: (K5 dtmfSpeed, DM speed bits)
DM_DTMF = 0x10
VARIANT_NAMES = ["MSB/hi", "MSB/lo", "LSB/hi", "LSB/lo"]


def say(text):
    print(time.strftime("%H:%M:%S ") + text, flush=True)


def variant_text(v):
    if v is None or v < 0:
        return "-"
    return "%d (%s%s)" % (v, VARIANT_NAMES[v & 3], ", invertiert" if v & 4 else "")


class K5(k5web.Radio):
    """k5web.Radio plus the 'T' receive counters and a log of the SMS the radio hands to the PC."""

    def __init__(self, port):
        super().__init__(port)
        self.inbox = []
        self.inbox_lock = threading.Lock()
        self.on_sms = self._got

    def _got(self, frm, to, text):
        with self.inbox_lock:
            self.inbox.append((time.time(), frm, to, text))

    def _frame(self, f):
        if f[0] & 0x0F == 6 and f[1:2] == b"T":
            self.mem.put(bytes(f[1:]))
            return
        super()._frame(f)

    def wait_alive(self, timeout=15):
        self.version = None
        end = time.time() + timeout
        while time.time() < end:
            self.info()
            for _ in range(10):
                if self.version:
                    return True
                time.sleep(0.1)
        return False

    def stats(self, reset=False):
        """(sync words found, packets received) since the last reset, or None (firmware without 'T')."""
        for _ in range(3):
            self._drain()
            self._send(6, b"T" + bytes([1 if reset else 0]))
            f = self._mem_wait(b"T")
            if f and len(f) >= 5:
                return f[1], f[2]
        return None

    def got(self, text, since):
        with self.inbox_lock:
            return any(t >= since and body.strip() == text for t, _f, _to, body in self.inbox)

    def setup(self, **fields):
        st = self.get_settings()
        now = st.to_dict()
        if all(now.get(k) == v for k, v in fields.items()):
            return
        st.update(fields)
        self.put_settings(st)   # the radio saves and restarts
        time.sleep(2)
        if not self.wait_alive():
            raise RuntimeError("K5 meldet sich nach dem Neustart nicht (PC Link = ON?)")


class DM:
    """The DM-1701's debug link; reopens it when the USB port went away (counted)."""

    def __init__(self, port):
        self.port = port
        self.drops = 0
        self.link = rfoundry_debug.DebugLink(port)

    def _reopen(self):
        self.drops += 1
        say("DM: USB-Verbindung weg, warte auf den Port ...")
        try:
            self.link.close()
        except Exception:
            pass
        end = time.time() + 60
        while time.time() < end:
            time.sleep(2)
            try:
                port = self.port or rfoundry_debug.pick_port()
                self.link = rfoundry_debug.DebugLink(port)
                self.link.ping()
                say("DM: wieder da")
                return
            except Exception:
                continue
        raise RuntimeError("DM-1701 kommt am USB nicht wieder (60 s)")

    def call(self, fn, *args):
        for attempt in range(3):
            try:
                return fn(self.link, *args)
            except rfoundry_debug.DebugLinkError as e:
                if e.status is not None:
                    raise   # the radio answered: a refusal, not a lost link
                self._reopen()
            except OSError:   # the serial port went away (pyserial's SerialException is an OSError)
                self._reopen()
        raise RuntimeError("DM-1701 antwortet nicht")

    def view(self):
        out = {}
        for sec in ("core", "aprs", "aprs_set", "link"):
            out.update(self.call(lambda l, s=sec: l.view_section(s)[2]))
        return out

    def set(self, field, value):
        self.call(lambda l: l.aprs_set(field, value))

    def send(self, to, text, timeout=60):
        end = time.time() + timeout
        while True:
            try:
                return self.call(lambda l: l.aprs_k5_message(to, text))
            except rfoundry_debug.DebugLinkError:
                if time.time() > end:
                    raise
                time.sleep(2)   # one still on its way

    def wait_idle(self, timeout=90):
        end = time.time() + timeout
        while time.time() < end:
            st = self.view().get("k5sms.state")
            if st in ("idle", "delivered", "failed"):
                return st
            time.sleep(1)
        return "timeout"


class Test:
    def __init__(self, k5, dm, rounds, log):
        self.k5, self.dm, self.rounds, self.log = k5, dm, rounds, log
        self.rows = []
        self.k5_call = k5.call
        self.dm_call = ""
        self.tag = "%02d" % random.randint(0, 99)
        self.n = 0

    def text(self, what):
        self.n += 1
        return ("%s %s%d" % (what, self.tag, self.n))[:40]

    def row(self, name, ok, total, note=""):
        self.rows.append((name, ok, total, note))
        say("  => %s: %d/%d %s" % (name, ok, total, note))

    def record(self, **d):
        d["t"] = time.time()
        self.log.append(d)

    # ---- one message, one way, to ALL (no ack, no retry): did the other side get it?
    def k5_to_dm(self, what, wait=25):
        text = self.text(what)
        before = self.dm.view()
        t0 = time.time()
        r = self.k5.sms("ALL", text)
        got, v = False, before
        end = time.time() + wait
        while time.time() < end:
            v = self.dm.view()
            if v.get("aprs.msg_text", "").strip() == text:
                got = True
                break
            time.sleep(1)
        self.record(dir="k5->dm", what=what, text=text, k5_result=r, got=got, secs=round(time.time() - t0, 1),
                    rx_packets=[before.get("k5sms.rx_packets"), v.get("k5sms.rx_packets")],
                    rx_bad=[before.get("k5sms.rx_bad"), v.get("k5sms.rx_bad")],
                    rx_fixed=[before.get("k5sms.rx_fixed"), v.get("k5sms.rx_fixed")],
                    fsk_heard=v.get("k5sms.fsk_heard"))
        return got, v

    def dm_to_k5(self, what, wait=25):
        text = self.text(what)
        self.k5.stats(reset=True)
        t0 = time.time()
        before = self.dm.view()
        self.dm.send("ALL", text)
        end = time.time() + wait
        got = False
        while time.time() < end:
            if self.k5.got(text, t0):
                got = True
                break
            time.sleep(0.5)
        self.dm.wait_idle(30)
        after = self.dm.view()
        st = self.k5.stats()
        self.record(dir="dm->k5", what=what, text=text, got=got, secs=round(time.time() - t0, 1),
                    k5_sync_pkt=st, dm_tx=[before.get("k5sms.tx_packets"), after.get("k5sms.tx_packets")],
                    variant=after.get("k5sms.fsk_send"), fsk=after.get("k5sms.fsk"),
                    tx_reattach=after.get("hostlink.tx_reattach"))
        return got, st

    # ---- the phases
    def check(self):
        say("Pruefe die Geraete ...")
        if not self.k5.wait_alive(5):
            raise RuntimeError("K5 antwortet nicht: PC Link = ON? Richtiger COM-Port? Kabel ganz drin?")
        if not self.k5_call:
            self.k5_call = self.k5.call
        if not self.k5_call:
            raise RuntimeError("Am K5 ist kein Rufzeichen gesetzt (Settings > SMS > My Call)")
        if self.k5.stats() is None:
            raise RuntimeError("K5-Firmware kennt den Zaehler-Befehl 'T' nicht: bitte die neue 1.8 flashen")
        v = self.dm.view()
        if v.get("aprs.built") != "1" or "k5sms.state" not in v:
            raise RuntimeError("DM-Firmware ohne K5-SMS-Debug-Befehle: bitte die neue mallu-dm1701.bin flashen")
        self.dm_call = v.get("aprs.call", "").split("-")[0].upper()
        if not self.dm_call:
            raise RuntimeError("Am DM-1701 ist kein APRS-Rufzeichen gesetzt")
        k5 = self.k5.get_settings().to_dict()
        hz = int(v.get("rx_hz", v.get("ch.rx_hz", "0")) or 0)
        say("K5: %s, Firmware %s, Data Mode %s, DTMF Speed %s, Lautstaerke %s, VFO A %.4f MHz, VFO B %.4f MHz" % (
            self.k5_call, self.k5.version, k5["rptData"], k5["dtmfSpeed"], k5["volume"],
            k5["vfo"][0]["freq"] / 1e5, k5["vfo"][1]["freq"] / 1e5))
        say("DM: %s, Modus %s, %.4f MHz, K5-Empfang %s, K5-Optionen 0x%02X" % (
            self.dm_call, v.get("mode", "?"), hz / 1e6, v.get("set.k5sms"), int(v.get("set.k5_flags", "0"))))
        if v.get("mode") not in (None, "fm"):
            raise RuntimeError("Der DM-1701 steht nicht auf FM: bitte auf den FM-Testkanal stellen")
        self.orig_k5 = {k: k5[k] for k in ("rptData", "dtmfSpeed", "volume")}
        self.orig_dm = int(v.get("set.k5_flags", "0"))
        if v.get("set.k5sms") != "1":
            self.dm.set("k5sms", 1)
        say("Beide Geraete muessen auf derselben Frequenz stehen. Abbruch mit Strg+C.")

    def restore(self):
        say("Stelle die Einstellungen wieder her ...")
        try:
            self.dm.set("k5_variant", 255)
            self.dm.set("k5_flags", self.orig_dm)
        except Exception as e:
            say("DM: %s" % e)
        try:
            self.k5.setup(**self.orig_k5)
        except Exception as e:
            say("K5: %s" % e)

    def fsk(self):
        say("== mallu FSK ==")
        self.k5.setup(rptData=K5_FSK)
        self.dm.set("k5_flags", self.orig_dm & ~DM_DTMF & ~3)
        self.dm.set("k5_variant", 255)
        ok = 0
        for _ in range(self.rounds):
            got, v = self.k5_to_dm("KD FSK")
            ok += got
        heard = self.dm.view().get("k5sms.fsk_heard")
        self.row("K5 -> DM  mallu FSK", ok, self.rounds,
                 "Variante des K5: %s" % variant_text(int(heard)) if heard not in (None, "-1") else "")
        best = []
        for var in range(8):
            self.dm.set("k5_variant", var)
            ok, syncs = 0, 0
            for _ in range(self.rounds):
                got, st = self.dm_to_k5("DF V%d" % var)
                ok += got
                syncs += st[0] if st else 0
            if ok:
                best.append(var)
            self.row("DM -> K5  mallu FSK Variante %s" % variant_text(var), ok, self.rounds,
                     "K5-Sync %d" % syncs)
        self.dm.set("k5_variant", 255)
        self.found_variants = best
        # the real thing: to the callsigns, with receipts, the DM finding the variant itself
        ok = 0
        for _ in range(self.rounds):
            text = self.text("KQ")
            r = self.k5.sms(self.dm_call, text)
            ok += r == "A"
            self.record(dir="k5->dm ack", text=text, k5_result=r)
        self.row("K5 -> DM  mit Quittung", ok, self.rounds, "A = DM hat quittiert")
        ok = 0
        for _ in range(self.rounds):
            text = self.text("DQ")
            t0 = time.time()
            self.dm.send(self.k5_call, text)
            st = self.dm.wait_idle(120)
            got = self.k5.got(text, t0)
            v = self.dm.view()
            ok += st == "delivered"
            self.record(dir="dm->k5 ack", text=text, state=st, k5_got=got, tries=v.get("k5sms.tries"),
                        variant=v.get("k5sms.fsk_send"))
        self.row("DM -> K5  mit Quittung", ok, self.rounds,
                 "DM sendet jetzt Variante %s" % variant_text(int(self.dm.view().get("k5sms.fsk_send", "-1"))))

    def dtmf(self):
        say("== DTMF ==")
        for name, (k5_speed, dm_speed) in SPEEDS.items():
            self.k5.setup(rptData=K5_DTMF_ALL, dtmfSpeed=k5_speed)
            self.dm.set("k5_flags", (self.orig_dm & ~3) | DM_DTMF | dm_speed)
            ok = fixed = 0
            for _ in range(self.rounds):
                got, v = self.k5_to_dm("KD " + name)
                ok += got
            rec = [r for r in self.log if r.get("dir") == "k5->dm"][-self.rounds:]
            fixed = sum(int(r["rx_fixed"][1] or 0) - int(r["rx_fixed"][0] or 0) for r in rec)
            self.row("K5 -> DM  DTMF %s" % name, ok, self.rounds, "repariert %d" % fixed)
            ok = 0
            for _ in range(self.rounds):
                got, _st = self.dm_to_k5("DD " + name)
                ok += got
            self.row("DM -> K5  DTMF %s" % name, ok, self.rounds)
        # the K5 decodes DTMF after its volume: how loud may it be?
        self.k5.setup(rptData=K5_DTMF_ALL, dtmfSpeed=SPEEDS["normal"][0])
        self.dm.set("k5_flags", (self.orig_dm & ~3) | DM_DTMF | SPEEDS["normal"][1])
        for vol in (1, 3, 5):
            self.k5.setup(volume=vol)
            ok = 0
            for _ in range(self.rounds):
                got, _st = self.dm_to_k5("DV%d" % vol)
                ok += got
            self.row("DM -> K5  DTMF normal, K5-Lautstaerke %d" % vol, ok, self.rounds)
        self.k5.setup(volume=self.orig_k5["volume"])

    def mixed(self):
        say("== gemischt: jeder hoert beides ==")
        self.k5.setup(rptData=K5_DTMF_ALL, dtmfSpeed=SPEEDS["normal"][0])
        self.dm.set("k5_flags", self.orig_dm & ~DM_DTMF & ~3)
        self.dm.set("k5_variant", 255)
        ok = 0
        for _ in range(self.rounds):
            got, _v = self.k5_to_dm("KM")
            ok += got
        self.row("K5 sendet DTMF, DM hoert", ok, self.rounds)
        ok = 0
        for _ in range(self.rounds):
            got, _st = self.dm_to_k5("DM")
            ok += got
        self.row("DM sendet mallu FSK, K5 (auf DTMF ALL) hoert", ok, self.rounds)

    def report(self, path):
        v = self.dm.view()
        print()
        print("=" * 78)
        print("%-52s %7s  %s" % ("Test", "Erfolg", "Hinweis"))
        print("-" * 78)
        for name, ok, total, note in self.rows:
            print("%-52s %3d/%-3d  %s" % (name, ok, total, note))
        print("-" * 78)
        print("DM USB-Abbrueche waehrend des Tests: %d, USB-Neustarts durch die Firmware: %s" % (
            self.dm.drops, v.get("hostlink.tx_reattach", "?")))
        if getattr(self, "found_variants", None) is not None:
            print("FSK-Varianten, die der K5 versteht: %s" % (
                ", ".join(variant_text(x) for x in self.found_variants) or "KEINE"))
        print("Rohdaten: %s" % path)
        print("=" * 78)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--k5", help="COM-Port des K5-Kabels (sonst gesucht)")
    ap.add_argument("--dm", help="COM-Port des DM-1701 (sonst gesucht)")
    ap.add_argument("--allow-rf", action="store_true", help="wirklich senden (ohne: nur pruefen)")
    ap.add_argument("--quick", action="store_true", help="jeder Punkt einmal statt dreimal")
    ap.add_argument("--rounds", type=int, default=3)
    ap.add_argument("--only", choices=["fsk", "dtmf", "mixed"], action="append", help="nur diese Teile")
    a = ap.parse_args()

    dm_port = a.dm or rfoundry_debug.pick_port()
    k5_port = a.k5
    if not k5_port:
        cables = [c for c in rfoundry_debug.find_cables() if c != dm_port]
        if len(cables) != 1:
            sys.exit("K5-Kabel nicht eindeutig gefunden (%s): bitte --k5 COMx angeben" % (cables or "keins"))
        k5_port = cables[0]
    say("K5 an %s, DM-1701 an %s" % (k5_port, dm_port))
    k5 = K5(k5_port)
    dm = DM(a.dm)
    log = []
    t = Test(k5, dm, 1 if a.quick else a.rounds, log)
    t.check()
    if not a.allow_rf:
        say("Nur geprueft. Mit --allow-rf wird gesendet.")
        return
    path = os.path.abspath("datatest-%s.json" % time.strftime("%Y%m%d-%H%M%S"))
    try:
        for part in a.only or ["fsk", "dtmf", "mixed"]:
            getattr(t, part)()
    except KeyboardInterrupt:
        say("Abgebrochen.")
    finally:
        t.restore()
        with open(path, "w") as f:
            json.dump({"rows": t.rows, "log": log, "k5": k5_port, "dm": dm_port}, f, indent=1)
        t.report(path)


if __name__ == "__main__":
    main()
