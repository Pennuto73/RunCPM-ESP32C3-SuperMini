#ifndef JOYSTICK_CORE_H
#define JOYSTICK_CORE_H

// Analog joystick logic (KY-023 style), no Arduino dependencies: unit-tested
// on the host (tests/display/). The hardware reads are in display_term.h.
//
// Order of processing, as configured in the board file:
//   1. offsets from the rest position measured at boot
//   2. JOY_SWAP_XY, then JOY_INVERT_X / JOY_INVERT_Y
//   3. central dead zone with hysteresis (press at `threshold`, release below `release`)
//   4. auto-repeat: one step at once, again after `delayMs`, then every
//      `repeatMs` (`fastMs` when the lever is pushed beyond `fast`)

#include <stdint.h>

namespace joy {

struct Config {
	int threshold;    // offset that counts as "moved"
	int release;      // offset below which the lever is back at rest
	int fast;         // offset for the fast repeat
	uint32_t delayMs; // first repeat
	uint32_t repeatMs;
	uint32_t fastMs;
};

// Raw ADC readings -> logical offsets (+x = right, +y = down once the
// inversions match the mounting).
static inline void mapAxes(int rawX, int rawY, int centerX, int centerY,
                           bool swapXY, bool invertX, bool invertY, int *dx, int *dy) {
	int x = rawX - centerX;
	int y = rawY - centerY;
	if (swapXY) {
		int t = x;
		x = y;
		y = t;
	}
	*dx = invertX ? -x : x;
	*dy = invertY ? -y : y;
}

// Display rotated by `deg` (0, 90, 180, 270; U8G2_R0..R3, clockwise) with
// respect to the orientation the joystick settings were made for: the board
// is held turned the other way, so the lever directions turn with it.
// (dx, dy) in: screen directions at 0 degrees; out: at `deg`.
static inline void rotateAxes(int deg, int *dx, int *dy) {
	int x = *dx, y = *dy;
	switch (deg) {
	case 90: // content turned clockwise, board held turned anticlockwise
		*dx = y;
		*dy = -x;
		break;
	case 180:
		*dx = -x;
		*dy = -y;
		break;
	case 270:
		*dx = -y;
		*dy = x;
		break;
	default:
		break;
	}
}

// One axis: returns -1, 0 or +1 steps for this poll.
class Axis {
public:
	Axis() : dir(0), next(0) {}

	int update(int offset, uint32_t now, const Config &c) {
		int mag = offset < 0 ? -offset : offset;
		int sign = offset < 0 ? -1 : 1;
		if (dir != 0 && (mag < c.release || sign != dir))
			dir = 0; // back at rest (or reversed through the centre)
		if (dir == 0) {
			if (mag < c.threshold)
				return 0;
			dir = sign;
			next = now + c.delayMs;
			return dir;
		}
		if ((int32_t)(now - next) >= 0) {
			next = now + (mag >= c.fast ? c.fastMs : c.repeatMs);
			return dir;
		}
		return 0;
	}

	int direction() const { return dir; }

private:
	int dir;
	uint32_t next;
};

// Debounced push button: update() returns true once per press.
class Button {
public:
	Button() : stable(false), last(false), since(0) {}

	bool update(bool pressed, uint32_t now, uint32_t debounceMs) {
		if (pressed != last) {
			last = pressed;
			since = now;
			return false;
		}
		if (pressed != stable && now - since >= debounceMs) {
			stable = pressed;
			return stable;
		}
		return false;
	}

	bool isPressed() const { return stable; }

private:
	bool stable, last;
	uint32_t since;
};

// Push button with short and long presses. update() returns PRESS_SHORT when
// released after less than longMs, PRESS_LONG once as soon as it has been
// held for longMs (then nothing on release), PRESS_NONE otherwise.
enum { PRESS_NONE = 0, PRESS_SHORT = 1, PRESS_LONG = 2 };

class PressButton {
public:
	PressButton() : held(false), longSent(false), downAt(0) {}

	int update(bool pressed, uint32_t now, uint32_t debounceMs, uint32_t longMs) {
		if (btn.update(pressed, now, debounceMs)) { // debounced press
			held = true;
			longSent = false;
			downAt = now;
			return PRESS_NONE;
		}
		if (!held)
			return PRESS_NONE;
		if (!btn.isPressed()) { // debounced release
			held = false;
			return longSent ? PRESS_NONE : PRESS_SHORT;
		}
		if (!longSent && now - downAt >= longMs) {
			longSent = true;
			return PRESS_LONG;
		}
		return PRESS_NONE;
	}

private:
	Button btn;
	bool held, longSent;
	uint32_t downAt;
};

} // namespace joy

#endif // JOYSTICK_CORE_H
