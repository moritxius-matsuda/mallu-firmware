#include <string.h>

#include "driver/st7565.h"
#include "font.h"
#include "gfx.h"

// The display memory is 8 rows of 8 pixels ("pages"). One byte = 8 pixels
// on top of each other, bit 0 at the top.
// Page 0 is gStatusLine, pages 1..7 are gFrameBuffer[0..6].
static uint8_t *Page(int page)
{
    return page == 0 ? gStatusLine : gFrameBuffer[page - 1];
}

void GFX_Clear(void)
{
    memset(gStatusLine, 0, sizeof(gStatusLine));
    memset(gFrameBuffer, 0, sizeof(gFrameBuffer));
}

__attribute__((weak)) void GFX_Overlay(void) {}   // main.c draws pop-ups on top of every screen

void GFX_Flush(void)
{
    GFX_Overlay();
    ST7565_BlitStatusLine();
    ST7565_BlitFullScreen();
}

void GFX_Pixel(int x, int y, bool on)
{
    if (x < 0 || x >= GFX_W || y < 0 || y >= GFX_H)
        return;
    uint8_t *p = &Page(y >> 3)[x];
    if (on) *p |=  (1u << (y & 7));
    else    *p &= ~(1u << (y & 7));
}

static bool GetPixel(int x, int y)
{
    if (x < 0 || x >= GFX_W || y < 0 || y >= GFX_H)
        return false;
    return Page(y >> 3)[x] & (1u << (y & 7));
}

void GFX_Fill(int x, int y, int w, int h, bool on)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            GFX_Pixel(i, j, on);
}

void GFX_Invert(int x, int y, int w, int h)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            GFX_Pixel(i, j, !GetPixel(i, j));
}

// draw one column of up to 8 pixels, bit 0 at the top
static void Column(int x, int y, uint8_t bits, int height)
{
    for (int j = 0; j < height; j++, bits >>= 1)
        if (bits & 1)
            GFX_Pixel(x, y + j, true);
}

int GFX_Tiny(int x, int y, const char *s)
{
    for (; *s; s++, x += 4) {
        const unsigned c = (unsigned char)*s;
        if (c < ' ' || c > 127) continue;
        for (int i = 0; i < 3; i++)
            Column(x + i, y, gFont3x5[c - ' '][i], 6);
    }
    return x;
}

int GFX_Small(int x, int y, const char *s)
{
    for (; *s; s++, x += 7) {
        const unsigned c = (unsigned char)*s;
        if (c <= ' ' || c > '~') continue;
        for (int i = 0; i < 6; i++)
            Column(x + i, y, gFontSmall[c - ' ' - 1][i], 8);
    }
    return x;
}

int GFX_Big(int x, int y, const char *s)
{
    for (; *s; s++, x += 8) {
        unsigned c = (unsigned char)*s;
        if (c <= ' ' || c > '~') continue;
        if (c >= 'a') c -= 32;   // the big font has capitals only
        const uint8_t *g = gFontBig[c - ' ' - 1];
        for (int i = 0; i < 7; i++) {
            Column(x + i, y,     g[i],     8);
            Column(x + i, y + 8, g[i + 7], 8);
        }
    }
    return x;
}

void GFX_Frame(int x, int y, int w, int h)
{
    GFX_Fill(x, y, w, 1, true);
    GFX_Fill(x, y + h - 1, w, 1, true);
    GFX_Fill(x, y, 1, h, true);
    GFX_Fill(x + w - 1, y, 1, h, true);
}

void GFX_Art(int x, int y, const uint32_t *rows, int h)
{
    for (int j = 0; j < h; j++)
        for (int i = 0; i < 32; i++)
            if (rows[j] >> i & 1)
                GFX_Pixel(x + i, y + j, true);
}

void GFX_Header(const char *title, const char *left, const char *right)
{
    GFX_Small((GFX_W - GFX_SmallWidth(title)) / 2, 0, title);
    if (left)  GFX_Tiny(1, 1, left);
    if (right) GFX_Tiny(GFX_W - GFX_TinyWidth(right) - 1, 1, right);
    GFX_Fill(0, 9, GFX_W, 2, true);
}
