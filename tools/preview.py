"""Draws the screens of the firmware as PNG (preview without a radio).

Same fonts (read from font.c) and same pixel positions as gfx.c, mainscreen.c, menu.c.
Usage:  python tools/preview.py      -> vorschau_main.png, vorschau_settings.png
If you change the layout in C, change it here too.
"""
import re, os
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
src = open(os.path.join(ROOT, 'font.c'), encoding='utf-8').read()

def table(name):
    i = src.index(name); j = src.index('};', i)
    body = re.sub(r'//[^\n]*', '', src[i:j])
    body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
    body = body[body.index('{') + 1:]
    return [[int(x, 16) for x in re.findall(r'0x[0-9A-Fa-f]+', row)] for row in re.findall(r'\{([^{}]*)\}', body)]

SMALL, BIG, TINY = table('gFontSmall['), table('gFontBig['), table('gFont3x5[')
W, H = 128, 64
px = [[False] * W for _ in range(H)]

def pixel(x, y, on=True):
    if 0 <= x < W and 0 <= y < H: px[y][x] = on
def fill(x, y, w, h, on=True):
    for j in range(y, y + h):
        for i in range(x, x + w): pixel(i, j, on)
def invert(x, y, w, h):
    for j in range(y, y + h):
        for i in range(x, x + w):
            if 0 <= i < W and 0 <= j < H: px[j][i] = not px[j][i]
def column(x, y, bits, n):
    for j in range(n):
        if bits >> j & 1: pixel(x, y + j)
def tiny(x, y, s):
    for c in s:
        if ' ' <= c <= '\x7f':
            for i in range(3): column(x + i, y, TINY[ord(c) - 32][i], 6)
        x += 4
    return x
def small(x, y, s):
    for c in s:
        if ' ' < c <= '~':
            for i in range(6): column(x + i, y, SMALL[ord(c) - 33][i], 8)
        x += 7
    return x
def big(x, y, s):
    for c in s:
        if ' ' < c <= '~':
            g = BIG[(ord(c) - 32 if c >= 'a' else ord(c)) - 33]
            for i in range(7):
                column(x + i, y, g[i], 8); column(x + i, y + 8, g[i + 7], 8)
        x += 8
    return x
tw = lambda s: len(s) * 4 - 1 if s else 0
sw = lambda s: len(s) * 7 - 1 if s else 0
bw = lambda s: len(s) * 8 - 1 if s else 0
def frame(x, y, w, h):
    fill(x, y, w, 1); fill(x, y + h - 1, w, 1); fill(x, y, 1, h); fill(x + w - 1, y, 1, h)
def art(x, y, rows):
    for j, r in enumerate(rows):
        for i, c in enumerate(r):
            if c == '#': pixel(x + i, y + j)
