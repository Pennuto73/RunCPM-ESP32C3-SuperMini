#ifndef VTERM_CORE_H
#define VTERM_CORE_H

// Virtual CP/M screen (80x24) fed by the console output: shown on the LCD and
// sent to a telnet client when it connects (renderAnsi()).
// No Arduino dependencies: unit-tested on the host (tests/display/).
//
// Handled:
//   control  BS, TAB (every 8), LF, CR, BEL (ignored)
//   ADM-3A   ^K up, ^L right, ^Z clear+home, ^^ home, ESC = row+32 col+32
//   VT100/ANSI (BBS)
//            ESC [ n A/B/C/D/E/F, ESC [ r;c H/f, ESC [ n G/`/d, ESC [ n a/e
//            (relative column/row), ESC [ n J (0,1,2,3), ESC [ n K (0,1,2),
//            ESC [ n X (erase chars), ESC [ n L/M (insert/delete line),
//            ESC [ n @/P (insert/delete char), ESC [ n S/T (scroll up/down),
//            ESC [ n b (repeat the last character), ESC [ n I/Z (tabs),
//            ESC [ t;b r (scrolling region: LF, ESC D/M, L/M, S/T inside it),
//            ESC [ s/u and ESC 7/8 (save/restore cursor), ESC D/M/E, ESC c,
//            ESC [ ... m (colours: TermT<true> only, see Attr below),
//            ESC ( 0 / ESC ) 0 / SO / SI: VT100 line-drawing set (ZMC's
//            frames), stored as the code page 437 frame characters.
//            ESC [ ? ... and other private or unknown sequences are ignored, as
//            are ESC P/]/_/^/X strings (up to ESC \\ or BEL), ESC + intermediates
//            (ESC # 8, ESC SP F...) and ESC = when an ESC follows (VT100 keypad).
// Note: ^K and ^L follow the ADM-3A (cursor up/right), not the VT100 (LF), and
// ESC = is the ADM-3A cursor address (the VT100 keypad-mode ESC = is not used).

#include <stdint.h>
#include <string.h>

