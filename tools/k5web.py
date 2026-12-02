#!/usr/bin/env python3
"""mallu firmware - Web-Oberflaeche fuer das Gateway-Funkgeraet (Raspberry Pi, Linux, Windows)

Ein UV-K5 mit mallu Firmware haengt per Programmierkabel am Rechner
(Settings > Internet > PC Link = ON). Im Browser gibt es dann:

    Status        Rufzeichen, Firmware, Verbindung, PC-Link-Modus
    Gateway       Internet-Gateway an/aus, Dienste ohne Funk testen
    SMS           SMS senden und empfangen (mallu SMS)
    Packet-Radio  AX.25-Terminal: Connect zu Knoten/Mailboxen (FlexNet, BPQ ...), UI-Baken
    Monitor       alles, was das Funkgeraet empfaengt, AX.25 dekodiert
    TNC           KISS-TCP-Server und KISS-Port (/run/mallu/kiss) fuer andere Programme
    Einstellungen k5gate.ini im Browser bearbeiten

Start:   python3 k5web.py --port /dev/ttyUSB0          -> http://<rechner>:8080
         python3 k5web.py --port COM5                   (Windows)
Braucht: pyserial (Raspberry Pi: sudo apt install python3-serial)
"""

import argparse
import base64
import collections
import json
import os
import queue
import re
import socket
import sys
import threading
import time
import traceback
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import k5gate                                         # noqa: E402
import k5mem                                          # noqa: E402
import k5flash                                        # noqa: E402
from k5gate import FEND, FESC, TFEND, TFESC           # noqa: E402

VERSION = k5gate.VERSION
WEB_DEFAULTS = {
    "http_port": "8080",       # Web-Oberflaeche
    "password": "",            # leer = ohne Passwort (nur im eigenen Netz!)
    "serial": "",              # leer = automatisch (/dev/mallu-k5, /dev/ttyUSB0, /dev/ttyACM0)
    "kiss_bind": "0.0.0.0",    # 127.0.0.1 = KISS nur auf dem Pi, 0.0.0.0 = im ganzen Netz
    "kiss_pty": "/run/mallu/kiss",   # serieller KISS-Port fuer kissattach & Co. (leer = aus)
    "gateway": "ja",           # Internet-Gateway beim Start an
    "pc_mode": "ja",           # PC-Link-Modus halten (Funkgeraet speichert dann keine SMS)
    "mycall": "",              # Rufzeichen fuer Packet-Radio (leer = das vom Funkgeraet)
    "paclen": "128",           # Bytes pro I-Rahmen
    "maxframe": "2",           # Rahmen unterwegs ohne Bestaetigung (1-7)
    "t1": "12",                # Sekunden bis zur Wiederholung
    "retries": "10",           # Wiederholungen bis zum Abbruch
}
WEB_TEMPLATE = """
[web]
# Web-Oberflaeche (k5web.py)
http_port = 8080
# Passwort fuer die Weboberflaeche (Benutzername egal). Leer = ohne Passwort.
password =
# Programmierkabel. Leer = automatisch (/dev/mallu-k5, /dev/ttyUSB0 ...)
serial =
# KISS-TCP-Server (Port steht oben bei kiss_port): 127.0.0.1 = nur dieser Rechner, 0.0.0.0 = ganzes Netz
kiss_bind = 0.0.0.0
# Serieller KISS-Port fuer Linux-Programme (kissattach, linbpq, Direwolf-Clients). Leer = aus
kiss_pty = /run/mallu/kiss
# Internet-Gateway beim Start an (ja / nein)
gateway = ja
# PC-Link-Modus halten (ja / nein)
pc_mode = ja
# Packet-Radio: eigenes Rufzeichen mit SSID (leer = das aus dem Funkgeraet), z. B. DO5LC-7
mycall =
paclen = 128
maxframe = 2
t1 = 12
retries = 10
"""


def yes(v):
    return str(v).strip().lower() not in ("nein", "no", "0", "aus", "off", "false", "")


# ---------------------------------------------------------------- events for the browser
class Events:
    """Ring buffer; the browser asks for everything after the last id it has (long poll)."""

    def __init__(self, size=3000):
        self.buf = collections.deque(maxlen=size)
        self.next_id = 1
        self.cond = threading.Condition()

    def add(self, kind, **data):
        with self.cond:
            data.update(id=self.next_id, kind=kind, t=time.strftime("%H:%M:%S"))
            self.next_id += 1
            self.buf.append(data)
            self.cond.notify_all()

    def since(self, last, wait=20.0):
        end = time.time() + wait
        with self.cond:
            while True:
                out = [e for e in self.buf if e["id"] > last]
                if out or time.time() >= end:
                    if last >= self.next_id:   # server restarted: browser starts over
                        out = list(self.buf)
                    return out, self.next_id - 1
                self.cond.wait(max(0.1, end - time.time()))


EV = Events()
_orig_log = k5gate.log


def log(text):
    _orig_log(text)
    EV.add("log", text=str(text))


k5gate.log = log   # everything k5gate.py writes lands in the browser too


# ---------------------------------------------------------------- AX.25 helpers
def call_split(call):
    call = call.strip().upper()
    if "-" in call:
        c, s = call.split("-", 1)
        ssid = int(s) if s.isdigit() else -1
    else:
        c, ssid = call, 0
    if not re.fullmatch(r"[A-Z0-9]{1,6}", c) or not 0 <= ssid <= 15:
        raise ValueError("Rufzeichen ungueltig: %s" % call)
    return c, ssid


def call_norm(call):
    c, s = call_split(call)
    return c if s == 0 else "%s-%d" % (c, s)


def addr_enc(call, flag=False, last=False):
    c, ssid = call_split(call)
    b = bytearray((ord(ch) << 1) for ch in c.ljust(6))
    b.append((0x80 if flag else 0) | 0x60 | (ssid << 1) | (1 if last else 0))
    return bytes(b)


def addr_dec(b):
    c = "".join(chr(x >> 1) for x in b[:6]).strip()
    ssid = (b[6] >> 1) & 0x0F
    return (c if ssid == 0 else "%s-%d" % (c, ssid)), bool(b[6] & 0x80)


