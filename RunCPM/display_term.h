#ifndef DISPLAY_TERM_H
#define DISPLAY_TERM_H

// CP/M screen on the LCD (Nokia 5110, 128x64 ST7565/ST7567, a 128x64 I2C
// OLED SSD1306/SH1106, or the colour TFTs 240x240 ST7789, 128x128 ST7735
// and 128x128 ILI9163C)
// with joystick navigation. Configured with the #defines of the board file
// (hardware/esp32/esp32_c3_supermini.h). Included by console_telnet.h.
//
// - The console output (_putch) feeds an 80x24 virtual screen (vterm_core.h),
//   with the ANSI colours of each cell: the colour TFTs show them, the
//   monochrome displays draw cells with a background in negative.
// - Normal mode: the LCD shows a VIEW_COLS x VIEW_ROWS window of it. The
//   window follows the cursor (DISPLAY_FOLLOW_CURSOR: from boot) until the
//   lever moves it; each press of the joystick button toggles between the
//   window position of the user and following the cursor (vt::WindowMode).
// - Overview mode, in reserve (DISPLAY_OVERVIEW, all displays but the Nokia):
//   a long press shows the whole 80x24 screen as an 80x48 px
//   map (larger when there is room) with the window as a rectangle; the lever
//   moves the rectangle, a press goes back to normal mode on it. With
//   DISPLAY_OVERVIEW the toggle happens on release of a short press.
//
// Concurrency: a "display" task (priority 1, like the emulator) reads the
// joystick and redraws. The SPI bus is shared with the SD: arduino-esp32 holds
// a mutex between SPI.beginTransaction() and endTransaction(), and both SdFat
// (SHARED_SPI) and U8g2 (HW SPI) toggle their chip select inside a transaction,
// so SD and LCD transfers never interleave. The ST7789 has no CS: it gets the
// SPI clock on its own pin only inside its transactions (display_st7789.h). The virtual screen is written by
// the emulator task and copied by the display task under a short spinlock.

#include <U8g2lib.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "vterm_core.h"
#include "joystick_core.h"
#include "display_render.h"

// ---------------------------------------------------------------------------
// Configuration checks and derived values
// ---------------------------------------------------------------------------
// Display type: exactly one, chosen in the board file.
#ifdef DISPLAY_ST7735_ILI9163
#error "DISPLAY_ST7735_ILI9163 is gone: the ILI9163C is a display type of its own. In my_display.h write DISPLAY_TYPE_ILI9163 instead of DISPLAY_TYPE_ST7735 and DISPLAY_ST7735_ILI9163 (its settings: DISPLAY_ILI9163_...)"
#endif
#if (defined(DISPLAY_TYPE_5110) + defined(DISPLAY_TYPE_12864) + defined(DISPLAY_TYPE_ST7789) + \
     defined(DISPLAY_TYPE_ST7735) + defined(DISPLAY_TYPE_ILI9163) + defined(DISPLAY_TYPE_OLED_I2C)) != 1
#error "Define exactly one of DISPLAY_TYPE_5110, DISPLAY_TYPE_12864, DISPLAY_TYPE_OLED_I2C, DISPLAY_TYPE_ST7789, DISPLAY_TYPE_ST7735 and DISPLAY_TYPE_ILI9163 (board file or my_display.h)"
#endif
#ifndef DISPLAY_SETTINGS_FROM
#define DISPLAY_SETTINGS_FROM "the board file" // where the display was chosen, for the log
#endif
// The square colour TFTs (display_st7789.h)
#if defined(DISPLAY_TYPE_ST7789) || defined(DISPLAY_TYPE_ST7735) || defined(DISPLAY_TYPE_ILI9163)
#define DISPLAY_TFT
#endif
// Name of this display type in config.ini ("st7789.rotation = 90")
#if defined(DISPLAY_TYPE_ST7789)
#define DISPLAY_CFG NETCFG_ST7789
#elif defined(DISPLAY_TYPE_ST7735)
#define DISPLAY_CFG NETCFG_ST7735
#elif defined(DISPLAY_TYPE_ILI9163)
#define DISPLAY_CFG NETCFG_ILI9163
#elif defined(DISPLAY_TYPE_OLED_I2C)
#define DISPLAY_CFG NETCFG_OLED
#elif defined(DISPLAY_TYPE_12864)
#define DISPLAY_CFG NETCFG_12864
#else
#define DISPLAY_CFG NETCFG_NOKIA
#endif