namespace vt {

static const int COLS = 80;
static const int ROWS = 24;

// Colours of a cell, one byte: bits 0-3 foreground (0-15, ANSI order: black,
// red, green, yellow, blue, magenta, cyan, white, then the bright ones),
// bits 4-6 background (0-7), bit 7 = default foreground (the display's own
// ink; bits 0-3 then hold 7, or 15 when bold). Reverse video is resolved when
// the cell is written: foreground and background swapped.
static const uint8_t ATTR_DEFAULT = 0x87;
static const uint8_t ATTR_DEFFG = 0x80;
static inline uint8_t attrFg(uint8_t a) { return a & 0x0F; }
static inline uint8_t attrBg(uint8_t a) { return (a >> 4) & 0x07; }

// Nearest of the 16 colours for 24-bit RGB (ESC [ 38;2;r;g;b m), and for the
// xterm 256-colour table (ESC [ 38;5;n m): each channel on or off, bright
// when the strongest channel is near full; greys apart. `dark`: only the
// first 8 (backgrounds).
static inline uint8_t nearest16(int r, int g, int b, bool dark) {
	int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
	int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
	if (mx - mn < 32) { // grey
		if (dark)
			return mx < 96 ? 0 : 7;
		return (uint8_t)(mx < 48 ? 0 : mx < 128 ? 8 : mx < 213 ? 7 : 15);
	}
	int lvl = (mx * 2 + 127) / 255; // 0, 1, 2
	if (lvl == 0)
		return 0;
	uint8_t c = (uint8_t)((r * 2 > mx ? 1 : 0) | (g * 2 > mx ? 2 : 0) | (b * 2 > mx ? 4 : 0));
	return (uint8_t)(lvl == 2 && !dark ? c + 8 : c);
}
static inline uint8_t colour256(int n, bool dark) {
	if (n < 16)
		return (uint8_t)(dark ? n & 7 : n);
	if (n < 232) {
		static const uint8_t lv[6] = {0, 95, 135, 175, 215, 255};
		n -= 16;
		return nearest16(lv[n / 36], lv[(n / 6) % 6], lv[n % 6], dark);
	}
	int v = 8 + (n - 232) * 10;
	return nearest16(v, v, v, dark);
}

// VT100 special graphics (ESC ( 0) for 5Fh-7Eh, as code page 437 bytes:
// frames, checkerboard, degree, plus-minus... (0 = the character as it is).
static const uint8_t decGraphics[32] = {
	0x20, 0xFE, 0xB1, 0x00, 0x00, 0x00, 0x00, 0xF8, 0xF1, 0x00, 0x00, 0xD9, 0xBF, 0xDA, 0xC0, 0xC5, // _ ` a-n
	0xC4, 0xC4, 0xC4, 0xC4, 0xC4, 0xC3, 0xB4, 0xC1, 0xC2, 0xB3, 0xF3, 0xF2, 0xE3, 0x00, 0x9C, 0xFA, // o-z { | } ~
};

// Cell colours, kept only by the LCD's terminal (TermT<true>): the copy for
// the telnet redraw (TermT<false>) stores nothing.
template <bool C> struct Attrs {
	uint8_t a[ROWS][COLS];
	uint8_t get(int y, int x) const { return a[y][x]; }
	void set(int y, int x, uint8_t v) { a[y][x] = v; }
	void fill(int y, int x0, int x1, uint8_t v) {
		if (x1 > x0)
			memset(&a[y][x0], v, (size_t)(x1 - x0));
	}
	void fillAll(uint8_t v) { memset(a, v, sizeof(a)); }
	void moveRows(int dst, int src, int n) { memmove(a[dst], a[src], (size_t)n * COLS); }
	void moveCells(int y, int dst, int src, int n) { memmove(&a[y][dst], &a[y][src], (size_t)n); }
};
template <> struct Attrs<false> {
	uint8_t get(int, int) const { return ATTR_DEFAULT; }
	void set(int, int, uint8_t) {}
	void fill(int, int, int, uint8_t) {}
	void fillAll(uint8_t) {}
	void moveRows(int, int, int) {}
	void moveCells(int, int, int, int) {}
};

template <bool COLOR> class TermT {
public:
	char vterm[ROWS][COLS]; // screen text, ' ' = empty
	Attrs<COLOR> attr;      // cell colours (TermT<true> only)
	int cursorX, cursorY;   // 0-based
	uint32_t gen;           // incremented on every change

	TermT() : gen(0) { reset(); }

	void reset() {
		memset(vterm, ' ', sizeof(vterm));
		attr.fillAll(ATTR_DEFAULT);
		cursorX = cursorY = 0;
		savedX = savedY = 0;
		sgrReset();
		savedSgr = sgr;
		g0Graphics = g1Graphics = shiftOut = false;
		marginTop = 0;
		marginBot = ROWS - 1;
		savedG0 = savedG1 = savedShift = false;
		lastCh = ' ';
		wrapPending = false;
		state = S_NORMAL;
		++gen;
	}

	void put(uint8_t c) {
		++gen;
		switch (state) {
		case S_ESC:
			escape(c);
			return;
		case S_CSI:
			csi(c);
			return;
		case S_ADM_ROW:
		case S_ADM_COL:
			if (c < 0x20) { // not an address (VT100 ESC = keypad mode, then ESC...)
				state = S_NORMAL;
				break;
			}
			if (state == S_ADM_ROW) {
				admRow = (int)c - 32;
				state = S_ADM_COL;
			} else {
				moveTo((int)c - 32, admRow);
				state = S_NORMAL;
			}
			return;
		case S_INTER: // ESC, intermediates (20h-2Fh), then one final byte
			if (c == 0x1B)
				state = S_ESC;
			else if (c < 0x20)
				control(c);
			else if (c >= 0x30)
				state = S_NORMAL;
			return;
		case S_STRING: // DCS, OSC, APC, PM, SOS: up to ST (ESC \) or BEL
			if (c == 0x1B)
				state = S_STRING_ESC;
			else if (c == 0x07)
				state = S_NORMAL;
			return;
		case S_STRING_ESC:
			if (c == '\\')
				state = S_NORMAL;
			else
				escape(c);
			return;
		case S_G0:
		case S_G1: // '0' = line drawing, 'B' (and the rest) = ASCII
			(state == S_G0 ? g0Graphics : g1Graphics) = c == '0';
			state = S_NORMAL;
			return;
		default:
			break;
		}
		if (c == 0x1B) {
			state = S_ESC;
			return;
		}
		if (c < 0x20) {
			control(c);
			return;
		}
		if (c == 0x7F) // 80h-FFh are kept: code page 437, drawn by display_render.h
			return;
		if ((shiftOut ? g1Graphics : g0Graphics) && c >= 0x5F && c <= 0x7E && decGraphics[c - 0x5F])
			c = decGraphics[c - 0x5F];
		print(c);
	}

	void puts(const char *s) {
		while (*s)
			put((uint8_t)*s++);
	}

	uint8_t curAttr() const { return sgr.cell; } // colours of the next character

private:
	enum { S_NORMAL, S_ESC, S_CSI, S_ADM_ROW, S_ADM_COL, S_INTER, S_G0, S_G1, S_STRING, S_STRING_ESC };
	static const int MAXP = 16; // ESC [ 38;2;r;g;b;48;2;r;g;b m needs 10
	int state;
	int params[MAXP];
	int nparam;
	bool priv; // ESC [ ? ..., ESC [ > ..., intermediates: not ours
	int admRow;
	int savedX, savedY;
	bool wrapPending;
	uint8_t lastCh; // for ESC [ n b
	int marginTop, marginBot; // scrolling region (ESC [ t;b r), 0-based
	bool g0Graphics, g1Graphics, shiftOut; // ESC ( 0, ESC ) 0, SO
	bool savedG0, savedG1, savedShift;

	// Graphic rendition (ESC [ ... m): what was asked, and the resulting cell
	struct Sgr {
		uint8_t fg, bg;     // 0-15 (fg) / 0-7 (bg)
		bool defFg, bold, reverse;
		uint8_t cell;       // attribute byte for new characters
		uint8_t erase;      // for erased cells: default ink, current background
	} sgr, savedSgr;

	void sgrReset() {
		sgr.fg = 7;
		sgr.bg = 0;
		sgr.defFg = true;
		sgr.bold = sgr.reverse = false;
		sgrUpdate();
	}

	void sgrUpdate() {
		uint8_t fg = sgr.fg;
		if (sgr.bold && fg < 8)
			fg = (uint8_t)(fg + 8);
		uint8_t a = (uint8_t)(fg | (sgr.bg << 4) | (sgr.defFg ? ATTR_DEFFG : 0));
		if (sgr.reverse) // swapped: the ink becomes the background (bright lost)
			a = (uint8_t)(sgr.bg | ((fg & 7) << 4));
		sgr.cell = a;
		sgr.erase = (uint8_t)(ATTR_DEFAULT | (sgr.bg << 4));
	}

	static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

	void print(uint8_t c) {
		if (wrapPending) {
			cursorX = 0;
			lineFeed();
			wrapPending = false;
		}
		vterm[cursorY][cursorX] = (char)c;
		attr.set(cursorY, cursorX, sgr.cell);
		lastCh = c;
		if (cursorX == COLS - 1)
			wrapPending = true; // VT100 deferred wrap
		else
			++cursorX;
	}

	void moveTo(int x, int y) {
		cursorX = clampi(x, 0, COLS - 1);
		cursorY = clampi(y, 0, ROWS - 1);
		wrapPending = false;
	}

	void clearRange(int y, int x0, int x1) { // [x0, x1), current background
		if (x1 > x0) {
			memset(&vterm[y][x0], ' ', (size_t)(x1 - x0));
			attr.fill(y, x0, x1, sgr.erase);
		}
	}

	void clearAll(uint8_t a) {
		memset(vterm, ' ', sizeof(vterm));
		attr.fillAll(a);
	}

	// Rows top..bot move up by n (one copy: this runs with the interrupts
	// off, displayPutch()), the n rows at the bottom are cleared.
	void scrollUp(int top, int bot, int n = 1) {
		int h = bot - top + 1;
		if (n > h)
			n = h;
		if (n < h) {
			memmove(vterm[top], vterm[top + n], (size_t)(h - n) * COLS);
			attr.moveRows(top, top + n, h - n);
		}
		for (int y = bot - n + 1; y <= bot; ++y)
			clearRange(y, 0, COLS);
	}

	void scrollDown(int top, int bot, int n = 1) { // rows top..bot move down by n
		int h = bot - top + 1;
		if (n > h)
			n = h;
		if (n < h) {
			memmove(vterm[top + n], vterm[top], (size_t)(h - n) * COLS);
			attr.moveRows(top + n, top, h - n);
		}
		for (int y = top; y < top + n; ++y)
			clearRange(y, 0, COLS);
	}

	void lineFeed() { // at the bottom margin the scrolling region scrolls
		if (cursorY == marginBot)
			scrollUp(marginTop, marginBot);
		else if (cursorY < ROWS - 1)
			++cursorY;
	}

	void saveCursor() {
		savedX = cursorX;
		savedY = cursorY;
		savedSgr = sgr;
		savedG0 = g0Graphics;
		savedG1 = g1Graphics;
		savedShift = shiftOut;
	}

	void restoreCursor() {
		moveTo(savedX, savedY);
		sgr = savedSgr;
		g0Graphics = savedG0;
		g1Graphics = savedG1;
		shiftOut = savedShift;
	}
	void control(uint8_t c) {
		switch (c) {
		case 0x08: // BS
			if (cursorX > 0)
				--cursorX;
			wrapPending = false;
			break;
		case 0x09: // TAB
			moveTo(((cursorX / 8) + 1) * 8, cursorY);
			break;
		case 0x0A: // LF
			lineFeed();
			wrapPending = false;
			break;
		case 0x0B: // ^K ADM-3A cursor up
			moveTo(cursorX, cursorY - 1);
			break;
		case 0x0C: // ^L ADM-3A cursor right
			moveTo(cursorX + 1, cursorY);
			break;
		case 0x0D: // CR
			cursorX = 0;
			wrapPending = false;
			break;
		case 0x1A: // ^Z ADM-3A clear screen
			clearAll(ATTR_DEFAULT);
			moveTo(0, 0);
			break;
		case 0x1E: // ^^ ADM-3A home
			moveTo(0, 0);
			break;
		case 0x0E: // SO: G1 set
			shiftOut = true;
			break;
		case 0x0F: // SI: G0 set
			shiftOut = false;
			break;
		default: // BEL and the rest: ignored
			break;
		}
	}

	void escape(uint8_t c) {
		state = S_NORMAL;
		switch (c) {
		case '[':
			state = S_CSI;
			nparam = 0;
			priv = false;
			for (int i = 0; i < MAXP; ++i)
				params[i] = 0;
			break;
		case '=':
			state = S_ADM_ROW;
			break;
		case 'D': // index
			lineFeed();
			wrapPending = false;
			break;
		case 'M': // reverse index
			if (cursorY == marginTop)
				scrollDown(marginTop, marginBot);
			else if (cursorY > 0)
				--cursorY;
			wrapPending = false;
			break;
		case 'E': // next line
			cursorX = 0;
			lineFeed();
			wrapPending = false;
			break;
		case '7':
			saveCursor();
			break;
		case '8':
			restoreCursor();
			break;
		case 'c':
			reset();
			break;
		case '(':
			state = S_G0;
			break;
		case ')':
			state = S_G1;
			break;
		case 'P': // DCS
		case ']': // OSC (window title, palette...)
		case '_': // APC (SyncTERM queries)
		case '^': // PM
		case 'X': // SOS
			state = S_STRING; // text up to ESC \ or BEL: not shown
			break;
		case 0x1B:
			state = S_ESC;
			break;
		default:
			if (c >= 0x20 && c < 0x30) // ESC # 8, ESC SP F, ESC * 0, ESC % G...: one more byte at least
				state = S_INTER;
			else if (c < 0x20) // a control inside the sequence is executed
				control(c);
			// ESC > and the other final bytes: ignored
			break;
		}
	}

	int param(int i, int def) const {
		int v = i < nparam ? params[i] : 0;
		return v == 0 ? def : v;
	}

	void csi(uint8_t c) {
		if (c >= '0' && c <= '9') {
			if (nparam == 0)
				nparam = 1;
			if (nparam <= MAXP && params[nparam - 1] < 1000)
				params[nparam - 1] = params[nparam - 1] * 10 + (c - '0');
			return;
		}
		if (c == ';' || c == ':') { // ':' separates sub-parameters (38:5:n)
			if (nparam == 0)
				nparam = 1;
			if (nparam < MAXP)
				++nparam;
			else
				nparam = MAXP + 1; // extra parameters are dropped
			return;
		}
		if (c == 0x1B) {
			state = S_ESC;
			return;
		}
		if (c < 0x20) { // controls inside a sequence are executed
			control(c);
			return;
		}
		if (c < 0x40) { // '?', '>', '=', '<' and intermediates: not for us
			priv = true;
			return;
		}
		if (nparam > MAXP)
			nparam = MAXP;
		state = S_NORMAL;
		if (priv) // ESC [ ? 25 l, ESC [ > c, ESC [ 2 SP q, ...: ignored
			return;
		int n = param(0, 1);
		switch (c) {
		case 'A':
			moveTo(cursorX, cursorY - n);
			break;
		case 'B':
		case 'e': // VPR
			moveTo(cursorX, cursorY + n);
			break;
		case 'C':
		case 'a': // HPR
			moveTo(cursorX + n, cursorY);
			break;
		case 'D':
			moveTo(cursorX - n, cursorY);
			break;
		case 'E': // next line
			moveTo(0, cursorY + n);
			break;
		case 'F': // previous line
			moveTo(0, cursorY - n);
			break;
		case 'H':
		case 'f':
			moveTo(param(1, 1) - 1, param(0, 1) - 1);
			break;
		case 'G':
		case '`': // HPA
			moveTo(n - 1, cursorY);
			break;
		case 'd':
			moveTo(cursorX, n - 1);
			break;
		case 'I': // forward tabs
			moveTo(((cursorX / 8) + (n < COLS ? n : COLS)) * 8, cursorY);
			break;
		case 'Z': // backward tabs
			moveTo(((cursorX + 7) / 8 - (n < COLS ? n : COLS)) * 8, cursorY);
			break;
		case 'J': {
			int mode = nparam ? params[0] : 0;
			if (mode == 0) {
				clearRange(cursorY, cursorX, COLS);
				for (int y = cursorY + 1; y < ROWS; ++y)
					clearRange(y, 0, COLS);
			} else if (mode == 1) {
				for (int y = 0; y < cursorY; ++y)
					clearRange(y, 0, COLS);
				clearRange(cursorY, 0, cursorX + 1);
			} else if (mode == 2 || mode == 3) {
				clearAll(sgr.erase);
			}
			break;
		}
		case 'K': {
			int mode = nparam ? params[0] : 0;
			if (mode == 0)
				clearRange(cursorY, cursorX, COLS);
			else if (mode == 1)
				clearRange(cursorY, 0, cursorX + 1);
			else if (mode == 2)
				clearRange(cursorY, 0, COLS);
			break;
		}
		case 'X': // erase chars, the cursor stays
			clearRange(cursorY, cursorX, cursorX + (n > COLS - cursorX ? COLS - cursorX : n));
			wrapPending = false;
			break;
		case 'L': // insert lines: inside the scrolling region only
			if (cursorY >= marginTop && cursorY <= marginBot)
				scrollDown(cursorY, marginBot, n);
			wrapPending = false;
			break;
		case 'M':
			if (cursorY >= marginTop && cursorY <= marginBot)
				scrollUp(cursorY, marginBot, n);
			wrapPending = false;
			break;
		case 'S': // scroll the region up, the cursor stays
			scrollUp(marginTop, marginBot, n);
			break;
		case 'T': // scroll down
			scrollDown(marginTop, marginBot, n);
			break;
		case 'r': { // scrolling region (DECSTBM), then the cursor goes home
			int t = param(0, 1) - 1, b = param(1, ROWS) - 1;
			if (b > ROWS - 1)
				b = ROWS - 1;
			if (t < b) {
				marginTop = t;
				marginBot = b;
			}
			moveTo(0, 0);
			break;
		}
		case 'P': { // delete chars
			int k = n > COLS - cursorX ? COLS - cursorX : n;
			memmove(&vterm[cursorY][cursorX], &vterm[cursorY][cursorX + k], (size_t)(COLS - cursorX - k));
			attr.moveCells(cursorY, cursorX, cursorX + k, COLS - cursorX - k);
			clearRange(cursorY, COLS - k, COLS);
			wrapPending = false;
			break;
		}
		case '@': { // insert blanks
			int k = n > COLS - cursorX ? COLS - cursorX : n;
			memmove(&vterm[cursorY][cursorX + k], &vterm[cursorY][cursorX], (size_t)(COLS - cursorX - k));
			attr.moveCells(cursorY, cursorX + k, cursorX, COLS - cursorX - k);
			clearRange(cursorY, cursorX, cursorX + k);
			wrapPending = false;
			break;
		}
		case 'b': // repeat the last character
			for (int i = 0; i < n && i < ROWS * COLS; ++i)
				print(lastCh);
			break;
		case 's': // ANSI.SYS: the position only (ESC 7 saves the colours too)
			savedX = cursorX;
			savedY = cursorY;
			break;
		case 'u':
			moveTo(savedX, savedY);
			break;
		case 'm':
			setRendition();
			break;
		default: // h, l, n, c, q, ...: ignored
			break;
		}
	}

	void setRendition() {
		if (nparam == 0)
			nparam = 1; // ESC [ m = ESC [ 0 m
		for (int i = 0; i < nparam; ++i) {
			int p = params[i];
			if (p == 0) {
				sgrReset();
			} else if (p == 1) {
				sgr.bold = true;
			} else if (p == 22) {
				sgr.bold = false;
			} else if (p == 7) {
				sgr.reverse = true;
			} else if (p == 27) {
				sgr.reverse = false;
			} else if (p >= 30 && p <= 37) {
				sgr.fg = (uint8_t)(p - 30);
				sgr.defFg = false;
			} else if (p == 39) {
				sgr.fg = 7;
				sgr.defFg = true;
			} else if (p >= 40 && p <= 47) {
				sgr.bg = (uint8_t)(p - 40);
			} else if (p == 49) {
				sgr.bg = 0;
			} else if (p >= 90 && p <= 97) {
				sgr.fg = (uint8_t)(p - 90 + 8);
				sgr.defFg = false;
			} else if (p >= 100 && p <= 107) {
				sgr.bg = (uint8_t)(p - 100); // 8 background colours only
			} else if ((p == 38 || p == 48) && i + 1 < nparam) {
				uint8_t col;
				if (params[i + 1] == 5 && i + 2 < nparam) {
					col = colour256(params[i + 2], p == 48);
					i += 2;
				} else if (params[i + 1] == 2 && i + 4 < nparam) {
					col = nearest16(params[i + 2], params[i + 3], params[i + 4], p == 48);
					i += 4;
				} else {
					break; // malformed: the rest is unreliable
				}
				if (p == 38) {
					sgr.fg = col;
					sgr.defFg = false;
				} else {
					sgr.bg = col;
				}
			} // 2, 3, 4, 5, 8, 9, 23-25, ...: ignored
		}
		sgrUpdate();
	}
};

// Pixels lit for one character cell in the 1x2 px overview map:
// 0 = blank, 1 = lowercase / light punctuation (lower pixel), 2 = the rest.
static inline uint8_t miniDensity(char c) {
	if (c == ' ' || c == 0)
		return 0;
	if (c >= 'a' && c <= 'z')
		return 1;
	if (strchr(".,'`:;-_\"~", c) != NULL)
		return 1;
	return 2;
}

// Clamp a window origin so that a window of `size` cells fits in `total`.
static inline int clampOrigin(int v, int size, int total) {
	int max = total - size;
	if (max < 0)
		max = 0;
	return v < 0 ? 0 : (v > max ? max : v);
}

// Window that follows the cursor: vertically the cursor on the window's last
// row (the top rows while the output is still short), horizontally the
// leftmost window that shows the cursor (column 0 while the cursor is in
// the first `cols` columns). It does not depend on where the window was, so
// following starts on the prompt also after the lever moved the window.
static inline void followCursor(int cx, int cy, int cols, int rows, int *ox, int *oy) {
	*oy = clampOrigin(cy - rows + 1, rows, ROWS);
	*ox = clampOrigin(cx - cols + 1, cols, COLS);
}

// Who places the window: the cursor (follow) or the joystick. A click
// toggles between the two and comes back to the place the window had when
// following started; moving the lever while following keeps the window
// where it is and drops that place.
struct WindowMode {
	enum { FOLLOWING = 1, RESTORED = 2, STAYS = 3 };
	bool follow, saved;
	int savedX, savedY;

