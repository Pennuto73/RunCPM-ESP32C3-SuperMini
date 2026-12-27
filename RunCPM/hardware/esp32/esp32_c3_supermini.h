#ifndef ESP32_H
#define ESP32_H

// ESP32-C3 SuperMini (hardware: the PocketTape PCB, pin map below)
//
// Build with FQBN esp32:esp32:nologo_esp32c3_super_mini:CDCOnBoot=cdc
// "USB CDC On Boot" MUST be enabled: GPIO20/21 are the UART0 pins and the PCB
// uses them for the display, so Serial has to be the USB CDC port.
//
// Console: telnet over WiFi (console_telnet.h, configured in network_config.h).
// Serial (USB CDC) is used only for debug logs.
//
// SdFat: SDFAT_FILE_TYPE must be 1 (set in RunCPM.ino and, for the library
// itself, with -DSDFAT_FILE_TYPE=1 or in SdFat/src/SdFatConfig.h).
// SPI_DRIVER_SELECT must be 0 in SdFat/src/SdFatConfig.h (default is 0).

#if !defined(CONFIG_IDF_TARGET_ESP32C3)
#error "esp32_c3_supermini.h is for the ESP32-C3 (FQBN esp32:esp32:nologo_esp32c3_super_mini)"
#endif
#if !ARDUINO_USB_CDC_ON_BOOT
#error "Enable 'USB CDC On Boot' (FQBN option CDCOnBoot=cdc): GPIO20/21 are used by the display"
#endif

// ---------------------------------------------------------------------------
// Pin map of the PCB, same as PocketTape (single source of truth)
// ---------------------------------------------------------------------------
// SPI bus, shared by the SD card and the Nokia 5110 (PCD8544) display
#define SPI_PIN_SCK 4
#define SPI_PIN_MISO 5 // SD only (the PCD8544 has no MISO)
#define SPI_PIN_MOSI 6

// microSD (SPI, FAT32)
#define SD_PIN_SCK SPI_PIN_SCK
#define SD_PIN_MISO SPI_PIN_MISO
#define SD_PIN_MOSI SPI_PIN_MOSI
#define SD_PIN_CS 7

// Display: the same GPIOs serve all the display types (wiring of each type
// next to its DISPLAY_TYPE_ line below).
#define DISPLAY_PIN_SCK SPI_PIN_SCK
#define DISPLAY_PIN_MOSI SPI_PIN_MOSI
#define DISPLAY_PIN_SCE 20 // chip enable, active low: driven HIGH at boot
#define DISPLAY_PIN_SCL DISPLAY_PIN_SCE // ST7789 only: its own SPI clock (idle HIGH)
#define DISPLAY_PIN_DC 21  // data/command
#define DISPLAY_PIN_RST 9  // shared with the BOOT button: only pulsed LOW in open drain, never driven HIGH
#define DISPLAY_SPI_MHZ 4  // LCD SPI clock (the PCD8544 is rated 4 MHz)
#define DISPLAY_PIN_I2C_SDA 20 // OLED I2C only: data  (where the Nokia has CE)
#define DISPLAY_PIN_I2C_SCL 21 // OLED I2C only: clock (where the Nokia has DC)

// Analog joystick, KY-023 module powered at 3V3 (NOT 5V)
#define JOY_PIN_X 0  // VRx, ADC1
#define JOY_PIN_Y 1  // VRy, ADC1
#define JOY_PIN_SW 2 // SW to GND, internal pull-up. GPIO2 is a strapping pin: do not press at power-on

// On-board blue LED, active low: disk activity (a CP/M program can take it
// as an output, USER_OUT_PIN below)
#define LED_PIN 8

// ---------------------------------------------------------------------------
// LCD console and joystick: comment/uncomment to configure
// ---------------------------------------------------------------------------

// YOUR DISPLAY: hardware/esp32/my_display.h, if it exists, is read here and
// its #defines win over every display setting below (type, font, colours,
// clock, rotation, ...). No update ever contains it, so your choices stay.
// Start from my_display.h.example. Without it (or with no type chosen):
// no display, the console is telnet only.
#if __has_include("my_display.h")
#include "my_display.h"
#define DISPLAY_SETTINGS_FROM "my_display.h"
#else
#define DISPLAY_SETTINGS_FROM "the board file"
#endif

