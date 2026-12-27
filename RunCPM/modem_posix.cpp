// WiFi modem on the posix build of RunCPM (make posix MODEM=1 build): the
// same modem as on the ESP32-C3, on the host's network, for tests on a PC.
// modem.ini is read from the folder RunCPM runs in (the "SD root").
// Log: only with the environment variable RUNCPM_MODEM_LOG set (stderr).
// Not part of the Arduino build (the IDE compiles every .cpp of the sketch).
#ifndef ARDUINO
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define MODEM_NET_UP() true
#define MODEM_NET_DESCRIBE(buf, size) snprintf(buf, size, "host network (RunCPM for Linux)")
#include "modem_net.h"

#ifndef MODEM_PORT_BASE
#define MODEM_PORT_BASE 0x10
#endif

static void posixLog(const char *fmt, ...) {
	static int on = -1;
	if (on < 0)
		on = getenv("RUNCPM_MODEM_LOG") != nullptr;
	if (!on)
		return;
	va_list ap;
	va_start(ap, fmt);
	fprintf(stderr, "[modem] ");
	vfprintf(stderr, fmt, ap);
	fprintf(stderr, "\r\n");
	va_end(ap);
}

struct FileStore : modem::Store {
	long load(char *buf, size_t max) override {
		FILE *f = fopen(MODEM_INI, "rb");
		if (!f)
			return -1;
		size_t n = fread(buf, 1, max + 1, f);
		fclose(f);
		return n > max ? -2 : (long)n;
	}
	bool save(const char *buf, size_t len) override {
		FILE *f = fopen(MODEM_INI_TMP, "wb");
		if (!f)
			return false;
		bool ok = fwrite(buf, 1, len, f) == len;
		ok = fclose(f) == 0 && ok;
		if (!ok || rename(MODEM_INI_TMP, MODEM_INI) != 0) {
			remove(MODEM_INI_TMP);
			return false;
		}
		return true;
	}
};

static modem::BsdNet net;
static FileStore store;
static modem::Modem *mdm;

static uint32_t nowMs(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

static modem::Modem &get(void) {
	if (!mdm) {
		mdm = new modem::Modem;
		mdm->begin(&net, &store, posixLog);
	}
	return *mdm;
}

extern "C" int modemOut(unsigned port, unsigned value) {
	port &= 0xFF;
	if (port < MODEM_PORT_BASE || port > MODEM_PORT_BASE + 2)
		return 0;
	if (port == MODEM_PORT_BASE + 1)
		get().write((uint8_t)value, nowMs());
	else if (port == MODEM_PORT_BASE + 2)
		get().setLines((uint8_t)value, nowMs());
	return 1; // base+0: 6850 control, ignored
}

extern "C" int modemIn(unsigned port, unsigned *value) {
	port &= 0xFF;
	if (port < MODEM_PORT_BASE || port > MODEM_PORT_BASE + 3)
		return 0;
	uint32_t now = nowMs();
	if (port == MODEM_PORT_BASE)
		*value = get().status(now);
	else if (port == MODEM_PORT_BASE + 1)
		*value = get().read(now);
	else if (port == MODEM_PORT_BASE + 3)
		*value = (uint8_t)(now / 10); // 1/100 s ticks, for the program's timeouts
	else
		*value = get().lines(now);
	return 1;
}

#endif // ARDUINO