def parse_ax25(f):
    """Returns dict or None (not AX.25)."""
    if len(f) < 15:
        return None
    addrs, i = [], 0
    while True:
        if i + 7 > len(f) or i >= 70:
            return None
        a = f[i:i + 7]
        if any((x & 1) for x in a[:6]):
            return None
        name, flag = addr_dec(a)
        if not re.fullmatch(r"[A-Z0-9]{1,6}(-\d{1,2})?", name):
            return None
        addrs.append((name, flag))
        i += 7
        if a[6] & 1:
            break
    if len(addrs) < 2 or i >= len(f):
        return None
    ctl = f[i]
    d = {"dst": addrs[0][0], "src": addrs[1][0], "digis": addrs[2:], "ctl": ctl,
         "cmd": addrs[0][1] and not addrs[1][1], "resp": addrs[1][1] and not addrs[0][1],
         "pid": None, "info": b""}
    rest = f[i + 1:]
    if ctl & 1 == 0:                       # I frame
        d.update(type="I", ns=(ctl >> 1) & 7, nr=ctl >> 5, pf=bool(ctl & 0x10))
        d["pid"], d["info"] = (rest[0], rest[1:]) if rest else (None, b"")
    elif ctl & 3 == 1:                     # S frame
        d.update(type={0: "RR", 1: "RNR", 2: "REJ", 3: "SREJ"}[(ctl >> 2) & 3],
                 nr=ctl >> 5, pf=bool(ctl & 0x10))
    else:                                  # U frame
        u = ctl & ~0x10
        d.update(type={0x2F: "SABM", 0x6F: "SABME", 0x43: "DISC", 0x63: "UA", 0x0F: "DM",
                       0x87: "FRMR", 0x03: "UI", 0xAF: "XID", 0xE3: "TEST"}.get(u, "U%02X" % u),
                 pf=bool(ctl & 0x10))
        if u == 0x03 and rest:
            d["pid"], d["info"] = rest[0], rest[1:]
    return d


def describe(d):
    path = "".join(",%s%s" % (n, "*" if h else "") for n, h in d["digis"])
    t = d["type"]
    if t == "I":
        t = "I%d%d" % (d["nr"], d["ns"])
    elif t in ("RR", "RNR", "REJ", "SREJ"):
        t += str(d["nr"])
    if d.get("pf"):
        t += "+" if d.get("cmd") else "-"
    return "%s>%s%s <%s>" % (d["src"], d["dst"], path, t)


def printable(b):
    s = b.decode("latin-1")
    return "".join(c if c in "\r\n\t" or 32 <= ord(c) < 127 or ord(c) >= 160 else "." for c in s)


def mon_info(d):
    """Text for the monitor: NET/ROM (PID 0xCF) decoded, the rest as printable text."""
    info = d["info"]
    if not info:
        return ""
    if d.get("pid") == 0xCF:
        if d["type"] == "UI" and info[0] == 0xFF and len(info) >= 7:   # NODES broadcast
            alias = info[1:7].decode("ascii", "replace").strip()
            out = ["NET/ROM NODES von %s (%s)" % (d["src"], alias)]
            for i in range(7, len(info) - 20, 21):
                call, _ = addr_dec(info[i:i + 7])
                ali = info[i + 7:i + 13].decode("ascii", "replace").strip()
                via, _ = addr_dec(info[i + 13:i + 20])
                out.append("  %s:%s ueber %s, Qualitaet %d" % (ali or "-", call, via, info[i + 20]))
            return "\n".join(out)
        return "NET/ROM-Daten, %d Bytes" % len(info)
    return printable(info)


# ---------------------------------------------------------------- radio
class Radio(k5gate.Radio):
    """k5gate.Radio, but: serial ports by URL (also socket:// for tests), a dead cable is noticed."""

    def __init__(self, port):
        import serial
        self.serial_mod = serial
        self.port_name = port
        self.ser = serial.serial_for_url(port, 38400, timeout=0.1, write_timeout=2,
                                         rtscts=False, dsrdtr=False, xonxoff=False)
        self.lock = threading.Lock()
        self.write_errors = 0
        self.version = None
        self.last_mask = None
        self.burst = 4
        self.results = queue.Queue()
        self.on_sms = None
        self.on_data = None
        self.call = None
        self.dead = False
        self.mem = queue.Queue()   # answers to G / R (1.8)
        self.last_rx = 0.0
        self.rx_frames = 0
        self.tx_frames = 0
        threading.Thread(target=self._reader, daemon=True).start()

    def _reader(self):
        try:
            super()._reader()
        except Exception as e:
            log("Verbindung zum Kabel verloren: %s" % e)
            self.dead = True

    def _frame(self, f):
        self.last_rx = time.time()
        if f[0] & 0x0F == 0:
            self.rx_frames += 1
        if f[0] & 0x0F == 6 and len(f) > 1 and f[1:2] in (b"G", b"g", b"v", b"R"):
            self.mem.put(bytes(f[1:]))
            return
        try:
            super()._frame(f)
        except Exception:
            log("Fehler beim Auswerten: %s" % traceback.format_exc(limit=1))

    def send_data(self, frame):
        self.tx_frames += 1
        return self._send(0, frame)

    # ---- 1.8: settings and memory over the cable (always from the gateway's job thread)
    def _mem_wait(self, kind, timeout=1.5):
        end = time.time() + timeout
        while time.time() < end:
            try:
                f = self.mem.get(timeout=max(0.05, end - time.time()))
            except queue.Empty:
                break
            if f[:1] == kind:
                return f
        return None

    def _drain(self):
        while not self.mem.empty():
            self.mem.get_nowait()
        while not self.results.empty():
            self.results.get_nowait()

    def get_settings(self):
        for _ in range(4):
            self._drain()
            self._send(6, b"G")
            g = self._mem_wait(b"G")
            e = self._mem_wait(b"g")
            v = self._mem_wait(b"v")
            if g and e and v:
                if (g[1], g[2], g[3]) != (k5mem.SETTINGS_SIZE, k5mem.EXT_SIZE, k5mem.VFOCD_SIZE):
                    raise ValueError("Firmware %s passt nicht zu dieser k5web-Version" % (self.version or "?"))
                return k5mem.Settings(g[4:], e[1:], v[1:])
        raise ValueError("Funkgeraet antwortet nicht auf 'Einstellungen lesen' (Firmware 1.8 noetig, PC Link = ON)")

    def _result(self, payload, timeout=3):
        for _ in range(4):
            self._drain()
            self._send(6, payload)
            try:
                return self.results.get(timeout=timeout)
            except queue.Empty:
                continue
        return None

    def put_settings(self, st):
        r = self._result(b"E" + st.payload())
        if r != "A":
            raise ValueError("Funkgeraet hat die Einstellungen nicht angenommen (%s)" % r)
        self.version = None   # it restarts now
        self.call = None

    def read_mem(self, addr, length):
        out = bytearray()
        while len(out) < length:
            n = min(128, length - len(out))
            a = addr + len(out)
            for _ in range(5):
                self._drain()
                self._send(6, bytes([ord("R"), a & 0xFF, a >> 8, n]))
                f = self._mem_wait(b"R")
                if f and len(f) == 3 + n and f[1] | f[2] << 8 == a:
                    out += f[3:]
                    break
            else:
                raise ValueError("Speicher lesen bei 0x%04X: keine Antwort (Firmware 1.8 noetig?)" % a)
        return bytes(out)

    def write_mem(self, addr, data):
        for i in range(0, len(data), 128):
            a, chunk = addr + i, data[i:i + 128]
            r = self._result(bytes([ord("X"), a & 0xFF, a >> 8]) + chunk)
            if r != "A":
                raise ValueError("Speicher schreiben bei 0x%04X fehlgeschlagen (%s)" % (a, r))

    def reboot(self):
        self._send(6, b"B")
        self.version = None
        self.call = None


