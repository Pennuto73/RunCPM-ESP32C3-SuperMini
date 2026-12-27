#ifndef DISPLAY_ST7789_H
#define DISPLAY_ST7789_H

// Square colour TFTs, drawn by U8g2 in page mode on a small monochrome
// buffer (u8g2_canvas.h), DISPLAY_TFT_PAGE_ROWS tile rows (8 pixel rows
// each) at a time; each page is sent coloured: each pixel with the ANSI
// colours of its console cell (display_colour.h), or all in
// DISPLAY_TFT_FG/_BG with DISPLAY_TFT_NO_COLOURS (then cells with a
// background are drawn in negative, as on the monochrome displays).
// Included by display_term.h. Two panels:
//
// - DISPLAY_TYPE_ST7789: 240x240 IPS without a CS pin (e.g. GMT130 1.3").
//   No CS: the display would take any SPI traffic as its own. So it does not
//   share the clock with the SD: its SCL is wired to GPIO20 (the Nokia's
//   SCE) and only during a display transaction the SPI clock signal is moved
//   there from GPIO4 (GPIO matrix), then moved back. MOSI (GPIO6) stays
//   shared: without clock edges the display ignores it. Idle levels are kept
//   so that no stray edge reaches the display (SPI mode 3: clock idles high).
//   Wiring: SCK (SCL) -> GPIO20, SDA -> GPIO6, RES -> GPIO9, DC -> GPIO21,
//           BLK -> 3V3 or unconnected, VCC -> 3V3, GND. Nothing on GPIO4.
// - DISPLAY_TYPE_ST7735: 128x128 ST7735S with CS, on the shared SPI bus
//   like the Nokia: CS -> GPIO20, A0 (DC) -> GPIO21, RESET -> GPIO9, SDA ->
//   GPIO6, SCK -> GPIO4, LED -> 3V3. The 128x128 picture sits in the
//   controller's 132x162 memory at an offset (DISPLAY_ST7735_X/Y_OFFSET).
// - DISPLAY_TYPE_ILI9163: 128x128 ILI9163C with CS (e.g. the red "1.44'
//   SPI 128*128 V1.1"), wired like the ST7735. Memory 128x160, the panel
//   on rows 32..159 (DISPLAY_ILI9163_X/Y_OFFSET). The same 8 pins in the
//   same order as the ST7735 modules: only the controller differs (it is
//   not printed: with the other one's init the panel shows only bands).

#include <soc/gpio_sig_map.h>
#include "u8g2_canvas.h"
#include "display_colour.h"

// The character size comes from the font: the DISPLAY_ST7789_SCALE_n
// settings of older board files are gone.
#if defined(DISPLAY_ST7789_SCALE_2) || defined(DISPLAY_ST7789_SCALE_3)
#warning "DISPLAY_ST7789_SCALE_2/_3 no longer exist: the ST7789 is drawn at 240x240; choose the size with DISPLAY_ST7789_FONT (e.g. FONT_8X13)"
#endif

// Colour settings shared by both panels; older board files used the
// DISPLAY_ST7789_ names, still understood.
#if !defined(DISPLAY_TFT_FG) && defined(DISPLAY_ST7789_FG)
#define DISPLAY_TFT_FG DISPLAY_ST7789_FG
#endif
#if !defined(DISPLAY_TFT_BG) && defined(DISPLAY_ST7789_BG)
#define DISPLAY_TFT_BG DISPLAY_ST7789_BG
#endif
#if !defined(DISPLAY_TFT_FG_BOLD) && defined(DISPLAY_ST7789_FG_BOLD)
#define DISPLAY_TFT_FG_BOLD DISPLAY_ST7789_FG_BOLD
#endif
#if !defined(DISPLAY_TFT_NO_COLOURS) && defined(DISPLAY_ST7789_NO_COLOURS)
#define DISPLAY_TFT_NO_COLOURS
#endif
#if !defined(DISPLAY_TFT_PAGE_ROWS) && defined(DISPLAY_ST7789_PAGE_ROWS)
#define DISPLAY_TFT_PAGE_ROWS DISPLAY_ST7789_PAGE_ROWS
#endif
#ifndef DISPLAY_TFT_FG
#define DISPLAY_TFT_FG 0x07E0 // RGB565 green
#endif
#ifndef DISPLAY_TFT_BG
#define DISPLAY_TFT_BG 0x0000
#endif

