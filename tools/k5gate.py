#!/usr/bin/env python3
"""mallu firmware - Internet-Gateway fuer den Quansheng UV-K5

Ein UV-K5 mit dieser Firmware haengt per Programmierkabel am PC
(Settings > Internet > PC Link = ON). Andere K5 schicken eine SMS an das
Rufzeichen dieses Geraets, das Programm holt die Antwort aus dem Internet
und schickt sie zurueck.

    WX Berlin        Wetter (open-meteo.com)
    NEWS             Schlagzeilen (tagesschau.de)
    WIKI Amateurfunk Wikipedia, kurz
    TIME             Datum und Uhrzeit
    TG Hallo         Nachricht an Telegram
    MAIL mama Hallo  E-Mail an einen Namen aus k5gate.ini
    HELP             Liste der Befehle

Ausserdem: KISS-TCP-Server (Port 8001) fuer Programme, die ein KISS-Modem
brauchen (PC-Modem). Antworten aus Telegram und E-Mail gehen per Funk
zurueck an das Rufzeichen, das zuletzt geschrieben hat.

Start:   python k5gate.py COM5
Test:    python k5gate.py --test "WX Berlin"      (ohne Funkgeraet)
Braucht: pip install pyserial
"""

import argparse
import configparser
import datetime
import email
import email.message
import email.utils
import imaplib
import json
import math
import os
import queue
import re
import smtplib
import socket
import sys
import threading
import time
import unicodedata
import urllib.error
import urllib.parse
import urllib.request

VERSION = "1.8"
PART_LEN = 49          # characters per answer part (2 bytes header: part, number of parts)
MAX_PARTS = 8          # default when a request says nothing ("#12 WIKI Funk" = up to 12 parts)
PARTS_LIMIT = 20       # the radio keeps at most 20 parts
SMS_LEN = 49
UA = "k5gate/" + VERSION

FEND, FESC, TFEND, TFESC = 0xC0, 0xDB, 0xDC, 0xDD

CONFIG_TEMPLATE = """\
# Einstellungen fuer k5gate.py
[gateway]
# Rufzeichen, die das Gateway benutzen duerfen (Komma getrennt). Leer = alle.
allowed =
# Wetter-Ort, wenn bei WX keiner angegeben ist
home = Berlin
# Antwort-Teile pro Sendung (1 = jeder Teil einzeln, 2-6 = Burst; ueber Relais viel schneller)
burst = 4
# SMS-Relais: ">DL1ABC text" an das Gateway wird an DL1ABC weitergeschickt (ja / nein)
relay = ja
# Rueckmeldung an den Absender: fehler = nur wenn nicht zugestellt, alle = immer, nie
relay_report = fehler
# KISS-TCP-Server fuer das PC-Modem (0 = aus)
kiss_port = 8001

[telegram]
# Bot bei @BotFather anlegen, Token hier eintragen.
# chat_id: dem Bot schreiben, dann https://api.telegram.org/bot<TOKEN>/getUpdates oeffnen.
token =
chat_id =

[mail]
# SMTP zum Senden, IMAP (optional) zum Empfangen von Antworten
smtp_host =
smtp_port = 587
imap_host =
user =
password =
from =

[hamqth]
# Optional: Login von hamqth.com, dann findet CALL Rufzeichen aus allen Laendern
# (ohne Login nur US-Rufzeichen ueber callook.info)
user =
password =

[names]
# Adressbuch fuer MAIL: name = adresse
# mama = mama@example.com
"""


# ---------------------------------------------------------------- text helpers
def ascii_text(s):
    """Display can only show ASCII: Umlaute umschreiben, Rest weglassen."""
    for a, b in (("ä", "ae"), ("ö", "oe"), ("ü", "ue"), ("Ä", "Ae"), ("Ö", "Oe"), ("Ü", "Ue"),
                 ("ß", "ss"), ("°", ""), ("€", "EUR"), ("–", "-"), ("—", "-"), ("„", '"'),
                 ("“", '"'), ("”", '"'), ("‚", "'"), ("‘", "'"), ("’", "'"), ("…", "..."),
                 (" ", " ")):
        s = s.replace(a, b)
    s = unicodedata.normalize("NFKD", s)
    return "".join(c for c in s if c == "\n" or 32 <= ord(c) < 127)


def split_parts(text, size=PART_LEN, max_parts=MAX_PARTS):
    """Cut into parts of exactly `size` characters.
    The radio puts the parts back together seamlessly and wraps the lines itself,
    so no space is wasted: text shortened to max_parts * size always fits completely
    (cutting at spaces lost up to half a part each time and cut off the end)."""
    text = ascii_text(text).strip()
    if not text:
        return ["(leer)"]
    if len(text) > size * max_parts:   # did not fit: mark the end
        text = text[:size * max_parts - 3].rstrip() + "..."
    return [text[k:k + size] for k in range(0, len(text), size)]


def shorten(text, limit):
    text = " ".join(text.split())
    if len(text) <= limit:
        return text
    cut = text.rfind(". ", 0, limit)
    if cut > limit // 2:
        return text[:cut + 1]
    return text[:limit - 3].rsplit(" ", 1)[0] + "..."


def http_json(url, timeout=15):
    req = urllib.request.Request(url, headers={"User-Agent": UA, "Accept": "application/json"})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return json.loads(r.read().decode("utf-8"))


# ---------------------------------------------------------------- internet services
WMO = {0: "klar", 1: "heiter", 2: "wolkig", 3: "bedeckt", 45: "Nebel", 48: "Reifnebel",
       51: "Niesel", 53: "Niesel", 55: "Niesel", 56: "Eisniesel", 57: "Eisniesel",
       61: "Regen", 63: "Regen", 65: "starker Regen", 66: "Eisregen", 67: "Eisregen",
       71: "Schnee", 73: "Schnee", 75: "viel Schnee", 77: "Griesel",
       80: "Schauer", 81: "Schauer", 82: "starke Schauer", 85: "Schneeschauer", 86: "Schneeschauer",
       95: "Gewitter", 96: "Gewitter+Hagel", 99: "Gewitter+Hagel"}


def weather(place, max_chars=PART_LEN * MAX_PARTS):
    geo = http_json("https://geocoding-api.open-meteo.com/v1/search?" +
                    urllib.parse.urlencode({"name": place, "count": 1, "language": "de"}))
    if not geo.get("results"):
        return "Ort '%s' nicht gefunden." % place
    g = geo["results"][0]
    w = http_json("https://api.open-meteo.com/v1/forecast?" + urllib.parse.urlencode({
        "latitude": g["latitude"], "longitude": g["longitude"], "timezone": "auto", "forecast_days": 7,
        "current": "temperature_2m,weather_code,wind_speed_10m,relative_humidity_2m",
        "daily": "temperature_2m_max,temperature_2m_min,weather_code,precipitation_probability_max",
    }))
    c, d = w["current"], w["daily"]
    lines = ["%s: %.0fC %s, Wind %.0f km/h, %d%% Feuchte" % (
        g["name"], c["temperature_2m"], WMO.get(c["weather_code"], "?"),
        c["wind_speed_10m"], c["relative_humidity_2m"])]
    days = ["Heute", "Morgen", "Uebermorgen"]
    for i in range(3, len(d["time"])):   # more parts allowed: more days
        days.append(datetime.date.fromisoformat(d["time"][i]).strftime("%d.%m."))
    for i, day in enumerate(days):
        rain = d["precipitation_probability_max"][i] or 0
        sky = WMO.get(d["weather_code"][i], "?")
        wet = any(w in sky for w in ("Regen", "Schauer", "Niesel", "Schnee", "Gewitter"))
        lines.append("%s %.0f..%.0fC %s%s" % (
            day, d["temperature_2m_min"][i], d["temperature_2m_max"][i], sky,
            (" %d%%" if wet else ", Regen %d%%") % rain if rain >= 20 else ""))
    out = lines[0]
    for line in lines[1:]:   # only as many days as fit
        if len(out) + 1 + len(line) > max_chars:
            break
        out += "\n" + line
    return out