def header(title, left=None, right=None):
    small((W - sw(title)) // 2, 0, title)
    if left: tiny(1, 1, left)
    if right: tiny(W - tw(right) - 1, 1, right)
    fill(0, 9, W, 2)
def footer(hint):
    fill(0, 56, W, 1); tiny((W - tw(hint)) // 2, 58, hint)
def clear():
    for row in px: row[:] = [False] * W

def save(name, scale=5):
    img = Image.new('RGB', (W * scale + 40, H * scale + 40), (40, 40, 40))
    bg, fg = (183, 201, 160), (20, 28, 22)
    for y in range(H):
        for x in range(W):
            c = fg if px[y][x] else bg
            for j in range(scale):
                for i in range(scale):
                    img.putpixel((20 + x * scale + i, 20 + y * scale + j), c)
    img.save(os.path.join(ROOT, name))
    print('saved', name)

# ---------------------------------------------------------------- main screen (mainscreen.c)
HALF_W = 62
def fmt_freq(f): return f'{f // 100000}.{(f // 100) % 1000:03d}' if f % 100 == 0 else f'{f // 100000}.{f % 100000:05d}'
def fmt_off(o):
    s = f'{o // 100000}.{(o // 100) % 1000:03d}'
    while s.endswith('0') and not s.endswith('.0'): s = s[:-1]
    return s
def centered(x, w, y, s, isbig):
    if isbig and bw(s) <= w: big(x + (w - bw(s)) // 2, y, s)
    elif sw(s) <= w: small(x + (w - sw(s)) // 2, y + 3, s)
    else: tiny(x + (w - tw(s)) // 2, y + 4, s)

def draw_vfo(idx, v, active, view):
    x0 = W - HALF_W if idx else 0
    tiny(x0 + 2, 1, 'B' if idx else 'A')
    if active: invert(x0, 0, 7, 7)
    tiny(x0 + 10, 1, f"CH{v['channel'] + 1:03d}" if v['isChannel'] else 'VFO')
    if active and (view['txOn'] or view['rxOpen']):
        tiny(x0 + HALF_W - 9, 1, 'TX' if view['txOn'] else 'RX'); invert(x0 + HALF_W - 11, 0, 11, 7)
    freq = fmt_freq(v['freq'])
    show_name = bool(v['name'])
    centered(x0, HALF_W, 9, v['name'] if show_name else freq, active)
    t = freq + ' ' if show_name else ''
    if v['dir']: t += ('+' if v['dir'] == 1 else '-') + fmt_off(v['offset'])
    elif not show_name: t += 'SIMPLEX'
    tiny(x0 + 2, 24, t)
    bwt = '12.5K' if v['bw'] else '25K'
    tiny(x0 + 2, 31, f"TX {['LOW', 'MID', 'HIGH'][v['power']]} {bwt}")

def draw_boot(call, version):
    """MAIN_DrawBoot() in mainscreen.c"""
    clear(); frame(0, 0, W, H)
    big((W - bw(call)) // 2, 18, call)
    t = f'MALLU FIRMWARE {version}'; tiny((W - tw(t)) // 2, 41, t)
    t = 'DF5LC  OK8LC'; tiny((W - tw(t)) // 2, 51, t)

def draw_save(ch, used=None, name=None):
    """DrawSave() in mainscreen.c: right half while saving the VFO into a channel"""
    x0 = W - HALF_W
    fill(x0, 0, HALF_W, 38, False)
    tiny(x0 + 2, 1, 'NAME' if name is not None else 'SAVE TO'); invert(x0, 0, HALF_W, 7)
    t = f'CH{ch + 1:03d}'
    if name is not None:
        centered(x0, HALF_W, 9, name + '_', True); tiny(x0 + 2, 24, t)
    else:
        centered(x0, HALF_W, 9, t, True)
        tiny(x0 + 2, 24, used if used else 'FREE')
        if used: tiny(x0 + 2, 31, 'OVERWRITE')
    fill(0, 57, W, 7, False)
    tiny(1, 58, 'M = SAVE   EXIT = NO NAME' if name is not None else 'UP/DN = CH  M = OK  EXIT = NO')

def draw_main(a, b, view):
    clear()
    draw_vfo(0, a, True, view); draw_vfo(1, b, False, view)
    fill(63, 0, 2, 38); fill(0, 38, W, 2)
    level = (view['rssi'] + 147) // 6
    for i in range(9):
        x = 2 + i * 10
        tiny(x + 3, 41, str(i + 1))
        fill(x, 47, 8, 3) if level >= i + 1 else fill(x, 49, 8, 1)
    for i, lab in enumerate(['+20', '+40']):
        x = 93 + i * 18
        tiny(x + 1, 41, lab)
        fill(x, 47, 14, 3) if view['rssi'] >= -73 + i * 20 else fill(x, 49, 14, 1)
    r = view['rssi']; s = (r + 147) // 6
    tiny(1, 52, f'{r} dBm  S9+{r + 93}' if s > 9 else f'{r} dBm  S{s}' if s >= 1 else f'{r} dBm')
    bt = f"{view['battery'] // 100}.{view['battery'] % 100:02d}V"
    batx = W - tw(bt) - 1
    tiny(batx, 52, bt)
    x = batx - 3
    if view.get('locked'):
        x -= 5; frame(x, 54, 5, 4); pixel(x + 1, 53); fill(x + 1, 52, 3, 1); pixel(x + 3, 53); x -= 3
    if view.get('unread'):
        t = str(view['unread']); x -= tw(t); tiny(x, 52, t); x -= 2
        x -= 7; frame(x, 52, 7, 5)
        for dx, dy in [(1, 1), (2, 2), (3, 3), (4, 2), (5, 1)]: pixel(x + dx, 52 + dy)
    t = f"SQ {view['squelch']}"
    if a['dir']: t += '  TX ' + fmt_freq(a['freq'] + (a['offset'] if a['dir'] == 1 else -a['offset']))
    if a['ctcss']: t += f"  T {a['ctcss'] // 10}.{a['ctcss'] % 10}"
    tiny(1, 58, t)

def draw_quad(vfos, cur, rx):
    """DrawQuad() in mainscreen.c: quad scan, all four VFOs, arrow = the one listening now"""
    fill(0, 0, W, 38, False)
    for i, v in enumerate(vfos):
        y = 1 + i * 9
        x = small(9, y, 'ABCD'[i] + ' ' + fmt_freq(v['freq']))
        tiny(x + 3, y + 2, v['name'])
        if i == cur:
            small(1, y, '>')
            if rx: invert(8, y - 1, 8, 9)
    fill(0, 57, W, 7, False)
    tiny(1, 58, 'QUAD A-D  UP/DN = STAY  * = STOP')

# ---------------------------------------------------------------- settings (menu.c)
def draw_settings(column, group, item, groups, values):
    clear()
    small((W - sw('SETTINGS')) // 2, 0, 'SETTINGS')
    tiny(W - 20, 1, 'VFO A')
    fill(0, 9, W, 2)
    fill(33, 11, 2, H - 11); fill(84, 11, 2, H - 11)
    cols = [(0, 33), (35, 49), (86, 42)]
    for n, (title, (x, w)) in enumerate(zip(['Groups', 'Setting', 'Config'], cols)):
        t = f'>{title}<' if column == n else title
        tiny(x + (w - tw(t)) // 2, 13, t)
    def cell(c, row, text, sel):
        x, w = cols[c]; y = 22 + row * 7
        tiny(x + (2 if x else 1), y, text)
        if sel: invert(x, y - 1, w, 7)
    fg = group - 5 if group >= 6 else 0
    for i, (g, _) in enumerate(groups[fg:fg + 6]): cell(0, i, g, i + fg == group)
    names = groups[group][1]
    first = item - 5 if item >= 6 else 0
    if first: tiny(36, 13, '^')
    if len(names) > first + 6: tiny(35 + 49 - 4, 13, 'v')
    for i in range(first, min(len(names), first + 6)):
        cell(1, i - first, names[i], column >= 1 and i == item)
        cell(2, i - first, values[i], column == 2 and i == item)


# ---------------------------------------------------------------- launcher (launcher.c)
def icons():
    src = open(os.path.join(ROOT, 'launcher.c'), encoding='utf-8').read()
    out = []
    for name in ['ICON_SMS[', 'ICON_SETTINGS[', 'ICON_NET[']:
        i = src.index(name); j = src.index('};', i)
        out.append([''.join('#' if int(v, 16) >> b & 1 else '.' for b in range(20))
                    for v in re.findall(r'0x([0-9A-F]+)', src[i:j])])
    return out
def draw_launcher(sel, unread):
    clear()
    names = ['SMS', 'SETTINGS', 'INTERNET']
    first = 0
    header('MENU', '<' if first > 0 else None, None)
    ics = icons()
    for k in range(3):
        i = first + k; x = 2 + k * 42
        frame(x, 14, 40, 40); art(x + 10, 20, ics[i])
        tiny(x + (40 - tw(names[i])) // 2, 40, names[i]); tiny(x + 2, 16, str(i + 1))
        if i == 0 and unread:
            t = str(unread); tiny(x + 37 - tw(t), 16, t); invert(x + 36 - tw(t), 15, tw(t) + 2, 7)
        if i == sel: invert(x + 1, 15, 38, 38)
    t = 'UP/DOWN  MENU = OPEN'; tiny(64 - tw(t) // 2, 58, t)

# ---------------------------------------------------------------- SMS (smsui.c)
def draw_sms_menu(sel, unread, inbox, sent, call):
    clear(); header('SMS')
    for i, it in enumerate(['Write SMS', 'Inbox', 'Sent', 'Delete All']):
        y = 13 + i * 11; small(4, y, it)
        r = (f'{unread} NEW' if unread else str(inbox)) if i == 1 else str(sent) if i == 2 else ''
        tiny(W - tw(r) - 3, y + 2, r)
        if i == sel: invert(0, y - 1, W, 10)
    footer(f'MY CALL: {call}')
def draw_sms_list(title, msgs, sel, hint):
    clear(); header(title, None, f'{sel + 1}/{len(msgs)}')
    for r, (mark, call, text) in enumerate(msgs[:6]):
        y = 13 + r * 7
        tiny(1, y, mark); tiny(6, y, call); tiny(36, y, text[:23])
        if r == sel: invert(0, y - 1, W, 7)
    footer(hint)
def wrap(s, width):
    out = []
    while s:
        s = s.lstrip(' ')
        if not s: break
        l = len(s)
        if l > width:
            l = width
            while l > 0 and s[l] != ' ': l -= 1
            if l == 0: l = width
        out.append(s[:l]); s = s[l:]
    return out[:4]
def draw_sms_read(call, label, pos, text, state, hint):
    clear(); header(call, label, pos)
    for i, line in enumerate(wrap(text, 18)): small(1, 13 + i * 9, line)
    if state:
        tiny(W - tw(state) - 1, 49, state); invert(W - tw(state) - 3, 48, tw(state) + 3, 7)
    footer(hint)
def draw_sms_write(to, text, field, mode, via='', via2=''):
    clear(); header('NEW SMS', f'{len(text)}/{(31 if via2 else 36) if via else 49}', mode)
    tiny(1, 14, 'TO')
    if field == 0: invert(0, 13, 10, 7)
    small(14, 12, to)
    tiny(64, 14, 'V')
    tiny(70, 14, via or '-'); tiny(99, 14, via2 or '-')
    field = 1 if field >= 1 else 0
    fill(0, 21, W, 1)
    for r in range(3):
        if r * 18 > len(text): break
        small(1, 24 + r * 10, text[r * 18:r * 18 + 18])
    if field == 1:
        pos = len(text); x = 1 + (pos % 18) * 7; y = 24 + (pos // 18) * 10
        fill(x, y + 7, 6, 1)
    footer('UP/DN LIST  0-9 TYPE  MENU OK' if field == 0 else 'UP/DN QUICK  # MODE  MENU SEND')

# ---------------------------------------------------------------- FM radio (fmradio.c), frequency catch (fc.c)
def draw_fm(freq, rssi, paused=False):
    clear(); header('FM RADIO')
    t = f'{freq // 10}.{freq % 10}'
    big((W - bw(t) - 22) // 2, 20, t); small((W + bw(t) - 22) // 2 + 4, 25, 'MHz')
    frame(13, 39, 102, 5); fill(14, 40, min(100, rssi * 100 // 60), 3)
    if paused: t = 'PAUSED - SIGNAL ON CHANNEL'; tiny((W - tw(t)) // 2, 47, t)
    footer('UP/DN TUNE   * SEARCH   EXIT')
def draw_fc(freq=None, tone=None):
    clear(); header('FREQ CATCH')
    if freq is None:
        small(10, 18, 'SEARCHING..'); tiny(4, 33, 'SEND WITH THE OTHER RADIO'); tiny(4, 40, 'CLOSE BY (UNDER 1 M)')
        footer('EXIT = BACK')
    else:
        big((W - bw(freq)) // 2, 16, freq)
        t = f'CTCSS {tone} HZ' if tone else 'NO CTCSS TONE'; tiny((W - tw(t)) // 2, 36, t)
        footer('MENU TAKE  * AGAIN  EXIT')

# ---------------------------------------------------------------- Internet (netui.c)
NET_ITEMS = ['Weather', 'News', 'Wikipedia', 'Time', 'Telegram', 'E-Mail', 'Help', 'Last Answer']
NET_GROUPS = ['Info', 'Network', 'Ham Radio', 'Tools', 'Messages', 'Help', 'Last Answer']
NET_SUB = {'Network': ['Ping', 'Traceroute', 'DNS Lookup', 'Whois', 'Website Check', 'Port Check', 'Gateway IP'],
           'Ham Radio': ['Band Cond.', 'DX Cluster', 'Callsign', 'QTH Locator']}
def net_list(title, items, sel, gateway, groups=False, last=None):
    """List() in netui.c"""
    clear(); header(title)
    first = sel - 3 if sel > 3 else 0
    for r in range(4):
        i = first + r; y = 13 + r * 11
        if i >= len(items): break
        if i < 9: tiny(2, y + 2, str(i + 1))
        small(9, y, items[i])
        if groups and i == 6 and last: tiny(W - tw(last) - 4, y + 2, last)
        if groups and i < 5: tiny(W - 8, y + 2, '>')
        if i == sel: invert(0, y - 1, W - 3, 10)
    if len(items) > 4:
        fill(W - 1, 12, 1, 43); fill(W - 2, 12 + first * 43 // len(items), 2, 4 * 43 // len(items))
    footer(f'GATEWAY: {gateway}')
def draw_net_menu(sel, gateway, last=None):
    net_list('INTERNET', NET_GROUPS, sel, gateway, True, last)
def draw_net_input(cmd, label, text, mode, maxlen):
    clear(); header(NET_ITEMS[cmd], f'{len(text)}/{maxlen}', mode)
    tiny(1, 14, label); fill(0, 21, W, 1)
    for r in range(3):
        if r * 18 > len(text): break
        small(1, 24 + r * 10, text[r * 18:r * 18 + 18])
    pos = len(text); fill(1 + (pos % 18) * 7, 24 + (pos // 18) * 10 + 7, 6, 1)
    footer('# MODE  * DEL  MENU SEND')
def draw_net_wait(cmd, request, secs, tick):
    clear(); header(NET_ITEMS[cmd])
    tiny((W - tw(request)) // 2, 14, request)
    for y, t in ((24, 'GATEWAY GOT IT'), (35, f'WAITING {secs} S')): small((W - sw(t)) // 2, y, t)
    frame(24, 46, 80, 5); fill(26 + tick % 70, 47, 6, 3)
    footer('EXIT = CANCEL')
def draw_net_receiving(cmd, request, n, parts):
    clear(); header(NET_ITEMS[cmd])
    tiny((W - tw(request)) // 2, 14, request)
    for y, t in ((24, 'RECEIVING'), (35, f'PART {n} OF {parts}')): small((W - sw(t)) // 2, y, t)
    frame(24, 46, 80, 5); fill(26, 47, 76 * n // parts, 3)
    footer('EXIT = CANCEL')
def draw_net_confirm(cmd):
    clear(); header(NET_ITEMS[cmd])
    small((W - sw('CANCEL REQUEST?')) // 2, 15, 'CANCEL REQUEST?')
    for y, t in ((30, 'THE ANSWER WILL BE REJECTED'), (38, 'AND NOT SHOWN')): tiny((W - tw(t)) // 2, y, t)
    footer('MENU = YES    EXIT = NO')
def draw_diag(sel):
    items = ['Info', 'RX Signal', 'Key Test', 'Display Test', 'LED Test', 'EEPROM View',
             'Reset Settings', 'Delete SMS', 'Erase FW Data', 'Erase Channels', 'Restart']
    clear(); header('SERVICE MODE', None, '1.8')
    first = sel - 3 if sel > 3 else 0
    for r in range(4):
        i = first + r; y = 13 + r * 11
        tiny(1, y + 2, str(i + 1)); small(11, y, items[i])
        if i == sel: invert(0, y - 1, W - 3, 10)
    fill(W - 1, 12, 1, 43); fill(W - 2, 12 + first * 43 // 11, 2, 4 * 43 // 11)
    fill(0, 56, W, 1); tiny(2, 58, 'MENU OPEN   EXIT RESTART')
def draw_popup(title, frm, hint='MENU = OPEN  EXIT = LATER'):
    """GFX_Overlay() in main.c, on top of whatever is drawn"""
    fill(6, 12, 116, 40, False); frame(6, 12, 116, 40); frame(8, 14, 112, 36)
    small((W - sw(title)) // 2, 15, title); invert(8, 14, 112, 9)
    small((W - sw(frm)) // 2, 27, frm)
    tiny((W - tw(hint)) // 2, 41, hint)
def net_layout(text, cols=18):
    """same as Layout() in netui.c"""
    lines, s = [], text
    while s and len(lines) < 40:
        if s[0] == '\n':
            s = s[1:]
            if not s.startswith('\n'): continue
        s = s.lstrip(' ')
        l = 0
        while l < len(s) and s[l] != '\n' and l < cols: l += 1
        if l < len(s) and s[l] not in '\n ':
            b = l
            while b > 0 and s[b] != ' ': b -= 1
            if b > 0: l = b
        lines.append(s[:l]); s = s[l:]
    return lines
def draw_net_view(frm, parts, got, top=0):
    clear()
    text = ''.join(p if g else ' [...] ' for p, g in zip(parts, got))
    right = '' if all(got) else f'{sum(got)}/{len(parts)}'
    header(frm, 'NET', right)
    lines = net_layout(text)
    for r in range(5):
        if top + r < len(lines): small(0, 12 + r * 9, lines[top + r])
    if len(lines) > 5:
        h = 52 * 5 // len(lines)
        fill(W - 1, 12, 1, 52); fill(W - 2, 12 + top * (52 - h) // (len(lines) - 5), 2, h)
    return lines

if __name__ == '__main__':
    A = dict(freq=43917500, offset=760000, dir=2, power=2, bw=0, ctcss=0, isChannel=1, channel=11, name='DB0SAG')
    B = dict(freq=43937500, offset=760000, dir=2, power=2, bw=0, ctcss=0, isChannel=1, channel=12, name='DB0DTR')
    draw_main(A, B, dict(rssi=-87, rxOpen=True, txOn=False, battery=792, squelch=3, unread=2, locked=True))
    save('vorschau_main.png')
    C = dict(A, freq=14480000, name='APRS'); D = dict(A, freq=43998750, name='PAGER')
    draw_main(A, B, dict(rssi=-121, rxOpen=False, txOn=False, battery=792, squelch=3))
    draw_quad([A, B, C, D], 2, False); save('vorschau_quad.png')
    V = dict(freq=14550000, offset=0, dir=0, power=0, bw=0, ctcss=0, isChannel=0, channel=0, name='')
    draw_main(V, B, dict(rssi=-121, rxOpen=False, txOn=False, battery=792, squelch=3))
    draw_save(5); save('vorschau_kanal_speichern.png')
    draw_main(V, B, dict(rssi=-121, rxOpen=False, txOn=False, battery=792, squelch=3))
    draw_save(5, name='DB0XYZ'); save('vorschau_kanal_name.png')
    draw_boot('DF5LC', '1.8'); save('vorschau_start.png')

    GROUPS = [('Repeater', ['TX Offset', 'Offset Dir', 'Reverse', 'CTCSS TX', '1750 Burst']),
              ('Channel', ['Channel', 'Name', 'Frequency', 'TX Offset', 'Offset Dir', 'CTCSS TX', 'TX Power', 'Bandwidth', 'Modulation', 'Delete']),
              ('Radio', ['TX Power', 'Bandwidth', 'Step', 'Modulation', 'TX Lock', 'Busy Lock', 'Roger Beep', 'Dual Watch']),
              ('Audio', ['Squelch', 'Volume', 'Mic Gain', 'Key Beep']),
              ('Display', ['Brightness', 'Light Off', 'Light on RX', 'Contrast', 'Invert', 'Battery In']),
              ('SMS', ['My Call', 'Auto ACK', 'Retries', 'TX Delay', 'Rptr Delay', 'Show All', 'SMS Beep', 'Digi', 'Rptr Data', 'DTMF Speed']),
              ('Internet', ['Gateway', 'PC Link', 'Max Parts', 'TNC Mode', 'AFSK Baud', 'Dual GW/PKT']),
              ('Pager', ['Pager', 'RIC 1', 'RIC 2', 'Pager Var']),
              ('System', ['TX Timeout', 'Key Lock', 'Boot Screen', 'Reset All', 'Battery', 'RX Signal', 'Data RX', 'Data Test', 'AX25 Heard', 'Firmware'])]
    draw_settings(2, 0, 0, GROUPS, ['-007.600', '-', 'OFF', 'OFF', 'HOLD'])
    save('vorschau_settings.png')
    draw_settings(1, 2, 6, GROUPS, ['HIGH', 'WIDE 25K', '12.5K', 'FM', 'OFF', 'ON', '2 TONES', 'A + B'])
    save('vorschau_settings_radio.png')
    draw_settings(2, 5, 6, GROUPS, ['DO5LC_', 'ON', '2', '200 MS', '500 MS', 'OFF', 'ON', 'OFF', 'DTMF', 'NORMAL'])
    save('vorschau_settings_sms.png')

    draw_settings(2, 1, 1, GROUPS, ['CH006', 'DB0XYZ_', '145.500', '+000.000', 'OFF', 'OFF', 'LOW', 'WIDE 25K', 'FM', 'MENU = DEL'])
    save('vorschau_settings_kanal.png')
    draw_settings(2, 6, 4, GROUPS, ['DB0GW', 'ON', '12 (588)', 'AX.25 V1', '1200 BD', 'A / B'])
    save('vorschau_settings_internet.png')
    draw_settings(2, 8, 5, GROUPS, ['60 S', 'HOLD #', 'CALL', 'MENU = YES', '7.92V 85%', '-121/78/12', 'S2P2C2', '3:E0@0', 'DB0ABC-1 5/0', '1.8'])
    save('vorschau_settings_system.png')
    draw_launcher(0, 2); save('vorschau_menu.png')
    draw_launcher(2, 2); save('vorschau_menu_internet.png')
    draw_net_menu(1, 'DB0GW', 'READY'); save('vorschau_net.png')
    net_list('Network', NET_SUB['Network'], 1, 'DB0GW'); save('vorschau_net_netzwerk.png')
    net_list('Ham Radio', NET_SUB['Ham Radio'], 0, 'DB0GW'); save('vorschau_net_funk.png')
    NL = chr(10)
    tr = 'Trace 1.1.1.1:' + NL + '1 192.168.6.1 1ms' + NL + '2 62.155.246.167 6ms' + NL + '3 217.239.38.18 8ms' + NL + '4 80.150.168.199 8ms' + NL + '5 162.158.84.135 8ms' + NL + '6 1.1.1.1 9ms'
    pp = [tr[k:k + 49] for k in range(0, len(tr), 49)]
    draw_net_view('DB0GW', pp, [True] * len(pp)); save('vorschau_net_trace.png')
    draw_net_input(0, 'PLACE', 'Hamburg', 'abc', 46); save('vorschau_net_eingabe.png')
    draw_net_wait(0, 'WX Hamburg', 4, 30); save('vorschau_net_warten.png')
    draw_net_receiving(0, 'WX Hamburg', 2, 3); save('vorschau_net_empfang.png')
    draw_net_confirm(0); save('vorschau_net_abbrechen.png')
    draw_settings(2, 5, 0, GROUPS, ['DO5LC_', 'ON', '2', '200 MS', '500 MS', 'OFF', 'ON'])
    draw_popup('NEW SMS', 'DO1ABC'); save('vorschau_popup.png')
    draw_diag(8); save('vorschau_wartung.png')
    NL = chr(10)
    wx = ['Hamburg: 4C bedeckt, Wind 9 km/h, 77%', ' Feuchte' + NL + 'Heute 1..7C Regen 80%' + NL + 'Morgen 1..7C Regen',
          ' 50%' + NL + 'Uebermorgen -1..1C Reifnebel']
    draw_net_view('DB0GW', wx, [True] * 3); save('vorschau_net_antwort.png')
    draw_sms_menu(1, 2, 5, 3, 'DO5LC'); save('vorschau_sms.png')
    draw_sms_list('INBOX', [('*', 'DL1ABC', 'Bin auf dem Relais'), ('*', 'DB2XY', 'QRV?'), (' ', 'DO1MM', 'QSL, 73!'), (' ', 'DL1ABC', 'Wo bist du?')], 0, '* = NEW   MENU = OPEN')
    save('vorschau_sms_inbox.png')
    draw_sms_read('DL1ABC', 'FROM', '1/4', 'Bin auf dem Relais DB0SAG, ruf mich wenn du QRV bist', '', 'MENU REPLY   * DELETE')
    save('vorschau_sms_lesen.png')
    draw_sms_write('DL1ABC', 'Komme in 10 Min auf das Relais', 1, 'abc')
    save('vorschau_sms_schreiben.png')
    draw_sms_write('DL1ABC', 'Bin um 5 da', 2, 'abc', 'DB0ABC', 'DB0DEF')
    save('vorschau_sms_via.png')
    draw_fm(1027, 44); save('vorschau_fm.png')
    draw_fc('145.500', '88.5'); save('vorschau_fc.png')