// Speaker (sound_port.h): system beep (BEL), notes from CP/M programs on
// Z80 ports 14h-19h and an emulated YM2149 on the MSX ports A0h-A2h, as a
// 78 kHz PWM on SPEAKER_PIN. A PASSIVE piezo buzzer: GPIO10 -> 100
// ohm -> piezo -> GND. An 8 ohm speaker: NPN transistor (BC337), base via
// 470 ohm, speaker with 33 ohm 1/2 W in series to 5V, a 1N4148 across the
// speaker (cathode to 5V), 100 uF on 5V. -1 = no speaker (my_display.h).
#ifndef SPEAKER_PIN
#define SPEAKER_PIN 10
#endif
#if SPEAKER_PIN >= 0
#define SOUND_SPEAKER
#endif

// User GPIOs for CP/M programs (userio_port.h, Z80 ports 1Ah-1Dh, README
// §16): USER_OUT_PIN an output (GPIO8 = the on-board LED: disk activity
// until a program writes port 1Ah; GPIO8 is a strapping pin: nothing may pull
// it low while the board is put in download mode), USER_IO_PIN an input,
// output or analog input (GPIO3, ADC1 channel 3; left as at reset until a
// program sets its mode). -1 = not offered (my_display.h).
#ifndef USER_OUT_PIN
#define USER_OUT_PIN 8
#endif
#ifndef USER_IO_PIN
#define USER_IO_PIN 3
#endif
#if USER_OUT_PIN >= 0 || USER_IO_PIN >= 0
#define USER_IO
#endif
#if (USER_IO_PIN >= 0 && (USER_IO_PIN == SPEAKER_PIN || USER_IO_PIN == USER_OUT_PIN)) || \
    (USER_OUT_PIN >= 0 && USER_OUT_PIN == SPEAKER_PIN)
#error "SPEAKER_PIN, USER_OUT_PIN and USER_IO_PIN must be different GPIOs (or -1)"
#endif

// Display type: at most ONE (two = compile error). Choose it in
// my_display.h, or remove the // in front of one of these lines. None
// chosen: no display, the console is telnet only (the joystick unused;
// GPIO0-2, 9, 20, 21 left as at reset).
// #define DISPLAY_TYPE_5110      // Nokia 5110, PCD8544 84x48
//   wiring (module pins 1-8): VCC->3V3  GND->GND  SCE->GPIO20  RST->GPIO9  D/C->GPIO21  DN(MOSI)->GPIO6  SCLK->GPIO4  LED->3V3
// #define DISPLAY_TYPE_12864     // ST7565/ST7567 128x64 (GMG12864-06D)
//   wiring: CS->GPIO20  RST->GPIO9  RS(A0)->GPIO21  SDA->GPIO6  SCK->GPIO4  VDD->3V3  GND->GND
// #define DISPLAY_TYPE_OLED_I2C  // OLED 128x64 I2C, SSD1306 or SH1106 (Heltec 0.96", 4 pins)
//   wiring: SDA->GPIO20  SCL->GPIO21  VCC->3V3  GND->GND  (nothing on GPIO4, 6, 9)
// #define DISPLAY_TYPE_ST7789    // IPS ST7789 240x240, colour, no CS (GMT130 1.3")
//   wiring: SCK->GPIO20  SDA->GPIO6  RES->GPIO9  DC->GPIO21  BLK->3V3 (or open)  VCC->3V3  GND->GND  (GPIO4 NOT connected)
// #define DISPLAY_TYPE_ST7735    // TFT ST7735S 128x128, colour, with CS ("1.44' SPI 128*128 V1.1")
//   wiring (module pins 1-8, same order as the Nokia): VCC->3V3  GND->GND  CS->GPIO20  RESET->GPIO9  A0->GPIO21  SDA->GPIO6  SCK->GPIO4  LED->3V3
// #define DISPLAY_TYPE_ILI9163   // TFT ILI9163C 128x128, colour, with CS (red "1.44' SPI 128*128 V1.1")
//   wiring (module pins 1-8, same order as the Nokia): VCC->3V3  GND->GND  CS->GPIO20  RESET->GPIO9  A0->GPIO21  SDA->GPIO6  SCK->GPIO4  LED->3V3
// The ST7735 and ILI9163 modules look the same and the controller is not
// printed: with the wrong type the panel shows only vertical bands.
// A display chosen: the CP/M screen on it, with the joystick
// (display_term.h). None: LCD and joystick left untouched.
#if defined(DISPLAY_TYPE_5110) || defined(DISPLAY_TYPE_12864) || defined(DISPLAY_TYPE_OLED_I2C) || \
    defined(DISPLAY_TYPE_ST7789) || defined(DISPLAY_TYPE_ST7735) || defined(DISPLAY_TYPE_ILI9163)
