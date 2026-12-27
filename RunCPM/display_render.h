#ifndef DISPLAY_RENDER_H
#define DISPLAY_RENDER_H

// Drawing of the LCD console on a U8g2 buffer, with the U8g2 C API only, so
// the same code runs on the board (display_term.h) and on the host
// (tests/display/preview.cpp renders it to an image).
// The caller includes U8g2 (U8g2lib.h or clib/u8g2.h) before this file.

#include "vterm_core.h"

namespace drender {

typedef char Screen[vt::ROWS][vt::COLS];
typedef uint8_t AttrScreen[vt::ROWS][vt::COLS]; // cell colours (vt::Attrs)

// Monochrome displays: a cell with a background colour (also reverse video:
// menu bars, selections, ANSI pictures) is drawn in negative. A character in
// the colour of its background is not drawn, as on a colour terminal.
static inline bool attrNegative(uint8_t a) { return vt::attrBg(a) != 0; }
static inline bool attrHidden(uint8_t a) { return !(a & vt::ATTR_DEFFG) && vt::attrFg(a) == vt::attrBg(a); }

struct Window {
	int x, y;         // top-left cell of the window in the 80x24 screen
	int cols, rows;   // window size in cells (VIEW_COLS x VIEW_ROWS)
	int cellW, cellH; // font cell in pixels
	const uint8_t *font;
};

// Bytes 80h-FFh are the IBM PC character set (code page 437), as BBSes
// send it: letters from the font's Latin-1 half (0 = drawn below), others
// as the nearest ASCII letter.
static const uint8_t cp437Glyph[128] = {
	0xC7, 0xFC, 0xE9, 0xE2, 0xE4, 0xE0, 0xE5, 0xE7, 0xEA, 0xEB, 0xE8, 0xEF, 0xEE, 0xEC, 0xC4, 0xC5,
	0xC9, 0xE6, 0xC6, 0xF4, 0xF6, 0xF2, 0xFB, 0xF9, 0xFF, 0xD6, 0xDC, 0xA2, 0xA3, 0xA5, 0x50, 0x66,
	0xE1, 0xED, 0xF3, 0xFA, 0xF1, 0xD1, 0xAA, 0xBA, 0xBF, 0xAC, 0xAC, 0xBD, 0xBC, 0xA1, 0xAB, 0xBB,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x61, 0xDF, 0x47, 0x6E, 0x45, 0x6F, 0xB5, 0x74, 0x4F, 0x4F, 0x4F, 0x64, 0x38, 0x6F, 0x65, 0x6E,
	0x3D, 0xB1, 0x3E, 0x3C, 0x7C, 0x7C, 0xF7, 0x7E, 0xB0, 0xB7, 0xB7, 0x76, 0x6E, 0xB2, 0x00, 0x00,
};

// Frame characters B3h-DAh: the lines leaving the centre of the cell
// (1 up, 2 down, 4 left, 8 right). Double lines are drawn single: the
// cells are 4-6 pixels wide.
static const uint8_t cp437Arms[40] = {
	0x03, 0x07, 0x07, 0x07, 0x06, 0x06, 0x07, 0x03, 0x06, 0x05, 0x05, 0x05, 0x06, // B3-BF
	0x09, 0x0D, 0x0E, 0x0B, 0x0C, 0x0F, 0x0B, 0x0B, 0x09, 0x0A, 0x0D, 0x0E, 0x0B, 0x0C, 0x0F, 0x0D, // C0-CF
	0x0D, 0x0E, 0x0E, 0x09, 0x09, 0x0A, 0x0A, 0x0F, 0x0F, 0x05, 0x0A, // D0-DA
};

// One cell at pixel (x, y), w x h. The font is set and positioned at the top.
static inline void drawCell(u8g2_t *g, int x, int y, int w, int h, uint8_t ch) {
	if (ch < 0x80) {
		if (ch > ' ' && ch < 0x7F)
			u8g2_DrawGlyph(g, (u8g2_uint_t)x, (u8g2_uint_t)y, ch);
		return;
	}
	if (cp437Glyph[ch - 0x80]) {
		u8g2_DrawGlyph(g, (u8g2_uint_t)x, (u8g2_uint_t)y, cp437Glyph[ch - 0x80]);
		return;
	}
	const int cx = x + (w - 1) / 2, cy = y + (h - 1) / 2;
	if (ch >= 0xB3 && ch <= 0xDA) {
		uint8_t a = cp437Arms[ch - 0xB3];
		if (a & 1)
			u8g2_DrawVLine(g, (u8g2_uint_t)cx, (u8g2_uint_t)y, (u8g2_uint_t)(cy - y + 1));
		if (a & 2)
			u8g2_DrawVLine(g, (u8g2_uint_t)cx, (u8g2_uint_t)cy, (u8g2_uint_t)(y + h - cy));
		if (a & 4)
			u8g2_DrawHLine(g, (u8g2_uint_t)x, (u8g2_uint_t)cy, (u8g2_uint_t)(cx - x + 1));
		if (a & 8)
			u8g2_DrawHLine(g, (u8g2_uint_t)cx, (u8g2_uint_t)cy, (u8g2_uint_t)(x + w - cx));
		return;
	}
	switch (ch) {
	case 0xB0: // light, medium, dark shade: dot patterns on the display grid
	case 0xB1:
	case 0xB2:
		for (int py = y; py < y + h; ++py)
			for (int px = x; px < x + w; ++px) {
				bool on = ch == 0xB0 ? !(px & 1) && !(py & 1) : ch == 0xB1 ? !((px + py) & 1) : (px & 1) || (py & 1);
				if (on)
					u8g2_DrawPixel(g, (u8g2_uint_t)px, (u8g2_uint_t)py);
			}
		break;
	case 0xDB: u8g2_DrawBox(g, (u8g2_uint_t)x, (u8g2_uint_t)y, (u8g2_uint_t)w, (u8g2_uint_t)h); break;
	case 0xDC: u8g2_DrawBox(g, (u8g2_uint_t)x, (u8g2_uint_t)(y + h / 2), (u8g2_uint_t)w, (u8g2_uint_t)(h - h / 2)); break;
	case 0xDD: u8g2_DrawBox(g, (u8g2_uint_t)x, (u8g2_uint_t)y, (u8g2_uint_t)(w / 2), (u8g2_uint_t)h); break;
	case 0xDE: u8g2_DrawBox(g, (u8g2_uint_t)(x + w / 2), (u8g2_uint_t)y, (u8g2_uint_t)(w - w / 2), (u8g2_uint_t)h); break;
	case 0xDF: u8g2_DrawBox(g, (u8g2_uint_t)x, (u8g2_uint_t)y, (u8g2_uint_t)w, (u8g2_uint_t)(h / 2)); break;
	case 0xFE: // small square
		u8g2_DrawBox(g, (u8g2_uint_t)(x + w / 4), (u8g2_uint_t)(y + h / 4), (u8g2_uint_t)((w + 1) / 2), (u8g2_uint_t)((h + 1) / 2));
		break;
	default: // FFh: non-breaking space
		break;
	}
}

// Normal mode: the window, with a blinking block cursor (XOR). With `attrs`
// (monochrome displays) the cells with a background are drawn in negative;
// without, the text only (the ST7789 colours the pixels itself).
static inline void drawNormal(u8g2_t *g, const Screen &s, int curX, int curY, const Window &w, bool cursorOn,
                              const AttrScreen *attrs = 0) {
	u8g2_SetFont(g, w.font);
	u8g2_SetFontRefHeightAll(g); // the top of the cell is the top of the tallest glyph (accented capitals)
	u8g2_SetFontPosTop(g);
	u8g2_SetDrawColor(g, 1);
	for (int r = 0; r < w.rows; ++r) {
		const char *line = s[w.y + r] + w.x;
		const uint8_t *al = attrs ? (*attrs)[w.y + r] + w.x : 0;
		for (int c = 0; c < w.cols; ++c) {
			const int x = c * w.cellW, y = r * w.cellH;
			if (al && attrNegative(al[c])) {
				u8g2_DrawBox(g, (u8g2_uint_t)x, (u8g2_uint_t)y, (u8g2_uint_t)w.cellW, (u8g2_uint_t)w.cellH);
				if (!attrHidden(al[c])) {
					u8g2_SetDrawColor(g, 0);
					drawCell(g, x, y, w.cellW, w.cellH, (uint8_t)line[c]);
					u8g2_SetDrawColor(g, 1);
				}
			} else if (!al || !attrHidden(al[c])) {
				drawCell(g, x, y, w.cellW, w.cellH, (uint8_t)line[c]);
			}
		}
	}
	int cx = curX - w.x, cy = curY - w.y;
	if (cursorOn && cx >= 0 && cx < w.cols && cy >= 0 && cy < w.rows) {
		u8g2_SetDrawColor(g, 2); // XOR: the character under the cursor stays readable
		u8g2_DrawBox(g, (u8g2_uint_t)(cx * w.cellW), (u8g2_uint_t)(cy * w.cellH), (u8g2_uint_t)w.cellW, (u8g2_uint_t)w.cellH);
		u8g2_SetDrawColor(g, 1);
	}
}

// Overview mode: the whole 80x24 screen as an 80x48 px map (1x2 px per cell)
// centred on the display, with the window (selX, selY, cols x rows) as an XOR
// rectangle and the cursor as a blinking 1x2 px mark.
static inline void drawOverview(u8g2_t *g, const Screen &s, int curX, int curY, int dispW, int dispH,
                                int selX, int selY, int cols, int rows, bool cursorOn) {
	// Map scale: each cell is ms x 2ms pixels, 1x2 on the 128x64 display,
	// larger when the display has room (ST7789 at scale 1: 2x4).
	int ms = (dispW - 2) / vt::COLS;
	if ((dispH - 2) / (vt::ROWS * 2) < ms)
		ms = (dispH - 2) / (vt::ROWS * 2);
	if (ms < 1)
		ms = 1;
	const int cw = ms, ch = 2 * ms, half = ms;
	const int mw = vt::COLS * cw, mh = vt::ROWS * ch;
	const int mx = (dispW - mw) / 2;
	const int my = (dispH - mh) / 2;
	u8g2_SetDrawColor(g, 1);
	u8g2_DrawFrame(g, (u8g2_uint_t)(mx - 1), (u8g2_uint_t)(my - 1), (u8g2_uint_t)(mw + 2), (u8g2_uint_t)(mh + 2));
	for (int y = 0; y < vt::ROWS; ++y) {
		for (int x = 0; x < vt::COLS; ++x) {
			uint8_t d = vt::miniDensity(s[y][x]);
			if (d == 0)
				continue;
			// density 1: lower half of the cell; density 2: whole cell
			const int top = (d == 2) ? 0 : half;
			u8g2_DrawBox(g, (u8g2_uint_t)(mx + x * cw), (u8g2_uint_t)(my + y * ch + top), (u8g2_uint_t)cw,
			             (u8g2_uint_t)(ch - top));
		}
	}
	u8g2_SetDrawColor(g, 2); // XOR: the rectangle stays visible over text
	u8g2_DrawFrame(g, (u8g2_uint_t)(mx + selX * cw), (u8g2_uint_t)(my + selY * ch), (u8g2_uint_t)(cols * cw),
	               (u8g2_uint_t)(rows * ch));
	if (cursorOn)
		u8g2_DrawBox(g, (u8g2_uint_t)(mx + curX * cw), (u8g2_uint_t)(my + curY * ch), (u8g2_uint_t)cw, (u8g2_uint_t)ch);
	u8g2_SetDrawColor(g, 1);
}

} // namespace drender

#endif // DISPLAY_RENDER_H
