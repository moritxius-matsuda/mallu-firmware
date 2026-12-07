/* Internet screens
 *
 *  MENU    groups: Info / Network / Ham Radio / Tools / Messages / Help / Last Answer
 *  SUB     the services of a group (Ping, Traceroute, DNS ...)
 *  INPUT   place, search word or text (E-Mail: name, then text), MENU = send
 *  WAIT    request on its way, then waiting for all parts of the answer.
 *          Nothing else can be done meanwhile (no PTT either); EXIT asks
 *          "cancel?" and then the parts still coming are rejected (NAK).
 *  VIEW    the answer, UP/DOWN scrolls
 */
#include <string.h>

#include "clock.h"
#include "external/printf/printf.h"
#include "gfx.h"
#include "netui.h"
#include "radio.h"
#include "settings.h"
#include "sms.h"
#include "textin.h"

#define PARTS     20   // the most parts an answer can have (Settings > Internet > Max Parts)
#define PART_LEN  49   // packet text: [0] part index, [1] number of parts, then 49 characters
#define VIEW_COLS 18
#define VIEW_ROWS 5
#define MAX_LINES 90

enum { N_MENU, N_INPUT, N_WAIT, N_VIEW, N_CONFIRM, N_SUB };
enum { W_SENDING, W_AT_GATEWAY, W_RECEIVING, W_NO_GATEWAY, W_TX_LOCKED, W_TIMEOUT };

#define WAIT_ANSWER  9000   // 90 s for the Internet answer
#define WAIT_PART    2500   // 25 s without a new part: show what is there
// every service: menu name, request word for the gateway, what to type (empty = nothing), text mode
typedef struct { const char *name, *prefix, *label; uint8_t mode; } Service_t;

enum {
    C_WEATHER, C_NEWS, C_WIKI, C_TIME, C_SUN, C_TRAIN, C_HOLIDAY,     // Info
    C_PING, C_TRACE, C_DNS, C_WHOIS, C_WEB, C_PORT, C_MYIP,           // Network
    C_SOLAR, C_DXC, C_CALL, C_LOC,                                     // Ham Radio
    C_CALC, C_FX, C_CRYPTO,                                            // Tools
    C_TELEGRAM, C_MAIL,                                                // Messages
    C_HELP, C_COUNT
};

static const Service_t SV[C_COUNT] = {
    [C_WEATHER]  = { "Weather",       "WX",     "PLACE",          TEXT_UPPER },
    [C_NEWS]     = { "News",          "NEWS",   "",               0 },
    [C_WIKI]     = { "Wikipedia",     "WIKI",   "SEARCH",         TEXT_UPPER },
    [C_TIME]     = { "Time",          "TIME",   "",               0 },
    [C_SUN]      = { "Sun + Moon",    "SUN",    "PLACE",          TEXT_UPPER },
    [C_TRAIN]    = { "Train Times",   "BAHN",   "STATION",        TEXT_UPPER },
    [C_HOLIDAY]  = { "Holidays",      "FEIERTAG", "",             0 },
    [C_PING]     = { "Ping",          "PING",   "HOST OR IP",     TEXT_LOWER },
    [C_TRACE]    = { "Traceroute",    "TRACE",  "HOST OR IP",     TEXT_LOWER },
    [C_DNS]      = { "DNS Lookup",    "DNS",    "HOST",           TEXT_LOWER },
    [C_WHOIS]    = { "Whois",         "WHOIS",  "DOMAIN",         TEXT_LOWER },
    [C_WEB]      = { "Website Check", "WEB",    "ADDRESS",        TEXT_LOWER },
    [C_PORT]     = { "Port Check",    "PORT",   "HOST PORT",      TEXT_LOWER },
    [C_MYIP]     = { "Gateway IP",    "IP",     "",               0 },
    [C_SOLAR]    = { "Band Cond.",    "SOLAR",  "",               0 },
    [C_DXC]      = { "DX Cluster",    "DXC",    "",               0 },
    [C_CALL]     = { "Callsign",      "CALL",   "CALLSIGN",       TEXT_UPPER },
    [C_LOC]      = { "QTH Locator",   "LOC",    "PLACE",          TEXT_UPPER },
    [C_CALC]     = { "Calculator",    "CALC",   "TERM  UP/DN=+-*/", TEXT_DIGITS },
    [C_FX]       = { "Currency",      "FX",     "100 USD EUR",    TEXT_UPPER },
    [C_CRYPTO]   = { "Crypto",        "CRYPTO", "COIN, E.G. BTC", TEXT_UPPER },
    [C_TELEGRAM] = { "Telegram",      "TG",     "MESSAGE",        TEXT_UPPER },
    [C_MAIL]     = { "E-Mail",        "MAIL",   "TO",             TEXT_UPPER },
    [C_HELP]     = { "Help",          "HELP",   "",               0 },
};

