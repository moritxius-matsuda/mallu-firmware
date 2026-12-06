#!/bin/bash
# mallu Gateway - Installation auf dem Raspberry Pi (3/4/5, Zero 2, Raspberry Pi OS / Debian)
#
#   sudo bash install-raspi.sh                 installieren / aktualisieren
#   sudo bash install-raspi.sh --password XYZ  mit Passwort fuer die Weboberflaeche
#   sudo bash install-raspi.sh --http 80       Weboberflaeche auf Port 80
#   sudo bash install-raspi.sh --ax25          zusaetzlich Linux-AX.25 (kissattach) einrichten
#   sudo bash install-raspi.sh --node DO5LC-7 --alias MALLU --locator JO62QM
#                                              Benutzereinstieg: linbpq-Node + Mailbox am Funkgeraet
#        --link DB0XYZ-7@44.225.1.2[:10093]    Node-Partner im HAMNET (AXUDP), mehrfach moeglich
#        --sysop-password XYZ                  Sysop-Passwort des Nodes (Telnet/Web, PASSWORD-Befehl)
#        --node-user NAME:PASSWORT[:CALL]      weiterer Telnet-Benutzer des Nodes, mehrfach moeglich
#        --no-mail                             Node ohne Mailbox starten
#   sudo bash install-raspi.sh --vpn hamnet.conf   HAMNET-VPN (WireGuard .conf oder OpenVPN .ovpn)
#   sudo bash install-raspi.sh --uninstall     alles wieder entfernen (Einstellungen bleiben)
#
# Danach: Funkgeraet mit mallu Firmware per Programmierkabel an den Pi,
# am Funkgeraet Settings > Internet > PC Link = ON, im Browser http://<pi>:8080
set -e

APP=/opt/mallu
CONF_DIR=/etc/mallu
CONF=$CONF_DIR/k5gate.ini
SVC=mallu-web
USER_NAME=mallu
HTTP_PORT=""
PASSWORD=""
AX25=0
UNINSTALL=0
NODE=""
ALIAS="MALLU"
LOCATOR=""
LINKS=()
VPN=""
GENPW=""
SYSOPPW=""
NODEUSERS=()
MAIL=1

while [ $# -gt 0 ]; do
    case "$1" in
        --password) PASSWORD="$2"; shift 2 ;;
        --http)     HTTP_PORT="$2"; shift 2 ;;
        --ax25)     AX25=1; shift ;;
        --node)     NODE="$2"; shift 2 ;;
        --alias)    ALIAS="$2"; shift 2 ;;
        --locator)  LOCATOR="$2"; shift 2 ;;
        --link)     LINKS+=("$2"); shift 2 ;;
        --sysop-password) SYSOPPW="$2"; shift 2 ;;
        --node-user) NODEUSERS+=("$2"); shift 2 ;;
        --no-mail)  MAIL=0; shift ;;
        --vpn)      VPN="$(readlink -f "$2")"; shift 2 ;;
        --uninstall) UNINSTALL=1; shift ;;
        -h|--help)  sed -n 2,18p "$0"; exit 0 ;;
        *) echo "Unbekannte Option: $1"; exit 1 ;;
    esac
done

say()  { printf '\033[1;32m==>\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m!!\033[0m  %s\n' "$*"; }

if [ "$(id -u)" -ne 0 ]; then
    echo "Bitte mit sudo starten:  sudo bash $0 $*"
    exit 1
fi

# ------------------------------------------------------------ uninstall
if [ $UNINSTALL -eq 1 ]; then
    say "Entferne mallu Gateway"
    systemctl disable --now $SVC 2>/dev/null || true
    systemctl disable --now mallu-ax25 2>/dev/null || true
    systemctl disable --now wg-quick@hamnet 2>/dev/null || true
    systemctl disable --now openvpn-client@hamnet 2>/dev/null || true
    if grep -q "mallu Gateway" /etc/bpq32.cfg 2>/dev/null; then
        systemctl disable --now linbpq 2>/dev/null || true
        say "linbpq angehalten (Paket und /etc/bpq32.cfg bleiben; entfernen: sudo apt remove linbpq)"
    fi
    rm -f /etc/systemd/system/$SVC.service /etc/systemd/system/mallu-ax25.service
    rm -f /etc/systemd/system/linbpq.service.d/mallu.conf
    rmdir /etc/systemd/system/linbpq.service.d 2>/dev/null || true
    rm -f /etc/udev/rules.d/99-mallu-k5.rules /etc/sudoers.d/mallu
    systemctl daemon-reload
    udevadm control --reload-rules || true
    rm -rf "$APP"
    say "Fertig. Einstellungen liegen noch in $CONF_DIR (bei Bedarf: sudo rm -rf $CONF_DIR)."
    [ -f /etc/wireguard/hamnet.conf ] && say "VPN-Datei bleibt: /etc/wireguard/hamnet.conf" || true
    [ -f /etc/openvpn/client/hamnet.conf ] && say "VPN-Datei bleibt: /etc/openvpn/client/hamnet.conf" || true
    exit 0