#define DISPLAY_CONSOLE
#endif

// Fonts: each display has its own (DISPLAY_xxx_FONT in its block below), so
// changing the display type keeps a font that suits it. The display shows a
// window of the 80x24 CP/M screen, moved with the joystick:
//
//                 cell       characters shown, columns x rows
//   font          (pixels)   Nokia 5110  128x64, OLED  ST7735, ILI9163 ST7789 240x240
//                                                      128x128
//   FONT_TINY     4x6        21 x 8      32 x 10       32 x 21         60 x 24 (tiny)
//   FONT_SMALL    4x6        21 x 8      32 x 10       32 x 21         60 x 24 (tiny)
//   FONT_MEDIUM   5x8        16 x 6      25 x 8        25 x 16         48 x 24
//   FONT_LARGE    6x10       14 x 4      21 x 6        21 x 12         40 x 24
//   FONT_6X13     6x13       14 x 3      21 x 4        21 x 9          40 x 18
//   FONT_8X13     8x13       10 x 3      16 x 4        16 x 9          30 x 18
//   FONT_8X16     8x16       10 x 3      16 x 4        16 x 8          30 x 15
//   FONT_9X15     9x15        9 x 3      14 x 4        14 x 8          26 x 16
//   FONT_10X20    10x20       8 x 2      12 x 3        12 x 6          24 x 12
//
// TINY is tom_thumb, MEDIUM the 5x7 font, 8X16 Spleen, 6X13...10X20 the X11
// fonts (8X13 is xterm's). The last five are sharp at their own size: they
// are meant for the colour TFTs.

// --- Nokia 5110 ------------------------------------------------------------
#ifndef DISPLAY_5110_FONT
#define DISPLAY_5110_FONT FONT_SMALL
#endif
// Optional: contrast (0..255), U8g2 default if not defined
// #define DISPLAY_5110_CONTRAST 128

// --- 128x64 ST7565/ST7567 --------------------------------------------------
#ifndef DISPLAY_12864_FONT
#define DISPLAY_12864_FONT FONT_SMALL
#endif
// U8g2 driver. If the picture is shifted, mirrored or blank, try one of
//   U8G2_ST7565_ERC12864_F_4W_HW_SPI, U8G2_ST7567_JLX12864_F_4W_HW_SPI,
//   U8G2_ST7567_OS12864_F_4W_HW_SPI, U8G2_ST7567_ENH_DG128064_F_4W_HW_SPI
#ifndef DISPLAY_12864_DRIVER
#define DISPLAY_12864_DRIVER U8G2_ST7565_ERC12864_ALT_F_4W_HW_SPI
#endif
#ifndef DISPLAY_12864_CONTRAST
#define DISPLAY_12864_CONTRAST 40 // 0..255 (u8g2.setContrast)
#endif

// --- OLED 128x64 I2C -------------------------------------------------------
#ifndef DISPLAY_OLED_FONT
#define DISPLAY_OLED_FONT FONT_SMALL
#endif
// Controller: SSD1306 (usual on 0.96" modules) or SH1106 (usual on 1.3").
// If the picture is shifted by 2 columns or garbled, try the other one.
#ifndef DISPLAY_OLED_DRIVER
#define DISPLAY_OLED_DRIVER U8G2_SSD1306_128X64_NONAME_F_HW_I2C
#endif
// #define DISPLAY_OLED_DRIVER U8G2_SH1106_128X64_NONAME_F_HW_I2C
// I2C address as printed on the module ("Address Select 0x78 / 0x7A"):
// 0x78 is the usual one (= 0x3C in 7-bit notation).
#ifndef DISPLAY_OLED_I2C_ADDRESS
#define DISPLAY_OLED_I2C_ADDRESS 0x78
#endif
// I2C clock in kHz: 400 is the standard; 800-1000 often works and redraws faster.
#ifndef DISPLAY_OLED_I2C_KHZ
#define DISPLAY_OLED_I2C_KHZ 400
#endif
// Brightness at boot (0..255); config.ini "contrast" and the web page take precedence.
#ifndef DISPLAY_OLED_CONTRAST
#define DISPLAY_OLED_CONTRAST 128
#endif

