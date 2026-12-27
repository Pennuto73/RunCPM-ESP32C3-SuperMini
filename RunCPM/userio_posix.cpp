// User GPIOs on the posix build of RunCPM (make posix GPIO=1 build): the same
// Z80 ports 1Ah-1Dh as on the ESP32-C3 (userio_core.h), simulated for tests
// on a PC. Every change is written to the file named by RUNCPM_GPIO_LOG
// ("gpio <pin> mode <m>", "gpio <pin> <level>");
// inputs come from RUNCPM_GPIO_IN (the input pin's level, 0 or 1) and
// RUNCPM_GPIO_ADC (the analog reading, 0-4095; millivolts = x * 3300 / 4095).
// Not part of the Arduino build (the IDE compiles every .cpp of the sketch).
#ifndef ARDUINO
#include <stdio.h>
#include <stdlib.h>

#include "userio_core.h"

static uio::UserIo io;
static int level[64];
static uint8_t mode[64];

static void logLine(const char *text) {
	const char *path = getenv("RUNCPM_GPIO_LOG");
	if (!path)
		return;
	FILE *f = fopen(path, "a");
	if (!f)
		return;
	fputs(text, f);
	fputc('\n', f);
	fclose(f);
}

static int envInt(const char *name) {
	const char *v = getenv(name);
	return v ? atoi(v) : 0;
}

static void config(int pin, uint8_t m, int lv) {
	char b[40];
	mode[pin] = m;
	if (m == uio::M_OUT)
		level[pin] = lv;
	snprintf(b, sizeof b, "gpio %d mode %u", pin, (unsigned)m);
	logLine(b);
}

static void write(int pin, int lv) {
	char b[40];
	level[pin] = lv;
	snprintf(b, sizeof b, "gpio %d %d", pin, lv);
	logLine(b);
}

static int read(int pin) {
	if (mode[pin] == uio::M_OUT)
		return level[pin]; // an output reads back its level
	return envInt("RUNCPM_GPIO_IN") ? 1 : 0;
}

static int analog(int, bool mv) {
	int raw = envInt("RUNCPM_GPIO_ADC");
	return mv ? raw * 3300 / 4095 : raw;
}

static bool diskLed() { return true; } // disk activity would show on GPIO8 (disk_led = on)

static void begin(void) {
	static bool done = false;
	if (done)
		return;
	done = true;
	io.b.config = config;
	io.b.write = write;
	io.b.read = read;
	io.b.analog = analog;
	io.b.diskLed = diskLed;
	io.begin(8, 3);
}

extern "C" int userIoOut(unsigned port, unsigned value) {
	begin();
	return io.out(port, value) ? 1 : 0;
}

extern "C" int userIoIn(unsigned port, unsigned *value) {
	begin();
	return io.in(port, value) ? 1 : 0;
}
#endif