fi

# ------------------------------------------------------------ sources
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC=""
for d in "$HERE/../tools" "$HERE/tools" "$HERE"; do
    if [ -f "$d/k5web.py" ] && [ -f "$d/k5gate.py" ] && [ -f "$d/k5mem.py" ] && [ -f "$d/web/index.html" ]; then
        SRC="$(cd "$d" && pwd)"; break
    fi
done
if [ -z "$SRC" ]; then
    echo "k5web.py / k5gate.py / k5mem.py / web/index.html nicht gefunden."
    echo "Das Skript im Ordner raspi/ des mallu-Pakets starten (tools/ muss daneben liegen)."
    exit 1
fi

say "mallu Gateway installieren (Quelle: $SRC)"
if [ -r /proc/device-tree/model ]; then
    say "Geraet: $(tr -d '\0' < /proc/device-tree/model)"
fi

# ------------------------------------------------------------ packages
say "Pakete installieren (python3, pyserial)"
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq python3 python3-serial wget >/dev/null
if [ $AX25 -eq 1 ]; then
    say "Linux-AX.25 installieren (ax25-tools, ax25-apps)"
    apt-get install -y -qq ax25-tools ax25-apps >/dev/null
fi

# ------------------------------------------------------------ user
if ! id $USER_NAME >/dev/null 2>&1; then
    say "Benutzer $USER_NAME anlegen"
    useradd --system --no-create-home --home-dir $APP --shell /usr/sbin/nologin $USER_NAME
fi
usermod -a -G dialout $USER_NAME
# whoever ran sudo may also use the cable directly (k5gate.py, CHIRP ...)
if [ -n "$SUDO_USER" ] && [ "$SUDO_USER" != "root" ]; then
    usermod -a -G dialout "$SUDO_USER" || true
fi

# ------------------------------------------------------------ files
say "Programm nach $APP kopieren"
mkdir -p $APP/web $CONF_DIR
install -m 0644 "$SRC/k5gate.py" "$SRC/k5web.py" "$SRC/k5mem.py" $APP/
[ -f "$SRC/k5flash.py" ] && install -m 0644 "$SRC/k5flash.py" $APP/ || true
# firmware for "Flashen" in the web interface (the one from this package)
[ -f "$SRC/../firmware.packed.bin" ] && install -m 0644 "$SRC/../firmware.packed.bin" $APP/ || true
install -m 0644 "$SRC/web/index.html" $APP/web/
rm -rf $APP/__pycache__

if [ ! -f $CONF ]; then
    say "Einstellungen anlegen: $CONF"
    python3 $APP/k5web.py --config $CONF --write-config >/dev/null
else
    say "Einstellungen bleiben erhalten: $CONF"
    python3 $APP/k5web.py --config $CONF --write-config >/dev/null   # adds a missing [web] section
fi
set_ini() {   # set_ini key value  (inside [web])
    python3 - "$CONF" "$1" "$2" <<'EOF'
import re, sys
path, key, val = sys.argv[1:]
s = open(path, encoding="utf-8").read()
m = re.search(r"^\[web\][^\[]*", s, re.M)
part = m.group(0)
if re.search(r"^%s\s*=.*$" % key, part, re.M):
    new = re.sub(r"^%s\s*=.*$" % key, "%s = %s" % (key, val), part, count=1, flags=re.M)
else:
    new = part.rstrip("\n") + "\n%s = %s\n\n" % (key, val)
open(path, "w", encoding="utf-8").write(s.replace(part, new, 1))
EOF
}
[ -n "$PASSWORD" ] && set_ini password "$PASSWORD" && say "Passwort fuer die Weboberflaeche gesetzt" || true
[ -n "$HTTP_PORT" ] && set_ini http_port "$HTTP_PORT" || true
chown -R $USER_NAME:$USER_NAME $CONF_DIR
chmod 0750 $CONF_DIR
chmod 0640 $CONF

