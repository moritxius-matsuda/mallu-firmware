#include <string.h>

#include "textin.h"

static const char *const LETTERS[10] = {
    " 0", ".,?!-:/@'1", "ABC2", "DEF3", "GHI4", "JKL5", "MNO6", "PQRS7", "TUV8", "WXYZ9"
};
static const char *const CALL_LETTERS[10] = {
    "0", "1/", "ABC2", "DEF3", "GHI4", "JKL5", "MNO6", "PQRS7", "TUV8", "WXYZ9"
};

void TEXTIN_Start(TextIn_t *t, char *buf, uint8_t max, bool callsign)
{
    t->buf      = buf;
    t->max      = max;
    t->len      = strlen(buf);
    t->mode     = TEXT_UPPER;
    t->callsign = callsign;
    t->pending  = false;
    t->lastKey  = KEY_INVALID;
}

static char Letter(const TextIn_t *t, KEY_Code_t key, uint8_t tap)
{
    const char *set = (t->callsign ? CALL_LETTERS : LETTERS)[key];
    char c = set[tap % strlen(set)];
    if (t->mode == TEXT_LOWER && c >= 'A' && c <= 'Z')
        c += 'a' - 'A';
    return c;
}

bool TEXTIN_Key(TextIn_t *t, KEY_Code_t key, uint32_t now)
{
    if (key <= KEY_9) {
        if (t->mode == TEXT_DIGITS && !t->callsign) {
            t->pending = false;
            if (t->len < t->max) t->buf[t->len++] = '0' + key;
        } else if (t->pending && key == t->lastKey && now - t->lastAt < 100) {
            t->tap++;
            t->buf[t->len - 1] = Letter(t, key, t->tap);   // next letter on the same key
        } else if (t->len < t->max) {
            t->tap = 0;
            t->buf[t->len++] = Letter(t, key, 0);
            t->pending = true;
        }
        t->buf[t->len] = 0;
        t->lastKey = key;
        t->lastAt  = now;
        return true;
    }

    if (key == KEY_STAR) {   // delete
        if (t->len) t->buf[--t->len] = 0;
        t->pending = false;
        return true;
    }

    if (key == KEY_F && !t->callsign) {   // ABC -> abc -> 123
        t->mode = (t->mode + 1u) % 3;
        t->pending = false;
        return true;
    }
    return false;
}

void TEXTIN_Tick(TextIn_t *t, uint32_t now)
{
    if (t->pending && now - t->lastAt >= 100)
        t->pending = false;
}

const char *TEXTIN_ModeName(const TextIn_t *t)
{
    static const char *const NAMES[] = { "ABC", "abc", "123" };
    return t->callsign ? "CALL" : NAMES[t->mode];
}