#if defined(DISPLAY_TYPE_ST7735)
#define DISPLAY_W 128
#define DISPLAY_H 128
#ifndef DISPLAY_ST7735_SPI_MHZ
#define DISPLAY_ST7735_SPI_MHZ 15 // the ST7735S is rated 15 MHz for writes; often works faster
#endif
#ifndef DISPLAY_ST7735_X_OFFSET
#define DISPLAY_ST7735_X_OFFSET 2
#endif
#ifndef DISPLAY_ST7735_Y_OFFSET
#define DISPLAY_ST7735_Y_OFFSET 1
#endif
#define TFT_HAS_CS
#define TFT_SPI_MHZ DISPLAY_ST7735_SPI_MHZ
#define TFT_SPI_MODE SPI_MODE0
#define TFT_X_OFFSET DISPLAY_ST7735_X_OFFSET
#define TFT_Y_OFFSET DISPLAY_ST7735_Y_OFFSET
#ifdef DISPLAY_ST7735_RGB
#define TFT_MADCTL 0x00
#else
#define TFT_MADCTL 0x08 // BGR, the usual one on these modules
#endif
#ifdef DISPLAY_ST7735_INVERT
#define TFT_INVERT
#endif

#elif defined(DISPLAY_TYPE_ILI9163)
#define DISPLAY_W 128
#define DISPLAY_H 128
#ifndef DISPLAY_ILI9163_SPI_MHZ
#define DISPLAY_ILI9163_SPI_MHZ 15
#endif
#ifndef DISPLAY_ILI9163_X_OFFSET
#define DISPLAY_ILI9163_X_OFFSET 0
#endif
#ifndef DISPLAY_ILI9163_Y_OFFSET
#define DISPLAY_ILI9163_Y_OFFSET 32 // memory 128x160, panel on rows 32..159
#endif
#define TFT_HAS_CS
#define TFT_SPI_MHZ DISPLAY_ILI9163_SPI_MHZ
#define TFT_SPI_MODE SPI_MODE0
#define TFT_X_OFFSET DISPLAY_ILI9163_X_OFFSET
#define TFT_Y_OFFSET DISPLAY_ILI9163_Y_OFFSET
#ifdef DISPLAY_ILI9163_RGB
#define TFT_MADCTL 0x00
#else
#define TFT_MADCTL 0x08 // BGR
#endif
#ifdef DISPLAY_ILI9163_INVERT
#define TFT_INVERT
#endif

#else // DISPLAY_TYPE_ST7789
#define DISPLAY_W 240
#define DISPLAY_H 240
#ifndef DISPLAY_ST7789_SPI_MHZ
#define DISPLAY_ST7789_SPI_MHZ 27 // through the GPIO matrix; 40 may work with short wires
#endif
#ifndef DISPLAY_ST7789_SPI_MODE
#define DISPLAY_ST7789_SPI_MODE SPI_MODE3 // the usual mode for ST7789 modules without CS
#endif
#ifndef DISPLAY_PIN_SCL
#define DISPLAY_PIN_SCL DISPLAY_PIN_SCE
#endif
#define TFT_SPI_MHZ DISPLAY_ST7789_SPI_MHZ
#define TFT_SPI_MODE DISPLAY_ST7789_SPI_MODE
#define TFT_X_OFFSET 0
#define TFT_Y_OFFSET 0
#define TFT_MADCTL 0x00
#ifdef DISPLAY_ST7789_INVERT
#define TFT_INVERT // IPS panels
#endif
#endif

// Page height in tile rows (8 pixel rows each): 4 = a buffer of 960 bytes
// on the ST7789 (8 drawing passes per frame) or 512 on the 128x128 ones (4
// passes); DISPLAY_H / 8 = the whole frame in one pass.
#ifndef DISPLAY_TFT_PAGE_ROWS
#define DISPLAY_TFT_PAGE_ROWS 4
#endif
#if DISPLAY_TFT_PAGE_ROWS < 1 || DISPLAY_TFT_PAGE_ROWS > DISPLAY_H / 8
#error "DISPLAY_TFT_PAGE_ROWS: 1 to DISPLAY_H / 8 tile rows (30 on the ST7789, 16 on the 128x128 ones)"
#endif