// Console font: one per display type, so that changing the display type
// keeps a font that suits it. In the board file DISPLAY_5110_FONT,
// DISPLAY_12864_FONT, DISPLAY_OLED_FONT, DISPLAY_ST7789_FONT,
// DISPLAY_ST7735_FONT and DISPLAY_ILI9163_FONT are set to
// one of these:
#define FONT_TINY 1   // 4x6, tom_thumb
#define FONT_SMALL 2  // 4x6
#define FONT_MEDIUM 3 // 5x8 (5x7 font)
#define FONT_LARGE 4  // 6x10
#define FONT_6X13 5   // X11 6x13
#define FONT_8X13 6   // X11 8x13 (xterm)
#define FONT_8X16 7   // Spleen 8x16
#define FONT_9X15 8   // X11 9x15
#define FONT_10X20 9  // X11 10x20

#if defined(CONSOLE_FONT_TINY) || defined(CONSOLE_FONT_SMALL) || defined(CONSOLE_FONT_MEDIUM) || \
    defined(CONSOLE_FONT_LARGE) || defined(CONSOLE_FONT_6X13) || defined(CONSOLE_FONT_8X13) || \
    defined(CONSOLE_FONT_8X16) || defined(CONSOLE_FONT_9X15) || defined(CONSOLE_FONT_10X20)
// Board files before the per-display fonts: one CONSOLE_FONT_... for all
#if (defined(CONSOLE_FONT_TINY) + defined(CONSOLE_FONT_SMALL) + defined(CONSOLE_FONT_MEDIUM) + defined(CONSOLE_FONT_LARGE) + \
     defined(CONSOLE_FONT_6X13) + defined(CONSOLE_FONT_8X13) + defined(CONSOLE_FONT_8X16) + defined(CONSOLE_FONT_9X15) + \
     defined(CONSOLE_FONT_10X20)) != 1
#error "Define at most one CONSOLE_FONT_... (better: DISPLAY_xxx_FONT for each display, see the board file)"
#endif
#if defined(CONSOLE_FONT_TINY)
#define DISPLAY_FONT FONT_TINY
#elif defined(CONSOLE_FONT_SMALL)
#define DISPLAY_FONT FONT_SMALL
#elif defined(CONSOLE_FONT_MEDIUM)
#define DISPLAY_FONT FONT_MEDIUM
#elif defined(CONSOLE_FONT_LARGE)
#define DISPLAY_FONT FONT_LARGE
#elif defined(CONSOLE_FONT_6X13)
#define DISPLAY_FONT FONT_6X13
#elif defined(CONSOLE_FONT_8X13)
#define DISPLAY_FONT FONT_8X13
#elif defined(CONSOLE_FONT_8X16)
#define DISPLAY_FONT FONT_8X16
#elif defined(CONSOLE_FONT_9X15)
#define DISPLAY_FONT FONT_9X15
#else
#define DISPLAY_FONT FONT_10X20
#endif
#elif defined(DISPLAY_TYPE_ST7789)
#ifndef DISPLAY_ST7789_FONT
#define DISPLAY_ST7789_FONT FONT_8X13
#endif
#define DISPLAY_FONT DISPLAY_ST7789_FONT
#elif defined(DISPLAY_TYPE_ST7735)
#ifndef DISPLAY_ST7735_FONT
#define DISPLAY_ST7735_FONT FONT_LARGE
#endif
#define DISPLAY_FONT DISPLAY_ST7735_FONT
#elif defined(DISPLAY_TYPE_ILI9163)
#ifndef DISPLAY_ILI9163_FONT
#define DISPLAY_ILI9163_FONT FONT_LARGE
#endif
#define DISPLAY_FONT DISPLAY_ILI9163_FONT
#elif defined(DISPLAY_TYPE_OLED_I2C)
#ifndef DISPLAY_OLED_FONT
#define DISPLAY_OLED_FONT FONT_SMALL
#endif
#define DISPLAY_FONT DISPLAY_OLED_FONT
#elif defined(DISPLAY_TYPE_12864)
#ifndef DISPLAY_12864_FONT
#define DISPLAY_12864_FONT FONT_SMALL
#endif
#define DISPLAY_FONT DISPLAY_12864_FONT
#else // DISPLAY_TYPE_5110
#ifndef DISPLAY_5110_FONT
#define DISPLAY_5110_FONT FONT_SMALL
#endif
#define DISPLAY_FONT DISPLAY_5110_FONT
#endif