	explicit WindowMode(bool followAtBoot) : follow(followAtBoot), saved(false), savedX(0), savedY(0) {}

	// Button click; *x, *y = window origin. Returns what happened.
	int click(int *x, int *y) {
		if (!follow) {
			savedX = *x;
			savedY = *y;
			saved = true;
			follow = true;
			return FOLLOWING;
		}
		follow = false;
		if (saved) {
			*x = savedX;
			*y = savedY;
			saved = false;
			return RESTORED;
		}
		return STAYS;
	}

	// Lever moved: true if this stopped following.
	bool moved(void) {
		if (!follow)
			return false;
		follow = false;
		saved = false;
		return true;
	}
};

typedef TermT<false> Term;     // text only: the telnet redraw copy
typedef TermT<true> ColorTerm; // with cell colours: the LCD

// The screen as an ANSI/VT100 byte stream, to redraw it on a terminal that
// connects late: clear, the rows up to the last non-blank one (trailing spaces
// trimmed, CR LF between rows), then the cursor position. Never ends with a
// line feed, so the terminal does not scroll. `cap` should be REPLAY_MAX.
static const size_t REPLAY_MAX = 7 + ROWS * (COLS + 2) + 10;
template <bool C> static inline size_t renderAnsi(const TermT<C> &t, char *out, size_t cap) {
	if (cap < REPLAY_MAX)
		return 0;
	size_t n = 0;
	memcpy(out, "\x1b[H\x1b[2J", 7);
	n = 7;
	int last = -1; // last row with text
	for (int y = 0; y < ROWS; ++y)
		for (int x = 0; x < COLS; ++x)
			if (t.vterm[y][x] != ' ')
				last = y;
	for (int y = 0; y <= last; ++y) {
		if (y > 0) {
			out[n++] = '\r';
			out[n++] = '\n';
		}
		int len = COLS;
		while (len > 0 && t.vterm[y][len - 1] == ' ')
			--len;
		memcpy(out + n, t.vterm[y], (size_t)len);
		n += (size_t)len;
	}
	// ESC [ row ; col H, 1-based: at most 10 bytes
	int r = t.cursorY + 1, c = t.cursorX + 1;
	out[n++] = '\x1b';
	out[n++] = '[';
	if (r >= 10)
		out[n++] = (char)('0' + r / 10);
	out[n++] = (char)('0' + r % 10);
	out[n++] = ';';
	if (c >= 10)
		out[n++] = (char)('0' + c / 10);
	out[n++] = (char)('0' + c % 10);
	out[n++] = 'H';
	return n;
}

} // namespace vt

#endif // VTERM_CORE_H
