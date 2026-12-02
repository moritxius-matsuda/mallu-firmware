/* Small printf for this firmware (replaces the mpaland printf, about 1.3 KB less flash).
 * Supports: %d %i %u %x %X %c %s %%, flag 0, width, precision for %s (.N or .*),
 * length l/h/z (ignored, int and long are both 32 bit here). No floats, no left alignment.
 */
#include <stdbool.h>
#include <stdint.h>

#include "printf.h"

typedef struct {
    char  *buf;    // NULL = to _putchar()
    size_t max;
    size_t len;
} Out_t;

static void Put(Out_t *o, char c)
{
    if (!o->buf)
        _putchar(c);
    else if (o->len + 1 < o->max)
        o->buf[o->len] = c;
    o->len++;
}

static int Format(char *buf, size_t max, const char *f, va_list va)
{
    Out_t o = { buf, max, 0 };

    for (; *f; f++) {
        if (*f != '%') {
            Put(&o, *f);
            continue;
        }
        f++;
        char pad = ' ';
        if (*f == '0') {
            pad = '0';
            f++;
        }
        unsigned width = 0;
        while (*f >= '0' && *f <= '9')
            width = width * 10 + (unsigned)(*f++ - '0');
        unsigned prec = ~0u;
        if (*f == '.') {
            f++;
            if (*f == '*') {
                const int p = va_arg(va, int);
                prec = p < 0 ? ~0u : (unsigned)p;
                f++;
            } else {
                prec = 0;
                while (*f >= '0' && *f <= '9')
                    prec = prec * 10 + (unsigned)(*f++ - '0');
            }
        }
        while (*f == 'l' || *f == 'h' || *f == 'z')
            f++;
        if (!*f)
            break;

        char        tmp[12];
        const char *s   = tmp;
        unsigned    n   = 1;
        bool        neg = false;
        switch (*f) {
        case 's':
            s = va_arg(va, const char *);
            if (!s)
                s = "";
            for (n = 0; n < prec && s[n]; n++) {}
            break;
        case 'c':
            tmp[0] = (char)va_arg(va, int);
            break;
        case 'd': case 'i': case 'u': case 'x': case 'X': {
            uint32_t v = va_arg(va, unsigned);
            if (*f != 'u' && *f != 'x' && *f != 'X' && (int32_t)v < 0) {
                neg = true;
                v   = 0u - v;
            }
            const unsigned base = (*f == 'x' || *f == 'X') ? 16 : 10;
            const char     a    = *f == 'x' ? 'a' : 'A';
            char          *p    = tmp + sizeof(tmp);
            do {
                const unsigned d = v % base;
                *--p = (char)(d < 10 ? '0' + d : a + d - 10);
                v /= base;
            } while (v);
            s = p;
            n = (unsigned)(tmp + sizeof(tmp) - p);
            break;
        }
        default:   // "%%" and unknown: the character itself
            tmp[0] = *f;
            break;
        }

        unsigned len = n + neg;
        if (neg && pad == '0')
            Put(&o, '-');
        for (; len < width; len++)
            Put(&o, pad);
        if (neg && pad == ' ')
            Put(&o, '-');
        while (n--)
            Put(&o, *s++);
    }

    if (buf && max)
        buf[o.len < max ? o.len : max - 1] = 0;
    return (int)o.len;
}

int vsnprintf_(char *buffer, size_t count, const char *format, va_list va)
{
    return Format(buffer, count, format, va);
}

int snprintf_(char *buffer, size_t count, const char *format, ...)
{
    va_list va;
    va_start(va, format);
    const int r = Format(buffer, count, format, va);
    va_end(va);
    return r;
}

int sprintf_(char *buffer, const char *format, ...)
{
    va_list va;
    va_start(va, format);
    const int r = Format(buffer, (size_t)-1, format, va);
    va_end(va);
    return r;
}

int vprintf_(const char *format, va_list va)
{
    return Format(NULL, 0, format, va);
}

int printf_(const char *format, ...)
{
    va_list va;
    va_start(va, format);
    const int r = Format(NULL, 0, format, va);
    va_end(va);
    return r;
}
