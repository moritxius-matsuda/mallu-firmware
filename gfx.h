/* Drawing on the 128 x 64 display, pixel by pixel.
 * Draw into the buffer, then GFX_Flush() sends it to the screen.
 */
#ifndef GFX_H_INCLUDED
#define GFX_H_INCLUDED

#include <stdbool.h>
#include <stdint.h>

#define GFX_W 128
#define GFX_H 64

void GFX_Clear(void);
void GFX_Flush(void);
void GFX_Overlay(void);   // drawn by GFX_Flush on top of every screen (pop-ups)

void GFX_Pixel(int x, int y, bool on);
void GFX_Fill(int x, int y, int w, int h, bool on);
void GFX_Invert(int x, int y, int w, int h);

void GFX_Frame(int x, int y, int w, int h);              // 1 px outline
void GFX_Art(int x, int y, const uint32_t *rows, int h);   // picture: one word per row, bit i = pixel x + i
void GFX_Header(const char *title, const char *left, const char *right);   // title bar, y 0..10

// text: x/y = top left corner, return value = x after the last character
int GFX_Tiny (int x, int y, const char *s);   // 3x5,  4 px per character
int GFX_Small(int x, int y, const char *s);   // 6x8,  7 px per character
int GFX_Big  (int x, int y, const char *s);   // 7x13, 8 px per character

static inline int GFX_TinyWidth (const char *s) { int n = 0; while (s[n]) n++; return n ? n * 4 - 1 : 0; }
static inline int GFX_SmallWidth(const char *s) { int n = 0; while (s[n]) n++; return n ? n * 7 - 1 : 0; }
static inline int GFX_BigWidth  (const char *s) { int n = 0; while (s[n]) n++; return n ? n * 8 - 1 : 0; }

#endif