#if DISPLAY_FONT == FONT_TINY
#define CONSOLE_FONT u8g2_font_tom_thumb_4x6_tf
#define FONT_CELL_W 4
#define FONT_CELL_H 6
#elif DISPLAY_FONT == FONT_SMALL
#define CONSOLE_FONT u8g2_font_4x6_tf
#define FONT_CELL_W 4
#define FONT_CELL_H 6
#elif DISPLAY_FONT == FONT_MEDIUM
#define CONSOLE_FONT u8g2_font_5x7_tf
#define FONT_CELL_W 5
#define FONT_CELL_H 8
#elif DISPLAY_FONT == FONT_LARGE
#define CONSOLE_FONT u8g2_font_6x10_tf
#define FONT_CELL_W 6
#define FONT_CELL_H 10
// Larger fonts, sharp at their own size: for the colour TFTs.
#elif DISPLAY_FONT == FONT_6X13
#define CONSOLE_FONT u8g2_font_6x13_tf
#define FONT_CELL_W 6
#define FONT_CELL_H 13
#elif DISPLAY_FONT == FONT_8X13
#define CONSOLE_FONT u8g2_font_8x13_tf
#define FONT_CELL_W 8
#define FONT_CELL_H 13
#elif DISPLAY_FONT == FONT_8X16
#define CONSOLE_FONT u8g2_font_spleen8x16_mf
#define FONT_CELL_W 8
#define FONT_CELL_H 16
#elif DISPLAY_FONT == FONT_9X15
#define CONSOLE_FONT u8g2_font_9x15_tf
#define FONT_CELL_W 9
#define FONT_CELL_H 15
#elif DISPLAY_FONT == FONT_10X20
#define CONSOLE_FONT u8g2_font_10x20_tf
#define FONT_CELL_W 10
#define FONT_CELL_H 20
#else
#error "DISPLAY_xxx_FONT must be one of FONT_TINY, FONT_SMALL, FONT_MEDIUM, FONT_LARGE, FONT_6X13, FONT_8X13, FONT_8X16, FONT_9X15, FONT_10X20"
#endif

#if defined(DISPLAY_ROTATE_90) + defined(DISPLAY_ROTATE_180) + defined(DISPLAY_ROTATE_270) > 1
#error "Define at most one of DISPLAY_ROTATE_90, DISPLAY_ROTATE_180, DISPLAY_ROTATE_270"
#endif
#if (defined(DISPLAY_ROTATE_90) || defined(DISPLAY_ROTATE_270)) && !defined(DISPLAY_TFT)
#error "DISPLAY_ROTATE_90/270 need a square display (DISPLAY_TYPE_ST7789, DISPLAY_TYPE_ST7735 or DISPLAY_TYPE_ILI9163)"
#endif
#if defined(DISPLAY_ROTATE_90)
#define DISPLAY_ROTATION U8G2_R1
#define DISPLAY_ROT_DEG 90
#elif defined(DISPLAY_ROTATE_180)
#define DISPLAY_ROTATION U8G2_R2
#define DISPLAY_ROT_DEG 180
#elif defined(DISPLAY_ROTATE_270)
#define DISPLAY_ROTATION U8G2_R3
#define DISPLAY_ROT_DEG 270
#else
#define DISPLAY_ROTATION U8G2_R0
#define DISPLAY_ROT_DEG 0
#endif
// Contrast at boot (config.ini: contrast). -1 = the display has none.
#if defined(DISPLAY_TFT)
#define DISPLAY_CONTRAST_BOOT -1
#elif defined(DISPLAY_TYPE_OLED_I2C)
#ifndef DISPLAY_OLED_CONTRAST
#define DISPLAY_OLED_CONTRAST 128
#endif
#define DISPLAY_CONTRAST_BOOT DISPLAY_OLED_CONTRAST // brightness
#elif defined(DISPLAY_TYPE_12864)
#define DISPLAY_CONTRAST_BOOT DISPLAY_12864_CONTRAST
#elif defined(DISPLAY_5110_CONTRAST)
#define DISPLAY_CONTRAST_BOOT DISPLAY_5110_CONTRAST
#else
#define DISPLAY_CONTRAST_BOOT 128 // what the U8g2 init sequence sets (Vop 0x40)
#endif

#if defined(DISPLAY_OVERVIEW) && defined(DISPLAY_TYPE_5110)
#error "DISPLAY_OVERVIEW: no room on the Nokia 5110"
#endif

