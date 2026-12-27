#ifndef MODEM_PORT_H
#define MODEM_PORT_H

// WiFi modem (modem_core.h) on the ESP32-C3: Z80 ports MODEM_PORT_BASE..+3
// (default 10h-13h), lwIP sockets, modem.ini in the SD root (SdFat).
// Runs in the emulator task, like the CP/M disk access, so SdFat is safe.
// Included by abstraction_arduino.h after console_telnet.h (WiFi, SYSLOG).

#ifndef CONSOLE_TELNET
#error "WIFI_MODEM needs CONSOLE_TELNET (WiFi and the log come from console_telnet.h)"
#endif

#include <WiFi.h>
#include <stdarg.h>

#ifndef MODEM_PORT_BASE
#define MODEM_PORT_BASE 0x10
#endif

static void modemDescribe(char *buf, size_t size) {
	if (WiFi.status() == WL_CONNECTED)
		snprintf(buf, size, "WiFi: \"%s\", IP %s, RSSI %d dBm", WiFi.SSID().c_str(),
		         WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
	else
		snprintf(buf, size, "WiFi: not connected");
}
#define MODEM_NET_UP() (WiFi.status() == WL_CONNECTED)
#define MODEM_NET_DESCRIBE(buf, size) modemDescribe(buf, size)
#include "modem_net.h"

static void modemLog(const char *fmt, ...) {
	char b[200];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	SYSLOG("%s", b);
}

struct SdModemStore : modem::Store {
	long load(char *buf, size_t max) override {
		File32 f = SD.open(MODEM_INI, O_RDONLY);
		if (!f)
			return -1;
		uint32_t size = f.size();
		if (f.isDirectory() || size > max) {
			f.close();
			return -2;
		}
		int n = f.read(buf, size);
		f.close();
		return n == (int)size ? (long)size : -2;
	}
	// New text to MODEM.TMP first, then it replaces modem.ini.
	bool save(const char *buf, size_t len) override {
		File32 t = SD.open(MODEM_INI_TMP, O_WRONLY | O_CREAT | O_TRUNC);
		bool ok = t && t.write(buf, len) == len;
		if (t)
			ok = t.close() && ok;
		if (ok && SD.exists(MODEM_INI))
			ok = SD.remove(MODEM_INI);
		if (ok)
			ok = SD.rename(MODEM_INI_TMP, MODEM_INI);
		if (!ok)
			SD.remove(MODEM_INI_TMP);
		return ok;
	}
};

static modem::BsdNet modemNet;
static SdModemStore modemStore;
static modem::Modem modemDev;
static bool modemStarted = false;

// Service task: memory diagnostics of the call (console_telnet.h, ndiag).
// Reads the modem's state from another task: two plain values, only for the log.
static void modemService(void) {
	tcon::ndiag::poll(modemDev.connected(), modemDev.rxPending());
}

static inline modem::Modem &modemGet(void) {
	if (!modemStarted) {
		modemStarted = true;
		tcon::serviceHook = modemService;
		modemDev.begin(&modemNet, &modemStore, modemLog);
	}
	return modemDev;
}

int modemOut(unsigned port, unsigned value) {
	port &= 0xFF;
	if (port < MODEM_PORT_BASE || port > MODEM_PORT_BASE + 2)
		return 0;
	uint32_t now = millis();
	if (port == MODEM_PORT_BASE + 1)
		modemGet().write((uint8_t)value, now);
	else if (port == MODEM_PORT_BASE + 2)
		modemGet().setLines((uint8_t)value, now);
	return 1; // base+0: 6850 control, ignored
}

int modemIn(unsigned port, unsigned *value) {
	port &= 0xFF;
	if (port < MODEM_PORT_BASE || port > MODEM_PORT_BASE + 3)
		return 0;
	uint32_t now = millis();
	if (port == MODEM_PORT_BASE)
		*value = modemGet().status(now);
	else if (port == MODEM_PORT_BASE + 1)
		*value = modemGet().read(now);
	else if (port == MODEM_PORT_BASE + 3)
		*value = (uint8_t)(now / 10); // 1/100 s ticks, for the program's timeouts
	else
		*value = modemGet().lines(now);
	return 1;
}

#endif // MODEM_PORT_H
