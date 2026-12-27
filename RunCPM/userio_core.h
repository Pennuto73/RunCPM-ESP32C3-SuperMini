#ifndef USERIO_CORE_H
#define USERIO_CORE_H

// Two GPIOs for CP/M programs, on Z80 ports from USERIO_PORT_BASE (1Ah),
// after the modem (10h-13h) and the sound (14h-19h). Plain C++ without
// Arduino: tested on a PC (tests/userio/); userio_port.h drives the real
// pins on the ESP32, userio_posix.cpp simulates them on the host build.
//
//   1Ah  the output pin (GPIO8 on the SuperMini, the on-board LED)
//        OUT 0 / 1  low / high. On the LED pin the disk activity goes on
//                   blinking it (unless disk_led = off in config.ini) and
//                   leaves it at this level after each access.
//        IN         bit 0 = the level set, bit 1 = 1 while disk activity
//                   shows on the pin
//   1Bh  the input/output pin (GPIO3): its mode
//        OUT 0 input, 1 input with pull-up, 2 input with pull-down,
//            3 output, 4 analog input (0-4095), 5 analog input in millivolts
//        IN  the mode (FFh = never set: the pin left as it is at reset)
//   1Ch  OUT 0 / 1  the level as an output (kept and applied when mode 3
//                   is set: set it first, no glitch)
//        IN  digital modes: the pin's level (0 / 1); analog modes: a new
//            reading, its low byte
//   1Dh  IN  the high byte of the last analog reading (1Ch first)

#include <stdint.h>

#ifndef USERIO_PORT_BASE
#define USERIO_PORT_BASE 0x1A
#endif

namespace uio {

enum : uint8_t { M_IN = 0, M_PULLUP = 1, M_PULLDOWN = 2, M_OUT = 3, M_ADC = 4, M_MV = 5, M_NONE = 0xFF };

struct Backend {
	void (*config)(int pin, uint8_t mode, int level) = nullptr; // mode as above (M_OUT: level first)
	void (*write)(int pin, int level) = nullptr;
	int (*read)(int pin) = nullptr;                // digital level
	int (*analog)(int pin, bool mv) = nullptr;     // 0-4095, or millivolts
	bool (*diskLed)() = nullptr;                   // disk activity shows on the output pin
};

struct UserIo {
	Backend b;
	int outPin = -1, ioPin = -1; // -1 = not offered (ports not answered)

	void begin(int out, int io) {
		outPin = out;
		ioPin = io;
		outLevel_ = 1;
		mode_ = M_NONE;
		level_ = 0;
		last_ = 0;
	}

	bool out(unsigned port, unsigned value) {
		port &= 0xFF;
		value &= 0xFF;
		if (port == USERIO_PORT_BASE && outPin >= 0) {
			if (value <= 1) {
				outLevel_ = (uint8_t)value;
				if (b.write)
					b.write(outPin, (int)value);
			}
			return true;
		}
		if (ioPin < 0 || port < USERIO_PORT_BASE + 1 || port > USERIO_PORT_BASE + 3)
			return false;
		if (port == USERIO_PORT_BASE + 1) {
			if (value <= M_MV && value != mode_) {
				mode_ = (uint8_t)value;
				if (b.config)
					b.config(ioPin, mode_, level_);
			}
		} else if (port == USERIO_PORT_BASE + 2) {
			level_ = value ? 1 : 0;
			if (mode_ == M_OUT && b.write)
				b.write(ioPin, level_);
		}
		return true;
	}

	bool in(unsigned port, unsigned *value) {
		port &= 0xFF;
		if (port == USERIO_PORT_BASE && outPin >= 0) {
			*value = (b.diskLed && b.diskLed() ? 2u : 0u) | outLevel_;
			return true;
		}
		if (ioPin < 0 || port < USERIO_PORT_BASE + 1 || port > USERIO_PORT_BASE + 3)
			return false;
		if (port == USERIO_PORT_BASE + 1) {
			*value = mode_;
		} else if (port == USERIO_PORT_BASE + 2) {
			if (mode_ == M_ADC || mode_ == M_MV) {
				last_ = b.analog ? (uint16_t)b.analog(ioPin, mode_ == M_MV) : 0;
				*value = last_ & 0xFF;
			} else if (mode_ == M_NONE) {
				*value = 0;
			} else {
				*value = b.read ? (unsigned)(b.read(ioPin) & 1) : 0u;
			}
		} else {
			*value = last_ >> 8;
		}
		return true;
	}

	uint8_t mode() const { return mode_; }

private:
	uint8_t outLevel_ = 1; // high: the active-low LED off
	uint8_t mode_ = M_NONE;
	uint8_t level_ = 0;
	uint16_t last_ = 0;
};

} // namespace uio

#endif // USERIO_CORE_H
