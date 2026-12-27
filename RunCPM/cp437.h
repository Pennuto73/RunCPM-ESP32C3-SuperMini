#ifndef CP437_H
#define CP437_H

// Code page 437 (the IBM PC character set) <-> UTF-8 for the telnet console.
//
// CP/M output is 7-bit unless a program asks for 8 bits (BDOS 230, as WTERM
// does for the BBSes). Those bytes 80h-FFh are taken as code page 437, the
// set the BBSes draw their frames with, and sent to the telnet client as
// UTF-8, which every terminal of today shows (Linux, macOS, Windows
// Terminal, PuTTY). Keys typed as UTF-8 come back as the CP437 byte, "?" if
// the character is not in code page 437. The LCD draws the same bytes
// (display_render.h), so both screens agree.
//
// No Arduino dependencies: unit-tested on the host (tests/telnet).

#include <stddef.h>
#include <stdint.h>

namespace cp437 {

// Unicode of bytes 80h-FFh.
static const uint16_t kUnicode[128] = {
	0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
	0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
	0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
	0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
	0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
	0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
	0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
	0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
	0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
	0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
	0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
	0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
	0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
	0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
	0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
	0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0,
};

// One byte as UTF-8 in out[] (1-3 bytes); returns the length. Never 0xFF,
// so nothing to escape for telnet.
static inline size_t toUtf8(uint8_t b, uint8_t out[3]) {
	if (b < 0x80) {
		out[0] = b;
		return 1;
	}
	uint16_t u = kUnicode[b - 0x80];
	if (u < 0x800) {
		out[0] = (uint8_t)(0xC0 | (u >> 6));
		out[1] = (uint8_t)(0x80 | (u & 0x3F));
		return 2;
	}
	out[0] = (uint8_t)(0xE0 | (u >> 12));
	out[1] = (uint8_t)(0x80 | ((u >> 6) & 0x3F));
	out[2] = (uint8_t)(0x80 | (u & 0x3F));
	return 3;
}

// Code point to byte: ASCII as it is, code page 437 characters to 80h-FFh,
// anything else '?'.
static inline uint8_t fromUnicode(uint32_t cp) {
	if (cp < 0x80)
		return (uint8_t)cp;
	for (int i = 0; i < 128; ++i)
		if (kUnicode[i] == cp)
			return (uint8_t)(0x80 + i);
	return '?';
}

// Keys: UTF-8 bytes in, CP437 bytes out.
struct FromUtf8 {
	uint32_t cp = 0;
	uint8_t need = 0; // continuation bytes still expected

	void reset() { need = 0; }

	// Feeds one byte; true when *out holds a character.
	bool feed(uint8_t b, uint8_t *out) {
		if (need) {
			if ((b & 0xC0) == 0x80) {
				cp = (cp << 6) | (b & 0x3F);
				if (--need)
					return false;
				*out = fromUnicode(cp);
				return true;
			}
			need = 0; // broken sequence: '?' lost, take b as a new start
		}
		if (b < 0x80) {
			*out = b;
			return true;
		}
		if ((b & 0xE0) == 0xC0) {
			cp = b & 0x1F;
			need = 1;
		} else if ((b & 0xF0) == 0xE0) {
			cp = b & 0x0F;
			need = 2;
		} else if ((b & 0xF8) == 0xF0) {
			cp = b & 0x07;
			need = 3;
		} else { // a stray continuation byte or an invalid one
			*out = '?';
			return true;
		}
		return false;
	}
};

} // namespace cp437

#endif // CP437_H