# ---------------------------------------------------------------- gateway
class Gateway(k5gate.Gateway):
    """k5gate.Gateway that can be switched off and runs our own jobs in its single TX thread."""

    def __init__(self, cfg, radio):
        self.enabled = yes(cfg["web"].get("gateway", "ja"))
        super().__init__(cfg, radio)

    def _worker(self):
        while True:
            job = self.jobs.get()
            try:
                if job[0] == "fn":
                    job[1]()
                    continue
                kind, to, text, max_parts = job
                if kind == "answer":
                    self.radio.answer(to, text, max_parts)
                elif kind == "relay":
                    self._relay(to, text)
                else:
                    r = self.radio.sms(to, text)
                    log("  SMS an %s: %s" % (to, k5gate.RESULT.get(r, r)))
            except Exception as e:
                log("Fehler beim Senden: %s" % e)

    def on_sms(self, frm, to, text):
        mine = not (self.radio and self.radio.call and to != self.radio.call)
        EV.add("sms", frm=frm, to=to, text=text, mine=mine)
        if self.enabled:
            super().on_sms(frm, to, text)

    def to_radio(self, text):
        if self.enabled:
            super().to_radio(text)


# ---------------------------------------------------------------- AX.25 connected mode (LAPB-like, mod 8)
class Link:
    DISC, CONNECTING, CONNECTED, DISCONNECTING = "getrennt", "verbinde", "verbunden", "trenne"

    def __init__(self, send, cfg):
        self.send_frame = send
        self.default_call = lambda: ""
        self.lock = threading.RLock()
        self.mycall = ""
        self.state = self.DISC
        self.remote = ""
        self.digis = []
        w = cfg["web"]
        self.paclen = max(16, min(256, int(w.get("paclen", "128") or 128)))
        self.k = max(1, min(7, int(w.get("maxframe", "2") or 2)))
        self.t1 = max(3.0, float(w.get("t1", "12") or 12))
        self.n2 = max(1, int(w.get("retries", "10") or 10))
        self._reset()
        threading.Thread(target=self._timer, daemon=True).start()

    def _reset(self):
        self.vs = self.vr = self.va = 0
        self.unacked = {}          # ns -> info bytes
        self.txbuf = bytearray()
        self.t1_at = 0.0
        self.t2_at = 0.0           # delayed RR (collects several I frames)
        self.retry = 0
        self.rej_sent = False
        self.remote_busy = False

    # ---- frames
    def _addr(self, command):
        a = addr_enc(self.remote, flag=command, last=False)
        a += addr_enc(self.mycall, flag=not command, last=not self.digis)
        for i, d in enumerate(self.digis):
            a += addr_enc(d, last=i == len(self.digis) - 1)
        return a

    def _u(self, ctl, command, pf=False):
        self.send_frame(self._addr(command) + bytes([ctl | (0x10 if pf else 0)]))

    def _s(self, kind, command, pf=False):
        ctl = {"RR": 0x01, "RNR": 0x05, "REJ": 0x09}[kind] | (self.vr << 5) | (0x10 if pf else 0)
        self.send_frame(self._addr(command) + bytes([ctl]))
        self.t2_at = 0.0

    def _i(self, ns, data, pf=False):
        ctl = (self.vr << 5) | (0x10 if pf else 0) | (ns << 1)
        self.send_frame(self._addr(True) + bytes([ctl, 0xF0]) + data)
        self.t2_at = 0.0

    def _out(self, text):
        EV.add("term", text=text)

    def _status(self, text):
        EV.add("term", text="\n*** %s\n" % text, sys=True)
        EV.add("link", state=self.state, remote=self.remote)

    # ---- user side
    def connect(self, mycall, remote, digis):
        with self.lock:
            if self.state != self.DISC:
                raise ValueError("Erst trennen (%s mit %s)" % (self.state, self.remote))
            self.mycall = call_norm(mycall)
            self.remote = call_norm(remote)
            self.digis = [call_norm(d) for d in digis][:8]
            self._reset()
            self.state = self.CONNECTING
            via = (" via " + " ".join(self.digis)) if self.digis else ""
            self._status("Verbinde %s mit %s%s ..." % (self.mycall, self.remote, via))
            self._u(0x2F, True, pf=True)
            self.t1_at = time.time() + self.t1

    def disconnect(self):
        with self.lock:
            if self.state == self.DISC:
                return
            if self.state == self.CONNECTING:
                self.state = self.DISC
                self._status("Verbindungsaufbau abgebrochen")
                return
            self.state = self.DISCONNECTING
            self.retry = 0
            self._u(0x43, True, pf=True)
            self.t1_at = time.time() + self.t1
            self._status("Trenne ...")

    def write(self, data):
        with self.lock:
            if self.state != self.CONNECTED:
                raise ValueError("Nicht verbunden")
            self.txbuf += data
            self._push()

    def _push(self):
        while self.txbuf and len(self.unacked) < self.k and not self.remote_busy:
            chunk = bytes(self.txbuf[:self.paclen])
            del self.txbuf[:self.paclen]
            ns = self.vs
            self.unacked[ns] = chunk
            self.vs = (self.vs + 1) & 7
            self._i(ns, chunk)
            if not self.t1_at:
                self.t1_at = time.time() + self.t1

    def _ack(self, nr):
        """Everything before nr has arrived."""
        n = (nr - self.va) & 7
        if n > len(self.unacked):
            return False   # nonsense N(R)
        for _ in range(n):
            self.unacked.pop(self.va, None)
            self.va = (self.va + 1) & 7
        if n:
            self.retry = 0
            self.t1_at = (time.time() + self.t1) if self.unacked else 0.0
        return True

    def _resend(self, poll=False):
        ns = self.va
        items = sorted(self.unacked.items(), key=lambda kv: (kv[0] - self.va) & 7)
        for i, (n, data) in enumerate(items):
            self._i(n, data, pf=poll and i == len(items) - 1)
        self.t1_at = time.time() + self.t1
        return ns

    # ---- from the radio
    def on_frame(self, d):
        with self.lock:
            me = self.mycall if self.state != self.DISC else self.default_call()
            if not me or d["dst"] != me:
                return
            if d["digis"] and not d["digis"][-1][1]:
                return   # not yet through the digipeaters
            t = d["type"]
            if t == "SABM":
                self._incoming(d, me)
                return
            if d["src"] != self.remote:
                return
            if t == "UA":
                if self.state == self.CONNECTING:
                    self.state = self.CONNECTED
                    self._reset()
                    self._status("Verbunden mit %s" % self.remote)
                elif self.state == self.DISCONNECTING:
                    self.state = self.DISC
                    self._reset()
                    self._status("Getrennt")
                return
            if t == "DM":
                if self.state != self.DISC:
                    was = self.state
                    self.state = self.DISC
                    self._reset()
                    self._status("%s: %s" % (self.remote, "besetzt / abgelehnt (DM)" if was == self.CONNECTING
                                             else "Verbindung beendet (DM)"))
                return
            if t == "DISC":
                self._u(0x63, False, pf=d["pf"])
                if self.state != self.DISC:
                    self.state = self.DISC
                    self._reset()
                    self._status("Gegenstelle hat getrennt")
                return
            if self.state != self.CONNECTED:
                if t in ("I", "RR", "RNR", "REJ") and d.get("cmd") and self.state == self.DISC:
                    self._u(0x0F, False, pf=d["pf"])   # DM: no link
                return
            if t == "FRMR":
                self._status("FRMR von %s - Verbindung wird neu aufgebaut" % self.remote)
                self.state = self.CONNECTING
                self._reset()
                self._u(0x2F, True, pf=True)
                self.t1_at = time.time() + self.t1
                return
            if t in ("RR", "RNR", "REJ", "I"):
                self._ack(d["nr"])
            if t == "RNR":
                self.remote_busy = True
            elif t in ("RR", "REJ"):
                self.remote_busy = False
            if t == "REJ" or (t == "RR" and d.get("resp") and d["pf"] and self.unacked):
                self._resend()
            if t == "I":
                if d["ns"] == self.vr:
                    self.vr = (self.vr + 1) & 7
                    self.rej_sent = False
                    self._out(printable(d["info"]))
                    if d["pf"]:
                        self._s("RR", False, pf=True)
                    elif not self.t2_at:
                        self.t2_at = time.time() + 1.5
                elif not self.rej_sent:
                    self.rej_sent = True
                    self._s("REJ", False, pf=d["pf"])
                elif d["pf"]:
                    self._s("RR", False, pf=True)
            elif d.get("cmd") and d["pf"]:     # poll from the other side
                self._s("RR", False, pf=True)
            self._push()

    def _incoming(self, d, me):
        if self.state != self.DISC and d["src"] != self.remote:
            keep = self.remote, self.digis
            self.remote, self.digis = d["src"], [n for n, _ in reversed(d["digis"])]
            self._u(0x0F, False, pf=d["pf"])   # busy with someone else: DM
            self.remote, self.digis = keep
            return
        self.mycall = me
        self.remote = d["src"]
        self.digis = [n for n, _ in reversed(d["digis"])]
        self._reset()
        self.state = self.CONNECTED
        self._u(0x63, False, pf=d["pf"])
        self._status("%s hat sich verbunden" % self.remote)

    def _timer(self):
        while True:
            time.sleep(0.2)
            try:
                with self.lock:
                    now = time.time()
                    if self.t2_at and now >= self.t2_at and self.state == self.CONNECTED:
                        self._s("RR", False)
                    if not self.t1_at or now < self.t1_at:
                        continue
                    self.retry += 1
                    if self.retry > self.n2:
                        self.state = self.DISC
                        self._reset()
                        self._status("Keine Antwort von %s - Verbindung aufgegeben" % self.remote)
                        continue
                    if self.state == self.CONNECTING:
                        self._u(0x2F, True, pf=True)
                        EV.add("term", text="*** Wiederhole SABM (%d/%d)\n" % (self.retry, self.n2), sys=True)
                    elif self.state == self.DISCONNECTING:
                        self._u(0x43, True, pf=True)
                    elif self.state == self.CONNECTED and self.unacked:
                        self._resend(poll=True)
                    self.t1_at = now + self.t1 if self.state != self.DISC else 0.0
            except Exception:
                log("AX.25: %s" % traceback.format_exc(limit=2))

    def info(self):
        return {"state": self.state, "remote": self.remote, "mycall": self.mycall,
                "digis": self.digis, "unacked": len(self.unacked), "queued": len(self.txbuf)}