# ------------------------------------------------------------ udev: fixed name /dev/mallu-k5 for the cable
say "udev-Regel: Programmierkabel erscheint als /dev/mallu-k5"
cat > /etc/udev/rules.d/99-mallu-k5.rules <<'EOF'
# mallu Gateway: USB-Programmierkabel fuer den UV-K5 (CH340, PL2303, CP210x, FTDI)
SUBSYSTEM=="tty", ATTRS{idVendor}=="1a86", ATTRS{idProduct}=="7523", SYMLINK+="mallu-k5", GROUP="dialout", MODE="0660"
SUBSYSTEM=="tty", ATTRS{idVendor}=="1a86", ATTRS{idProduct}=="55d4", SYMLINK+="mallu-k5", GROUP="dialout", MODE="0660"
SUBSYSTEM=="tty", ATTRS{idVendor}=="067b", ATTRS{idProduct}=="2303", SYMLINK+="mallu-k5", GROUP="dialout", MODE="0660"
SUBSYSTEM=="tty", ATTRS{idVendor}=="067b", ATTRS{idProduct}=="23a3", SYMLINK+="mallu-k5", GROUP="dialout", MODE="0660"
SUBSYSTEM=="tty", ATTRS{idVendor}=="10c4", ATTRS{idProduct}=="ea60", SYMLINK+="mallu-k5", GROUP="dialout", MODE="0660"
SUBSYSTEM=="tty", ATTRS{idVendor}=="0403", ATTRS{idProduct}=="6001", SYMLINK+="mallu-k5", GROUP="dialout", MODE="0660"
EOF
udevadm control --reload-rules
udevadm trigger --subsystem-match=tty || true

# ------------------------------------------------------------ systemd
say "Dienst $SVC einrichten (startet automatisch beim Booten)"
cat > /etc/systemd/system/$SVC.service <<EOF
[Unit]
Description=mallu Gateway (UV-K5 Weboberflaeche, Internet-Gateway, Packet-Radio, KISS-TNC)
After=network-online.target
Wants=network-online.target

[Service]
User=$USER_NAME
Group=$USER_NAME
SupplementaryGroups=dialout
ExecStart=/usr/bin/python3 -u $APP/k5web.py --config $CONF
WorkingDirectory=$APP
RuntimeDirectory=mallu
RuntimeDirectoryMode=0755
AmbientCapabilities=CAP_NET_BIND_SERVICE
Restart=always
RestartSec=3
Environment=PYTHONDONTWRITEBYTECODE=1

[Install]
WantedBy=multi-user.target
EOF

if [ $AX25 -eq 1 ]; then
    say "Linux-AX.25: Port 'radio' an /run/mallu/kiss"
    CALL=$(python3 - "$CONF" <<'EOF'
import configparser, sys
c = configparser.ConfigParser(); c.read(sys.argv[1])
print((c.get("web", "mycall", fallback="") or "NOCALL").strip().upper())
EOF
)
    [ -z "$CALL" ] && CALL=NOCALL || true
    mkdir -p /etc/ax25
    if ! grep -q "^radio" /etc/ax25/axports 2>/dev/null; then
        echo "radio	$CALL	1200	255	2	mallu UV-K5" >> /etc/ax25/axports
    fi
    [ "$CALL" = "NOCALL" ] && warn "In /etc/ax25/axports bei 'radio' dein Rufzeichen eintragen (statt NOCALL)" || true
    cat > /etc/systemd/system/mallu-ax25.service <<EOF
[Unit]
Description=mallu Gateway: Linux-AX.25-Port radio (kissattach)
After=$SVC.service
Requires=$SVC.service

[Service]
Type=forking
ExecStartPre=/bin/sh -c 'for i in \$(seq 30); do [ -e /run/mallu/kiss ] && exit 0; sleep 1; done; exit 1'
ExecStart=/usr/sbin/kissattach /run/mallu/kiss radio
ExecStartPost=/bin/sh -c 'sleep 1; /usr/sbin/kissparms -p radio -t 300 -l 10 -s 12 -r 80 -f n || true'
Restart=on-failure
RestartSec=10