typedef struct { const char *name; uint8_t first, count; } Group_t;
enum { G_HELP = 5, G_LAST = 6, G_COUNT = 7 };
static const Group_t GROUPS[G_COUNT] = {
    { "Info",        C_WEATHER,  7 },
    { "Network",     C_PING,     7 },
    { "Ham Radio",   C_SOLAR,    4 },
    { "Tools",       C_CALC,     3 },
    { "Messages",    C_TELEGRAM, 2 },
    { "Help",        C_HELP,     0 },
    { "Last Answer", 0,          0 },
};

// ------------------------------------------------------------------ answer
static char     partText[PARTS][PART_LEN + 1];
static uint8_t  parts;                   // number of parts
static uint32_t got;                     // bit mask of the parts that came
static char     ansFrom[8];
static bool     ansNew, ansStarted;
static uint32_t lastPartAt;

static char     viewText[PARTS * (PART_LEN + 6) + 1];
static uint16_t lineStart[MAX_LINES];
static uint8_t  lineLen[MAX_LINES];
static uint8_t  lines, top;

static bool Complete(void) { return parts && got == (parts >= 32 ? 0xFFFFFFFFu : (1u << parts) - 1); }

void NET_OnPart(const char *from, const char *data, int len)
{
    if (len < 2)
        return;
    const uint8_t idx = (uint8_t)data[0];
    uint8_t count = (uint8_t)data[1];
    if (count == 0 || idx >= count || idx >= PARTS)
        return;
    if (count > PARTS) count = PARTS;   // more than we can keep: the rest is dropped

    // a new answer starts: other sender, other size, old one complete, or part 1 again
    if (strcmp(from, ansFrom) != 0 || count != parts || Complete() || (idx == 0 && (got & 1))) {
        memset(partText, 0, sizeof(partText));
        strcpy(ansFrom, from);
        parts = count;
        got   = 0;
        ansStarted = true;
    }
    int n = 0;
    for (int i = 2; i < len && n < PART_LEN; i++) {
        const char c = data[i];
        partText[idx][n++] = (c == '\n' || (c >= 32 && c < 127)) ? c : '?';
    }
    partText[idx][n] = 0;
    got |= 1u << idx;
    ansNew = true;
    lastPartAt = CLOCK_Ticks();
}

uint32_t NET_GotMask(void)
{
    return got;
}

bool NETUI_TakeStarted(void)   // true once per new answer (for the beep)
{
    const bool s = ansStarted;
    ansStarted = false;
    return s;
}