# ---------------------------------------------------------------- KISS for other programs (TNC mode)
class KissPort:
    """KISS-TCP server and a Linux pty; every client gets all received frames,
    every data frame from a client goes out over the radio."""

    def __init__(self, radio_send):
        self.radio_send = radio_send
        self.on_txdelay = None      # KISS command 1 from a client -> radio
        self.clients = {}           # name -> write function
        self.lock = threading.Lock()
        self.tcp = None
        self.pty = None

    @staticmethod
    def encode(frame):
        out = bytearray([FEND, 0])
        for b in frame:
            if b == FEND:   out += bytes([FESC, TFEND])
            elif b == FESC: out += bytes([FESC, TFESC])
            else:           out.append(b)
        out.append(FEND)
        return bytes(out)

    def broadcast(self, frame):
        data = self.encode(frame)
        with self.lock:
            for name, write in list(self.clients.items()):
                try:
                    write(data)
                except OSError:
                    self.clients.pop(name, None)

    def _decoder(self, name):
        buf, esc = bytearray(), False

        def feed(data):
            nonlocal buf, esc
            for b in data:
                if b == FEND:
                    if len(buf) > 1 and (buf[0] & 0x0F) == 0:
                        self.radio_send(bytes(buf[1:]), name)
                    elif len(buf) == 2 and (buf[0] & 0x0F) == 1 and self.on_txdelay:
                        self.on_txdelay(buf[1])   # TXDELAY in 10 ms (e.g. linbpq TXDELAY=)
                    buf, esc = bytearray(), False
                elif esc:
                    buf.append(FEND if b == TFEND else FESC if b == TFESC else b)
                    esc = False
                elif b == FESC:
                    esc = True
                elif len(buf) < 1024:
                    buf.append(b)
        return feed

    def start_tcp(self, host, port):
        srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        srv.bind((host, port))
        srv.listen(8)
        self.tcp = "%s:%d" % (host, port)
        log("KISS-TCP-Server auf %s (TNC-Modus)" % self.tcp)

        def client(conn, addr):
            name = "TCP %s:%d" % addr
            log("KISS: %s verbunden" % name)
            feed = self._decoder(name)
            with self.lock:
                self.clients[name] = conn.sendall
            try:
                while True:
                    data = conn.recv(2048)
                    if not data:
                        break
                    feed(data)
            except OSError:
                pass
            with self.lock:
                self.clients.pop(name, None)
            conn.close()
            log("KISS: %s getrennt" % name)

        def accept():
            while True:
                conn, addr = srv.accept()
                threading.Thread(target=client, args=(conn, addr), daemon=True).start()
        threading.Thread(target=accept, daemon=True).start()

    def start_pty(self, link):
        if not link or not hasattr(os, "openpty"):
            return
        import tty
        master, slave = os.openpty()
        tty.setraw(slave)
        dev = os.ttyname(slave)
        try:
            os.makedirs(os.path.dirname(link), exist_ok=True)
            if os.path.islink(link) or os.path.exists(link):
                os.remove(link)
            os.symlink(dev, link)
        except OSError as e:
            log("KISS-Port %s nicht anlegbar (%s), benutze %s" % (link, e, dev))
            link = dev
        self.pty = link
        self._pty_keep = slave   # keep it open: no EIO when no program is attached
        log("KISS-Port fuer Linux-Programme: %s (z. B. kissattach %s radio)" % (link, link))
        feed = self._decoder("PTY")

        def write(data):
            os.write(master, data)
        with self.lock:
            self.clients["PTY"] = write

        def reader():
            while True:
                try:
                    feed(os.read(master, 2048))
                except OSError:
                    time.sleep(1)
        threading.Thread(target=reader, daemon=True).start()

    def names(self):
        with self.lock:
            return [n for n in self.clients if n != "PTY"]