#if defined(DISPLAY_TFT)
#include "display_st7789.h" // defines DISPLAY_W, DISPLAY_H
#if defined(DISPLAY_TYPE_ILI9163)
#define DISPLAY_NAME "ILI9163C 128x128"
#elif defined(DISPLAY_TYPE_ST7735)
#define DISPLAY_NAME "ST7735 128x128"
#else
#define DISPLAY_NAME "ST7789 240x240"
#endif
#ifdef DISPLAY_OVERVIEW
#define DISPLAY_HAS_OVERVIEW
#endif
#elif defined(DISPLAY_TYPE_OLED_I2C)
#define DISPLAY_NAME "OLED 128x64 I2C"
#ifdef DISPLAY_OVERVIEW
#define DISPLAY_HAS_OVERVIEW
#endif
#define DISPLAY_W 128
#define DISPLAY_H 64
#ifndef DISPLAY_OLED_DRIVER
#define DISPLAY_OLED_DRIVER U8G2_SSD1306_128X64_NONAME_F_HW_I2C
#endif
#ifndef DISPLAY_OLED_I2C_ADDRESS
#define DISPLAY_OLED_I2C_ADDRESS 0x78 // 8-bit form, as printed on the modules (0x3C)
#endif
#ifndef DISPLAY_OLED_I2C_KHZ
#define DISPLAY_OLED_I2C_KHZ 400
#endif
#elif defined(DISPLAY_TYPE_12864)
#define DISPLAY_NAME "128x64"
#ifdef DISPLAY_OVERVIEW
#define DISPLAY_HAS_OVERVIEW
#endif
#define DISPLAY_W 128
#define DISPLAY_H 64
#ifndef DISPLAY_12864_DRIVER
#define DISPLAY_12864_DRIVER U8G2_ST7565_ERC12864_ALT_F_4W_HW_SPI
#endif
#ifndef DISPLAY_12864_CONTRAST
#define DISPLAY_12864_CONTRAST 40
#endif
#else
#define DISPLAY_NAME "PCD8544 84x48"
#define DISPLAY_W 84
#define DISPLAY_H 48
#endif

#define VIEW_COLS_RAW (DISPLAY_W / FONT_CELL_W)
#define VIEW_ROWS_RAW (DISPLAY_H / FONT_CELL_H)
#define VIEW_COLS (VIEW_COLS_RAW < vt::COLS ? VIEW_COLS_RAW : vt::COLS)
#define VIEW_ROWS (VIEW_ROWS_RAW < vt::ROWS ? VIEW_ROWS_RAW : vt::ROWS)

#ifndef DISPLAY_SPI_MHZ
#define DISPLAY_SPI_MHZ 4
#endif
#ifndef DISPLAY_FRAME_MS
#define DISPLAY_FRAME_MS 50 // at most 20 frames/s
#endif
#ifndef DISPLAY_BLINK_MS
#define DISPLAY_BLINK_MS 500
#endif

// Joystick defaults (override in the board file)
#ifndef JOY_THRESHOLD
#define JOY_THRESHOLD 1000
#endif
#ifndef JOY_RELEASE
#define JOY_RELEASE 800
#endif
#ifndef JOY_FAST
#define JOY_FAST 1600
#endif
#ifndef JOY_REPEAT_DELAY_MS
#define JOY_REPEAT_DELAY_MS 300
#endif
#ifndef JOY_REPEAT_MS
#define JOY_REPEAT_MS 120
#endif
#ifndef JOY_REPEAT_FAST_MS
#define JOY_REPEAT_FAST_MS 40
#endif
#ifndef JOY_DEBOUNCE_MS
#define JOY_DEBOUNCE_MS 30
#endif
#ifndef JOY_LONG_PRESS_MS
#define JOY_LONG_PRESS_MS 800 // long press: overview (DISPLAY_OVERVIEW only)
#endif

#ifdef JOY_SWAP_XY
#define JOY_SWAP_ON true
#else
#define JOY_SWAP_ON false
#endif
#ifdef JOY_INVERT_X
#define JOY_INVX_ON true
#else
#define JOY_INVX_ON false
#endif
#ifdef JOY_INVERT_Y
#define JOY_INVY_ON true
#else
#define JOY_INVY_ON false
#endif

