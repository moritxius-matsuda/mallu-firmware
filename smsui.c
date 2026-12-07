/* SMS screens
 *
 *  MENU            Write SMS / Inbox / Sent / Delete All
 *  LIST            one line per message: mark, callsign, start of the text
 *  READ            whole message, MENU = reply (inbox) or send again (sent)
 *  WRITE           TO: callsign, then the text, MENU = send
 */
#include <string.h>

#include "external/printf/printf.h"
#include "gfx.h"
#include "settings.h"
#include "sms.h"
#include "pocsag.h"
#include "smsui.h"
#include "textin.h"

enum { S_MENU, S_LIST, S_READ, S_WRITE };
enum { F_INBOX, F_SENT };

static uint8_t  screen, menuSel, folder, listSel;
static uint16_t readSeq;
static bool     backToCaller;      // opened because a message came in
static bool     confirm;           // delete asked once
static const char *note;
static uint32_t noteUntil;

static char     to[CALL_LEN + 1];
static char     via[2][CALL_LEN + 1];   // digipeaters (or the gateway as relay), "" = direct
static char     text[SMS_TEXT_LEN + 1];
static TextIn_t tiTo, tiVia[2], tiText;
static uint8_t  field;             // 0 = TO, 1 = VIA1, 2 = VIA2, 3 = text
static uint8_t  pick;              // UP/DOWN position in callsigns or quick texts

static const char *const QUICK[] = {
    "QRV?", "QSL, 73!", "Bitte ruf mich", "Bin auf dem Relais", "Wo bist du?",
    "Komme gleich", "Bin QRT, 73", "Alles OK", "Danke!",
};
#define QUICK_COUNT (sizeof(QUICK) / sizeof(QUICK[0]))

// ------------------------------------------------------------------ helpers
static bool InFolder(const Sms_t *m, uint8_t f)
{
    return f == F_SENT ? (m->flags & SMS_OUT) != 0 : (m->flags & SMS_OUT) == 0;
}

static int FolderCount(uint8_t f)
{
    int n = 0;
    for (int i = 0; i < SMS_Count(); i++)
        if (InFolder(SMS_Get(i), f)) n++;
    return n;
}

static Sms_t *FolderGet(uint8_t f, int k)
{
    for (int i = 0; i < SMS_Count(); i++)
        if (InFolder(SMS_Get(i), f) && k-- == 0)
            return SMS_Get(i);
    return NULL;
}

static int FolderIndexOf(uint8_t f, uint16_t seq)
{
    int k = 0;
    for (int i = 0; i < SMS_Count(); i++) {
        const Sms_t *m = SMS_Get(i);
        if (!InFolder(m, f)) continue;
        if (m->seq == seq) return k;
        k++;
    }
    return -1;
}

static Sms_t *Reading(void)
{
    for (int i = 0; i < SMS_Count(); i++)
        if (SMS_Get(i)->seq == readSeq)
            return SMS_Get(i);
    return NULL;
}

void SMSUI_Note(const char *t, uint32_t now)
{
    note = t;
    noteUntil = now + 200;
}

// callsigns for UP/DOWN in the TO field: ALL, then everybody in the messages
static int Calls(const char **out, int max)
{
    int n = 0;
    out[n++] = "ALL";
    for (int i = 0; i < SMS_Count() && n < max; i++) {
        const char *c = SMS_Get(i)->call;
        bool known = false;
        for (int k = 0; k < n; k++)
            if (strcmp(out[k], c) == 0) known = true;
        if (!known) out[n++] = c;
    }
    return n;
}

// "[A] text" or "[A,B] text": length of the prefix, the calls in a and b ("" = none); 0 = no path
static int ParsePath(const char *s, char *a, char *b)
{
    a[0] = b[0] = 0;
    if (s[0] != '[') return 0;
    int i = 1, n = 0;
    char *out = a;
    for (;; i++) {
        const char c = s[i];
        if (c == ']' || c == ',') {
            out[n] = 0;
            if (n < 3) return 0;
            if (c == ']') break;
            if (out == b) return 0;
            out = b; n = 0;
            continue;
        }
        if (!c || c == ' ' || n >= CALL_LEN) return 0;
        out[n++] = c;
    }
    return s[i + 1] == ' ' ? i + 2 : 0;
}

static bool GatewayRelay(void)   // only the gateway as VIA: its relay (k5gate) passes it on
{
    return via[0][0] && !via[1][0] && gSettings.gateway[0] && strcmp(via[0], gSettings.gateway) == 0;
}