# ---------------------------------------------------------------- the whole station
class Station:
    _sys, _sys_at = {}, 0.0

    def __init__(self, cfg, cfg_path, port):
        self.cfg = cfg
        self.cfg_path = cfg_path
        self.port = port
        self.started = time.time()
        self.radio = None
        self.pc_mode = yes(cfg["web"].get("pc_mode", "ja"))
        self.kiss = KissPort(self.send_frame)
        self.kiss.on_txdelay = lambda v: self.radio and not self.radio.dead and self.radio._send(1, bytes([v]))
        self.link = Link(self.send_frame, cfg)
        self.link.default_call = lambda: call_norm(self.mycall()) if self.mycall() else ""
        self.heard = {}             # call -> (time, text)
        self.gw = None
        self.error = ""
        self.flashing = False       # the cable belongs to the flasher
        self.flash_cancel = False
        self.flash_info = {"state": "idle", "pct": 0, "text": ""}

    # all frames that go out over the radio
    def send_frame(self, frame, src="Web"):
        d = parse_ax25(frame)
        if self.radio is None or self.radio.dead:
            EV.add("mon", dir="err", text="Kein Funkgeraet - nicht gesendet: " + (describe(d) if d else "Daten"))
            return False
        EV.add("mon", dir="tx", src=src, text=describe(d) if d else "Daten %d Bytes" % len(frame),
               info=mon_info(d) if d else "")
        return self.radio.send_data(frame)

    def on_data(self, frame):
        self.kiss.broadcast(frame)
        d = parse_ax25(frame)
        if d:
            self.heard[d["src"]] = (time.time(), describe(d))
            if len(self.heard) > 200:
                oldest = min(self.heard, key=lambda c: self.heard[c][0])
                self.heard.pop(oldest)
            EV.add("mon", dir="rx", text=describe(d), info=mon_info(d))
            try:
                self.link.on_frame(d)
            except Exception:
                log("AX.25: %s" % traceback.format_exc(limit=2))
        else:
            EV.add("mon", dir="rx", text="Daten %d Bytes (kein AX.25)" % len(frame), info=frame[:64].hex(" "))

    def mycall(self):
        c = self.cfg["web"].get("mycall", "").strip()
        return c or (self.radio.call if self.radio and self.radio.call else "")

    # ---- serial port
    def find_port(self):
        if self.port:
            return self.port
        for p in ("/dev/mallu-k5", "/dev/ttyUSB0", "/dev/ttyACM0", "/dev/ttyUSB1"):
            if os.path.exists(p):
                return p
        return None

    def radio_loop(self):
        waited = False
        while True:
            if self.flashing:
                time.sleep(0.3)
                continue
            port = self.find_port()
            if not port:
                if not waited:
                    log("Kein Programmierkabel gefunden - warte (USB einstecken) ...")
                    self.error = "Kein Programmierkabel gefunden"
                    waited = True
                time.sleep(3)
                continue
            try:
                radio = Radio(port)
            except Exception as e:
                self.error = "%s: %s" % (port, e)
                if not waited:
                    log("Kabel %s nicht zu oeffnen: %s - versuche es weiter" % (port, e))
                    waited = True
                time.sleep(5)
                continue
            waited = False
            self.error = ""
            try:
                radio.burst = max(1, min(6, int(self.cfg["gateway"].get("burst", "4") or 4)))
            except ValueError:
                radio.burst = 4
            radio.on_data = self.on_data
            if self.gw is None:
                self.gw = Gateway(self.cfg, radio)
                threading.Thread(target=self.gw.telegram_loop, daemon=True).start()
                threading.Thread(target=self.gw.mail_loop, daemon=True).start()
            else:
                self.gw.radio = radio
                radio.on_sms = self.gw.on_sms
            self.radio = radio
            log("Programmierkabel %s geoeffnet" % port)
            EV.add("status")
            radio.check()
            EV.add("status")
            while not radio.dead and not self.flashing:
                if self.pc_mode:
                    radio.pc_mode(True)
                if not radio.version:
                    radio.info()
                for _ in range(50):
                    if radio.dead or self.flashing:
                        break
                    time.sleep(0.1)
            try:
                radio.ser.close()
            except Exception:
                pass
            self.radio = None if self.flashing else self.radio
            self.error = "Flash-Modus" if self.flashing else "Verbindung verloren"
            EV.add("status")
            time.sleep(0.3 if self.flashing else 3)

    # ---- flashing the radio (bootloader mode) over the same cable
    @staticmethod
    def bundled_firmware():
        for p in (os.path.join(HERE, "firmware.packed.bin"), os.path.join(HERE, "..", "firmware.packed.bin")):
            if os.path.exists(p):
                return os.path.abspath(p)
        return None

    def _flash_set(self, state, pct=None, text=None):
        if pct is not None:
            self.flash_info["pct"] = pct
        if text is not None:
            self.flash_info["text"] = text
        self.flash_info["state"] = state
        EV.add("flash", **self.flash_info)

    def flash(self, data_b64=None, bundled=False, name=""):
        if self.flashing:
            raise ValueError("Es wird schon geflasht")
        if bundled:
            path = self.bundled_firmware()
            if not path:
                raise ValueError("Keine mitgelieferte Firmware gefunden")
            with open(path, "rb") as f:
                data, name = f.read(), os.path.basename(path)
        else:
            try:
                data = base64.b64decode(data_b64 or "", validate=True)
            except ValueError:
                raise ValueError("Datei kaputt uebertragen")
        try:
            fw, version, text = k5flash.load_firmware(data)
        except k5flash.FlashError as e:
            raise ValueError(str(e))
        port = self.find_port()
        if not port:
            raise ValueError("Kein Programmierkabel gefunden")
        self.flashing, self.flash_cancel = True, False
        self.flash_info = {"state": "wait", "pct": 0, "text": "", "file": "%s (%s)" % (name or "Firmware", text)}
        log("Flashen: %s" % self.flash_info["file"])
        threading.Thread(target=self._flash_run, args=(port, fw, version), daemon=True).start()
        return {"file": self.flash_info["file"]}

    def _flash_run(self, port, fw, version):
        import serial
        ser = None
        try:
            if self.radio:
                try:
                    self.radio.pc_mode(False)
                except Exception:
                    pass
                self.radio.dead = True
            for _ in range(30):   # wait until radio_loop let go of the port
                try:
                    ser = serial.serial_for_url(port, 38400, timeout=0.05)
                    break
                except Exception:
                    time.sleep(0.2)
            if ser is None:
                raise k5flash.FlashError("Kabel %s laesst sich nicht oeffnen" % port)
            self._flash_set("wait", 0, "Funkgeraet aus, PTT gedrueckt halten, einschalten ...")
            def progress(pct, text):
                self._flash_set("wait" if pct == 0 else "write", pct, text)
            bl = k5flash.Flasher(ser, progress, lambda: self.flash_cancel).flash(fw, version, wait=90)
            self._flash_set("done", 100, "Fertig (Bootloader %s). Das Funkgeraet startet neu." % bl)
            log("Flashen fertig")
        except k5flash.FlashError as e:
            self._flash_set("error", None, str(e))
            log("Flashen: %s" % e)
        except Exception as e:
            self._flash_set("error", None, "%s: %s" % (type(e).__name__, e))
            log("Flashen: %s" % traceback.format_exc(limit=2))
        finally:
            if ser is not None:
                try:
                    ser.close()
                except Exception:
                    pass
            time.sleep(1.5)
            self.flashing = False

    # ---- linbpq node call / alias (Raspberry Pi, helper runs as root via sudo)
    NODE_HELPER = "/opt/mallu/node-set"

    def node_set(self, call, alias):
        import subprocess
        call, alias = (call or "").strip().upper(), (alias or "").strip().upper()
        if not re.fullmatch(r"[A-Z0-9]{3,6}(-([0-9]|1[0-5]))?", call):
            raise ValueError("Rufzeichen mit SSID, z. B. DO5LC-7 (SSID 0-15)")
        if not re.fullmatch(r"[A-Z0-9]{1,6}", alias):
            raise ValueError("Alias: 1-6 Buchstaben/Ziffern, z. B. MALLU")
        if call_norm(call) == call_norm(self.mycall() or "-"):
            raise ValueError("Der Node braucht eine andere SSID als das Packet-Terminal (%s)" % self.mycall())
        if not os.path.exists(self.NODE_HELPER):
            raise ValueError("Kein Node eingerichtet (install-raspi.sh --node ...)")
        r = subprocess.run(["sudo", "-n", self.NODE_HELPER, call, alias], capture_output=True, text=True, timeout=60)
        if r.returncode:
            raise ValueError((r.stderr or r.stdout or "Fehler %d" % r.returncode).strip()[-300:])
        Station._sys_at = 0.0
        log("Node geaendert: %s (%s)" % (call, alias))
        return {"call": call, "alias": alias}

    def set_pc_mode(self, on):
        self.pc_mode = on
        if self.radio and not self.radio.dead:
            self.radio.pc_mode(on)
        log("PC-Link-Modus %s" % ("an (Funkgeraet nur Frequenz/Leistung)" if on else "aus (Funkgeraet normal bedienbar)"))

    @staticmethod
    def system_info():
        """linbpq node and HAMNET VPN (Raspberry Pi), cached for 10 s."""
        now = time.time()
        if now - Station._sys_at < 10:
            return Station._sys
        import subprocess
        info = {"node": None, "vpn": None, "vpn_if": None, "node_call": None}
        if sys.platform.startswith("linux"):
            try:
                info["node"] = subprocess.run(["systemctl", "is-active", "linbpq"], capture_output=True,
                                              text=True, timeout=3).stdout.strip() or None
            except Exception:
                pass
            try:
                with open("/etc/bpq32.cfg", encoding="utf-8", errors="replace") as f:
                    text = f.read()
                    m = re.search(r"^NODECALL=(\S+)", text, re.M)
                    info["node_call"] = m.group(1) if m else None
                    m = re.search(r"^NODEALIAS=(\S+)", text, re.M)
                    info["node_alias"] = m.group(1) if m else None
            except OSError:
                pass
            for dev in ("hamnet", "tun0", "wg0"):
                if os.path.exists("/sys/class/net/" + dev):
                    info["vpn_if"] = dev
                    try:
                        out = subprocess.run(["ip", "-br", "addr", "show", "dev", dev], capture_output=True,
                                             text=True, timeout=3).stdout.split()
                        info["vpn"] = " ".join(out[2:]) or out[1] if len(out) > 1 else "?"
                    except Exception:
                        info["vpn"] = "?"
                    break
        Station._sys, Station._sys_at = info, now
        return info

    def state(self):
        r = self.radio
        return {
            "version": VERSION,
            "uptime": int(time.time() - self.started),
            "port": r.port_name if r else self.find_port(),
            "connected": bool(r and not r.dead),
            "answering": bool(r and r.version and time.time() - r.last_rx < 30),
            "call": r.call if r else None,
            "firmware": r.version if r else None,
            "error": self.error,
            "pc_mode": self.pc_mode,
            "gateway": bool(self.gw and self.gw.enabled),
            "mycall": self.mycall(),
            "rx": r.rx_frames if r else 0,
            "tx": r.tx_frames if r else 0,
            "link": self.link.info(),
            "kiss_tcp": self.kiss.tcp,
            "kiss_pty": self.kiss.pty,
            "kiss_clients": self.kiss.names(),
            "kiss_port": self.cfg["gateway"].get("kiss_port", "8001"),
            "heard": sorted(([c, int(t), txt] for c, (t, txt) in self.heard.items()), key=lambda x: -x[1])[:40],
            "telegram": bool(self.cfg["telegram"].get("token")),
            "mail": bool(self.cfg["mail"].get("smtp_host")),
            "hostname": socket.gethostname(),
            "sys": self.system_info(),
            "flash": self.flash_info,
            "flashing": self.flashing,
            "fw_bundled": os.path.basename(self.bundled_firmware() or "") or None,
            "node_edit": os.path.exists(self.NODE_HELPER),
        }

    # ---- actions from the browser
    def sms(self, to, text):
        to = call_norm(to) if to else ""
        if not to or not text:
            raise ValueError("Empfaenger und Text noetig")
        text = k5gate.ascii_text(text)[:k5gate.SMS_LEN]
        if not self.gw or not self.radio:
            raise ValueError("Kein Funkgeraet")
        EV.add("sms", frm=self.radio.call or "ICH", to=to, text=text, out=True, mine=True)

        def job():
            r = self.radio.sms(to, text)
            EV.add("smsres", to=to, text=text, result=k5gate.RESULT.get(r, r), ok=r in ("A", "S"))
            log("SMS an %s: %s" % (to, k5gate.RESULT.get(r, r)))
        self.gw.jobs.put(("fn", job))

    def answer(self, to, text, parts):
        if not self.gw or not self.radio:
            raise ValueError("Kein Funkgeraet")
        to = call_norm(to)
        self.gw.jobs.put(("answer", to, text, max(1, min(k5gate.PARTS_LIMIT, parts))))
        log("Langtext an %s eingereiht (%d Zeichen)" % (to, len(text)))

    def on_radio(self, fn, timeout=120):
        """Run fn(radio) in the single TX/command thread (no clash with SMS / gateway), wait for it."""
        if not self.gw or not self.radio or self.radio.dead:
            raise ValueError("Kein Funkgeraet verbunden")
        done, box = threading.Event(), {}

        def job():
            try:
                box["r"] = fn(self.radio)
            except Exception as e:
                box["e"] = e
            done.set()
        self.gw.jobs.put(("fn", job))
        if not done.wait(timeout):
            raise ValueError("Funkgeraet beschaeftigt - spaeter nochmal")
        if "e" in box:
            raise box["e"] if isinstance(box["e"], ValueError) else ValueError(str(box["e"]))
        return box.get("r")

    def radio_settings(self):
        st = self.on_radio(lambda r: r.get_settings())
        return {"values": st.to_dict(), "schema": k5mem.schema()}

    def radio_settings_save(self, values):
        def job(r):
            st = r.get_settings()
            st.update(values)
            r.put_settings(st)
        self.on_radio(job)
        log("Einstellungen ans Funkgeraet geschickt - es startet neu")
        EV.add("status")

    def channels(self):
        def job(r):
            data = r.read_mem(k5mem.CH_ADDR, k5mem.CHANNELS * 16)
            attrs = r.read_mem(k5mem.ATTR_ADDR, k5mem.CHANNELS)
            names = r.read_mem(k5mem.NAME_ADDR, k5mem.CHANNELS * 16)
            return k5mem.channels_decode(data, attrs, names)
        return {"channels": self.on_radio(job, 300), "schema": k5mem.schema()}

    def channels_save(self, changes):
        """changes = {"12": {...} or null}: channel number (0..199) -> new content."""
        todo = {}
        for k, c in changes.items():
            ch = int(k)
            if not 0 <= ch < k5mem.CHANNELS:
                raise ValueError("Kanal %s gibt es nicht" % k)
            todo[ch] = c
        if not todo:
            return 0

        def job(r):
            attrs = bytearray(r.read_mem(k5mem.ATTR_ADDR, k5mem.CHANNELS))
            for ch, c in sorted(todo.items()):
                data, name, attr = k5mem.channel_encode(c, attrs[ch])
                r.write_mem(k5mem.CH_ADDR + ch * 16, data)
                r.write_mem(k5mem.NAME_ADDR + ch * 16, name)
                attrs[ch] = attr
            blocks = sorted({ch & ~7 for ch in todo})
            for b in blocks:
                r.write_mem(k5mem.ATTR_ADDR + b, bytes(attrs[b:b + 8]).ljust(8, b"\xff"))
            r.reboot()
        self.on_radio(job, 300)
        log("%d Kanal/Kanaele gespeichert - Funkgeraet startet neu" % len(todo))
        EV.add("status")
        return len(todo)

    def ui(self, dst, via, text, src=None):
        src = src or self.mycall()
        if not src:
            raise ValueError("Kein eigenes Rufzeichen (Funkgeraet oder [web] mycall)")
        digis = [d for d in re.split(r"[\s,]+", via or "") if d]
        a = addr_enc(dst, flag=True) + addr_enc(src, last=not digis)
        for i, d in enumerate(digis):
            a += addr_enc(d, last=i == len(digis) - 1)
        if not self.send_frame(a + b"\x03\xF0" + text.encode("latin-1", "replace")[:256]):
            raise ValueError("Nicht gesendet (kein Funkgeraet)")