def news(max_chars=PART_LEN * MAX_PARTS):
    try:
        data = http_json("https://www.tagesschau.de/api2u/news/?regions=&ressort=")
        titles = [n["title"] for n in data.get("news", []) if n.get("title")]
    except Exception:
        titles = []
    if not titles:   # RSS as a fallback
        import xml.etree.ElementTree as ET
        req = urllib.request.Request("https://www.tagesschau.de/index~rss2.xml", headers={"User-Agent": UA})
        with urllib.request.urlopen(req, timeout=15) as r:
            titles = [i.findtext("title") for i in ET.fromstring(r.read()).iter("item")]
    out, total, seen = [], 0, set()
    for t in titles:
        line = "- " + ascii_text(t).strip()
        key = " ".join(line.lower().split()[1:4])
        if "tagesschau" in line.lower() or key in seen:
            continue   # video summaries, the same story twice
        seen.add(key)
        if total + len(line) > max_chars - 20:
            break
        out.append(line)
        total += len(line) + 1
    return "tagesschau:\n" + "\n".join(out) if out else "Keine Nachrichten gefunden."


def wiki(term, max_chars=PART_LEN * MAX_PARTS):
    q = urllib.parse.quote(term.replace(" ", "_"))
    try:
        data = http_json("https://de.wikipedia.org/api/rest_v1/page/summary/" + q)
    except Exception:
        found = http_json("https://de.wikipedia.org/w/api.php?" + urllib.parse.urlencode(
            {"action": "opensearch", "search": term, "limit": 1, "format": "json"}))
        if not found[1]:
            return "Nichts gefunden zu '%s'." % term
        data = http_json("https://de.wikipedia.org/api/rest_v1/page/summary/" +
                         urllib.parse.quote(found[1][0].replace(" ", "_")))
    text = data.get("extract") or "Kein Text."
    title = data.get("title", term)
    if max_chars > len(text) + 60:   # more parts allowed: take more of the article
        try:
            q = http_json("https://de.wikipedia.org/w/api.php?" + urllib.parse.urlencode({
                "action": "query", "prop": "extracts", "explaintext": 1, "exsectionformat": "plain",
                "titles": title, "format": "json", "formatversion": 2}))
            longer = q["query"]["pages"][0].get("extract", "")
            if len(longer) > len(text):
                text = longer
        except Exception:
            pass
    return title + ": " + shorten(ascii_text(text), max_chars - len(title) - 2)


# ---------------------------------------------------------------- more services (0.7)
HOST_RE = re.compile(r"^[A-Za-z0-9](?:[A-Za-z0-9.\-]{0,251}[A-Za-z0-9])?$|^[0-9A-Fa-f:]{2,39}$")


def check_host(host):
    """Only plain host names / IP addresses: nothing that could reach a shell."""
    host = host.strip().strip("/").lower()
    for pre in ("https://", "http://"):
        if host.startswith(pre):
            host = host[len(pre):].split("/")[0]
    if not HOST_RE.match(host):
        raise ValueError("Ungueltiger Host: %s" % host)
    return host


def run_tool(args, timeout):
    """Run ping / tracert without a shell, decode the console output."""
    import subprocess
    try:
        r = subprocess.run(args, capture_output=True, timeout=timeout)
        out = r.stdout + r.stderr
    except subprocess.TimeoutExpired as e:
        out = (e.stdout or b"") + (e.stderr or b"")
    except FileNotFoundError:
        return None
    for enc in (("oem", "cp850") if os.name == "nt" else ("utf-8",)):
        try:
            return out.decode(enc, "replace")
        except LookupError:
            continue
    return out.decode("latin-1", "replace")


def ping(host):
    host = check_host(host)
    args = ["ping", "-n", "4", "-w", "2000", host] if os.name == "nt" else ["ping", "-c", "4", "-W", "2", host]
    out = run_tool(args, 30)
    if out is None:
        return "ping ist auf dem Gateway-PC nicht vorhanden."
    times = [float(t) for t in re.findall(r"(?:zeit|time)\s*[=<]\s*([\d.,]+)\s*ms", out, re.I)
             if t.replace(",", ".").replace(".", "", 1).isdigit()]
    ip = re.search(r"\[([0-9a-fA-F.:]+)\]|\(([0-9a-fA-F.:]+)\)", out)
    ip = (ip.group(1) or ip.group(2)) if ip else ""
    name = host + (" [%s]" % ip if ip and ip != host else "")
    if not times:
        if re.search(r"(could not find|konnte .* nicht finden|unknown host|not known)", out, re.I):
            return "Ping %s: Name nicht gefunden." % host
        return "Ping %s: keine Antwort (0/4)." % name
    return "Ping %s: %d/4 Antworten, min %.0f / mittel %.0f / max %.0f ms" % (
        name, len(times), min(times), sum(times) / len(times), max(times))


def traceroute(host, max_chars=PART_LEN * MAX_PARTS):
    host = check_host(host)
    if os.name == "nt":
        args = ["tracert", "-d", "-h", "20", "-w", "800", host]
    else:
        args = ["traceroute", "-n", "-m", "20", "-w", "1", "-q", "1", host]
    out = run_tool(args, 75)
    if out is None:
        return "traceroute ist auf dem Gateway-PC nicht vorhanden."
    hops = []
    for line in out.splitlines():
        m = re.match(r"^\s*(\d+)\s+(.*)$", line)
        if not m:
            continue
        rest = m.group(2)
        ip = re.findall(r"\b(\d{1,3}(?:\.\d{1,3}){3})\b|([0-9a-f]+:[0-9a-f:]+)", rest, re.I)
        ms = [t.lstrip("<") for t in re.findall(r"(<?\d+(?:\.\d+)?)\s*ms", rest)]
        if ip:
            addr = ip[-1][0] or ip[-1][1]
            hops.append("%s %s %sms" % (m.group(1), addr, ms[0] if ms else "?"))
        else:
            hops.append("%s *" % m.group(1))
    if not hops:
        return "Traceroute %s: keine Antwort." % host
    text = "Trace %s:\n" % host + "\n".join(hops)
    return shorten_lines(text, max_chars)


def shorten_lines(text, max_chars):
    if len(text) <= max_chars:
        return text
    out = ""
    for line in text.split("\n"):
        if len(out) + len(line) + 1 > max_chars - 4:
            return out + "\n..."
        out += ("\n" if out else "") + line
    return out


