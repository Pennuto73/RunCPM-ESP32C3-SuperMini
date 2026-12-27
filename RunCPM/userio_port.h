#ifndef USERIO_PORT_H
#define USERIO_PORT_H

// The two user GPIOs (userio_core.h) on the ESP32-C3: USER_OUT_PIN (GPIO8,
// the on-board LED) and USER_IO_PIN (GPIO3, ADC1 channel 3), on Z80 ports
// 1Ah-1Dh. On the LED pin the disk activity goes on blinking it (unless
// disk_led = off) and leaves it at the level the program set. Included by
// abstraction_arduino.h after console_telnet.h (SYSLOG). Emulator task only.

#include "userio_core.h"
#include <driver/gpio.h>

namespace uiop {

static uio::UserIo io;

static void config(int pin, uint8_t mode, int level) {
	switch (mode) {
	case uio::M_PULLUP:
		pinMode(pin, INPUT_PULLUP);
		break;
	case uio::M_PULLDOWN:
		pinMode(pin, INPUT_PULLDOWN);
		break;
	case uio::M_OUT:
		gpio_set_level((gpio_num_t)pin, level); // the latch first: no glitch
		pinMode(pin, OUTPUT);
		digitalWrite(pin, level);
		break;
	case uio::M_ADC:
	case uio::M_MV:
		analogRead(pin); // the pin to the ADC now (no longer driven)
		break;
	default:
		pinMode(pin, INPUT);
		break;
	}
	SYSLOG("userio: GPIO%d mode %u", pin, (unsigned)mode);
}

static void write(int pin, int level) {
#if defined(LED)
	if (pin == LED)
		diskLedIdle = (uint8_t)level; // abstraction_arduino.h: kept after each disk access
#endif
	digitalWrite(pin, level);
}
static int read(int pin) { return digitalRead(pin); }
static int analog(int pin, bool mv) { return mv ? (int)analogReadMilliVolts(pin) : (int)analogRead(pin); }
static bool diskLedShown(void) {
#if defined(LED)
	return USER_OUT_PIN == LED && diskLedOn;
#else
	return false;
#endif
}

static void begin(void) {
	static bool done = false;
	if (done)
		return;
	done = true;
	io.b.config = config;
	io.b.write = write;
	io.b.read = read;
	io.b.analog = analog;
	io.b.diskLed = diskLedShown;
	io.begin(USER_OUT_PIN, USER_IO_PIN);
#if defined(LED)
	if (USER_OUT_PIN >= 0 && USER_OUT_PIN != LED)
#else
	if (USER_OUT_PIN >= 0)
#endif
	{
		digitalWrite(USER_OUT_PIN, HIGH);
		pinMode(USER_OUT_PIN, OUTPUT);
	}
}

} // namespace uiop

int userIoOut(unsigned port, unsigned value) {
	uiop::begin();
	return uiop::io.out(port, value) ? 1 : 0;
}

int userIoIn(unsigned port, unsigned *value) {
	uiop::begin();
	return uiop::io.in(port, value) ? 1 : 0;
}

#endif // USERIO_PORT_H