# ---------------------------------------------------------------- HTTP
STATION = None
INDEX = os.path.join(HERE, "web", "index.html")


class Handler(BaseHTTPRequestHandler):
    server_version = "mallu-web/" + VERSION

    def log_message(self, fmt, *args):
        pass

    def _auth(self):
        pw = STATION.cfg["web"].get("password", "").strip()
        if not pw:
            return True
        h = self.headers.get("Authorization", "")
        if h.startswith("Basic "):
            try:
                user_pw = base64.b64decode(h[6:]).decode("utf-8", "replace")
                if user_pw.split(":", 1)[-1] == pw:
                    return True
            except Exception:
                pass
        self.send_response(401)
        self.send_header("WWW-Authenticate", 'Basic realm="mallu Gateway"')
        self.send_header("Content-Length", "0")
        self.end_headers()
        return False

    def _send(self, code, body, ctype="application/json; charset=utf-8"):
        if isinstance(body, (dict, list)):
            body = json.dumps(body, ensure_ascii=False)
        if isinstance(body, str):
            body = body.encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if not self._auth():
            return
        path, _, qs = self.path.partition("?")
        q = dict(p.split("=", 1) for p in qs.split("&") if "=" in p)
        if path in ("/", "/index.html"):
            with open(INDEX, "rb") as f:
                return self._send(200, f.read(), "text/html; charset=utf-8")
        if path == "/api/state":
            return self._send(200, STATION.state())
        if path == "/api/events":
            try:
                last = int(q.get("since", "0"))
            except ValueError:
                last = 0
            wait = 0 if q.get("wait") == "0" else 20
            ev, top = EV.since(last, wait)
            return self._send(200, {"events": ev, "last": top})
        if path == "/api/radio/settings":
            try:
                return self._send(200, STATION.radio_settings())
            except ValueError as e:
                return self._send(400, {"error": str(e)})
        if path == "/api/radio/channels":
            try:
                return self._send(200, STATION.channels())
            except ValueError as e:
                return self._send(400, {"error": str(e)})
        if path == "/api/config":
            with open(STATION.cfg_path, encoding="utf-8") as f:
                return self._send(200, {"text": f.read(), "path": STATION.cfg_path})
        self._send(404, {"error": "unbekannt"})

    def do_POST(self):
        if not self._auth():
            return
        n = int(self.headers.get("Content-Length", "0") or 0)
        try:
            data = json.loads(self.rfile.read(n).decode("utf-8") or "{}") if n else {}
        except ValueError:
            return self._send(400, {"error": "JSON kaputt"})
        try:
            res = self.action(self.path, data)
            self._send(200, res if res is not None else {"ok": True})
        except ValueError as e:
            self._send(400, {"error": str(e)})
        except Exception as e:
            log("Web: %s" % traceback.format_exc(limit=3))
            self._send(500, {"error": "%s: %s" % (type(e).__name__, e)})

    def action(self, path, d):
        st = STATION
        if path == "/api/sms":
            return st.sms(d.get("to", ""), d.get("text", ""))
        if path == "/api/longtext":
            return st.answer(d.get("to", ""), d.get("text", ""), int(d.get("parts", 8)))
        if path == "/api/gateway":
            if not st.gw:
                raise ValueError("Noch kein Funkgeraet verbunden")
            st.gw.enabled = bool(d.get("on"))
            log("Internet-Gateway %s" % ("AN" if st.gw.enabled else "AUS"))
            return
        if path == "/api/pcmode":
            return st.set_pc_mode(bool(d.get("on")))
        if path == "/api/info":
            if st.radio:
                st.radio.info()
            return
        if path == "/api/test":
            cmd = (d.get("cmd") or "").strip()
            gw = st.gw or Gateway(st.cfg, None)
            max_parts, cmd = k5gate.parse_parts(cmd)
            ans = k5gate.ascii_text(gw.handle("WEB", cmd, max_parts))
            return {"answer": ans, "parts": k5gate.split_parts(ans, max_parts=max_parts)}
        if path == "/api/connect":
            me = (d.get("mycall") or st.mycall()).strip()
            if not me:
                raise ValueError("Kein eigenes Rufzeichen - im Funkgeraet (My Call) oder hier eintragen")
            target = (d.get("call") or "").strip()
            if not target:
                raise ValueError("Wohin? Rufzeichen des Knotens fehlt")
            via = [v for v in re.split(r"[\s,]+", d.get("via", "")) if v and v.upper() != "VIA"]
            return st.link.connect(me, target, via)
        if path == "/api/radio/settings":
            return st.radio_settings_save(d.get("values") or {})
        if path == "/api/radio/channels":
            return {"saved": st.channels_save(d.get("changes") or {})}
        if path == "/api/flash":
            return st.flash(d.get("data"), bool(d.get("bundled")), d.get("name", ""))
        if path == "/api/flash/cancel":
            st.flash_cancel = True
            return
        if path == "/api/node":
            return st.node_set(d.get("call"), d.get("alias"))
        if path == "/api/radio/reboot":
            return st.on_radio(lambda r: r.reboot())
        if path == "/api/disconnect":
            return st.link.disconnect()
        if path == "/api/send":
            text = d.get("text", "")
            eol = {"cr": "\r", "lf": "\n", "crlf": "\r\n"}.get(d.get("eol", "cr"), "\r")
            st.link.write((text + eol).encode("latin-1", "replace"))
            EV.add("term", text=text + "\n", own=True)
            return
        if path == "/api/ui":
            return st.ui(d.get("to") or "BEACON", d.get("via", ""), d.get("text", ""), d.get("from") or None)
        if path == "/api/config":
            text = d.get("text", "")
            import configparser
            cp = configparser.ConfigParser()
            try:
                cp.read_string(text)
            except configparser.Error as e:
                raise ValueError("Fehler in der Datei: %s" % e)
            with open(st.cfg_path, "w", encoding="utf-8") as f:
                f.write(text)
            log("Einstellungen gespeichert - Neustart noetig")
            return
        if path == "/api/restart":
            log("Neustart ...")
            threading.Thread(target=restart, daemon=True).start()
            return
        raise ValueError("unbekannte Aktion")