namespace tft {

static const int TW = DISPLAY_W / 8, TH = DISPLAY_H / 8; // tiles
static uint8_t frame[DISPLAY_W * DISPLAY_TFT_PAGE_ROWS]; // U8g2 page buffer
// What the panel shows, as one hash per tile row: a full copy would take
// DISPLAY_W * DISPLAY_H / 8 bytes; a changed row whose hash does not change (FNV-1a, 32 bit) is practically impossible and would be redrawn
// at its next change.
static uint32_t rowHash[TH];
static bool rowValid[TH];
static uint8_t line[DISPLAY_W * 2]; // one physical line, RGB565 big endian
static dcolour::Map colourMap;
static uint32_t colourDirty;  // tile rows whose colours changed since they were sent

// Before sendBuffer(): the colours of the window about to be sent.
static void colours(const uint8_t (*attrs)[vt::COLS], int winX, int winY, int cols, int rows, int cellW, int cellH,
                    int rotDeg, bool on) {
#ifdef DISPLAY_TFT_NO_COLOURS
	on = false;
#endif
	colourDirty |= colourMap.prepare(attrs, winX, winY, cols, rows, cellW, cellH, DISPLAY_W, rotDeg, on);
}

#ifdef TFT_HAS_CS
static void txBegin(void) {
	SPI.beginTransaction(SPISettings((uint32_t)TFT_SPI_MHZ * 1000000UL, MSBFIRST, TFT_SPI_MODE));
	digitalWrite(DISPLAY_PIN_SCE, LOW); // CS
}

static void txEnd(void) {
	digitalWrite(DISPLAY_PIN_SCE, HIGH);
	SPI.endTransaction();
}
#else
static void txBegin(void) {
	SPI.beginTransaction(SPISettings((uint32_t)TFT_SPI_MHZ * 1000000UL, MSBFIRST, TFT_SPI_MODE));
	// clock: GPIO4 (SD) -> plain GPIO low, GPIO20 (display, already high) -> SPI clock
	gpio_set_level((gpio_num_t)SPI_PIN_SCK, 0);
	pinMatrixOutDetach(SPI_PIN_SCK, false, false);
	pinMatrixOutAttach(DISPLAY_PIN_SCL, FSPICLK_OUT_IDX, false, false);
}

static void txEnd(void) {
	gpio_set_level((gpio_num_t)DISPLAY_PIN_SCL, 1); // idle level of mode 3
	pinMatrixOutDetach(DISPLAY_PIN_SCL, false, false);
	pinMatrixOutAttach(SPI_PIN_SCK, FSPICLK_OUT_IDX, false, false);
	SPI.endTransaction();
}
#endif

static void cmd(uint8_t c) {
	digitalWrite(DISPLAY_PIN_DC, LOW);
	SPI.write(c);
	digitalWrite(DISPLAY_PIN_DC, HIGH);
}

static void cmd4(uint8_t c, uint16_t a, uint16_t b) {
	const uint8_t d[4] = {(uint8_t)(a >> 8), (uint8_t)a, (uint8_t)(b >> 8), (uint8_t)b};
	cmd(c);
	SPI.writeBytes(d, 4);
}

#if defined(DISPLAY_TYPE_ST7735)
// Command with data bytes
static void cmdN(uint8_t c, const uint8_t *d, size_t n) {
	cmd(c);
	if (n)
		SPI.writeBytes(d, (uint32_t)n);
}
#endif

static void init(void) {
	pinMode(DISPLAY_PIN_DC, OUTPUT);
	digitalWrite(DISPLAY_PIN_DC, HIGH);
	txBegin();
	cmd(0x01); // SWRESET
	txEnd();
	delay(150);
	txBegin();
	cmd(0x11); // SLPOUT
	txEnd();
	delay(120);
	txBegin();
#if defined(DISPLAY_TYPE_ST7735)
	// Frame rate, power and gamma: the values of the Sitronix reference
	// initialisation for the ST7735R/S.
	static const uint8_t frm[] = {0x01, 0x2C, 0x2D, 0x01, 0x2C, 0x2D};
	cmdN(0xB1, frm, 3);  // FRMCTR1
	cmdN(0xB2, frm, 3);  // FRMCTR2
	cmdN(0xB3, frm, 6);  // FRMCTR3
	static const uint8_t inv[] = {0x07}, pw1[] = {0xA2, 0x02, 0x84}, pw2[] = {0xC5}, pw3[] = {0x0A, 0x00},
	                     pw4[] = {0x8A, 0x2A}, pw5[] = {0x8A, 0xEE}, vm1[] = {0x0E};
	cmdN(0xB4, inv, 1);  // INVCTR
	cmdN(0xC0, pw1, 3);  // PWCTR1..5
	cmdN(0xC1, pw2, 1);
	cmdN(0xC2, pw3, 2);
	cmdN(0xC3, pw4, 2);
	cmdN(0xC4, pw5, 2);
	cmdN(0xC5, vm1, 1);  // VMCTR1
	static const uint8_t gp[] = {0x02, 0x1C, 0x07, 0x12, 0x37, 0x32, 0x29, 0x2D,
	                             0x29, 0x25, 0x2B, 0x39, 0x00, 0x01, 0x03, 0x10};
	static const uint8_t gn[] = {0x03, 0x1D, 0x07, 0x06, 0x2E, 0x2C, 0x29, 0x2D,
	                             0x2E, 0x2E, 0x37, 0x3F, 0x00, 0x00, 0x02, 0x10};
	cmdN(0xE0, gp, sizeof gp); // GMCTRP1
	cmdN(0xE1, gn, sizeof gn); // GMCTRN1
	cmd(0x3A); // COLMOD: 16 bit/pixel
	SPI.write(0x05);
#elif defined(DISPLAY_TYPE_ILI9163)
	// ILI9163C: its own power-on settings stay; colour format and gamma
	// curve 3 (bit 2), the one these panels use.
	cmd(0x3A); // COLMOD: 16 bit/pixel
	SPI.write(0x05);
	cmd(0x26); // GAMSET
	SPI.write(0x04);
#else
	cmd(0x3A); // COLMOD: 16 bit/pixel
	SPI.write(0x55);
#endif
	cmd(0x36); // MADCTL: rotation is done by U8g2; colour order of the panel
	SPI.write(TFT_MADCTL);
#ifdef TFT_INVERT
	cmd(0x21); // INVON
#else
	cmd(0x20); // INVOFF
#endif
	cmd(0x13); // NORON
	cmd(0x29); // DISPON
	txEnd();
	memset(rowValid, 0, sizeof(rowValid));
#ifdef DISPLAY_TFT_FG_BOLD
	colourMap.begin(DISPLAY_TFT_FG, DISPLAY_TFT_BG, DISPLAY_TFT_FG_BOLD);
#else
	colourMap.begin(DISPLAY_TFT_FG, DISPLAY_TFT_BG); // bold: white (yellow if FG is white)
#endif
}

// New default colours (config.ini, web page): display task only. Every
// row is sent again.
static void setInk(uint16_t fg, uint16_t bg) {
#ifdef DISPLAY_TFT_FG_BOLD
	colourMap.setInk(fg, bg, DISPLAY_TFT_FG_BOLD);
#else
	colourMap.setInk(fg, bg, dcolour::boldInk(fg));
#endif
	memset(rowValid, 0, sizeof(rowValid));
}

static void power(bool on) {
	txBegin();
	cmd(on ? 0x29 : 0x28);
	txEnd();
}

static void sink(uint8_t tx, uint8_t ty, uint8_t cnt, const uint8_t *tiles, uint8_t repeat) {
	const int period = cnt * 8;            // bytes (= logical columns) in one group
	const int npx = period * repeat;        // logical columns to draw
	const int x0 = tx * 8;
	if (ty >= TH || x0 + npx > DISPLAY_W)
		return;
	const uint32_t bit = 1UL << ty;
	if (tx == 0 && npx == DISPLAY_W && repeat == 1) { // whole row from sendBuffer()
		uint32_t h = 2166136261u;
		for (int i = 0; i < DISPLAY_W; ++i)
			h = (h ^ tiles[i]) * 16777619u;
		if (rowValid[ty] && !(colourDirty & bit) && rowHash[ty] == h)
			return; // unchanged: nothing to send
		rowHash[ty] = h;
		rowValid[ty] = true;
		colourDirty &= ~bit;
	} else {
		rowValid[ty] = false;
	}
	txBegin();
	cmd4(0x2A, x0 + TFT_X_OFFSET, x0 + npx - 1 + TFT_X_OFFSET); // CASET
	cmd4(0x2B, ty * 8 + TFT_Y_OFFSET, ty * 8 + 7 + TFT_Y_OFFSET); // RASET
	cmd(0x2C);                                      // RAMWR
	for (int k = 0; k < 8; ++k) {
		uint8_t *p = line;
		uint8_t lastA = 0;
		uint16_t fg = DISPLAY_TFT_FG, bg = DISPLAY_TFT_BG;
		colourMap.colours(lastA, &fg, &bg);
		for (int i = 0; i < npx; ++i) {
			bool on = (tiles[i % period] >> k) & 1;
			uint8_t a = colourMap.attrAt(x0 + i, ty * 8 + k);
			if (a != lastA) {
				lastA = a;
				colourMap.colours(a, &fg, &bg);
			}
			const uint16_t c = on ? fg : bg;
			*p++ = (uint8_t)(c >> 8);
			*p++ = (uint8_t)c;
		}
		SPI.writeBytes(line, (uint32_t)(p - line));
	}
	txEnd();
}

static void setup(u8g2_t *g, const u8g2_cb_t *rotation) {
	ucanvas::sink = sink;
	ucanvas::initHook = init;
	ucanvas::powerHook = power;
	ucanvas::setup(g, rotation, DISPLAY_W, DISPLAY_H, frame, DISPLAY_TFT_PAGE_ROWS);
}

} // namespace tft

#endif // DISPLAY_ST7789_H