// all parts one after the other, [...] where one is missing, then cut into lines
static void Layout(void)
{
    char *p = viewText;
    for (int i = 0; i < parts; i++) {
        const char *s = (got & (1u << i)) ? partText[i] : " [...] ";
        strcpy(p, s);
        p += strlen(s);
    }
    *p = 0;

    lines = 0;
    const char *s = viewText;
    while (*s && lines < MAX_LINES) {
        if (*s == '\n') { s++; if (*s != '\n') continue; }   // empty line only for "\n\n"
        while (*s == ' ') s++;
        int l = 0;
        while (s[l] && s[l] != '\n' && l < VIEW_COLS) l++;
        if (s[l] && s[l] != '\n' && s[l] != ' ') {           // break at a space
            int b = l;
            while (b > 0 && s[b] != ' ') b--;
            if (b > 0) l = b;
        }
        lineStart[lines] = s - viewText;
        lineLen[lines++] = l;
        s += l;
    }
    if (top + VIEW_ROWS > lines)
        top = lines > VIEW_ROWS ? lines - VIEW_ROWS : 0;
}

// ------------------------------------------------------------------ state
static uint8_t  screen, sel, sub, cmd, field, waitState;
static bool     backToCaller;
static uint32_t waitSince;
static const char *note;
static uint32_t noteUntil;

static char     name[13];                // E-Mail: name from the gateway's address book
static char     text[SMS_TEXT_LEN + 1];
static TextIn_t tiName, tiText;
static char     request[SMS_TEXT_LEN + 1];
static char     gwCall[8];               // gateway of this request (1.8: from the "GW call" channel)
static int16_t  gwCh = -1;               // GW channel in use, -1 = none (frequency stays)

static void Note(const char *t, uint32_t now)
{
    note = t;
    noteUntil = now + 200;
}

void NETUI_Open(void)
{
    screen = N_MENU;
    backToCaller = false;
}

void NETUI_OpenAnswer(bool caller)
{
    ansNew = false;
    top = 0;
    Layout();
    screen = N_VIEW;
    backToCaller = caller;
}

bool NETUI_Typing(void)
{
    return screen == N_INPUT;
}

bool NETUI_Waiting(void)
{
    return screen == N_CONFIRM ||
           (screen == N_WAIT && (waitState == W_SENDING || waitState == W_AT_GATEWAY || waitState == W_RECEIVING));
}

void NETUI_PttBlocked(uint32_t now)
{
    Note("NO TX: WAITING - EXIT=CANCEL", now);
}

bool NETUI_AnswerCame(void)
{
    if (NETUI_Waiting() || screen == N_VIEW)
        return true;    // the wait screen counts the parts / Draw adds the new part
    if (screen == N_INPUT)
        return false;   // typing: main shows a pop-up
    NETUI_OpenAnswer(false);
    return true;
}

static int TextMax(void)   // request = PREFIX [name] text, max 49 characters
{
    int used = 4 + strlen(SV[cmd].prefix) + 1;   // "#20 " = how many parts at most
    if (cmd == C_MAIL) used += strlen(name) + 1;
    return SMS_TEXT_LEN - used;
}

static bool Request(uint32_t now)
{
    if (!SMS_SendTagged(gwCall, request, now, SMS_TAG_NET))
        return false;
    waitState = W_SENDING;
    waitSince = now;
    return true;
}

// 1.8: next channel named "GW ..." (its gateway callsign after GW), 30 s back after the answer
static bool NextGateway(void)
{
    strcpy(gwCall, gSettings.gateway);
    gwCh = RADIO_FindKind("GW", gwCh, gwCall);
    if (gwCh < 0)
        return false;
    RADIO_Visit(gwCh, 3000);
    return true;
}

static void Send(uint32_t now)
{
    if (!gSettings.call[0])    { Note("SET MY CALL: SETTINGS>SMS", now); return; }
    gwCh = -1;
    NextGateway();
    if (!gwCall[0])            { Note("SET GATEWAY: SETTINGS>INTERNET", now); return; }

    sprintf(request, "#%u %s", gSettings.netParts, SV[cmd].prefix);
    if (cmd == C_MAIL) { strcat(request, " "); strcat(request, name); }
    if (SV[cmd].label[0]) { strcat(request, " "); strcat(request, text); }

    if (!Request(now)) {
        Note("STILL SENDING, WAIT", now);
        return;
    }
    SMS_AcceptNet();          // a new request: answers are welcome again
    parts = got = 0;          // the old answer is replaced
    ansNew = false;
    if (cmd == C_WEATHER) {
        strncpy(gSettings.wxPlace, text, sizeof(gSettings.wxPlace) - 1);
        SETTINGS_Save();
    }
    screen    = N_WAIT;
}