def restart():
    time.sleep(0.5)
    try:
        if STATION.radio and STATION.pc_mode:
            STATION.radio.pc_mode(False)
            time.sleep(0.3)
    except Exception:
        pass
    if os.environ.get("INVOCATION_ID"):   # under systemd: Restart=always starts us again
        os._exit(3)
    os.execv(sys.executable, [sys.executable] + sys.argv)


# ---------------------------------------------------------------- main
def load_config(path):
    if not os.path.exists(path):
        d = os.path.dirname(path)
        if d:
            os.makedirs(d, exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(k5gate.CONFIG_TEMPLATE + WEB_TEMPLATE)
        log("Neue Einstellungsdatei angelegt: %s" % path)
    else:
        with open(path, encoding="utf-8") as f:
            text = f.read()
        if not re.search(r"^\[web\]", text, re.M):
            with open(path, "a", encoding="utf-8") as f:
                f.write(WEB_TEMPLATE)
    cfg = k5gate.load_config(path)
    if not cfg.has_section("web"):
        cfg.add_section("web")
    for k, v in WEB_DEFAULTS.items():
        if not cfg.has_option("web", k):
            cfg.set("web", k, v)
    return cfg


def main():
    global STATION
    ap = argparse.ArgumentParser(description="mallu Gateway - Weboberflaeche")
    ap.add_argument("--port", help="Programmierkabel, z. B. /dev/ttyUSB0 oder COM5 (sonst aus der ini / automatisch)")
    ap.add_argument("--config", default=os.path.join(HERE, "k5gate.ini"))
    ap.add_argument("--http", type=int, help="Port der Weboberflaeche (Standard 8080)")
    ap.add_argument("--write-config", action="store_true", help="nur die Einstellungsdatei anlegen")
    args = ap.parse_args()

    cfg = load_config(args.config)
    if args.write_config:
        return
    port = args.port or cfg["web"].get("serial", "").strip() or None
    STATION = Station(cfg, os.path.abspath(args.config), port)

    kp = int(cfg["gateway"].get("kiss_port", "8001") or 0)
    if kp:
        try:
            STATION.kiss.start_tcp(cfg["web"].get("kiss_bind", "0.0.0.0") or "0.0.0.0", kp)
        except OSError as e:
            log("KISS-TCP-Port %d belegt: %s" % (kp, e))
    try:
        STATION.kiss.start_pty(cfg["web"].get("kiss_pty", "").strip())
    except Exception as e:
        log("KISS-Port: %s" % e)

    threading.Thread(target=STATION.radio_loop, daemon=True).start()

    http_port = args.http or int(cfg["web"].get("http_port", "8080") or 8080)
    srv = ThreadingHTTPServer(("0.0.0.0", http_port), Handler)
    srv.daemon_threads = True
    log("mallu Gateway %s - Weboberflaeche auf http://%s:%d/" % (VERSION, socket.gethostname(), http_port))
    if not cfg["web"].get("password", "").strip():
        log("Hinweis: kein Passwort gesetzt ([web] password) - nur im eigenen Netz betreiben!")
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        try:
            if STATION.radio and STATION.pc_mode:
                STATION.radio.pc_mode(False)
                time.sleep(0.3)
        except Exception:
            pass
        log("Ende.")


if __name__ == "__main__":
    main()