static int TextMax(void)
{
    if (SMS_IsRic(to))  return POCSAG_TEXT;   // pager
    if (!via[0][0])     return SMS_TEXT_LEN;
    if (GatewayRelay()) return SMS_VIA_LEN;
    return SMS_PATH_LEN(via[1][0] ? 2 : 1);
}

static TextIn_t *Field(void)
{
    return field == 3 ? &tiText : field ? &tiVia[field - 1] : &tiTo;
}

static void StartText(void)
{
    const uint8_t mode = tiText.mode;
    text[TextMax()] = 0;
    TEXTIN_Start(&tiText, text, TextMax(), false);
    tiText.mode = mode;
}

static void Write(const char *call, const char *v1, const char *v2, const char *body, uint8_t startField)
{
    strncpy(to, call, CALL_LEN);
    to[CALL_LEN] = 0;
    strncpy(via[0], v1, CALL_LEN);
    via[0][CALL_LEN] = 0;
    strncpy(via[1], v1[0] ? v2 : "", CALL_LEN);
    via[1][CALL_LEN] = 0;
    strncpy(text, body, SMS_TEXT_LEN);
    text[SMS_TEXT_LEN] = 0;
    TEXTIN_Start(&tiTo, to, CALL_LEN, true);
    TEXTIN_Start(&tiVia[0], via[0], CALL_LEN, true);
    TEXTIN_Start(&tiVia[1], via[1], CALL_LEN, true);
    StartText();
    tiText.mode = text[0] ? TEXT_LOWER : TEXT_UPPER;
    field  = startField;
    pick   = 0;
    screen = S_WRITE;
}

static void Read(Sms_t *m)
{
    readSeq = m->seq;
    confirm = false;
    SMS_MarkRead(m);
    screen = S_READ;
}

// ------------------------------------------------------------------ open
void SMSUI_Open(void)
{
    screen = S_MENU;
    backToCaller = false;
    confirm = false;
}

void SMSUI_OpenNewest(void)
{
    Sms_t *m = FolderGet(F_INBOX, 0);
    SMSUI_Open();
    if (!m) return;
    folder  = F_INBOX;
    listSel = 0;
    Read(m);
    backToCaller = true;
}

void SMSUI_OpenWrite(void)   // straight to "new SMS"; EXIT / send goes back to the caller
{
    Write(to, via[0], via[1], text, to[0] ? 3 : 0);
    backToCaller = true;
}

bool SMSUI_Typing(void)
{
    return screen == S_WRITE;
}

// ------------------------------------------------------------------ keys
static bool MenuKey(KEY_Code_t key, uint32_t now)
{
    switch (key) {
    case KEY_UP:   menuSel = (menuSel + 3) % 4; confirm = false; break;
    case KEY_DOWN: menuSel = (menuSel + 1) % 4; confirm = false; break;
    case KEY_1: case KEY_2: case KEY_3: case KEY_4:
        menuSel = key - KEY_1;
        // fall through
    case KEY_MENU:
        if (menuSel == 0) {
            Write(to, via[0], via[1], text, to[0] ? 3 : 0);   // a started message is kept
        } else if (menuSel == 3) {
            if (!confirm) { confirm = true; break; }
            SMS_DeleteAll();
            confirm = false;
            SMSUI_Note("ALL DELETED", now);
        } else {
            folder  = menuSel == 1 ? F_INBOX : F_SENT;
            listSel = 0;
            screen  = S_LIST;
        }
        break;
    case KEY_EXIT:
        return false;
    default:
        break;
    }
    return true;
}

static void ListKey(KEY_Code_t key)
{
    const int n = FolderCount(folder);
    switch (key) {
    case KEY_UP:   if (n) listSel = listSel ? listSel - 1 : n - 1; break;
    case KEY_DOWN: if (n) listSel = listSel + 1 < n ? listSel + 1 : 0; break;
    case KEY_MENU: {
        Sms_t *m = FolderGet(folder, listSel);
        if (m) Read(m);
        break;
    }
    case KEY_EXIT: screen = S_MENU; break;
    default: break;
    }
}