namespace dterm {

// Reset is NOT given to U8g2: GPIO9 is shared with the BOOT button, so it is
// only pulsed in open-drain mode (see begin()).
#if defined(DISPLAY_TFT)
static U8G2 lcd; // set up on a page buffer by tft::setup() in displayBegin()
#elif defined(DISPLAY_TYPE_OLED_I2C)
// No reset pin on these modules; I2C on its own pins (Wire), not on the SD's SPI bus.
static DISPLAY_OLED_DRIVER lcd(DISPLAY_ROTATION, U8X8_PIN_NONE, DISPLAY_PIN_I2C_SCL, DISPLAY_PIN_I2C_SDA);
#elif defined(DISPLAY_TYPE_12864)
static DISPLAY_12864_DRIVER lcd(DISPLAY_ROTATION, DISPLAY_PIN_SCE, DISPLAY_PIN_DC, U8X8_PIN_NONE);
#else
static U8G2_PCD8544_84X48_F_4W_HW_SPI lcd(DISPLAY_ROTATION, DISPLAY_PIN_SCE, DISPLAY_PIN_DC, U8X8_PIN_NONE);
#endif

static vt::ColorTerm term;
static portMUX_TYPE termMux = portMUX_INITIALIZER_UNLOCKED;
static drender::Screen snap; // copy drawn by the display task
static drender::AttrScreen snapAttr;
static int snapX, snapY;

static int viewX = 0, viewY = 0; // top-left of the window, (0, 0) at boot
#ifdef DISPLAY_FOLLOW_CURSOR
static vt::WindowMode mode(true); // window follows the cursor from boot
#else
static vt::WindowMode mode(false);
#endif
#ifdef DISPLAY_HAS_OVERVIEW
static joy::PressButton button; // short press: follow on/off; long press: overview
#else
static joy::Button button; // each press: follow on/off
#endif

#ifdef DISPLAY_HAS_OVERVIEW
static bool overview = false;
static int selX = 0, selY = 0;   // rectangle in overview mode
#endif

// Rotation and contrast, changed at run time (config.ini at boot, web page):
// set by any task, applied by the display task, the only one that draws.
static volatile int rotDeg = DISPLAY_ROT_DEG;
static volatile int contrast = DISPLAY_CONTRAST_BOOT;
static volatile bool settingsChanged = false;
#ifdef DISPLAY_TFT
static volatile int32_t inkFg = DISPLAY_TFT_FG, inkBg = DISPLAY_TFT_BG; // default colours (config.ini, web page)
#endif

static const u8g2_cb_t *rotationCb(int deg) {
	return deg == 90 ? U8G2_R1 : deg == 180 ? U8G2_R2 : deg == 270 ? U8G2_R3 : U8G2_R0;
}

static int centerX = 2048, centerY = 2048;
static joy::Axis axisX, axisY;
static const joy::Config joyCfg = {JOY_THRESHOLD, JOY_RELEASE, JOY_FAST,
                                   JOY_REPEAT_DELAY_MS, JOY_REPEAT_MS, JOY_REPEAT_FAST_MS};

static int calibrate(int pin) {
	long sum = 0;
	for (int i = 0; i < 16; ++i) {
		sum += analogRead(pin);
		delay(2);
	}
	int c = (int)(sum / 16);
	// Lever held during boot: fall back to mid-scale rather than a skewed centre
	if (c < 1000 || c > 3500)
		c = 2048;
	return c;
}

static void joystickBegin(void) {
	analogReadResolution(12);
	pinMode(JOY_PIN_X, INPUT);
	pinMode(JOY_PIN_Y, INPUT);
	centerX = calibrate(JOY_PIN_X);
	centerY = calibrate(JOY_PIN_Y);
	pinMode(JOY_PIN_SW, INPUT_PULLUP);
}

static void snapshot(void) {
	portENTER_CRITICAL(&termMux);
	memcpy(snap, term.vterm, sizeof(snap));
	memcpy(snapAttr, term.attr.a, sizeof(snapAttr));
	snapX = term.cursorX;
	snapY = term.cursorY;
	portEXIT_CRITICAL(&termMux);
}

static uint32_t termGen(void) {
	portENTER_CRITICAL(&termMux);
	uint32_t g = term.gen;
	portEXIT_CRITICAL(&termMux);
	return g;
}

// One frame: on the colour TFTs drawn page by page (page mode, small buffer: the
// same drawing runs once per page and U8g2 keeps only what falls in it),
// on the other displays in their full frame buffer.
static void drawFrame(bool cursorOn, bool overviewNow) {
#ifdef DISPLAY_HAS_OVERVIEW
	if (overviewNow) {
		drender::drawOverview(lcd.getU8g2(), snap, snapX, snapY, DISPLAY_W, DISPLAY_H,
		                      selX, selY, VIEW_COLS, VIEW_ROWS, cursorOn);
		return;
	}
#else
	(void)overviewNow;
#endif
	const drender::Window w = {viewX, viewY, VIEW_COLS, VIEW_ROWS, FONT_CELL_W, FONT_CELL_H, CONSOLE_FONT};
#if defined(DISPLAY_TFT) && !defined(DISPLAY_TFT_NO_COLOURS)
	drender::drawNormal(lcd.getU8g2(), snap, snapX, snapY, w, cursorOn); // colours: tft::colours()
#else
	drender::drawNormal(lcd.getU8g2(), snap, snapX, snapY, w, cursorOn, &snapAttr); // negative
#endif
}

static void render(bool cursorOn) {
	snapshot();
	if (mode.follow)
		vt::followCursor(snapX, snapY, VIEW_COLS, VIEW_ROWS, &viewX, &viewY);
	bool overviewNow = false;
#ifdef DISPLAY_HAS_OVERVIEW
	overviewNow = overview;
#endif
#ifdef DISPLAY_TFT
	tft::colours(snapAttr, viewX, viewY, VIEW_COLS, VIEW_ROWS, FONT_CELL_W, FONT_CELL_H, rotDeg, !overviewNow);
	lcd.firstPage();
	do {
		drawFrame(cursorOn, overviewNow);
	} while (lcd.nextPage());
#else
	lcd.clearBuffer();
	drawFrame(cursorOn, overviewNow);
	lcd.sendBuffer();
#endif
}

// Returns true when the picture has to change.
// Statistics for the serial command 'joy' (Phase 3 tests): raw readings,
// their range and the window steps and button presses since the last 'joy'.
static portMUX_TYPE joyMux = portMUX_INITIALIZER_UNLOCKED;
static struct {
	int rawX, rawY, minX, maxX, minY, maxY;
	uint32_t steps, presses;
	bool pressed;
} joyStat = {0, 0, 4096, -1, 4096, -1, 0, 0, false};

static void joyStatUpdate(int rx, int ry, bool stepped, bool pressed, bool toggled) {
	portENTER_CRITICAL(&joyMux);
	joyStat.rawX = rx;
	joyStat.rawY = ry;
	if (rx < joyStat.minX) joyStat.minX = rx;
	if (rx > joyStat.maxX) joyStat.maxX = rx;
	if (ry < joyStat.minY) joyStat.minY = ry;
	if (ry > joyStat.maxY) joyStat.maxY = ry;
	if (stepped)
		++joyStat.steps;
	if (toggled)
		++joyStat.presses;
	joyStat.pressed = pressed;
	portEXIT_CRITICAL(&joyMux);
}

static bool pollJoystick(uint32_t now) {
	int dx, dy;
	int rx = analogRead(JOY_PIN_X), ry = analogRead(JOY_PIN_Y);
	bool swPressed = digitalRead(JOY_PIN_SW) == LOW;
	joy::mapAxes(rx, ry, centerX, centerY, JOY_SWAP_ON, JOY_INVX_ON, JOY_INVY_ON, &dx, &dy);
#ifdef JOY_FOLLOWS_ROTATION
	// The whole board is turned with the display: the lever turns too
	// (the JOY_* settings are for 0 degrees).
	joy::rotateAxes(rotDeg, &dx, &dy);
#endif
	// Default: the joystick is fixed on the PCB; a rotation only puts right
	// a display module mounted another way, so the lever does not change.
	int sx = axisX.update(dx, now, joyCfg);
	int sy = axisY.update(dy, now, joyCfg);
	bool changed = false;
#ifdef DISPLAY_HAS_OVERVIEW
	int press = button.update(swPressed, now, JOY_DEBOUNCE_MS, JOY_LONG_PRESS_MS);
	if (overview) {
		if (press != joy::PRESS_NONE) { // any press: back to normal at the rectangle
			viewX = selX;
			viewY = selY;
			overview = false;
			return true;
		}
	} else if (press == joy::PRESS_LONG) {
		mode.follow = false; // the overview places the window from now on
		mode.saved = false;
		selX = viewX;
		selY = viewY;
		overview = true;
		return true;
	}
	bool toggle = press == joy::PRESS_SHORT;
#else
	// Any press, short or long, toggles at once (on the press, not the release).
	bool toggle = button.update(swPressed, now, JOY_DEBOUNCE_MS);
#endif
	joyStatUpdate(rx, ry, sx || sy, swPressed, toggle);
	if (toggle) {
		int r = mode.click(&viewX, &viewY);
		if (r == vt::WindowMode::FOLLOWING)
			SYSLOG("Display: button, the window follows the cursor");
		else if (r == vt::WindowMode::RESTORED)
			SYSLOG("Display: button, the window is back where you left it");
		else
			SYSLOG("Display: button, the window stays here");
		changed = true;
	}
	if ((sx || sy) && mode.moved())
		SYSLOG("Display: joystick used, the window no longer follows the cursor");
#ifdef DISPLAY_HAS_OVERVIEW
	if (overview) {
		if (sx || sy) {
			selX = vt::clampOrigin(selX + sx, VIEW_COLS, vt::COLS);
			selY = vt::clampOrigin(selY + sy, VIEW_ROWS, vt::ROWS);
			changed = true;
		}
		return changed;
	}
#endif
	if (sx || sy) {
		viewX = vt::clampOrigin(viewX + sx, VIEW_COLS, vt::COLS);
		viewY = vt::clampOrigin(viewY + sy, VIEW_ROWS, vt::ROWS);
		changed = true;
	}
	return changed;
}

static void task(void *) {
	uint32_t lastGen = 0, lastFrame = 0, blinkAt = millis();
	bool cursorOn = true, dirty = true;
	vTaskDelay(pdMS_TO_TICKS(500)); // let consoleBegin() open the log first
	SYSLOG("Display: %s, logical %dx%d, font %dx%d, view %dx%d, joystick centre %d/%d, settings from %s",
	       DISPLAY_NAME, DISPLAY_W, DISPLAY_H, FONT_CELL_W, FONT_CELL_H, VIEW_COLS, VIEW_ROWS, centerX, centerY,
	       DISPLAY_SETTINGS_FROM);
	for (;;) {
		uint32_t now = millis();
		if (settingsChanged) {
			settingsChanged = false;
			lcd.setDisplayRotation(rotationCb(rotDeg));
			if (contrast >= 0)
				lcd.setContrast((uint8_t)contrast);
#ifdef DISPLAY_TFT
			tft::setInk((uint16_t)inkFg, (uint16_t)inkBg);
			char fb[12], bb[12];
			SYSLOG("Display: rotation %d degrees, text %s on %s", (int)rotDeg,
			       netCfgColourText((uint16_t)inkFg, fb, sizeof fb), netCfgColourText((uint16_t)inkBg, bb, sizeof bb));
#else
			SYSLOG("Display: rotation %d degrees, contrast %d", (int)rotDeg, (int)contrast);
#endif
			dirty = true;
		}
		if (pollJoystick(now))
			dirty = true;
		uint32_t g = termGen();
		if (g != lastGen) { // new output: show the cursor at once
			lastGen = g;
			cursorOn = true;
			blinkAt = now;
			dirty = true;
		} else if (now - blinkAt >= DISPLAY_BLINK_MS) {
			cursorOn = !cursorOn;
			blinkAt = now;
			dirty = true;
		}
		if (dirty && now - lastFrame >= DISPLAY_FRAME_MS) {
			render(cursorOn);
			lastFrame = now;
			dirty = false;
		}
		vTaskDelay(pdMS_TO_TICKS(10));
	}
}

} // namespace dterm

