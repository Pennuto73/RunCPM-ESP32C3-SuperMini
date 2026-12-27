#include "globals.h"

#include <SPI.h>

#define SDFAT_FILE_TYPE 1 // Uncomment for Due, Teensy and Pico
#define DISABLE_FS_H_WARNING

#include <SdFat.h>  // One SD library to rule them all - Greinman SdFat from Library Manager

// Board definitions go into the "hardware" folder, if you use a board different than the
// Arduino DUE, choose/change a file from there and reference that file here
//#include "hardware/arduino/due_sd_tf.h"
#include "hardware/esp32/esp32_c3_supermini.h"

// Delays for LED blinking
#define sDELAY 50
#define DELAY 100

#include "abstraction_arduino.h"

// Debug log on a side channel (defined by console_telnet.h, else no-op)
#ifndef SYSLOG
#define SYSLOG(...)
#endif

// Serial port speed
#define SERIALSPD 9600

// PUN: device configuration
#ifdef USE_PUN
File pun_dev;
int pun_open = FALSE;
#endif

// LST: device configuration
#ifdef USE_LST
File lst_dev;
int lst_open = FALSE;
#endif

#include "ram.h"
#include "console.h"
#include CPU
#include "disk.h"
#include "host.h"
#include "cpm.h"
#ifdef CCP_INTERNAL
#include "ccp.h"
#endif

void setup(void) {
#ifdef BOARD_EARLY_INIT
  BOARD_EARLY_INIT();	// Board specific, before anything else (e.g. deselect SPI devices)
#endif
  pinMode(LED, OUTPUT);
  digitalWrite(LED, LOW^LEDinv);
#ifdef CONSOLE_TELNET
  consoleBegin();	// Serial = debug log only; WiFi and telnet start in background
#else
  Serial.begin(SERIALSPD);
  while (!Serial) {	// Wait until serial is connected
    digitalWrite(LED, HIGH^LEDinv);
    delay(sDELAY);
    digitalWrite(LED, LOW^LEDinv);
    delay(sDELAY);
  }
#endif

#ifdef DEBUGLOG
  _sys_deletefile((uint8 *)LogName);
#endif

  _clrscr();
  _puts("CP/M 2.2 Emulator v" VERSION " by Marcelo Dantas\r\n");
  _puts("Arduino read/write support by Krzysztof Klis\r\n");
#ifdef CONSOLE_TELNET
  _puts("ESP32-C3 port by Paolo Iocco\r\n");
#ifdef WIFI_MODEM
  _puts("  telnet, LCD, HTTP, config.ini, WiFi modem\r\n");
#else
  _puts("  telnet, LCD, HTTP, config.ini\r\n");
#endif
#endif
  _puts("      Built " __DATE__ " - " __TIME__ "\r\n");
  _puts("--------------------------------------------\r\n");
  _puts("CPU is ");
  _puts(CPU_IS);
  _puts("\r\n");
#ifndef DEBUG
  Z80estimateClock();
#endif
	_puts("BIOS at 0x");
	_puthex16(BIOSjmppage);
	_puts(" - ");
	_puts("BDOS at 0x");
	_puthex16(BDOSjmppage);
	_puts("\r\n");
	_puts("CCP " CCPname " at 0x");
	_puthex16(CCPaddr);
	_puts("\r\n");

#if defined board_esp32
  _puts("Initializing SPI.\r\n");
  SPI.begin(SPIINIT);
#endif
  _puts("Initializing SD card.\r\n");
  bool sdOk = false; // for the halt message
  if (SD.begin(SDINIT)) {
    sdOk = true;
    SYSLOG("SD: OK, FAT%d, %lu MB, SPI %d MHz, CRC %s", SD.fatType(), (unsigned long)(SD.card()->sectorCount() / 2048), SDMHZ,
           USE_SD_CRC ? "on" : "OFF (build_opt.h missing: transfer errors go unnoticed)");
    if (VersionCCP >= 0x10 || SD.exists(CCPname)) {
#ifdef ABDOS
      _PatchBIOS();
#endif
      while (true) {
        SYSLOG("CP/M: CCP started");	// at every warm boot
        _puts(CCPHEAD);
        _PatchCPM();
	Status = STATUS_RUNNING;
#ifdef CCP_INTERNAL
        _ccp();
#else
        if (!_RamLoad((uint8 *)CCPname, CCPaddr ,0)) {
          _puts("Unable to load the CCP.\r\nCPU halted.\r\n");
          break;
        }
     		// Loads an autoexec file if it exists and this is the first boot
		    // The file contents are loaded at ccpAddr+8 up to 126 bytes then the size loaded is stored at ccpAddr+7
		    if (firstBoot) {
			    if (_sys_exists((uint8*)AUTOEXEC)) {
				    uint16 cmd = CCPaddr + 8;
				    uint8 bytesread = (uint8)_RamLoad((uint8*)AUTOEXEC, cmd, 125);
				    uint8 blen = 0;
				    while (blen < bytesread && _RamRead(cmd + blen) > 31)
				    	blen++;
				    _RamWrite(cmd + blen, 0x00);
				    _RamWrite(--cmd, blen);
			    }
			    if (BOOTONLY)
				    firstBoot = FALSE;
		    }
        Z80reset();
        SET_LOW_REGISTER(BC, _RamRead(DSKByte));
        PC = CCPaddr;
        Z80run(cpuDelayInstructions);
#endif
        if (Status == STATUS_EXIT)
#ifdef DEBUG
	#ifdef DEBUGONHALT
    			Debug = 1;
		    	Z80debug();
	#endif
#endif
          break;
#ifdef USE_PUN
        if (pun_dev)
          _sys_fflush(pun_dev);
#endif
#ifdef USE_LST
        if (lst_dev)
          _sys_fflush(lst_dev);
#endif
      }
    } else {
      SYSLOG("CP/M: CCP not found on the SD");
      _puts("Unable to load CP/M CCP.\r\nCPU halted.\r\n");
    }
  } else {
    SYSLOG("SD: init failed (error 0x%02X, data 0x%02X)", SD.sdErrorCode(), SD.sdErrorData());
    _puts("Unable to initialize SD card.\r\nCPU halted.\r\n");
  }
#ifdef CONSOLE_TELNET
  if (sdOk)
    _sys_cacheclose(); // EXIT right after a write (a .SUB): the open files to the SD now
  consoleHalted(sdOk); // Tell current/future telnet clients, reboot on a key press
#endif
}

void loop(void) {
#ifdef CONSOLE_TELNET
  consoleHaltedPoll();
#endif
  // Halted: the LED blinks, through diskLed() so that disk_led = off and the
  // level a program set on port 1Ah (user GPIOs) are kept
  diskLed(HIGH^LEDinv);
  delay(DELAY);
  diskLed(LOW^LEDinv);
  delay(DELAY);
  diskLed(HIGH^LEDinv);
  delay(DELAY);
  diskLed(LOW^LEDinv);
  delay(DELAY * 4);
}