static bool ReadKey(KEY_Code_t key, uint32_t now)
{
    Sms_t *m = Reading();
    if (!m) { screen = S_LIST; return true; }

    if (key != KEY_STAR) confirm = false;

    switch (key) {
    case KEY_UP:
    case KEY_DOWN: {
        const int n = FolderCount(folder);
        int k = FolderIndexOf(folder, m->seq);
        k = key == KEY_UP ? (k + n - 1u) % n : (k + 1u) % n;
        listSel = k;
        Read(FolderGet(folder, k));
        break;
    }
    case KEY_MENU:
    {
        char c[CALL_LEN + 1], a[CALL_LEN + 1], b[CALL_LEN + 1];
        const int pl = ParsePath(m->text, a, b);
        if (m->flags & SMS_OUT) {   // send again: ">DL1ABC text" went to the gateway, "[A,B] text" over digipeaters
            const int k = SMS_CallPrefix(m->text, '>', ' ', c);
            if (k)       Write(c, m->call, "", m->text + k, 3);
            else if (pl) Write(m->call, a, b, m->text + pl, 3);
            else         Write(m->call, "", "", m->text, 3);
        } else if (pl) {            // reply the same way back: [A,B] -> B, A
            Write(m->call, b[0] ? b : a, b[0] ? a : "", "", 3);
        } else {
            Write(m->call, "", "", "", 3);
        }
    }
        backToCaller = false;
        break;
    case KEY_STAR:
        if (!confirm) { confirm = true; break; }
        SMS_Delete(m);
        confirm = false;
        SMSUI_Note("DELETED", now);
        if (listSel && listSel >= FolderCount(folder)) listSel--;
        screen = S_LIST;
        if (backToCaller) return false;
        break;
    case KEY_EXIT:
        if (backToCaller) return false;
        screen = S_LIST;
        break;
    default:
        break;
    }
    return true;
}

static void WriteKey(KEY_Code_t key, uint32_t now)
{
    TextIn_t *ti = Field();

    if (TEXTIN_Key(ti, key, now))
        return;

    switch (key) {
    case KEY_UP:
    case KEY_DOWN:
        if (field == 0) {
            const char *calls[9];
            const int n = Calls(calls, 9);
            pick = key == KEY_DOWN ? (pick + 1u) % n : (pick + n - 1u) % n;
            strcpy(to, calls[pick]);
            TEXTIN_Start(&tiTo, to, CALL_LEN, true);
        } else if (field <= 2) {   // digipeater: none, the gateway, then the calls ("ALL" is none)
            const char *calls[9], *opt[11];
            const int nc = Calls(calls, 9);
            char *v = via[field - 1];
            int n = 0;
            opt[n++] = "";
            if (gSettings.gateway[0]) opt[n++] = gSettings.gateway;
            for (int k = 0; k < nc; k++)
                if (strcmp(calls[k], "ALL") && strcmp(calls[k], to) && strcmp(calls[k], gSettings.gateway))
                    opt[n++] = calls[k];
            pick = key == KEY_DOWN ? (pick + 1u) % n : (pick + n - 1u) % n;
            strcpy(v, opt[pick]);
            TEXTIN_Start(&tiVia[field - 1], v, CALL_LEN, true);
        } else {
            pick = key == KEY_DOWN ? (pick + 1) % QUICK_COUNT : (pick + QUICK_COUNT - 1) % QUICK_COUNT;
            strcpy(text, QUICK[pick]);
            StartText();
        }
        break;

    case KEY_MENU:
        if (field == 0) {
            if (strlen(to) < 3) { SMSUI_Note("CALLSIGN TOO SHORT", now); break; }
            field = strcmp(to, "ALL") == 0 || SMS_IsRic(to) ? 3 : 1;   // to all / pager: no digipeater
            if (field == 3) { via[0][0] = via[1][0] = 0; StartText(); }
            pick  = 0;
            break;
        }
        if (field <= 2) {
            char *v = via[field - 1];
            if (v[0] && strlen(v) < 3) { SMSUI_Note("VIA CALL TOO SHORT", now); break; }
            if (strcmp(v, to) == 0 || (field == 2 && strcmp(v, via[0]) == 0)) v[0] = 0;
            TEXTIN_Start(&tiVia[field - 1], v, CALL_LEN, true);
            if (field == 1 && !v[0]) via[1][0] = 0;          // no VIA1: no VIA2 either
            field = field == 1 && v[0] ? 2 : 3;
            pick  = 0;
            StartText();   // over digipeaters the text is shorter
            break;
        }
        if (!text[0])                 { SMSUI_Note("TEXT IS EMPTY", now); break; }
        if (!gSettings.call[0])       { SMSUI_Note("SET MY CALL: SETTINGS>SMS", now); break; }
        bool ok;
        if (SMS_IsRic(to)) {    // digits only: POCSAG page to this RIC
            SMSUI_Note("PAGING...", now);
            SMSUI_Draw(now);
            if (!SMS_SendPage(to, text)) { SMSUI_Note("TX NOT ALLOWED HERE", now); break; }
            text[0] = 0;
            folder  = F_SENT;
            listSel = 0;
            screen  = S_LIST;
            SMSUI_Note("PAGE SENT", now);
            break;
        } else if (GatewayRelay()) {   // k5gate relay: ">DL1ABC text" to the gateway
            char wire[SMS_TEXT_LEN + 1];
            snprintf(wire, sizeof(wire), ">%s %s", to, text);
            ok = SMS_Send(via[0], wire, now);
        } else {
            ok = SMS_SendPath(to, via[0], via[1], text, now);
        }
        if (!ok) { SMSUI_Note("STILL SENDING, WAIT", now); break; }
        text[0] = 0;
        folder  = F_SENT;
        listSel = 0;
        screen  = S_LIST;
        SMSUI_Note("SENDING...", now);
        break;

    case KEY_EXIT:
        if (field == 3 && !via[0][0]) field = strcmp(to, "ALL") == 0 || SMS_IsRic(to) ? 0 : 1;
        else if (field) field--;
        else            screen = S_MENU;
        break;

    default:
        break;
    }
}