// --- ST7789 240x240 --------------------------------------------------------
#ifndef DISPLAY_ST7789_FONT
#define DISPLAY_ST7789_FONT FONT_8X13
#endif
// No CS on the module: it would take the SD traffic as its own. So it does
// not get the shared clock on GPIO4: the clock is routed to GPIO20 only while
// the display is written (display_st7789.h).
// SPI clock in MHz: 27 is safe with short wires; try 40 for faster refresh,
// 10 if the picture is garbled, shifted or missing.
#ifndef DISPLAY_ST7789_SPI_MHZ
#define DISPLAY_ST7789_SPI_MHZ 27
#endif
// Colour inversion: IPS panels (GMT130 included) show black as white
// without it. DISPLAY_ST7789_NO_INVERT (my_display.h) only if the
// background comes out white.
#ifndef DISPLAY_ST7789_NO_INVERT
#define DISPLAY_ST7789_INVERT
#endif

// --- ST7735 128x128 --------------------------------------------------------
#ifndef DISPLAY_ST7735_FONT
#define DISPLAY_ST7735_FONT FONT_LARGE
#endif
// SPI clock in MHz: the ST7735S is rated 15; 20-27 often works.
#ifndef DISPLAY_ST7735_SPI_MHZ
#define DISPLAY_ST7735_SPI_MHZ 15
#endif
// Where the 128x128 picture sits in the controller's 132x162 memory. If a
// strip of random pixels shows at one edge, try X 0..4 and Y 0..32
// (common: 2/1, 2/3, 0/32).
#ifndef DISPLAY_ST7735_X_OFFSET
#define DISPLAY_ST7735_X_OFFSET 2
#endif
#ifndef DISPLAY_ST7735_Y_OFFSET
#define DISPLAY_ST7735_Y_OFFSET 1
#endif
// Red and blue swapped? Uncomment (most modules are BGR, the default).
// #define DISPLAY_ST7735_RGB
// Black background shown white? Uncomment (IPS versions).
// #define DISPLAY_ST7735_INVERT

// --- ILI9163C 128x128 ------------------------------------------------------
#ifndef DISPLAY_ILI9163_FONT
#define DISPLAY_ILI9163_FONT FONT_LARGE
#endif
// SPI clock in MHz; 10 if the picture is garbled.
#ifndef DISPLAY_ILI9163_SPI_MHZ
#define DISPLAY_ILI9163_SPI_MHZ 15
#endif
// Where the 128x128 picture sits in the controller's 128x160 memory: rows
// 32..159 on the usual modules. A strip of random pixels at the top or the
// bottom: try Y 0.
#ifndef DISPLAY_ILI9163_X_OFFSET
#define DISPLAY_ILI9163_X_OFFSET 0
#endif
#ifndef DISPLAY_ILI9163_Y_OFFSET
#define DISPLAY_ILI9163_Y_OFFSET 32
#endif
// Red and blue swapped? Uncomment (BGR is the default).
// #define DISPLAY_ILI9163_RGB
// Black background shown white? Uncomment.
// #define DISPLAY_ILI9163_INVERT

// --- Colour displays (ST7789, ST7735, ILI9163) -----------------------------
// Colours, RGB565 (config.ini st7789.fg / .bg take precedence). Others:
// amber 0xFD20, white 0xFFFF, light blue 0x5D1F; dark blue 0x0010.
#ifndef DISPLAY_TFT_FG
#define DISPLAY_TFT_FG 0x07E0    // green (green phosphor terminal)
#endif
#ifndef DISPLAY_TFT_BG
#define DISPLAY_TFT_BG 0x0000    // black
#endif
// Bold text in the text colour (ESC [ 1 m: TE's keys, Turbo Pascal's
// highlights): not defined = white (bright yellow if FG is white).
// #define DISPLAY_TFT_FG_BOLD 0x87F0 // pale green
// ANSI colours of the BBSes (ESC [ ... m) in their own colours. Uncomment
// for FG/BG only, with the cells that have a background in negative (as on
// the monochrome displays).
// #define DISPLAY_TFT_NO_COLOURS

// --- All displays ----------------------------------------------------------
// Rotation: leave at most ONE active; none = 0 degrees (U8G2_R0, the right
// way up on this PCB). 90 and 270 only with the square colour displays.
// The joystick stays as on the PCB (JOY_FOLLOWS_ROTATION: it turns too).
// #define DISPLAY_ROTATE_90  // U8G2_R1, square colour displays only
// #define DISPLAY_ROTATE_180 // U8G2_R2
// #define DISPLAY_ROTATE_270 // U8G2_R3, square colour displays only