[Install]
WantedBy=multi-user.target
EOF
fi

# ------------------------------------------------------------ HAMNET VPN
if [ -n "$VPN" ]; then
    [ -f "$VPN" ] || { echo "VPN-Datei nicht gefunden: $VPN"; exit 1; }
    if grep -q "^\[Interface\]" "$VPN"; then
        say "HAMNET-VPN: WireGuard (Schnittstelle hamnet)"
        apt-get install -y -qq wireguard-tools >/dev/null
        install -m 0600 "$VPN" /etc/wireguard/hamnet.conf
        systemctl enable wg-quick@hamnet >/dev/null 2>&1
        systemctl restart wg-quick@hamnet || warn "VPN startet nicht - Fehler: journalctl -u wg-quick@hamnet"
    else
        say "HAMNET-VPN: OpenVPN"
        apt-get install -y -qq openvpn >/dev/null
        mkdir -p /etc/openvpn/client
        install -m 0600 "$VPN" /etc/openvpn/client/hamnet.conf
        systemctl enable openvpn-client@hamnet >/dev/null 2>&1
        systemctl restart openvpn-client@hamnet || warn "VPN startet nicht - Fehler: journalctl -u openvpn-client@hamnet"
    fi
fi

# ------------------------------------------------------------ user access: linbpq node
ini_get() {   # ini_get section key default
    python3 - "$CONF" "$1" "$2" "$3" <<'PYEOF'
import configparser, sys
c = configparser.ConfigParser(); c.read(sys.argv[1])
print(c.get(sys.argv[2], sys.argv[3], fallback=sys.argv[4]).strip() or sys.argv[4])
PYEOF
}
if [ -n "$NODE" ]; then
    NODE=$(echo "$NODE" | tr a-z A-Z)
    ALIAS=$(echo "$ALIAS" | tr a-z A-Z | cut -c1-6)
    if ! echo "$NODE" | grep -Eq '^[A-Z0-9]{3,6}(-([0-9]|1[0-5]))?$'; then
        echo "--node: Rufzeichen mit SSID, z. B. DO5LC-7"; exit 1
    fi
    BASECALL=${NODE%%-*}
    if ! dpkg -s linbpq >/dev/null 2>&1; then
        say "linbpq (BPQ-Node) aus dem Hibbian-Paketarchiv installieren"
        . /etc/os-release
        case "$VERSION_CODENAME" in
            trixie)   KR="hibbian-archive-keyring_20240924~packetrepo~TRIXIE+3_all.deb" ;;
            bookworm) KR="hibbian-archive-keyring_20240924~packetrepo12+3_all.deb" ;;
            bullseye) KR="hibbian-archive-keyring_20240924~packetrepo11+3_all.deb" ;;
            *) echo "linbpq-Paket gibt es nur fuer Debian/Raspberry Pi OS bullseye, bookworm, trixie (hier: $VERSION_CODENAME)"; exit 1 ;;
        esac
        TMPD=$(mktemp -d)
        wget -q -O "$TMPD/keyring.deb" "http://repo.hibbian.org/packetrepo/pool/main/h/hibbian-archive-keyring/$KR"
        apt-get install -y -qq "$TMPD/keyring.deb" >/dev/null
        rm -rf "$TMPD"
        apt-get update -qq
        apt-get install -y -qq linbpq >/dev/null
    fi
    if [ -f /etc/bpq32.cfg ] && ! grep -q "mallu Gateway" /etc/bpq32.cfg; then
        cp /etc/bpq32.cfg /etc/bpq32.cfg.vor-mallu
        warn "Vorhandene /etc/bpq32.cfg gesichert als /etc/bpq32.cfg.vor-mallu"
    fi
    for U in "${NODEUSERS[@]}"; do
        echo "$U" | grep -Eq '^[A-Za-z0-9_.-]+:[^,:[:space:]]+(:[A-Za-z0-9]{3,6}(-[0-9]{1,2})?)?$' \
            || { echo "--node-user: NAME:PASSWORT[:CALL], z. B. dl1abc:geheim:DL1ABC"; exit 1; }
    done
    case "$SYSOPPW" in *,*|*" "*) echo "--sysop-password: ohne Komma und Leerzeichen"; exit 1 ;; esac
    # keep the sysop password and extra users of an earlier mallu install
    OLDUSERS=()
    if grep -q "mallu Gateway" /etc/bpq32.cfg 2>/dev/null; then
        [ -z "$SYSOPPW" ] && SYSOPPW=$(sed -n 's/^ *USER=sysop,\([^,]*\),.*/\1/p' /etc/bpq32.cfg | head -1) || true
        while IFS= read -r l; do OLDUSERS+=("$l"); done < <(sed -n 's/^ *\(USER=.*\)/\1/p' /etc/bpq32.cfg | grep -v '^USER=sysop,')
    fi
    [ -z "$SYSOPPW" ] && SYSOPPW="$PASSWORD" || true
    [ -z "$SYSOPPW" ] && SYSOPPW=$(ini_get web password "") || true
    case "$SYSOPPW" in *,*|*" "*) SYSOPPW="" ;; esac
    if [ -z "$SYSOPPW" ]; then
        SYSOPPW=$(head -c 24 /dev/urandom | base64 | tr -dc A-Za-z0-9 | cut -c1-10)
        GENPW=1
    fi
    KISSPORT=$(ini_get gateway kiss_port 8001)
    say "linbpq-Node $NODE ($ALIAS) einrichten: /etc/bpq32.cfg"
    {
        echo "; mallu Gateway - linbpq-Node, angelegt von install-raspi.sh am $(date +%F)"
        echo "; Funk: mallu-Funkgeraet ueber k5web (KISS-TCP 127.0.0.1:$KISSPORT)"
        echo "SIMPLE"
        echo "NODECALL=$NODE"
        echo "NODEALIAS=$ALIAS"
        [ -n "$LOCATOR" ] && echo "LOCATOR=$LOCATOR" || true
        echo "BBS=1"
        echo "NODE=1"
        echo "PASSWORD=$SYSOPPW"
        echo "IDMSG:"
        echo "$NODE mallu Gateway (UV-K5) - Benutzereinstieg und HAMNET"
        echo "***"
        echo "CTEXT:"
        echo "Willkommen am $ALIAS ($NODE)! ? = Befehle, BBS = Mailbox, N = Nachbarknoten"
        echo "***"
        echo ""
        echo "PORT"
        echo " ID=Funk 1200 Bd (mallu UV-K5)"
        echo " TYPE=ASYNC"
        echo " PROTOCOL=KISS"
        echo " IPADDR=127.0.0.1"
        echo " TCPPORT=$KISSPORT"
        echo " CHANNEL=A"
        echo " QUALITY=192"
        echo " MAXFRAME=3"
        echo " FRACK=8000"
        echo " RESPTIME=1000"
        echo " RETRIES=8"
        echo " PACLEN=120"
        echo " TXDELAY=300"
        echo " SLOTTIME=100"
        echo " PERSIST=64"
        echo "ENDPORT"
        echo ""
        echo "PORT"
        echo " ID=HAMNET AXUDP"
        echo " DRIVER=BPQAXIP"
        echo " QUALITY=200"
        echo " MAXFRAME=4"
        echo " FRACK=7000"
        echo " RESPTIME=1000"
        echo " RETRIES=10"
        echo " PACLEN=236"
        echo " CONFIG"
        echo " UDP 10093"
        echo " MHEARD"
        echo " BROADCAST NODES"
        for L in "${LINKS[@]}"; do
            LCALL=$(echo "${L%%@*}" | tr a-z A-Z); LADDR=${L#*@}; LPORT=10093
            case "$LADDR" in *:*) LPORT=${LADDR##*:}; LADDR=${LADDR%:*} ;; esac
            echo " MAP $LCALL $LADDR UDP $LPORT B"
        done
        echo "ENDPORT"
        echo ""
        echo "PORT"
        echo " ID=Telnet und Web"
        echo " DRIVER=Telnet"
        echo " CONFIG"
        echo " LOGGING=1"
        echo " DisconnectOnClose=1"
        echo " TCPPORT=8010"
        echo " FBBPORT=8011"
        echo " HTTPPORT=8008"
        echo " LOGINPROMPT=user:"
        echo " PASSWORDPROMPT=password:"
        echo " MAXSESSIONS=10"
        echo " USER=sysop,$SYSOPPW,$BASECALL,,SYSOP"
        declare -A SEEN=()
        for U in "${NODEUSERS[@]}"; do
            UN=${U%%:*}; R=${U#*:}; UP=${R%%:*}; UC=$BASECALL
            [ "$R" != "$UP" ] && UC=$(echo "${R#*:}" | tr a-z A-Z) || true
            SEEN[$UN]=1
            echo " USER=$UN,$UP,$UC,,"
        done
        for l in "${OLDUSERS[@]}"; do
            UN=${l#USER=}; UN=${UN%%,*}
            [ -z "${SEEN[$UN]}" ] && echo " $l" || true
        done
        echo "ENDPORT"
        echo ""
        echo "APPLICATION 1,BBS,,$BASECALL-1,${ALIAS:0:3}BBS,255"
    } > /etc/bpq32.cfg
    chown root:linbpq /etc/bpq32.cfg 2>/dev/null || true
    chmod 0640 /etc/bpq32.cfg
    # the web interface may change call and alias of the node (only that, via this helper)
    cat > $APP/node-set <<'NSEOF'
#!/bin/bash
# mallu: Rufzeichen und Alias des linbpq-Nodes aendern (von der Weboberflaeche per sudo)
CFG=/etc/bpq32.cfg
NEW="$1"; NALIAS="$2"
echo "$NEW" | grep -Eq '^[A-Z0-9]{3,6}(-([0-9]|1[0-5]))?$' || { echo "Rufzeichen ungueltig: $NEW" >&2; exit 2; }
echo "$NALIAS" | grep -Eq '^[A-Z0-9]{1,6}$' || { echo "Alias ungueltig: $NALIAS" >&2; exit 2; }
grep -q "mallu Gateway" $CFG 2>/dev/null || { echo "$CFG wurde nicht von mallu angelegt - bitte von Hand aendern" >&2; exit 3; }
OLD=$(sed -n 's/^NODECALL=//p' $CFG | head -1)
OALIAS=$(sed -n 's/^NODEALIAS=//p' $CFG | head -1)
NB=${NEW%%-*}
cp -p $CFG $CFG.bak
sed -i -e "s/^NODECALL=.*/NODECALL=$NEW/" -e "s/^NODEALIAS=.*/NODEALIAS=$NALIAS/" \
    -e "/^IDMSG:/,/^\*\*\*/{/^IDMSG:/!s/$OLD/$NEW/g}" \
    -e "/^CTEXT:/,/^\*\*\*/{/^CTEXT:/!{s/$OLD/$NEW/g;s/$OALIAS/$NALIAS/g}}" \
    -e "s/^\(APPLICATION 1,BBS,,\)[^,]*,[^,]*,/\1$NB-1,${NALIAS:0:3}BBS,/" \
    -e "s/^\( *USER=sysop,[^,]*,\)[^,]*,/\1$NB,/" $CFG
systemctl restart linbpq || { echo "linbpq startet nicht - alte Datei: $CFG.bak" >&2; exit 4; }
echo "Node: $NEW ($NALIAS)"
NSEOF
    chown root:root $APP/node-set
    chmod 0755 $APP/node-set
    echo "$USER_NAME ALL=(root) NOPASSWD: $APP/node-set" > /etc/sudoers.d/mallu
    chmod 0440 /etc/sudoers.d/mallu
    visudo -cf /etc/sudoers.d/mallu >/dev/null || { rm -f /etc/sudoers.d/mallu; warn "sudoers-Regel fehlerhaft - Node im Web nicht aenderbar"; }
    # mailbox: linbpq only starts the BBS with the parameter "mail" (drop-in keeps the package's ExecStart)
    DROPIN=/etc/systemd/system/linbpq.service.d/mallu.conf
    rm -f $DROPIN
    systemctl daemon-reload
    if [ $MAIL -eq 1 ]; then
        EXEC=$(systemctl cat linbpq 2>/dev/null | sed -n 's/^ExecStart=\(..*\)$/\1/p' | tail -1)
        if [ -z "$EXEC" ]; then
            warn "ExecStart von linbpq nicht gefunden - Mailbox von Hand einschalten (Parameter mail)"
        elif echo " $EXEC " | grep -q " mail "; then
            say "linbpq startet die Mailbox bereits (mail)"
        else
            say "linbpq mit Mailbox starten (Parameter mail)"
            mkdir -p "$(dirname $DROPIN)"
            printf '# mallu Gateway: linbpq mit Mailbox (BBS)\n[Service]\nExecStart=\nExecStart=%s mail\n' "$EXEC" > $DROPIN
            systemctl daemon-reload
        fi
    fi
    systemctl enable linbpq >/dev/null 2>&1 || true
    if ! systemctl restart linbpq || { sleep 3; ! systemctl is-active --quiet linbpq; }; then
        if [ -f $DROPIN ]; then
            warn "linbpq startet mit 'mail' nicht - versuche es ohne Mailbox"
            rm -f $DROPIN; systemctl daemon-reload
            systemctl restart linbpq || true
        fi
        systemctl is-active --quiet linbpq || warn "linbpq startet nicht - Fehler: journalctl -u linbpq -n 50"
    fi
    [ ${#LINKS[@]} -eq 0 ] && warn "Noch keine HAMNET-Partner (--link CALL@IP). Spaeter in /etc/bpq32.cfg bei MAP eintragen." || true
fi

systemctl daemon-reload
systemctl enable $SVC >/dev/null 2>&1
systemctl restart $SVC
if [ $AX25 -eq 1 ]; then
    systemctl enable mallu-ax25 >/dev/null 2>&1
    systemctl restart mallu-ax25 || warn "kissattach startet noch nicht - laeuft, sobald der Dienst bereit ist"
fi

sleep 2
PORT=$(python3 - "$CONF" <<'EOF'
import configparser, sys
c = configparser.ConfigParser(); c.read(sys.argv[1])
print(c.get("web", "http_port", fallback="8080").strip() or "8080")
EOF
)
IP=$(hostname -I 2>/dev/null | awk '{print $1}')
echo
if systemctl is-active --quiet $SVC; then
    say "Fertig! Der Dienst laeuft."
else
    warn "Der Dienst laeuft nicht - Fehler ansehen mit: journalctl -u $SVC -n 50"
fi
cat <<EOF

  Weboberflaeche:   http://${IP:-<pi-adresse>}:$PORT/     (oder http://$(hostname).local:$PORT/)
  Einstellungen:    $CONF   (auch im Browser unter "Einstellungen")
  KISS-TCP (TNC):   ${IP:-<pi-adresse>}:8001
  KISS seriell:     /run/mallu/kiss
  Protokoll:        journalctl -u $SVC -f
  Neustart:         sudo systemctl restart $SVC
  Entfernen:        sudo bash $0 --uninstall

EOF
if [ -n "$NODE" ]; then
    echo "  Packet-Node:      $NODE ($ALIAS) - per Funk connecten: C $NODE"
    echo "  Node verwalten:   http://${IP:-<pi-adresse>}:8008/   Telnet ${IP:-<pi-adresse>}:8010   Benutzer: sysop"
    [ -n "$GENPW" ] && echo "  Node-Passwort:    $SYSOPPW   (steht in /etc/bpq32.cfg)" || true
    if [ -f /etc/systemd/system/linbpq.service.d/mallu.conf ]; then
        echo "  Mailbox:          per Funk C $NODE, dann BBS   (Einrichtung: http://${IP:-<pi-adresse>}:8008/ > Mail Mgmt)"
    fi
fi
if [ -n "$VPN" ]; then
    echo "  HAMNET-VPN:       $(ip -br addr show hamnet 2>/dev/null || ip -br addr show tun0 2>/dev/null || echo 'noch nicht verbunden')"
fi
cat <<EOF

  Am Funkgeraet:    Settings > SMS > My Call = dein Rufzeichen
                    Settings > Internet > PC Link = ON
                    Packet-Radio: Settings > Internet > TNC Mode = AX25
EOF
if [ -z "$(python3 - "$CONF" <<'EOF'
import configparser, sys
c = configparser.ConfigParser(); c.read(sys.argv[1])
print(c.get("web", "password", fallback="").strip())
EOF
)" ]; then
    echo
    warn "Kein Passwort gesetzt. Jeder im Netz kann senden! Setzen mit:"
    echo "      sudo bash $0 --password MEINPASSWORT"
fi