// Settings for config.ini and the web page (any task).
static inline bool displayRotationOk(int deg) {
#ifdef DISPLAY_TFT
	return deg == 0 || deg == 90 || deg == 180 || deg == 270; // square panel
#else
	return deg == 0 || deg == 180;
#endif
}
static inline bool displayHasContrast(void) { return DISPLAY_CONTRAST_BOOT >= 0; }
static inline int displayRotation(void) { return dterm::rotDeg; }
static inline int displayContrast(void) { return dterm::contrast; }
static inline const char *displayName(void) { return DISPLAY_NAME; }
static inline int displayCfgIndex(void) { return DISPLAY_CFG; }
static inline const char *displayCfgName(void) { return netCfgDisplayNames[DISPLAY_CFG]; }
#ifdef DISPLAY_TFT
static inline bool displayHasColours(void) { return true; }
static inline long displayFg(void) { return dterm::inkFg; }
static inline long displayBg(void) { return dterm::inkBg; }
#else
static inline bool displayHasColours(void) { return false; }
static inline long displayFg(void) { return -1; }
static inline long displayBg(void) { return -1; }
#endif
// -1 = leave as it is. Values are checked by the caller.
static void displaySet(int contrast, int deg) {
	if (contrast >= 0 && displayHasContrast())
		dterm::contrast = contrast;
	if (deg >= 0 && displayRotationOk(deg))
		dterm::rotDeg = deg;
	dterm::settingsChanged = true;
}
// Default text and background colours (RGB565) of the colour displays;
// -1 = leave as it is. Ignored by the monochrome displays.
static void displaySetColours(long fg, long bg) {
#ifdef DISPLAY_TFT
	if (fg >= 0)
		dterm::inkFg = (int32_t)(fg & 0xFFFF);
	if (bg >= 0)
		dterm::inkBg = (int32_t)(bg & 0xFFFF);
	dterm::settingsChanged = true;
#else
	(void)fg;
	(void)bg;
#endif
}