static void StartInput(void)
{
    if (cmd == C_WEATHER) strcpy(text, gSettings.wxPlace);
    else                  text[0] = 0;
    field = cmd == C_MAIL ? 0 : 1;
    TEXTIN_Start(&tiName, name, sizeof(name) - 1, false);
    tiName.mode = TEXT_LOWER;
    TEXTIN_Start(&tiText, text, TextMax(), false);
    tiText.mode = SV[cmd].mode;
    screen = N_INPUT;
}

void NETUI_SmsEvent(uint8_t ev, uint32_t now)
{
    if ((ev & SMS_EV_REJECTED) && !(ev & SMS_EV_FAILED))
        Note("ANSWER PART REJECTED", now);
    if (screen != N_WAIT || waitState != W_SENDING || SMS_DoneTag() != SMS_TAG_NET)
        return;
    if (ev & SMS_EV_DELIVERED) { waitState = W_AT_GATEWAY; waitSince = now; }
    else if (ev & SMS_EV_FAILED) waitState = (ev & SMS_EV_TX_LOCKED) ? W_TX_LOCKED : W_NO_GATEWAY;
}

// ------------------------------------------------------------------ keys
static uint8_t Home(void)   // the list the current service was chosen from
{
    return cmd == C_HELP ? N_MENU : N_SUB;
}

static void Choose(uint8_t c, uint32_t now)
{
    cmd = c;
    if (SV[cmd].label[0]) StartInput();
    else                  Send(now);
}

static bool MenuKey(KEY_Code_t key, uint32_t now)
{
    switch (key) {
    case KEY_UP:   sel = (sel + G_COUNT - 1u) % G_COUNT; break;
    case KEY_DOWN: sel = (sel + 1u) % G_COUNT; break;
    case KEY_1: case KEY_2: case KEY_3: case KEY_4: case KEY_5: case KEY_6: case KEY_7:
        sel = key - KEY_1;
        // fall through
    case KEY_MENU:
        if (sel == G_LAST) {
            if (parts) NETUI_OpenAnswer(false);
            else       Note("NO ANSWER YET", now);
        } else if (sel == G_HELP) {
            Choose(C_HELP, now);
        } else {
            sub = 0;
            screen = N_SUB;
        }
        break;
    case KEY_EXIT:
        return false;
    default:
        break;
    }
    return true;
}

static void SubKey(KEY_Code_t key, uint32_t now)
{
    const Group_t *g = &GROUPS[sel];
    switch (key) {
    case KEY_UP:   sub = (sub + g->count - 1u) % g->count; break;
    case KEY_DOWN: sub = (sub + 1u) % g->count; break;
    case KEY_1: case KEY_2: case KEY_3: case KEY_4: case KEY_5:
    case KEY_6: case KEY_7: case KEY_8: case KEY_9:
        if (key - KEY_1 >= g->count) break;
        sub = key - KEY_1;
        // fall through
    case KEY_MENU:
        Choose(g->first + sub, now);
        break;
    case KEY_EXIT:
        screen = N_MENU;
        break;
    default:
        break;
    }
}