def dns(host):
    host = check_host(host)
    if re.match(r"^\d{1,3}(\.\d{1,3}){3}$|:", host):   # an address: reverse lookup
        try:
            return "%s = %s" % (host, socket.gethostbyaddr(host)[0])
        except OSError:
            return "%s: kein Name eingetragen." % host
    out = [host + ":"]
    for rtype in ("A", "AAAA", "MX", "NS"):
        try:
            data = http_json("https://dns.google/resolve?" + urllib.parse.urlencode({"name": host, "type": rtype}))
        except Exception:
            continue
        vals = [a["data"].rstrip(".") for a in data.get("Answer", []) if a.get("type") in (1, 28, 15, 2)]
        if vals:
            out.append("%s %s" % (rtype, ", ".join(vals[:4])))
    if len(out) == 1:   # DNS over HTTPS not reachable: the PC's own resolver
        try:
            ips = sorted({a[4][0] for a in socket.getaddrinfo(host, None)})
            out.append(", ".join(ips[:6]))
        except OSError:
            return "%s: nicht gefunden." % host
    return "\n".join(out)


def whois43(domain):
    """Classic whois on port 43; the server comes from IANA (.de: DENIC)."""
    def ask(server, query):
        with socket.create_connection((server, 43), timeout=10) as c:
            c.sendall(query.encode("ascii") + b"\r\n")
            data = b""
            while len(data) < 65536:
                chunk = c.recv(4096)
                if not chunk:
                    break
                data += chunk
        return data.decode("utf-8", "replace")
    tld = domain.rsplit(".", 1)[-1]
    server = "whois.denic.de" if tld == "de" else None
    if not server:
        ref = re.search(r"^refer:\s*(\S+)", ask("whois.iana.org", tld), re.M)
        if not ref:
            return None
        server = ref.group(1)
    text = ask(server, ("-T dn " if server == "whois.denic.de" else "") + domain)
    keep = {"domain": "Domain", "status": "Status", "changed": "Geaendert", "nserver": "NS", "name server": "NS",
            "creation date": "Erstellt", "registry expiry date": "Laeuft ab", "registrar": "Registrar"}
    out, ns = [], []
    for line in text.splitlines():
        if ":" not in line or line.startswith(("%", "#")):
            continue
        k, v = [x.strip() for x in line.split(":", 1)]
        name = keep.get(k.lower())
        if not name or not v:
            continue
        if name == "NS":
            ns.append(v.lower().split()[0])
        elif name not in [o.split(" ")[0] for o in out]:
            out.append("%s %s" % (name, v[:40]))
    if ns:
        out.append("NS " + ", ".join(ns[:3]))
    if any(o.lower() in ("status free", "status available") for o in out):
        return "%s: FREI (nicht registriert)." % domain
    if not out:
        return "%s: nicht registriert (frei)." % domain if re.search(r"free|not found|no match", text, re.I) else None
    return "\n".join(out)


def whois(domain):
    domain = check_host(domain)
    try:
        d = http_json("https://rdap.org/domain/" + urllib.parse.quote(domain))
    except (urllib.error.HTTPError, urllib.error.URLError):
        d = None   # many country domains (.de) have no RDAP: classic whois
    if d is None:
        try:
            return whois43(domain) or "%s: Whois hat nichts geliefert." % domain
        except OSError as e:
            return "%s: Whois nicht erreichbar (%s)" % (domain, type(e).__name__)
    out = [d.get("ldhName", domain).lower() + ":"]
    for ev in d.get("events", []):
        act = {"registration": "Erstellt", "expiration": "Laeuft ab", "last changed": "Geaendert"}.get(ev.get("eventAction"))
        if act:
            out.append("%s %s" % (act, ev.get("eventDate", "")[:10]))
    for ent in d.get("entities", []):
        if "registrar" in ent.get("roles", []):
            vc = ent.get("vcardArray", [None, []])[1]
            name = next((v[3] for v in vc if v[0] == "fn"), "")
            if name:
                out.append("Registrar " + name)
    ns = [n.get("ldhName", "").lower() for n in d.get("nameservers", [])]
    if ns:
        out.append("NS " + ", ".join(ns[:3]))
    st = d.get("status", [])
    if st:
        out.append("Status " + ", ".join(st[:2]))
    return "\n".join(out)


