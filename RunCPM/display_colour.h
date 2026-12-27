#ifndef DISPLAY_COLOUR_H
#define DISPLAY_COLOUR_H

// Colours of the ST7789 console: U8g2 draws the text in one colour on a
// monochrome canvas (u8g2_canvas.h); when the tiles are sent, each panel pixel
// gets the colours of the console cell it belongs to (vt::Attrs): lit pixels
// the cell's ink, the others its background. Rotation is done by U8g2, so a
// panel pixel is first taken back to the logical (rotated) picture.
// No Arduino dependencies: used by display_st7789.h and by the host preview
// (tests/display/preview.cpp).

#include "vterm_core.h"

namespace dcolour {

// The 16 ANSI colours in RGB565 (the usual PC/CGA ones). Black is the
// display's background colour and the default ink its text colour (board
// file: DISPLAY_ST7789_BG / _FG).
static const uint16_t ansi565[16] = {
    0x0000, 0xA800, 0x0540, 0xAAA0, 0x0015, 0xA815, 0x0555, 0xAD55, // black red green brown blue magenta cyan grey
    0x52AA, 0xFAAA, 0x57EA, 0xFFEA, 0x52BF, 0xFABF, 0x57FF, 0xFFFF, // bright versions
};

static const int MAXD = 240; // logical side, at most

// Bold in the default ink (ESC [ 1 m with no colour, as TE and Turbo Pascal
// use it): white, or bright yellow if the ink is already white, unless the
// board file sets DISPLAY_ST7789_FG_BOLD.
static inline uint16_t boldInk(uint16_t fg) { return fg == 0xFFFF ? 0xFFE0 : 0xFFFF; }

struct Map {
	uint16_t defFg, defBg, defBold;
	bool on;                       // false: everything in the default colours (overview)
	int side, rot;                 // logical side (square canvas), 0/90/180/270
	int cols, rows, cellW, cellH;  // window
	uint8_t colOf[MAXD], rowOf[MAXD]; // logical x/y -> window column/row, 0xFF = none
	uint8_t cells[vt::ROWS][vt::COLS]; // window colours of the last prepare()

	void colours(uint8_t a, uint16_t *fg, uint16_t *bg) const {
		uint8_t f = vt::attrFg(a), b = vt::attrBg(a);
		if (a & vt::ATTR_DEFFG) // default ink: bits 0-3 are 15 when bold
			*fg = (f & 8) ? defBold : defFg;
		else
			*fg = f == 0 ? defBg : ansi565[f];
		*bg = b == 0 ? defBg : ansi565[b];
	}

	// Colours of the cell under panel pixel (px, py) of the canvas.
	uint8_t attrAt(int px, int py) const {
		if (!on)
			return vt::ATTR_DEFAULT;
		int lx, ly; // inverse of U8g2's u8g2_draw_l90_r1/r2/r3
		switch (rot) {
		case 90: lx = py; ly = side - 1 - px; break;
		case 180: lx = side - 1 - px; ly = side - 1 - py; break;
		case 270: lx = side - 1 - py; ly = px; break;
		default: lx = px; ly = py; break;
		}
		if (lx < 0 || ly < 0 || lx >= side || ly >= side)
			return vt::ATTR_DEFAULT;
		uint8_t c = colOf[lx], r = rowOf[ly];
		return (c == 0xFF || r == 0xFF) ? vt::ATTR_DEFAULT : cells[r][c];
	}

	// Panel tile rows (bit n = pixel rows 8n..8n+7) holding cell (c, r).
	uint32_t cellRows(int c, int r) const {
		int a0, a1; // logical span that becomes the panel's y
		if (rot == 90 || rot == 270) {
			a0 = c * cellW;
			a1 = a0 + cellW - 1;
		} else {
			a0 = r * cellH;
			a1 = a0 + cellH - 1;
		}
		int y0 = a0, y1 = a1;
		if (rot == 180 || rot == 270) {
			y0 = side - 1 - a1;
			y1 = side - 1 - a0;
		}
		uint32_t m = 0;
		for (int t = y0 / 8; t <= y1 / 8 && t < 32; ++t)
			m |= 1UL << t;
		return m;
	}

	// Before each frame: the window and its colours. Returns the panel tile
	// rows whose colours changed (to be sent even if their pixels did not).
	uint32_t prepare(const uint8_t (*attrs)[vt::COLS], int winX, int winY, int nCols, int nRows, int cw, int chH,
	                 int sideIn, int rotIn, bool onIn) {
		bool layout = onIn != on || sideIn != side || rotIn != rot || nCols != cols || nRows != rows ||
		              cw != cellW || chH != cellH;
		uint32_t dirty = 0;
		if (layout) {
			on = onIn;
			side = sideIn > MAXD ? MAXD : sideIn;
			rot = rotIn;
			cols = nCols;
			rows = nRows;
			cellW = cw;
			cellH = chH;
			for (int i = 0; i < MAXD; ++i) {
				int c = i / cellW, r = i / cellH;
				colOf[i] = (uint8_t)(i < side && c < cols ? c : 0xFF);
				rowOf[i] = (uint8_t)(i < side && r < rows ? r : 0xFF);
			}
			dirty = 0xFFFFFFFFUL;
		}
		if (!on)
			return dirty;
		for (int r = 0; r < rows; ++r)
			for (int c = 0; c < cols; ++c) {
				uint8_t a = attrs[winY + r][winX + c];
				if (a != cells[r][c]) {
					cells[r][c] = a;
					dirty |= cellRows(c, r);
				}
			}
		return dirty;
	}

	// New default colours, the layout stays.
	void setInk(uint16_t fg, uint16_t bg, uint16_t bold) {
		defFg = fg;
		defBg = bg;
		defBold = bold;
	}

	// bold < 0: boldInk(fg)
	void begin(uint16_t fg, uint16_t bg, long bold = -1) {
		defFg = fg;
		defBg = bg;
		defBold = bold < 0 ? boldInk(fg) : (uint16_t)bold;
		on = false;
		side = rot = cols = rows = cellW = cellH = 0;
		memset(cells, vt::ATTR_DEFAULT, sizeof(cells));
	}
};

} // namespace dcolour

#endif // DISPLAY_COLOUR_H