static void InputKey(KEY_Code_t key, uint32_t now)
{
    TextIn_t *ti = field ? &tiText : &tiName;
    if (cmd == C_CALC && (key == KEY_UP || key == KEY_DOWN)) {   // UP/DOWN: + - * / ( ) .
        static const char OPS[] = "+-*/().";
        const int l = strlen(text);
        const char *at = l ? strchr(OPS, text[l - 1]) : NULL;
        if (at && text[l - 1]) {   // last one is an operator: change it
            const int k = (at - OPS + (key == KEY_UP ? 1u : 6u)) % 7;
            text[l - 1] = OPS[k];
        } else if (l < TextMax()) {
            text[l] = key == KEY_UP ? '+' : '-';
            text[l + 1] = 0;
        }
        tiText.len = strlen(text);
        tiText.pending = false;
        return;
    }
    if (TEXTIN_Key(ti, key, now))
        return;

    switch (key) {
    case KEY_MENU:
        if (field == 0) {
            if (!name[0]) { Note("NAME IS EMPTY", now); break; }
            field = 1;
            TEXTIN_Start(&tiText, text, TextMax(), false);   // room left after the name
            tiText.mode = TEXT_UPPER;
            break;
        }
        if (!text[0]) { Note("TEXT IS EMPTY", now); break; }
        Send(now);
        break;
    case KEY_EXIT:
        if (field == 1 && cmd == C_MAIL) field = 0;
        else                             screen = Home();
        break;
    default:
        break;
    }
}

static bool ViewKey(KEY_Code_t key)
{
    switch (key) {
    case KEY_UP:   if (top) top--; break;
    case KEY_DOWN: if (top + VIEW_ROWS < lines) top++; break;
    case KEY_MENU:
    case KEY_EXIT:
        if (backToCaller) return false;
        screen = N_MENU;   // from an answer: the group list
        break;
    default:
        break;
    }
    return true;
}

bool NETUI_Key(KEY_Code_t key, uint32_t now)
{
    switch (screen) {
    case N_MENU:  return MenuKey(key, now);
    case N_SUB:   SubKey(key, now); return true;
    case N_INPUT: InputKey(key, now); return true;
    case N_WAIT:
        if (NETUI_Waiting()) {
            if (key == KEY_EXIT) screen = N_CONFIRM;
            else                 Note("WAIT FOR ANSWER - EXIT=CANCEL", now);
        } else if (key == KEY_EXIT || key == KEY_MENU) {
            screen = Home();
        }
        return true;
    case N_CONFIRM:
        if (key == KEY_MENU) {   // yes: stop the request, refuse the answer
            SMS_CancelTagged(SMS_TAG_NET);
            SMS_RejectNet(gwCall, now);
            RADIO_Visit(-1, 0);
            screen = Home();
            Note("CANCELLED - ANSWER REJECTED", now);
        } else if (key == KEY_EXIT) {
            screen = N_WAIT;
        }
        return true;
    case N_VIEW:  return ViewKey(key);
    }
    return false;
}

// ------------------------------------------------------------------ drawing
static void Footer(const char *hint, uint32_t now)
{
    if (note && (int32_t)(now - noteUntil) < 0) hint = note;
    else                                        note = NULL;
    GFX_Fill(0, 56, GFX_W, 1, true);
    GFX_Tiny((GFX_W - GFX_TinyWidth(hint)) / 2, 58, hint);
}

static const char *GroupName(int i);

static void List(const char *title, int count, int at, const char *(*name)(int), uint32_t now)
{
    char footer[32];
    GFX_Header(title, NULL, NULL);
    const int first = at > 3 ? at - 3 : 0;
    for (int r = 0; r < 4 && first + r < count; r++) {
        const int i = first + r, y = 13 + r * 11;
        char num[2] = { (char)('1' + i), 0 };
        if (i < 9) GFX_Tiny(2, y + 2, num);
        GFX_Small(9, y, name(i));
        if (name == GroupName && i == G_LAST && parts) {
            const char *s = Complete() ? "READY" : "PART";
            GFX_Tiny(GFX_W - GFX_TinyWidth(s) - 4, y + 2, s);
        }
        if (name == GroupName && i < G_HELP)
            GFX_Tiny(GFX_W - 8, y + 2, ">");
        if (i == at)
            GFX_Invert(0, y - 1, GFX_W - 3, 10);
    }
    if (count > 4) {   // scroll bar
        GFX_Fill(GFX_W - 1, 12, 1, 43, true);
        GFX_Fill(GFX_W - 2, 12 + first * 43u / count, 2, 4 * 43u / count, true);
    }
    if (gSettings.gateway[0]) sprintf(footer, "GATEWAY: %s", gSettings.gateway);
    else                      strcpy(footer, "SET GATEWAY: SETTINGS>INTERNET");
    Footer(footer, now);
}