def web_check(url):
    url = url.strip()
    if not re.match(r"^https?://", url, re.I):
        url = "https://" + url
    check_host(urllib.parse.urlparse(url).hostname or "")
    t0 = time.time()
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    try:
        with urllib.request.urlopen(req, timeout=15) as r:
            body = r.read(200000)
            code, final = r.status, r.geturl()
    except urllib.error.HTTPError as e:
        return "%s: Fehler %d %s (%.1f s)" % (url, e.code, e.reason, time.time() - t0)
    except Exception as e:
        return "%s: nicht erreichbar (%s)" % (url, type(e).__name__)
    dt = time.time() - t0
    title = re.search(rb"<title[^>]*>(.*?)</title>", body, re.I | re.S)
    title = " ".join(title.group(1).decode("utf-8", "replace").split()) if title else ""
    import html
    out = "%s: OK %d, %.1f s, %d KB" % (final, code, dt, len(body) // 1024)
    return out + ("\nTitel: " + html.unescape(title)[:120] if title else "")


def port_check(arg):
    words = arg.replace(":", " ").split()
    if len(words) != 2 or not words[1].isdigit() or not 0 < int(words[1]) < 65536:
        return "PORT host port, z. B. PORT example.com 443"
    host, port = check_host(words[0]), int(words[1])
    t0 = time.time()
    try:
        with socket.create_connection((host, port), timeout=5):
            return "%s Port %d: OFFEN (%.0f ms)" % (host, port, (time.time() - t0) * 1000)
    except socket.timeout:
        return "%s Port %d: keine Antwort (gefiltert)" % (host, port)
    except OSError as e:
        return "%s Port %d: ZU (%s)" % (host, port, e.strerror or type(e).__name__)


def my_ip():
    ip = http_json("https://api.ipify.org?format=json")["ip"]
    try:
        info = http_json("https://ipinfo.io/%s/json" % ip)
        return "Gateway-IP %s\n%s, %s\n%s" % (ip, info.get("city", "?"), info.get("country", "?"), info.get("org", ""))
    except Exception:
        return "Gateway-IP %s" % ip


def moon_phase(day):
    """0 = new moon ... 0.5 = full moon (simple synodic month)."""
    known_new = datetime.datetime(2000, 1, 6, 18, 14)
    days = (datetime.datetime.combine(day, datetime.time(12)) - known_new).total_seconds() / 86400
    return (days % 29.530588) / 29.530588


def moon_text(day):
    p = moon_phase(day)
    names = ["Neumond", "zunehmende Sichel", "erstes Viertel", "zunehmender Mond", "Vollmond",
             "abnehmender Mond", "letztes Viertel", "abnehmende Sichel"]
    lit = (1 - math.cos(2 * math.pi * p)) / 2 * 100
    return "%s, %.0f%% beleuchtet" % (names[int(p * 8 + 0.5) % 8], lit)


def sun(place):
    geo = http_json("https://geocoding-api.open-meteo.com/v1/search?" +
                    urllib.parse.urlencode({"name": place, "count": 1, "language": "de"}))
    if not geo.get("results"):
        return "Ort '%s' nicht gefunden." % place
    g = geo["results"][0]
    w = http_json("https://api.open-meteo.com/v1/forecast?" + urllib.parse.urlencode({
        "latitude": g["latitude"], "longitude": g["longitude"], "timezone": "auto", "forecast_days": 2,
        "daily": "sunrise,sunset,daylight_duration"}))
    d = w["daily"]
    out = [g["name"] + ":"]
    for i, day in enumerate(("Heute", "Morgen")):
        h = d["daylight_duration"][i] / 3600
        out.append("%s Sonne %s-%s (%dh%02d)" % (day, d["sunrise"][i][-5:], d["sunset"][i][-5:], int(h), int(h % 1 * 60)))
    out.append("Mond: " + moon_text(datetime.date.today()))
    return "\n".join(out)


def train(station, max_chars=PART_LEN * MAX_PARTS):
    """Departures from DBF (dbf.finalrewind.org, DB realtime data)."""
    url = "https://dbf.finalrewind.org/%s.json?" % urllib.parse.quote(station.strip()) + \
        urllib.parse.urlencode({"mode": "json", "limit": 20})
    try:
        dep = http_json(url, timeout=20).get("departures", [])
    except urllib.error.HTTPError as e:
        return "Bahnhof '%s' nicht gefunden." % station if e.code in (300, 404) else "Bahn: Fehler %d" % e.code
    if not dep:
        return "%s: keine Abfahrten (Bahnhof genau schreiben, z. B. HAMBURG HBF)." % station
    out = [station.strip() + ":"]
    for d in dep:
        when = d.get("scheduledDeparture") or d.get("scheduledArrival") or ""
        if not d.get("scheduledDeparture"):
            continue   # ends here
        late = d.get("delayDeparture") or 0
        tr = (d.get("train") or "?").split()
        if len(tr) == 2 and tr[1].startswith(tr[0]):
            tr = tr[1:]   # "S S1" -> "S1"
        txt = "%s %s %s Gl%s" % (when, "".join(tr), ascii_text(d.get("destination") or "?")[:16],
                                 d.get("platform") or "?")
        if d.get("isCancelled"):
            txt += " FAELLT AUS"
        elif late:
            txt += " +%d" % late
        out.append(txt)
    return shorten_lines("\n".join(out), max_chars)


def holidays():
    data = http_json("https://date.nager.at/api/v3/NextPublicHolidays/DE")
    out = ["Naechste Feiertage:"]
    for h in data[:8]:
        d = datetime.date.fromisoformat(h["date"])
        where = "" if h.get("global", True) else " (teilw.)"
        out.append("%s %s%s" % (d.strftime("%d.%m."), h.get("localName", h.get("name", "?")), where))
    return "\n".join(out)


def solar():
    import xml.etree.ElementTree as ET
    req = urllib.request.Request("https://www.hamqsl.com/solarxml.php", headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=15) as r:
        root = ET.fromstring(r.read())
    s = root.find("solardata")
    g = lambda k: (s.findtext(k) or "?").strip()
    out = ["SFI %s SN %s A %s K %s X %s" % (g("solarflux"), g("sunspots"), g("aindex"), g("kindex"), g("xray"))]
    bands = {}
    for b in s.iter("band"):
        bands.setdefault(b.get("name"), {})[b.get("time")] = (b.text or "?").strip()
    short = {"Good": "gut", "Fair": "mittel", "Poor": "schlecht"}
    for name, t in bands.items():
        out.append("%s Tag %s Nacht %s" % (name, short.get(t.get("day"), t.get("day")), short.get(t.get("night"), t.get("night"))))
    out.append("Geomag " + g("geomagfield"))
    return "\n".join(out)


def dx_cluster(max_chars=PART_LEN * MAX_PARTS):
    req = urllib.request.Request("https://www.hamqth.com/dxc_csv.php?limit=25", headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=15) as r:
        rows = r.read().decode("utf-8", "replace").splitlines()
    out = ["DX Cluster:"]
    for row in rows:
        f = row.split("^")
        if len(f) < 5:
            continue
        spotter, freq, dx, comment, when = f[0], f[1], f[2], f[3], f[4]
        hhmm = re.search(r"(\d{2}):?(\d{2})", when)
        out.append("%s %s %s%s" % (hhmm.group(1) + hhmm.group(2) if hhmm else "", freq.split(".")[0], dx,
                                   (" " + comment[:14]) if comment else ""))
    return shorten_lines("\n".join(out), max_chars)


def callsign(call, cfg):
    call = re.sub(r"[^A-Z0-9/]", "", call.upper())
    if not call:
        return "CALL rufzeichen"
    user, pw = cfg["hamqth"].get("user", ""), cfg["hamqth"].get("password", "")
    if user and pw:
        try:
            import xml.etree.ElementTree as ET
            def xml(url):
                req = urllib.request.Request(url, headers={"User-Agent": UA})
                with urllib.request.urlopen(req, timeout=15) as r:
                    return ET.fromstring(r.read())
            ns = "{https://www.hamqth.com}"
            sid = xml("https://www.hamqth.com/xml.php?" + urllib.parse.urlencode({"u": user, "p": pw})).find(".//%ssession_id" % ns).text
            s = xml("https://www.hamqth.com/xml.php?" + urllib.parse.urlencode({"id": sid, "callsign": call, "prg": "k5gate"})).find(".//%ssearch" % ns)
            if s is not None:
                g = lambda k: (s.findtext(ns + k) or "").strip()
                return "%s: %s\n%s %s\nLoc %s, ITU %s CQ %s" % (call, g("nick") or g("adr_name"), g("qth"), g("country"),
                                                              g("grid"), g("itu"), g("cq"))
        except Exception as e:
            log("  HamQTH: %r" % e)
    try:   # US callsigns, no login needed
        d = http_json("https://callook.info/%s/json" % call)
        if d.get("status") == "VALID":
            cls = d["current"].get("operClass") or ("Club" if d.get("type") == "CLUB" else "?")
            return "%s: %s\n%s\nKlasse %s, Loc %s" % (call, d["name"], d["address"]["line2"],
                                                     cls, d["location"]["gridsquare"])
    except Exception:
        pass
    return "%s: nicht gefunden. (Fuer alle Laender HamQTH-Login in k5gate.ini, [hamqth])" % call


def maidenhead(lat, lon):
    lon += 180
    lat += 90
    a = chr(65 + int(lon // 20)) + chr(65 + int(lat // 10))
    b = str(int(lon % 20 // 2)) + str(int(lat % 10))
    c = chr(97 + int(lon % 2 * 12)) + chr(97 + int(lat % 1 * 24))
    return a + b + c


def locator(place):
    geo = http_json("https://geocoding-api.open-meteo.com/v1/search?" +
                    urllib.parse.urlencode({"name": place, "count": 1, "language": "de"}))
    if not geo.get("results"):
        return "Ort '%s' nicht gefunden." % place
    g = geo["results"][0]
    return "%s: Locator %s\n%.4f N, %.4f E" % (g["name"], maidenhead(g["latitude"], g["longitude"]),
                                              g["latitude"], g["longitude"])


def calc(expr):
    import ast
    import operator
    expr = expr.replace(",", ".").replace("x", "*").replace(":", "/").replace("^", "**")
    ops = {ast.Add: operator.add, ast.Sub: operator.sub, ast.Mult: operator.mul, ast.Div: operator.truediv,
           ast.Pow: operator.pow, ast.Mod: operator.mod, ast.USub: operator.neg, ast.UAdd: operator.pos}

    def ev(n):
        if isinstance(n, ast.Expression):
            return ev(n.body)
        if isinstance(n, ast.Constant) and isinstance(n.value, (int, float)):
            return n.value
        if isinstance(n, ast.BinOp) and type(n.op) in ops:
            a, b = ev(n.left), ev(n.right)
            if isinstance(n.op, ast.Pow) and abs(b) > 100:
                raise ValueError("zu gross")
            return ops[type(n.op)](a, b)
        if isinstance(n, ast.UnaryOp) and type(n.op) in ops:
            return ops[type(n.op)](ev(n.operand))
        raise ValueError("nicht erlaubt")
    try:
        r = ev(ast.parse(expr, mode="eval"))
    except ZeroDivisionError:
        return "%s = Division durch 0" % expr
    except Exception:
        return "%s: kann ich nicht rechnen" % expr
    if isinstance(r, float) and r.is_integer() and abs(r) < 1e15:
        r = int(r)
    return "%s = %s" % (expr, ("%.10g" % r) if isinstance(r, float) else r)


def currency(arg):
    words = arg.upper().replace(",", ".").split()
    amount = 1.0
    if words and re.match(r"^\d+(\.\d+)?$", words[0]):
        amount = float(words.pop(0))
    src = words[0] if words else "USD"
    dst = words[1] if len(words) > 1 else ("EUR" if src != "EUR" else "USD")
    d = http_json("https://api.frankfurter.app/latest?" + urllib.parse.urlencode({"amount": amount, "from": src, "to": dst}))
    if dst not in d.get("rates", {}):
        return "Waehrung %s oder %s unbekannt." % (src, dst)
    return "%g %s = %.2f %s (EZB %s)" % (amount, src, d["rates"][dst], dst, d.get("date", ""))


def crypto(coin):
    coin = (coin or "BTC").strip().lower()
    known = {"btc": "bitcoin", "eth": "ethereum", "sol": "solana", "xrp": "ripple", "doge": "dogecoin",
             "ada": "cardano", "ltc": "litecoin", "dot": "polkadot", "bnb": "binancecoin"}
    cid = known.get(coin)
    if not cid:
        found = http_json("https://api.coingecko.com/api/v3/search?query=" + urllib.parse.quote(coin)).get("coins", [])
        if not found:
            return "Coin '%s' nicht gefunden." % coin
        cid = found[0]["id"]
    d = http_json("https://api.coingecko.com/api/v3/simple/price?" + urllib.parse.urlencode(
        {"ids": cid, "vs_currencies": "eur,usd", "include_24hr_change": "true"})).get(cid)
    if not d:
        return "Kein Kurs fuer %s." % coin
    return "%s: %s EUR / %s USD\n24h %+.1f%%" % (cid, "{:,.2f}".format(d["eur"]).replace(",", " "),
                                                "{:,.2f}".format(d["usd"]).replace(",", " "), d.get("eur_24h_change") or 0)


def now_text():
    days = ["Mo", "Di", "Mi", "Do", "Fr", "Sa", "So"]
    t = datetime.datetime.now().astimezone()
    off = t.utcoffset().total_seconds() / 3600
    return "%s %s, %s Uhr (UTC%+g)" % (days[t.weekday()], t.strftime("%d.%m.%Y"), t.strftime("%H:%M:%S"), off)


def parse_parts(text):
    """'#12 WIKI Funk' -> (12, 'WIKI Funk'). Without '#n': the default of 8 parts."""
    m = re.match(r"\s*#(\d{1,2})\s+(.*)", text, re.S)
    if not m:
        return MAX_PARTS, text
    return max(1, min(PARTS_LIMIT, int(m.group(1)))), m.group(2)


HELP = ("Info: WX ort | NEWS | WIKI x | TIME | SUN ort | BAHN bahnhof | FEIERTAG\n"
        "Netz: PING host | TRACE host | DNS host | WHOIS domain | WEB adresse | PORT host port | IP\n"
        "Funk: SOLAR | DXC | CALL rufz | LOC ort\n"
        "Tools: CALC 2*(3+4) | FX 100 USD EUR | CRYPTO btc\n"
        "Nachr.: TG text | MAIL name text")


# ---------------------------------------------------------------- radio (KISS over the cable)
class Radio:
    def __init__(self, port):
        import serial   # pip install pyserial
        self.serial_mod = serial
        self.ser = serial.Serial(port, 38400, timeout=0.1, write_timeout=2,
                                 rtscts=False, dsrdtr=False, xonxoff=False)
        self.lock = threading.Lock()
        self.write_errors = 0
        self.version = None
        self.last_mask = None
        self.burst = 4   # parts per transmission (k5gate.ini [gateway] burst)
        self.results = queue.Queue()
        self.on_sms = None
        self.on_data = None
        self.call = None
        threading.Thread(target=self._reader, daemon=True).start()

    def _send(self, command, payload):
        out = bytearray([FEND, command])
        for b in payload:
            if b == FEND:   out += bytes([FESC, TFEND])
            elif b == FESC: out += bytes([FESC, TFESC])
            else:           out.append(b)
        out.append(FEND)
        with self.lock:
            for attempt in range(3):
                try:
                    self.ser.write(out)
                    self.write_errors = 0
                    return True
                except self.serial_mod.SerialTimeoutException:
                    try:
                        self.ser.reset_output_buffer()
                    except Exception:
                        pass
                    time.sleep(0.2)
                except self.serial_mod.SerialException as e:
                    log("Fehler am COM-Port: %s" % e)
                    time.sleep(0.5)
            self.write_errors += 1
            if self.write_errors in (1, 10) or self.write_errors % 60 == 0:
                log("COM-Port nimmt keine Daten an (Write timeout). Pruefen: Kabel ganz im Funkgeraet "
                    "(beide Stecker bis zum Anschlag), anderer USB-Anschluss, Kabel-Treiber (CH340/PL2303), "
                    "kein anderes Programm (CHIRP, Web-Flasher im Browser) auf %s." % self.ser.port)
            return False

    def _reader(self):
        buf, esc = bytearray(), False
        while True:
            for b in self.ser.read(256):
                if b == FEND:
                    if len(buf) > 1:
                        self._frame(bytes(buf))
                    buf, esc = bytearray(), False
                elif esc:
                    buf.append(FEND if b == TFEND else FESC if b == TFESC else b)
                    esc = False
                elif b == FESC:
                    esc = True
                else:
                    buf.append(b)

    def _frame(self, f):
        cmd, p = f[0] & 0x0F, f[1:]
        if cmd == 0:
            if self.on_data:
                self.on_data(p)
        elif cmd == 6 and p:
            kind = chr(p[0])
            if kind == "M" and len(p) >= 15:
                frm = p[1:8].decode("ascii", "replace").strip()
                to = p[8:15].decode("ascii", "replace").strip()
                text = p[15:].decode("ascii", "replace")
                if self.on_sms:
                    threading.Thread(target=self.on_sms, args=(frm, to, text), daemon=True).start()
            elif kind == "D" and len(p) >= 2:
                # burst result: 'A' + 4 bytes = which parts the station has
                self.last_mask = int.from_bytes(p[2:6], "little") if len(p) >= 6 else None
                self.results.put(chr(p[1]))
            elif kind == "I":
                self.call = p[1:8].decode("ascii", "replace").strip()
                self.version = p[8:].decode("ascii", "replace")
                log("Funkgeraet: Rufzeichen %s, Firmware %s" % (self.call or "(nicht gesetzt)",
                                                                p[8:].decode("ascii", "replace")))

    def info(self):
        self._send(6, b"I")

    def pc_mode(self, on):
        """PC link mode: the radio only lets you change frequency and power, keeps no SMS.
        Must be repeated every 5 s, otherwise the radio goes back to normal after 15 s."""
        self._send(6, b"P" + bytes([1 if on else 0]))

    def keep_pc_mode(self):
        while True:
            try:
                self.pc_mode(True)
            except Exception as e:   # never let this thread die
                log("PC-Link-Modus: %s" % e)
            time.sleep(5)

    def check(self):
        """Ask the radio who it is; explain what is wrong when it does not answer."""
        for _ in range(3):
            self.info()
            for _ in range(20):
                if self.version:
                    break
                time.sleep(0.1)
            if self.version:
                break
        if not self.version:
            log("KEINE ANTWORT vom Funkgeraet. Pruefen:")
            log("  1. Am Gateway-Geraet Settings > Internet > PC Link = ON?")
            log("  2. Firmware 0.5 auf dem Gateway-Geraet geflasht?")
            log("  3. Richtiger COM-Port? (Geraete-Manager > Anschluesse)")
            log("  4. Kabel ganz drin, Geraet eingeschaltet?")
            log("Das Gateway laeuft trotzdem weiter und versucht es weiter.")
        elif self.version.strip() < "0.5":
            log("Funkgeraet hat Firmware %s - fuer den PC-Link-Modus bitte 0.5 flashen." % self.version)

    def send_data(self, frame):
        self._send(0, frame)

    def _wait_result(self, payload, tries=8):
        """Send an SMS / answer part, wait for the radio's result."""
        for _ in range(tries):
            while not self.results.empty():
                self.results.get_nowait()
            self._send(6, payload)
            try:
                r = self.results.get(timeout=40)
            except queue.Empty:
                return "F"
            if r != "B":       # B = radio still busy with another message
                return r
            time.sleep(2)
        return "B"

    @staticmethod
    def _pad(call):
        return call.upper().ljust(7)[:7].encode("ascii")

    def sms(self, to, text):
        return self._wait_result(b"S" + self._pad(to) + ascii_text(text)[:SMS_LEN].encode("ascii"))

    def answer(self, to, text, max_parts=MAX_PARTS):
        parts = split_parts(text, max_parts=max_parts)
        if self.burst > 1 and (self.version or "0").strip() >= "0.8":
            return self._answer_burst(to, parts)
        return self._answer_single(to, parts)

    def _answer_single(self, to, parts):
        """One part per transmission, each one acknowledged (firmware before 0.8)."""
        failed = 0
        for i, part in enumerate(parts):
            r = self._wait_result(b"N" + self._pad(to) + bytes([i, len(parts)]) +
                                  part.encode("ascii"))
            log("  Teil %d/%d an %s: %s" % (i + 1, len(parts), to, RESULT.get(r, r)))
            if r == "R":
                log("  %s hat die Anfrage abgebrochen - Rest wird nicht gesendet" % to)
                return r
            if r == "F":
                failed += 1
                if failed >= 2:   # station gone: stop, don't block the channel
                    return r
                continue          # one lost part: the radio shows [...] there
            if r != "A":
                return r
            failed = 0
        return "A"

    def _answer_burst(self, to, parts):
        """Several parts per transmission, one answer with the parts that arrived.
        Much faster over a repeater: one key-up and one repeater tail per burst."""
        n = len(parts)
        missing = list(range(n))
        tries = [0] * n
        silent = 0
        while missing:
            chunk = missing[:self.burst]
            payload = bytearray(b"W" + self._pad(to))
            for i in chunk:
                data = bytes([i, n]) + parts[i].encode("ascii")
                payload += bytes([len(data)]) + data
                tries[i] += 1
            r = self._wait_result(bytes(payload))
            label = "Teile %s/%d" % (",".join(str(i + 1) for i in chunk), n)
            if r == "R":
                log("  %s an %s: ABGELEHNT - %s hat abgebrochen, Rest wird nicht gesendet" % (label, to, to))
                return r
            if r == "A" and self.last_mask is not None:
                have = self.last_mask
                got = [i for i in chunk if have >> i & 1]
                log("  %s an %s: %d von %d angekommen" % (label, to, len(got), len(chunk)))
                missing = [i for i in missing if not have >> i & 1]
                silent = 0
            elif r == "F":
                log("  %s an %s: keine Antwort" % (label, to))
                silent += 1
                if silent >= 2:   # station gone: stop, don't block the channel / repeater
                    return r
            elif r != "A":
                log("  %s an %s: %s" % (label, to, RESULT.get(r, r)))
                return r
            gave_up = [i for i in missing if tries[i] >= 3]
            if gave_up:
                log("  Teil(e) %s nach 3 Versuchen aufgegeben" % ",".join(str(i + 1) for i in gave_up))
                missing = [i for i in missing if tries[i] < 3]
        return "A"


RESULT = {"A": "zugestellt", "S": "gesendet", "F": "keine Bestaetigung", "L": "TX hier gesperrt",
          "B": "Funkgeraet beschaeftigt", "R": "ABGELEHNT (Anfrage abgebrochen)"}


def log(text):
    print(time.strftime("%H:%M:%S"), text, flush=True)


# ---------------------------------------------------------------- gateway
class Gateway:
    def __init__(self, cfg, radio):
        self.cfg = cfg
        self.radio = radio
        self.jobs = queue.Queue()      # everything that transmits goes through one thread
        self.last_call = None           # who gets Telegram / mail answers
        self.last_parts = MAX_PARTS     # and in how many parts at most
        g = cfg["gateway"]
        self.allowed = {c.strip().upper() for c in g.get("allowed", "").split(",") if c.strip()}
        self.relay = g.get("relay", "ja").strip().lower() not in ("nein", "no", "0", "aus", "off")
        self.relay_report = g.get("relay_report", "fehler").strip().lower()
        if radio:
            radio.on_sms = self.on_sms
            threading.Thread(target=self._worker, daemon=True).start()

    # ---- what the radio sends
    def _worker(self):
        while True:
            kind, to, text, max_parts = self.jobs.get()
            try:
                if kind == "answer":
                    self.radio.answer(to, text, max_parts)
                elif kind == "relay":
                    self._relay(to, text)
                else:
                    r = self.radio.sms(to, text)
                    log("  SMS an %s: %s" % (to, RESULT.get(r, r)))
            except Exception as e:
                log("Fehler beim Senden: %s" % e)

    def reply(self, to, text, max_parts=MAX_PARTS):
        if self.radio:
            self.jobs.put(("answer", to, text, max_parts))
        else:
            for i, p in enumerate(split_parts(text, max_parts=max_parts)):
                print("  [%d] %s" % (i + 1, p))

    def to_radio(self, text):
        """Telegram / mail -> radio: short as SMS (lands in the inbox), long as an answer."""
        if not self.last_call:
            log("  Keine Station bekannt, die das bekommen soll (erst eine Anfrage per Funk senden).")
            return
        text = ascii_text(text)
        if len(text) <= SMS_LEN:
            self.jobs.put(("sms", self.last_call, text, 1))
        else:
            self.jobs.put(("answer", self.last_call, text, self.last_parts))

    def _relay(self, frm, text):
        """SMS relay: ">DL1ABC text" from DO5LC -> "<DO5LC text" to DL1ABC."""
        dest, body = text
        r = self.radio.sms(dest, ("<%s %s" % (frm, body))[:SMS_LEN])
        log("  Relais %s -> %s: %s" % (frm, dest, RESULT.get(r, r)))
        ok = r in ("A", "S")
        if self.relay_report == "nie" or (ok and self.relay_report != "alle"):
            return
        note = ("an %s zugestellt: " % dest if ok else "%s nicht erreicht: " % dest) + body
        time.sleep(1)
        self.radio.sms(frm, note[:SMS_LEN])

    def on_sms(self, frm, to, text):
        if self.radio and self.radio.call and to != self.radio.call:
            return   # heard, but not for the gateway
        m = re.match(r"^>([A-Za-z0-9/]{3,7}) (.*)$", text, re.S)
        if m and self.relay:   # relay: pass the SMS on
            dest = m.group(1).upper()
            log("Relais-SMS von %s an %s: %s" % (frm, dest, m.group(2)))
            if self.allowed and frm.upper() not in self.allowed:
                log("  %s darf das Gateway nicht benutzen (k5gate.ini, allowed)" % frm)
                return
            if not self.radio:
                print("  -> %s: <%s %s" % (dest, frm, m.group(2)))
                return
            if self.radio.call and dest == self.radio.call.upper():
                log("  an das Gateway selbst - wird als Anfrage behandelt")
                text = m.group(2)
            else:
                self.jobs.put(("relay", frm, (dest, m.group(2)), 1))
                return
        log("Anfrage von %s: %s" % (frm, text))
        if self.allowed and frm.upper() not in self.allowed:
            log("  %s darf das Gateway nicht benutzen (k5gate.ini, allowed)" % frm)
            return
        max_parts, text = parse_parts(text)
        self.last_call, self.last_parts = frm, max_parts
        self.reply(frm, self.handle(frm, text, max_parts), max_parts)

    # ---- commands
    def handle(self, frm, text, max_parts=MAX_PARTS):
        chars = PART_LEN * max_parts
        words = text.strip().split(None, 1)
        if not words:
            return HELP
        cmd, arg = words[0].upper(), (words[1].strip() if len(words) > 1 else "")
        try:
            if cmd in ("WX", "WETTER"):
                return weather(arg or self.cfg["gateway"].get("home", "Berlin"), chars)
            if cmd in ("NEWS", "NACHRICHTEN"):
                return news(chars)
            if cmd == "WIKI":
                return wiki(arg, chars) if arg else "WIKI begriff"
            if cmd in ("TIME", "ZEIT", "UHR"):
                return now_text()
            if cmd in ("TG", "TELEGRAM"):
                return self.telegram_send(frm, arg)
            if cmd in ("MAIL", "EMAIL"):
                return self.mail_send(frm, arg)
            if cmd in ("SUN", "SONNE", "MOND"):
                return sun(arg or self.cfg["gateway"].get("home", "Berlin"))
            if cmd in ("BAHN", "ZUG", "TRAIN"):
                return train(arg, chars) if arg else "BAHN bahnhof"
            if cmd in ("FEIERTAG", "FEIERTAGE", "HOLIDAY"):
                return holidays()
            if cmd == "PING":
                return ping(arg) if arg else "PING host"
            if cmd in ("TRACE", "TRACEROUTE", "TRACERT"):
                return traceroute(arg, chars) if arg else "TRACE host"
            if cmd in ("DNS", "NSLOOKUP"):
                return dns(arg) if arg else "DNS host"
            if cmd == "WHOIS":
                return whois(arg) if arg else "WHOIS domain"
            if cmd in ("WEB", "HTTP", "URL"):
                return web_check(arg) if arg else "WEB adresse"
            if cmd == "PORT":
                return port_check(arg)
            if cmd in ("IP", "MYIP"):
                return my_ip()
            if cmd in ("SOLAR", "BAND", "BANDS"):
                return solar()
            if cmd in ("DXC", "DX", "CLUSTER"):
                return dx_cluster(chars)
            if cmd in ("CALL", "QRZ"):
                return callsign(arg, self.cfg)
            if cmd in ("LOC", "LOCATOR", "QTH"):
                return locator(arg or self.cfg["gateway"].get("home", "Berlin"))
            if cmd in ("CALC", "RECHNE"):
                return calc(arg) if arg else "CALC 2*(3+4)"
            if cmd in ("FX", "KURS", "WAEHRUNG"):
                return currency(arg)
            if cmd in ("CRYPTO", "KRYPTO", "COIN"):
                return crypto(arg)
            if cmd in ("HELP", "HILFE", "?"):
                return HELP
            return "Unbekannt: %s. %s" % (cmd, HELP)
        except ValueError as e:
            return str(e)
        except Exception as e:
            log("  Fehler: %r" % e)
            return "Fehler beim Abruf: %s" % type(e).__name__

    # ---- Telegram
    def _tg(self, method, **params):
        token = self.cfg["telegram"].get("token", "")
        url = "https://api.telegram.org/bot%s/%s" % (token, method)
        data = urllib.parse.urlencode(params).encode()
        req = urllib.request.Request(url, data=data, headers={"User-Agent": UA})
        with urllib.request.urlopen(req, timeout=40) as r:
            return json.loads(r.read().decode())

    def telegram_send(self, frm, text):
        t = self.cfg["telegram"]
        if not t.get("token") or not t.get("chat_id"):
            return "Telegram ist am Gateway nicht eingerichtet."
        if not text:
            return "TG text"
        self._tg("sendMessage", chat_id=t["chat_id"], text="[%s] %s" % (frm, text))
        return "Telegram gesendet."

    def telegram_loop(self):
        t = self.cfg["telegram"]
        if not t.get("token") or not t.get("chat_id"):
            return
        log("Telegram: warte auf Nachrichten")
        offset = None
        while True:
            try:
                params = {"timeout": 30}
                if offset:
                    params["offset"] = offset
                res = self._tg("getUpdates", **params)
                for u in res.get("result", []):
                    offset = u["update_id"] + 1
                    m = u.get("message") or {}
                    if str(m.get("chat", {}).get("id")) != str(t["chat_id"]) or not m.get("text"):
                        continue
                    name = m.get("from", {}).get("first_name", "?")
                    log("Telegram von %s: %s" % (name, m["text"]))
                    self.to_radio("TG %s: %s" % (name, m["text"]))
            except Exception as e:
                log("Telegram: %s" % e)
                time.sleep(10)

    # ---- E-Mail
    def mail_send(self, frm, arg):
        m = self.cfg["mail"]
        if not m.get("smtp_host"):
            return "E-Mail ist am Gateway nicht eingerichtet."
        parts = arg.split(None, 1)
        if len(parts) < 2:
            return "MAIL name text"
        name, text = parts[0].lower(), parts[1]
        addr = self.cfg["names"].get(name)
        if not addr:
            return "Name '%s' fehlt im Adressbuch (k5gate.ini, [names])." % name
        msg = email.message.EmailMessage()
        msg["From"] = m.get("from") or m.get("user")
        msg["To"] = addr
        msg["Subject"] = "Funk-Nachricht von %s" % frm
        msg.set_content("%s\n\n-- gesendet per Funk von %s ueber das K5-Gateway" % (text, frm))
        with smtplib.SMTP(m["smtp_host"], int(m.get("smtp_port", 587)), timeout=30) as s:
            s.starttls()
            if m.get("user"):
                s.login(m["user"], m.get("password", ""))
            s.send_message(msg)
        return "Mail an %s gesendet." % name

    def mail_loop(self):
        m = self.cfg["mail"]
        if not m.get("imap_host"):
            return
        known = {v.strip().lower(): k for k, v in self.cfg["names"].items()}
        log("E-Mail: pruefe jede Minute auf Antworten")
        while True:
            try:
                with imaplib.IMAP4_SSL(m["imap_host"]) as box:
                    box.login(m["user"], m.get("password", ""))
                    box.select("INBOX")
                    _, ids = box.search(None, "UNSEEN")
                    for i in ids[0].split():
                        _, data = box.fetch(i, "(RFC822)")
                        msg = email.message_from_bytes(data[0][1])
                        sender = email.utils.parseaddr(msg.get("From", ""))[1].lower()
                        if sender not in known:
                            continue   # only people from the address book
                        body = ""
                        for part in msg.walk():
                            if part.get_content_type() == "text/plain":
                                body = part.get_payload(decode=True).decode(
                                    part.get_content_charset() or "utf-8", "replace")
                                break
                        # only the new text, not the quoted mail below
                        lines = []
                        for line in body.splitlines():
                            if line.startswith(">") or (line.startswith("Am ") and "schrieb" in line) \
                                    or (line.startswith("On ") and "wrote" in line):
                                break
                            lines.append(line)
                        text = " ".join(" ".join(lines).split())
                        log("Mail von %s: %s" % (known[sender], text))
                        self.to_radio("MAIL %s: %s" % (known[sender], text))
            except Exception as e:
                log("E-Mail: %s" % e)
            time.sleep(60)


# ---------------------------------------------------------------- KISS TCP server (PC modem)
def kiss_server(radio, port):
    clients, lock = [], threading.Lock()

    def to_clients(frame):
        out = bytearray([FEND, 0])
        for b in frame:
            if b == FEND:   out += bytes([FESC, TFEND])
            elif b == FESC: out += bytes([FESC, TFESC])
            else:           out.append(b)
        out.append(FEND)
        with lock:
            for c in list(clients):
                try:
                    c.sendall(out)
                except OSError:
                    clients.remove(c)

    def client(conn, addr):
        log("KISS: %s verbunden" % (addr[0],))
        buf, esc = bytearray(), False
        try:
            while True:
                data = conn.recv(1024)
                if not data:
                    break
                for b in data:
                    if b == FEND:
                        if len(buf) > 1 and (buf[0] & 0x0F) == 0:
                            radio.send_data(bytes(buf[1:]))
                        buf, esc = bytearray(), False
                    elif esc:
                        buf.append(FEND if b == TFEND else FESC if b == TFESC else b)
                        esc = False
                    elif b == FESC:
                        esc = True
                    else:
                        buf.append(b)
        except OSError:
            pass
        with lock:
            if conn in clients:
                clients.remove(conn)
        log("KISS: %s getrennt" % (addr[0],))

    radio.on_data = to_clients
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", port))
    srv.listen(4)
    log("KISS-TCP-Server auf 127.0.0.1:%d (PC-Modem)" % port)
    while True:
        conn, addr = srv.accept()
        with lock:
            clients.append(conn)
        threading.Thread(target=client, args=(conn, addr), daemon=True).start()


# ---------------------------------------------------------------- main
def load_config(path):
    if not os.path.exists(path):
        with open(path, "w", encoding="utf-8") as f:
            f.write(CONFIG_TEMPLATE)
        log("Neue Einstellungsdatei angelegt: %s" % path)
    cfg = configparser.ConfigParser()
    cfg.read_string(CONFIG_TEMPLATE)   # defaults for missing sections
    cfg.read(path, encoding="utf-8")
    return cfg


def main():
    ap = argparse.ArgumentParser(description="K5 Internet-Gateway")
    ap.add_argument("port", nargs="?", help="COM-Port des Programmierkabels, z. B. COM5")
    ap.add_argument("--config", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "k5gate.ini"))
    ap.add_argument("--test", metavar="BEFEHL", help='ohne Funkgeraet testen, z. B. --test "WX Berlin"')
    args = ap.parse_args()

    cfg = load_config(args.config)

    if args.test:
        gw = Gateway(cfg, None)
        max_parts, cmd = parse_parts(args.test)
        answer = gw.handle("TEST", cmd, max_parts)
        print("Antwort (%d Zeichen):" % len(ascii_text(answer)))
        gw.reply("TEST", answer, max_parts)
        return
    if not args.port:
        ap.error("COM-Port fehlt, z. B.: python k5gate.py COM5")

    radio = Radio(args.port)
    try:
        radio.burst = max(1, min(6, int(cfg["gateway"].get("burst", "4") or 4)))
    except ValueError:
        radio.burst = 4
    gw = Gateway(cfg, radio)
    radio.check()
    threading.Thread(target=radio.keep_pc_mode, daemon=True).start()
    if radio.version:
        log("Funkgeraet ist im PC-Link-Modus (nur Frequenz und Leistung einstellbar).")
    log("K5-Gateway %s laeuft auf %s. Beenden mit Strg+C." % (VERSION, args.port))

    threading.Thread(target=gw.telegram_loop, daemon=True).start()
    threading.Thread(target=gw.mail_loop, daemon=True).start()
    port = int(cfg["gateway"].get("kiss_port", "8001") or 0)
    if port:
        threading.Thread(target=kiss_server, args=(radio, port), daemon=True).start()
    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        pass
    finally:
        try:
            radio.pc_mode(False)   # radio back to normal at once
            time.sleep(0.3)
        except Exception:
            pass
        log("Ende. Funkgeraet wieder im normalen Modus.")


if __name__ == "__main__":
    main()