// Window position. Following the cursor = cursor on the window's bottom row,
// like a terminal. Moving the lever stops following: the window stays where
// the joystick puts it. Each press of the joystick button (short or long)
// toggles: from a position of yours to following the cursor, and back.
// DISPLAY_FOLLOW_CURSOR: follow the cursor from boot. Commented out: the
// window starts at the top-left corner (0,0), a click starts following.
#define DISPLAY_FOLLOW_CURSOR

// Overview, in reserve (all displays but the Nokia): a long
// press (0.8 s) of the button shows the whole 80x24 screen as a map; a short
// press keeps toggling, on release.
// #define DISPLAY_OVERVIEW

// Joystick orientation (as mounted on the PCB)
// Checked in Phase 2 with the Nokia at 0 degrees: without the swap, right
// moved the view up and up moved it right.
#define JOY_SWAP_XY     // swap X and Y (module rotated by 90/270 degrees)
#define JOY_INVERT_X    // invert left/right (applied after the swap)
// #define JOY_INVERT_Y // invert up/down
#define JOY_THRESHOLD 1000 // offset from the rest position (0..4095) that counts as moved
#define JOY_RELEASE 800    // below this the lever is back at rest

// ---------------------------------------------------------------------------
// RunCPM board definitions
// ---------------------------------------------------------------------------
SdFat SD;

// SD SPI clock in MHz. Lower it (e.g. -DSDMHZ=10 or 4) if the card is unstable
// (the log says "SD: card error ... CRC" or "Write data not accepted"). The
// CRC of every SD transfer is checked: RunCPM/build_opt.h (USE_SD_CRC=2),
// which the ESP32 core passes to SdFat too; the boot log says "CRC on".
#ifndef SDMHZ
#define SDMHZ 20
#endif

#define SPIINIT SD_PIN_SCK, SD_PIN_MISO, SD_PIN_MOSI, SD_PIN_CS // sck, miso, mosi, cs
// SHARED_SPI: the bus is shared with the display, so SdFat releases it
// (CS high, endTransaction) after every operation instead of keeping it.
// USER_SPI_BEGIN: SPI.begin(SPIINIT) is called by RunCPM.ino, not by SdFat.
#define SDINIT SdSpiConfig(SD_PIN_CS, SHARED_SPI | USER_SPI_BEGIN, SD_SCK_MHZ(SDMHZ))

#define LED LED_PIN
#define LEDinv 1

#define BOARD "ESP32-C3 SuperMini"
#define board_esp32
// board_digital_io is intentionally NOT defined: BDOS calls 220-222 would let
// CP/M programs reconfigure any GPIO, including the reserved ones above.

#define CONSOLE_TELNET // console on a telnet server (console_telnet.h)
// Line input (BDOS 10): arrows, Home, End, Delete; at the CCP prompt arrows
// up/down recall the last N commands (cpm.h). Commented out = upstream editor.
#define LINE_HISTORY 5
// Hayes WiFi modem for CP/M terminal programs on Z80 ports 10h-13h
// (modem_core.h, README §14). Commented out = no modem.
#define WIFI_MODEM

// Called first thing in setup(), before RunCPM.ino initializes SPI and the SD:
// keep the display deselected so it ignores the SD traffic on SCK/MOSI, then
// start the LCD console (display_term.h) so the boot messages are shown too.
// Without a display nothing is done: GPIO20 (and GPIO0-2, 9, 21) stay as
// they are at reset.
#ifdef DISPLAY_CONSOLE
static void displayBegin(void); // display_term.h
#endif
#define BOARD_EARLY_INIT() boardEarlyInit()
static inline void boardEarlyInit(void) {
#ifdef DISPLAY_CONSOLE
	gpio_set_level((gpio_num_t)DISPLAY_PIN_SCE, 1); // preload the output latch: no low glitch
	pinMode(DISPLAY_PIN_SCE, OUTPUT); // (OLED I2C: SDA, idle high too, until Wire takes it)
	digitalWrite(DISPLAY_PIN_SCE, HIGH);
	displayBegin();
#endif
}

// BDOS 232: reserved (display). Keep it, not used yet.
uint8 esp32bdos(uint16 dmaaddr) {
	return(0x00);
}

#endif