static const char *GroupName(int i)   { return GROUPS[i].name; }
static const char *ServiceName(int i) { return SV[GROUPS[sel].first + i].name; }

static void DrawMenu(uint32_t now)
{
    List("INTERNET", G_COUNT, sel, GroupName, now);
}

static void DrawSub(uint32_t now)
{
    List(GROUPS[sel].name, GROUPS[sel].count, sub, ServiceName, now);
}

static void DrawInput(uint32_t now)
{
    char left[8];
    TextIn_t *ti = field ? &tiText : &tiName;
    sprintf(left, "%d/%d", (int)strlen(text), TextMax());
    GFX_Header(SV[cmd].name, left, TEXTIN_ModeName(ti));

    const bool blink = (now / 50) & 1;

    // first row: name (E-Mail) or what to type
    GFX_Tiny(1, 14, SV[cmd].label);
    if (cmd == C_MAIL) {
        if (field == 0) GFX_Invert(0, 13, 10, 7);
        GFX_Small(14, 12, name);
        if (field == 0) {
            const int x = 14 + strlen(name) * 7;
            if (tiName.pending) GFX_Invert(x - 7, 11, 7, 9);
            else if (blink)     GFX_Fill(x, 19, 6, 1, true);
        }
    }
    GFX_Fill(0, 21, GFX_W, 1, true);

    if (cmd != C_MAIL || field == 1) {
        char line[19];
        const int l = strlen(text);
        for (int r = 0; r < 3; r++) {
            if (r * 18 > l) break;
            snprintf(line, 19, "%s", text + r * 18);
            GFX_Small(1, 24 + r * 10, line);
        }
        const unsigned pos = tiText.pending ? l - 1 : l;
        const int x = 1 + (pos % 18) * 7, y = 24 + (pos / 18) * 10;
        if (tiText.pending)                 GFX_Invert(x - 1, y - 1, 7, 9);
        else if (blink && l < TextMax())    GFX_Fill(x, y + 7, 6, 1, true);
    }
    Footer(field == 0 ? "0-9 TYPE   MENU = NEXT" : "# MODE  * DEL  MENU SEND", now);
}

static void Centered(int y, const char *s)
{
    GFX_Small((GFX_W - GFX_SmallWidth(s)) / 2, y, s);
}

static void DrawWait(uint32_t now)
{
    char line[24];
    GFX_Header(SV[cmd].name, NULL, NULL);
    snprintf(line, 24, "%s", strchr(request, ' ') + 1);   // without "#8 "
    GFX_Tiny((GFX_W - GFX_TinyWidth(line)) / 2, 14, line);

    const unsigned s = (now - waitSince) / TICKS_PER_S;

    switch (waitState) {
    case W_SENDING:
        Centered(26, "SENDING");
        sprintf(line, "TO %s", gwCall);
        Centered(36, line);
        break;
    case W_AT_GATEWAY:
        Centered(24, "GATEWAY GOT IT");
        sprintf(line, "WAITING %u S", s);
        Centered(35, line);
        // little bar that runs while waiting
        GFX_Frame(24, 46, 80, 5);
        GFX_Fill(26 + (now / 10) % 70, 47, 6, 3, true);
        break;
    case W_RECEIVING: {
        int n = 0;
        for (int i = 0; i < parts; i++) n += (got >> i) & 1;
        Centered(24, "RECEIVING");
        sprintf(line, "PART %d OF %d", n, parts);
        Centered(35, line);
        GFX_Frame(24, 46, 80, 5);
        GFX_Fill(26, 47, 76u * n / parts, 3, true);
        break;
    }
    case W_NO_GATEWAY:
        Centered(26, "GATEWAY DID");
        Centered(36, "NOT ANSWER");
        break;
    case W_TX_LOCKED:
        Centered(26, "TX NOT ALLOWED");
        Centered(36, "ON THIS FREQ.");
        break;
    case W_TIMEOUT:
        Centered(26, "NO ANSWER");
        Centered(36, "FROM INTERNET");
        break;
    }
    Footer(NETUI_Waiting() ? "EXIT = CANCEL" : "EXIT = BACK", now);
}