bool SMSUI_Key(KEY_Code_t key, uint32_t now)
{
    switch (screen) {
    case S_MENU:  return MenuKey(key, now);
    case S_LIST:  ListKey(key); return true;
    case S_READ:  return ReadKey(key, now);
    case S_WRITE:
        WriteKey(key, now);
        if (backToCaller && screen != S_WRITE) {   // quick SMS: sent or left
            screen = S_MENU;
            backToCaller = false;
            return false;
        }
        return true;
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

static void DrawMenu(uint32_t now)
{
    static const char *const ITEMS[4] = { "Write SMS", "Inbox", "Sent", "Delete All" };
    char right[12], footer[28];

    GFX_Header("SMS", NULL, NULL);

    for (int i = 0; i < 4; i++) {
        const int y = 13 + i * 11;
        GFX_Small(4, y, ITEMS[i]);
        right[0] = 0;
        if (i == 1) {
            const int u = SMS_Unread();
            if (u) sprintf(right, "%d NEW", u);
            else   sprintf(right, "%d", FolderCount(F_INBOX));
        }
        if (i == 2) sprintf(right, "%d", FolderCount(F_SENT));
        if (i == 3 && confirm) strcpy(right, "SURE? MENU");
        GFX_Tiny(GFX_W - GFX_TinyWidth(right) - 3, y + 2, right);
        if (i == menuSel)
            GFX_Invert(0, y - 1, GFX_W, 10);
    }

    if (gSettings.call[0]) sprintf(footer, "MY CALL: %s", gSettings.call);
    else                   strcpy(footer, "SET MY CALL: SETTINGS>SMS");
    Footer(footer, now);
}

static char Mark(const Sms_t *m)
{
    if (!(m->flags & SMS_OUT)) return (m->flags & SMS_READ) ? ' ' : '*';
    if (m->flags & SMS_SENDING) return '>';
    if (m->flags & SMS_FAILED)  return '!';
    if (m->flags & SMS_ACKED)   return '+';
    return ' ';
}

static void DrawList(uint32_t now)
{
    char right[10], line[40];
    const int n = FolderCount(folder);

    sprintf(right, n ? "%d/%d" : "0", listSel + 1, n);
    GFX_Header(folder == F_SENT ? "SENT" : "INBOX", NULL, right);

    if (!n) {
        GFX_Small((GFX_W - GFX_SmallWidth("EMPTY")) / 2, 28, "EMPTY");
    } else {
        const int first = listSel > 5 ? listSel - 5 : 0;
        for (int r = 0; r < 6 && first + r < n; r++) {
            const Sms_t *m = FolderGet(folder, first + r);
            const int y = 13 + r * 7;
            line[0] = Mark(m);
            line[1] = 0;
            GFX_Tiny(1, y, line);
            GFX_Tiny(6, y, m->call);
            snprintf(line, 24, "%s", m->text);
            GFX_Tiny(36, y, line);
            if (first + r == listSel)
                GFX_Invert(0, y - 1, GFX_W, 7);
        }
    }
    Footer(folder == F_SENT ? "+ OK  ! NO ANSWER  > SENDING" : "* = NEW   MENU = OPEN", now);
}

// word wrap into lines of max `width` characters
static int Wrap(const char *s, int width, const char **start, uint8_t *len, int maxLines)
{
    int n = 0;
    while (*s && n < maxLines) {
        while (*s == ' ') s++;
        int l = strlen(s);
        if (l > width) {
            l = width;
            while (l > 0 && s[l] != ' ') l--;   // break at a space
            if (l == 0) l = width;               // one long word
        }
        start[n] = s;
        len[n++] = l;
        s += l;
    }
    return n;
}

static void DrawRead(uint32_t now)
{
    const Sms_t *m = Reading();
    if (!m) { screen = S_LIST; return; }

    char right[10], line[20];
    const int n = FolderCount(folder);
    sprintf(right, "%d/%d", FolderIndexOf(folder, m->seq) + 1, n);
    GFX_Header(m->call, (m->flags & SMS_OUT) ? "TO" : "FROM", right);

    const char *start[4];
    uint8_t     len[4];
    const int lines = Wrap(m->text, 18, start, len, 4);
    for (int i = 0; i < lines; i++) {
        memcpy(line, start[i], len[i]);
        line[len[i]] = 0;
        GFX_Small(1, 13 + i * 9, line);
    }

    const char *state = "";
    if (m->flags & SMS_OUT) {
        if      (m->flags & SMS_SENDING) state = "SENDING...";
        else if (m->flags & SMS_FAILED)  state = "NOT DELIVERED";
        else if (m->flags & SMS_ACKED)   state = "DELIVERED";
        else if (m->flags & SMS_TO_ALL)  state = "SENT TO ALL";
    } else if (m->flags & SMS_TO_ALL) {
        state = "TO ALL";
    }
    if (state[0]) {
        GFX_Tiny(GFX_W - GFX_TinyWidth(state) - 1, 49, state);
        GFX_Invert(GFX_W - GFX_TinyWidth(state) - 3, 48, GFX_TinyWidth(state) + 3, 7);
    }

    if (confirm) Footer("PRESS * AGAIN = DELETE", now);
    else         Footer((m->flags & SMS_OUT) ? "MENU SEND AGAIN  * DEL" : "MENU REPLY   * DELETE", now);
}

static void DrawWrite(uint32_t now)
{
    char left[8];
    sprintf(left, "%d/%d", (int)strlen(text), TextMax());
    GFX_Header("NEW SMS", left, TEXTIN_ModeName(Field()));

    const bool blink = (now / 50) & 1;

    // TO field, VIA field (relay) next to it
    GFX_Tiny(1, 14, "TO");
    if (field == 0) GFX_Invert(0, 13, 10, 7);
    GFX_Small(14, 12, to);
    if (field == 0) {
        const int x = 14 + strlen(to) * 7;
        if (tiTo.pending)  GFX_Invert(x - 7, 11, 7, 9);
        else if (blink)    GFX_Fill(x, 19, 6, 1, true);
    }
    // VIA1 and VIA2 in the small font: "V DB0ABC DB0DEF"
    GFX_Tiny(64, 14, "V");
    if (field == 1 || field == 2) GFX_Invert(63, 13, 6, 7);
    for (int i = 0; i < 2; i++) {
        const int x0 = 70 + i * 29;
        if (via[i][0])            GFX_Tiny(x0, 14, via[i]);
        else if (field != i + 1)  GFX_Tiny(x0, 14, "-");
        if (field == i + 1) {
            const int x = x0 + strlen(via[i]) * 4;
            if (tiVia[i].pending) GFX_Invert(x - 4, 13, 4, 7);
            else if (blink)       GFX_Fill(x, 20, 3, 1, true);
        }
    }
    GFX_Fill(0, 21, GFX_W, 1, true);

    // text, 18 characters per line
    char line[19];
    const int l = strlen(text);
    for (int r = 0; r < 3; r++) {
        if (r * 18 > l) break;
        snprintf(line, 19, "%s", text + r * 18);
        GFX_Small(1, 24 + r * 10, line);
    }
    if (field == 3) {
        const unsigned pos = tiText.pending ? l - 1 : l;
        const int x = 1 + (pos % 18) * 7, y = 24 + (pos / 18) * 10;
        if (tiText.pending)          GFX_Invert(x - 1, y - 1, 7, 9);
        else if (blink && l < TextMax()) GFX_Fill(x, y + 7, 6, 1, true);
    }

    Footer(field == 0 ? "UP/DN LIST  0-9 TYPE  MENU OK" :
           field <= 2 ? "DIGI OR EMPTY  * DEL  MENU OK" : "UP/DN QUICK  # MODE  MENU SEND", now);
}

void SMSUI_Draw(uint32_t now)
{
    TEXTIN_Tick(&tiTo, now);
    TEXTIN_Tick(&tiVia[0], now);
    TEXTIN_Tick(&tiVia[1], now);
    TEXTIN_Tick(&tiText, now);

    GFX_Clear();
    switch (screen) {
    case S_MENU:  DrawMenu(now);  break;
    case S_LIST:  DrawList(now);  break;
    case S_READ:  DrawRead(now);  break;
    case S_WRITE: DrawWrite(now); break;
    }
    GFX_Flush();
}