// Serial command 'joy': joystick readings and counters since the last 'joy'.
static void displayJoyLog(void) {
	using namespace dterm;
	portENTER_CRITICAL(&joyMux);
	auto s = joyStat;
	joyStat.minX = joyStat.minY = 4096;
	joyStat.maxX = joyStat.maxY = -1;
	joyStat.steps = joyStat.presses = 0;
	portEXIT_CRITICAL(&joyMux);
	if (s.maxX < 0) {
		SYSLOG("joystick: no reading yet");
		return;
	}
	SYSLOG("joystick: X raw %d (centre %d, range %d..%d = %d), Y raw %d (centre %d, range %d..%d = %d)",
	       s.rawX, centerX, s.minX, s.maxX, s.maxX - s.minX, s.rawY, centerY, s.minY, s.maxY, s.maxY - s.minY);
	SYSLOG("joystick: %u window steps, %u button presses since the last 'joy'; button %s; move at %d, rest below %d, "
	       "fast from %d (offset from the centre)",
	       (unsigned)s.steps, (unsigned)s.presses, s.pressed ? "pressed" : "released", JOY_THRESHOLD, JOY_RELEASE,
	       JOY_FAST);
}

// Called by the board's BOARD_EARLY_INIT, before SPI/SD are set up by
// RunCPM.ino, so that the boot messages are on the LCD too.
static void displayBegin(void) {
	// The SD sees SCK/MOSI too: keep it deselected until SdFat owns its CS.
	gpio_set_level((gpio_num_t)SD_PIN_CS, 1);
	pinMode(SD_PIN_CS, OUTPUT);
	digitalWrite(SD_PIN_CS, HIGH);
	SPI.begin(SPIINIT); // RunCPM.ino calls it again later: no-op then

	// Reset pulse on GPIO9 (shared with BOOT): open drain, never driven high.
	pinMode(DISPLAY_PIN_RST, OUTPUT_OPEN_DRAIN);
	digitalWrite(DISPLAY_PIN_RST, LOW);
	delay(2);
	digitalWrite(DISPLAY_PIN_RST, HIGH); // released
	pinMode(DISPLAY_PIN_RST, INPUT_PULLUP);
	delay(10);

#ifdef DISPLAY_TFT
	delay(110); // ST7789/ST7735: 120 ms after a hardware reset before the first command
	tft::setup(dterm::lcd.getU8g2(), DISPLAY_ROTATION);
#elif defined(DISPLAY_TYPE_OLED_I2C)
	dterm::lcd.setI2CAddress(DISPLAY_OLED_I2C_ADDRESS);
	dterm::lcd.setBusClock((uint32_t)DISPLAY_OLED_I2C_KHZ * 1000UL);
#else
	dterm::lcd.setBusClock((uint32_t)DISPLAY_SPI_MHZ * 1000000UL);
#endif
	dterm::lcd.begin();
#ifdef DISPLAY_TYPE_12864
	dterm::lcd.setContrast(DISPLAY_12864_CONTRAST);
#elif defined(DISPLAY_TYPE_OLED_I2C)
	dterm::lcd.setContrast(DISPLAY_OLED_CONTRAST);
#elif defined(DISPLAY_TYPE_5110) && defined(DISPLAY_5110_CONTRAST)
	dterm::lcd.setContrast(DISPLAY_5110_CONTRAST);
#endif
#ifdef DISPLAY_TFT
	dterm::lcd.clearDisplay(); // page mode: every page
#else
	dterm::lcd.clearBuffer();
	dterm::lcd.sendBuffer();
#endif

	dterm::joystickBegin();
	xTaskCreate(dterm::task, "display", 4096, NULL, 1, NULL);
}

// Console output hook (_putch), emulator task.
static inline void displayPutch(uint8_t ch) {
	portENTER_CRITICAL(&dterm::termMux);
	dterm::term.put(ch);
	portEXIT_CRITICAL(&dterm::termMux);
}

#endif // DISPLAY_TERM_H
