// Host test of userio_core.h: the two user GPIOs on Z80 ports 1Ah-1Dh,
// against a simulated backend that records every call.
#include <stdio.h>
#include <string>

#include "../../RunCPM/userio_core.h"

static int failures = 0, checks = 0;
static void check(bool ok, const char *what, int line) {
	++checks;
	if (!ok) {
		++failures;
		printf("FAIL line %d: %s\n", line, what);
	}
}
#define CHECK(c) check((c), #c, __LINE__)

static std::string calls;
static int pinLevel[32], pinIn[32], adcRaw = 0;
static void add(const char *fmt, int a, int b = 0, int c = 0) {
	char t[64];
	snprintf(t, sizeof t, fmt, a, b, c);
	calls += t;
}
static void config(int pin, uint8_t mode, int level) { add("cfg%d:%d:%d ", pin, mode, level); }
static void write(int pin, int level) {
	pinLevel[pin] = level;
	add("w%d:%d ", pin, level);
}
static int read(int pin) { return pinIn[pin]; }
static int analog(int pin, bool mv) {
	add("a%d:%d ", pin, mv);
	return mv ? adcRaw * 3300 / 4095 : adcRaw;
}
static bool diskOn = true;
static bool diskLed() { return diskOn; }

static unsigned inp(uio::UserIo &u, unsigned port) {
	unsigned v = 0xEE;
	CHECK(u.in(port, &v));
	return v;
}

int main() {
	uio::UserIo u;
	u.b.config = config;
	u.b.write = write;
	u.b.read = read;
	u.b.analog = analog;
	u.b.diskLed = diskLed;
	u.begin(8, 3);
	unsigned v;

	// ports outside 1Ah-1Ch are not ours; 1Dh only for IN... and OUT (ignored)
	CHECK(!u.out(0x19, 0) && !u.out(0x1E, 0) && !u.in(0x19, &v) && !u.in(0x1E, &v));
	CHECK(u.out(0x1D, 5) && calls.empty());

	// GPIO8: levels written at once; bit 1 tells whether disk activity shows on it
	CHECK(inp(u, 0x1A) == 3); // high (LED off), disk LED on
	u.out(0x1A, 0);
	CHECK(calls == "w8:0 " && inp(u, 0x1A) == 2);
	calls.clear();
	u.out(0x1A, 1);
	u.out(0x1A, 7); // not a level: nothing
	u.out(0x1A, 2);
	CHECK(calls == "w8:1 " && inp(u, 0x1A) == 3);
	diskOn = false; // disk_led = off
	CHECK(inp(u, 0x1A) == 1);
	calls.clear();

	// GPIO3: nothing done until a mode is set
	CHECK(inp(u, 0x1B) == 0xFF && inp(u, 0x1C) == 0 && calls.empty());
	u.out(0x1C, 1); // the level first: kept, the pin still untouched
	CHECK(calls.empty());
	u.out(0x1B, 3); // output: configured with the level already set
	CHECK(calls == "cfg3:3:1 " && inp(u, 0x1B) == 3);
	calls.clear();
	u.out(0x1C, 0);
	u.out(0x1C, 9); // any non-zero = 1
	CHECK(calls == "w3:0 w3:1 ");
	calls.clear();
	u.out(0x1B, 3); // the same mode again: nothing
	u.out(0x1B, 6); // unknown mode: nothing
	CHECK(calls.empty() && inp(u, 0x1B) == 3);
	u.out(0x1B, 1); // input with pull-up
	CHECK(calls == "cfg3:1:1 ");
	calls.clear();
	u.out(0x1C, 0); // as input: only kept
	CHECK(calls.empty());
	pinIn[3] = 1;
	CHECK(inp(u, 0x1C) == 1);
	pinIn[3] = 0;
	CHECK(inp(u, 0x1C) == 0);
	u.out(0x1B, 2);
	u.out(0x1B, 0);
	CHECK(calls == "cfg3:2:0 cfg3:0:0 ");
	calls.clear();

	// analog: a reading at every IN 1Ch, high byte at 1Dh
	u.out(0x1B, 4);
	adcRaw = 0xABC;
	CHECK(inp(u, 0x1C) == 0xBC && inp(u, 0x1D) == 0x0A);
	CHECK(calls == "cfg3:4:0 a3:0 ");
	adcRaw = 4095;
	u.out(0x1B, 5); // millivolts
	unsigned lo = inp(u, 0x1C), hi = inp(u, 0x1D);
	CHECK(lo + 256 * hi == 3300);
	CHECK(inp(u, 0x1D) == hi); // 1Dh does not read again

	// pins not offered: their ports are not answered
	uio::UserIo n;
	n.begin(-1, -1);
	CHECK(!n.out(0x1A, 1) && !n.out(0x1B, 3) && !n.in(0x1A, &v) && !n.in(0x1C, &v));
	uio::UserIo o;
	o.begin(8, -1);
	CHECK(o.out(0x1A, 1) && !o.out(0x1B, 3));

	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