static void DrawConfirm(uint32_t now)
{
    GFX_Header(SV[cmd].name, NULL, NULL);
    Centered(15, "CANCEL REQUEST?");
    GFX_Tiny((GFX_W - GFX_TinyWidth("THE ANSWER WILL BE REJECTED")) / 2, 30, "THE ANSWER WILL BE REJECTED");
    GFX_Tiny((GFX_W - GFX_TinyWidth("AND NOT SHOWN")) / 2, 38, "AND NOT SHOWN");
    Footer("MENU = YES    EXIT = NO", now);
}

// waiting: follow the parts, open the answer when it is complete
static void WaitTick(uint32_t now)
{
    if (screen != N_WAIT && screen != N_CONFIRM)
        return;
    ansNew = false;
    if (waitState == W_SENDING || waitState == W_AT_GATEWAY) {
        if (parts) waitState = W_RECEIVING;   // the request ACK may have been lost
        else if (waitState == W_AT_GATEWAY && now - waitSince >= WAIT_ANSWER) waitState = W_TIMEOUT;
    }
    // no answer here: the next GW channel, until none is left
    if (waitState >= W_NO_GATEWAY && gwCh >= 0 && screen == N_WAIT && !SMS_Sending() && NextGateway())
        Request(now);
    if (waitState == W_RECEIVING && (Complete() || now - lastPartAt >= WAIT_PART)) {
        NETUI_OpenAnswer(false);
        RADIO_Visit(-1, 1000);   // late parts still come on this channel, then back after 10 s
    }
}

static void DrawView(void)
{
    char right[10] = "", line[VIEW_COLS + 1];
    if (!Complete()) {
        int n = 0;
        for (int i = 0; i < parts; i++) n += (got >> i) & 1;
        sprintf(right, "%d/%d", n, parts);
    }
    GFX_Header(ansFrom, "NET", right);

    for (int r = 0; r < VIEW_ROWS && top + r < lines; r++) {
        memcpy(line, viewText + lineStart[top + r], lineLen[top + r]);
        line[lineLen[top + r]] = 0;
        GFX_Small(0, 12 + r * 9, line);
    }
    if (lines > VIEW_ROWS) {   // scroll bar
        const int h = 52u * VIEW_ROWS / lines;
        GFX_Fill(GFX_W - 1, 12, 1, 52, true);
        GFX_Fill(GFX_W - 2, 12 + top * (52u - h) / (lines - VIEW_ROWS), 2, h, true);
    }
}

void NETUI_Draw(uint32_t now)
{
    TEXTIN_Tick(&tiName, now);
    TEXTIN_Tick(&tiText, now);

    if (screen == N_VIEW && ansNew) {   // another part came in while reading
        ansNew = false;
        Layout();
    }
    WaitTick(now);

    GFX_Clear();
    switch (screen) {
    case N_MENU:  DrawMenu(now);  break;
    case N_SUB:   DrawSub(now);   break;
    case N_INPUT: DrawInput(now); break;
    case N_WAIT:  DrawWait(now);  break;
    case N_VIEW:  DrawView();     break;
    case N_CONFIRM: DrawConfirm(now); break;
    }
    GFX_Flush();
}
