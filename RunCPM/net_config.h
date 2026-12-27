#ifndef NET_CONFIG_H
#define NET_CONFIG_H

// Parser of config.ini, the configuration file in the root of the SD card
// (network, display, disk LED). Plain C++ without Arduino: tested on a PC
// (tests/config/). Read once at boot by console_telnet.h, before the WiFi
// starts; netConfigSet() rewrites the display lines when the web page saves.
//
//   ; comment (also # at the start of a line); [sections] are ignored
//   ssid     = my-network
//   password = my-password        (everything after '=' and the spaces)
//   hostname = runcpm             (DHCP name, runcpm.local, page titles)
//   ip       = 192.168.1.50       (or "dhcp"; with a static IP: gateway)
//   gateway  = 192.168.1.1
//   subnet   = 255.255.255.0      (default; also "netmask")
//   dns      = 192.168.1.1        (default: the gateway)
//   st7789.rotation = 90          display settings, one set per display
//   nokia.contrast  = 60          type: nokia, 12864, oled, st7789, st7735,
//                                 ili9163;
//   st7789.fg = green             the firmware uses the set of its own
//   st7789.bg = black             display (contrast, rotation; fg, bg on
//                                 the colour ones)
//   contrast = 128                without a display name (older files):
//   rotation = 180                for every display without its own line
//   disk_led = off                the board's LED no longer shows disk
//                                 activity (on = the default; also yes/no,
//                                 1/0, true/false)
//
// Keys are case-insensitive. A value may be written between double quotes,
// to keep spaces at its ends. A wrong line is reported (with its number)
// and ignored; the other lines still count.

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NETCFG_FILE "config.ini"
#define NETCFG_TMP "CONFIG.TMP" // new config.ini being written (SD root)
#define NETCFG_MAX_SIZE 4096 // larger files are not read
#define NETCFG_MAX_LINE 200

// Display settings, one set per display type: "<name>.<setting> = value".
// The same SD card can go into boards with different displays.
#define NETCFG_DISPLAYS 6
#define NETCFG_ANY NETCFG_DISPLAYS // keys without a display name: every display
enum { NETCFG_NOKIA, NETCFG_12864, NETCFG_OLED, NETCFG_ST7789, NETCFG_ST7735, NETCFG_ILI9163 };
static const char *const netCfgDisplayNames[NETCFG_DISPLAYS] = {"nokia", "12864", "oled", "st7789", "st7735", "ili9163"};
static inline bool netCfgHasContrast(int d) { return d == NETCFG_ANY || d <= NETCFG_OLED; }
static inline bool netCfgTft(int d) { return d == NETCFG_ST7789 || d == NETCFG_ST7735 || d == NETCFG_ILI9163; }
static inline bool netCfgHasColours(int d) { return d == NETCFG_ANY || netCfgTft(d); }
static inline bool netCfgSquare(int d) { return d == NETCFG_ANY || netCfgTft(d); }

struct NetCfgDisplay {
	bool hasContrast, hasRotation, hasFg, hasBg;
	int contrast;      // 0-255
	int rotation;      // 0, 90, 180, 270 (90 and 270 on the square displays)
	uint16_t fg, bg;   // RGB565, colour displays: default text and background
	int contrastLine, rotationLine, fgLine, bgLine; // for messages about the display
};

struct NetConfig {
	bool hasSsid, hasPass, hasHost, hasIp;
	char ssid[33]; // 1-32 bytes
	char pass[65]; // 8-63 characters, 64 hex digits (a PSK), or empty (open network)
	char host[33]; // 1-32 letters, digits, '-'
	bool dhcp;     // ip = dhcp
	bool hasGw, hasMask, hasDns;
	uint8_t ip[4], gw[4], mask[4], dns[4];
	NetCfgDisplay disp[NETCFG_DISPLAYS + 1]; // per display type; [NETCFG_ANY] = keys without a name
	bool hasDiskLed, diskLed; // disk_led = on / off
	int ipLine;   // line of "ip", for the message about a missing gateway
	int problems; // lines reported
};

// Called for every problem: line number (0 = the whole file) and text.
typedef void (*NetCfgReport)(int line, const char *text);

static inline bool netCfgIp(const char *s, uint8_t out[4]) {
	for (int i = 0; i < 4; ++i) {
		if (*s < '0' || *s > '9')
			return false;
		unsigned v = 0;
		int digits = 0;
		while (*s >= '0' && *s <= '9') {
			v = v * 10 + (unsigned)(*s++ - '0');
			if (++digits > 3 || v > 255)
				return false;
		}
		out[i] = (uint8_t)v;
		if (i < 3 && *s++ != '.')
			return false;
	}
	return *s == 0;
}

static inline bool netCfgHostname(const char *s) {
	size_t n = strlen(s);
	if (n < 1 || n > 32 || s[0] == '-' || s[n - 1] == '-')
		return false;
	for (; *s; ++s) {
		char c = *s;
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-'))
			return false;
	}
	return true;
}

static inline bool netCfgKeyIs(const char *key, const char *name) {
	for (; *key && *name; ++key, ++name) {
		char c = *key;
		if (c >= 'A' && c <= 'Z')
			c = (char)(c - 'A' + 'a');
		if (c != *name)
			return false;
	}
	return *key == 0 && *name == 0;
}

// Whole decimal number 0..max, nothing else.
static inline bool netCfgNum(const char *s, int max, int *out) {
	int v = 0, digits = 0;
	for (; *s >= '0' && *s <= '9'; ++s) {
		v = v * 10 + (*s - '0');
		if (++digits > 4)
			return false;
	}
	if (*s || !digits || v > max)
		return false;
	*out = v;
	return true;
}

// on / off, yes / no, 1 / 0, true / false (any case)
static inline bool netCfgBool(const char *s, bool *out) {
	if (netCfgKeyIs(s, "on") || netCfgKeyIs(s, "yes") || netCfgKeyIs(s, "1") || netCfgKeyIs(s, "true"))
		*out = true;
	else if (netCfgKeyIs(s, "off") || netCfgKeyIs(s, "no") || netCfgKeyIs(s, "0") || netCfgKeyIs(s, "false"))
		*out = false;
	else
		return false;
	return true;
}

static inline bool netCfgHex(const char *s) {
	for (; *s; ++s)
		if (!((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'f') || (*s >= 'A' && *s <= 'F')))
			return false;
	return true;
}

// Colours by name, for config.ini and the web page (RGB565)
struct NetCfgColourName {
	const char *name;
	uint16_t rgb565;
};
static const NetCfgColourName netCfgColours[] = {
    {"green", 0x07E0}, {"amber", 0xFD20},  {"white", 0xFFFF},    {"lightblue", 0x5D1F}, {"yellow", 0xFFE0},
    {"cyan", 0x07FF},  {"black", 0x0000},  {"darkblue", 0x0010}, {"darkgrey", 0x2104},
};
static const int NETCFG_COLOURS = sizeof netCfgColours / sizeof netCfgColours[0];

// A colour: a name above, 0xRRRR (RGB565, 1-4 hex digits) or #RRGGBB
// (24 bit, reduced to RGB565).
static inline bool netCfgColour(const char *s, uint16_t *out) {
	for (int i = 0; i < NETCFG_COLOURS; ++i)
		if (netCfgKeyIs(s, netCfgColours[i].name)) {
			*out = netCfgColours[i].rgb565;
			return true;
		}
	size_t n = strlen(s);
	if (n >= 3 && n <= 6 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X') && netCfgHex(s + 2)) {
		unsigned long v = strtoul(s + 2, NULL, 16);
		*out = (uint16_t)v;
		return true;
	}
	if (n == 7 && s[0] == '#' && netCfgHex(s + 1)) {
		unsigned long v = strtoul(s + 1, NULL, 16);
		unsigned r = (v >> 16) & 0xFF, g = (v >> 8) & 0xFF, b = v & 0xFF;
		*out = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
		return true;
	}
	return false;
}

// The name of a colour if it has one, else 0xRRRR. buf: at least 12 bytes.
static inline const char *netCfgColourText(uint16_t c, char *buf, size_t size) {
	for (int i = 0; i < NETCFG_COLOURS; ++i)
		if (netCfgColours[i].rgb565 == c)
			return netCfgColours[i].name;
	snprintf(buf, size, "0x%04X", (unsigned)c);
	return buf;
}

static inline void netCfgSay(NetConfig &cfg, NetCfgReport report, int line, const char *text) {
	++cfg.problems;
	if (report)
		report(line, text);
}

// Parses the file contents (len bytes, not necessarily 0-terminated).
// Returns false only when the file cannot be read at all (UTF-16).
static inline bool netConfigParse(const char *text, size_t len, NetConfig &cfg, NetCfgReport report) {
	memset(&cfg, 0, sizeof cfg);
	if (len >= 2 && (((uint8_t)text[0] == 0xFF && (uint8_t)text[1] == 0xFE) ||
	                 ((uint8_t)text[0] == 0xFE && (uint8_t)text[1] == 0xFF))) {
		netCfgSay(cfg, report, 0, "the file is UTF-16 (Unicode): save it as UTF-8 or ANSI");
		return false;
	}
	if (len >= 3 && (uint8_t)text[0] == 0xEF && (uint8_t)text[1] == 0xBB && (uint8_t)text[2] == 0xBF) {
		text += 3; // UTF-8 BOM (some editors add it)
		len -= 3;
	}
	char line[NETCFG_MAX_LINE + 2];
	int lineNo = 0;
	size_t pos = 0;
	while (pos < len) {
		++lineNo;
		size_t n = 0;
		bool tooLong = false;
		while (pos < len && text[pos] != '\n') {
			if (n < NETCFG_MAX_LINE)
				line[n++] = text[pos];
			else
				tooLong = true;
			++pos;
		}
		++pos; // the '\n'
		if (tooLong) {
			netCfgSay(cfg, report, lineNo, "line too long, ignored");
			continue;
		}
		while (n && (line[n - 1] == '\r' || line[n - 1] == ' ' || line[n - 1] == '\t'))
			--n;
		line[n] = 0;
		char *p = line;
		while (*p == ' ' || *p == '\t')
			++p;
		if (*p == 0 || *p == ';' || *p == '#' || *p == '[')
			continue; // empty, comment, section
		char *eq = strchr(p, '=');
		if (!eq) {
			netCfgSay(cfg, report, lineNo, "no '=': expected  key = value");
			continue;
		}
		char *ke = eq;
		while (ke > p && (ke[-1] == ' ' || ke[-1] == '\t'))
			--ke;
		*ke = 0;
		char *v = eq + 1;
		while (*v == ' ' || *v == '\t')
			++v;
		size_t vl = strlen(v);
		if (vl >= 2 && v[0] == '"' && v[vl - 1] == '"') {
			v[vl - 1] = 0;
			++v;
			vl -= 2;
		}
		const char *key = p;
		if (netCfgKeyIs(key, "ssid")) {
			if (vl < 1 || vl > 32) {
				netCfgSay(cfg, report, lineNo, vl ? "ssid longer than 32 characters, ignored" : "empty ssid, ignored");
				continue;
			}
			memcpy(cfg.ssid, v, vl + 1);
			cfg.hasSsid = true;
		} else if (netCfgKeyIs(key, "password")) {
			if ((vl > 0 && vl < 8) || vl > 64 || (vl == 64 && !netCfgHex(v))) {
				netCfgSay(cfg, report, lineNo,
				          "password must be 8-63 characters (or empty for an open network), ignored");
				continue;
			}
			memcpy(cfg.pass, v, vl + 1);
			cfg.hasPass = true;
		} else if (netCfgKeyIs(key, "hostname")) {
			if (!netCfgHostname(v)) {
				netCfgSay(cfg, report, lineNo,
				          "hostname: 1-32 letters, digits or '-' (not first or last), ignored");
				continue;
			}
			memcpy(cfg.host, v, vl + 1);
			cfg.hasHost = true;
		} else if (netCfgKeyIs(key, "ip")) {
			if (vl == 0 || netCfgKeyIs(v, "dhcp")) {
				cfg.hasIp = true;
				cfg.dhcp = true;
				cfg.ipLine = lineNo;
			} else if (netCfgIp(v, cfg.ip)) {
				cfg.hasIp = true;
				cfg.dhcp = false;
				cfg.ipLine = lineNo;
			} else {
				netCfgSay(cfg, report, lineNo, "ip: expected four numbers 0-255 like 192.168.1.50, or dhcp; ignored");
			}
		} else if (netCfgKeyIs(key, "gateway") || netCfgKeyIs(key, "subnet") || netCfgKeyIs(key, "netmask") ||
		           netCfgKeyIs(key, "dns")) {
			bool gw = netCfgKeyIs(key, "gateway"), dns = netCfgKeyIs(key, "dns");
			uint8_t *out = gw ? cfg.gw : dns ? cfg.dns : cfg.mask;
			if (!netCfgIp(v, out)) {
				netCfgSay(cfg, report, lineNo, "expected four numbers 0-255 like 192.168.1.1, ignored");
				continue;
			}
			if (gw)
				cfg.hasGw = true;
			else if (dns)
				cfg.hasDns = true;
			else
				cfg.hasMask = true;
		} else if (netCfgKeyIs(key, "disk_led")) {
			if (!netCfgBool(v, &cfg.diskLed)) {
				netCfgSay(cfg, report, lineNo, "disk_led: on or off, ignored");
				continue;
			}
			cfg.hasDiskLed = true;
		} else {
			// display settings: "<display>.<setting>", or "<setting>" for every display
			const char *dot = strchr(key, '.');
			int d = NETCFG_ANY;
			const char *what = key;
			char msg[120];
			if (dot) {
				char name[8];
				size_t nl = (size_t)(dot - key);
				d = -1;
				if (nl < sizeof name) {
					memcpy(name, key, nl);
					name[nl] = 0;
					for (int i = 0; i < NETCFG_DISPLAYS; ++i)
						if (netCfgKeyIs(name, netCfgDisplayNames[i]))
							d = i;
				}
				what = dot + 1;
				if (d < 0) {
					snprintf(msg, sizeof msg, "%.24s: unknown display (nokia, 12864, oled, st7789, st7735, ili9163), ignored", key);
					netCfgSay(cfg, report, lineNo, msg);
					continue;
				}
			}
			NetCfgDisplay &ds = cfg.disp[d];
			if (netCfgKeyIs(what, "contrast")) {
				if (!netCfgHasContrast(d)) {
					snprintf(msg, sizeof msg, "%.24s: this display has no contrast, ignored", key);
					netCfgSay(cfg, report, lineNo, msg);
					continue;
				}
				if (!netCfgNum(v, 255, &ds.contrast)) {
					snprintf(msg, sizeof msg, "%.24s: a number 0-255, ignored", key);
					netCfgSay(cfg, report, lineNo, msg);
					continue;
				}
				ds.hasContrast = true;
				ds.contrastLine = lineNo;
			} else if (netCfgKeyIs(what, "rotation")) {
				int r;
				if (!netCfgNum(v, 270, &r) || r % 90 || (!netCfgSquare(d) && r % 180)) {
					snprintf(msg, sizeof msg, "%.24s: %s, ignored", key,
					         netCfgSquare(d) ? "0, 90, 180 or 270" : "0 or 180 on this display");
					netCfgSay(cfg, report, lineNo, msg);
					continue;
				}
				ds.rotation = r;
				ds.hasRotation = true;
				ds.rotationLine = lineNo;
			} else if (netCfgKeyIs(what, "fg") || netCfgKeyIs(what, "bg")) {
				bool fg = netCfgKeyIs(what, "fg");
				if (!netCfgHasColours(d)) {
					snprintf(msg, sizeof msg, "%.24s: this display has no colours, ignored", key);
					netCfgSay(cfg, report, lineNo, msg);
					continue;
				}
				uint16_t c;
				if (!netCfgColour(v, &c)) {
					snprintf(msg, sizeof msg,
					         "%.24s: a colour name (green, amber, white, ...), 0xRRRR (RGB565) or #RRGGBB, ignored", key);
					netCfgSay(cfg, report, lineNo, msg);
					continue;
				}
				if (fg) {
					ds.fg = c;
					ds.hasFg = true;
					ds.fgLine = lineNo;
				} else {
					ds.bg = c;
					ds.hasBg = true;
					ds.bgLine = lineNo;
				}
			} else {
				netCfgSay(cfg, report, lineNo,
				          dot ? "unknown display setting (contrast, rotation, fg, bg), ignored"
				              : "unknown key (ssid, password, hostname, ip, gateway, subnet, dns, disk_led, contrast, "
				                "rotation, or <display>.<setting>), ignored");
			}
		}
	}
	if (cfg.hasIp && !cfg.dhcp && !cfg.hasGw) {
		netCfgSay(cfg, report, cfg.ipLine, "a static ip needs  gateway = ...  too: using DHCP");
		cfg.dhcp = true;
	}
	if (cfg.hasIp && !cfg.dhcp) {
		if (!cfg.hasMask) {
			static const uint8_t m[4] = {255, 255, 255, 0};
			memcpy(cfg.mask, m, 4);
		}
		if (!cfg.hasDns)
			memcpy(cfg.dns, cfg.gw, 4);
	}
	if (cfg.hasPass && !cfg.hasSsid)
		netCfgSay(cfg, report, 0, "password without ssid: both ignored");
	return true;
}

// Rewrites the text of config.ini with new values for some keys: every line
// "key = ..." of those keys becomes "key = value" (same line end); the keys
// not found are added at the end. All other lines (comments, password...)
// are copied byte for byte. inLen 0 = new file. Returns the new length,
// 0 if `out` is too small.
static inline size_t netConfigSet(const char *in, size_t inLen, char *out, size_t outSize, const char *const *keys,
                                  const char *const *values, int n) {
	const char *eol = "\r\n"; // new file: Windows line ends, fine everywhere
	for (size_t i = 0; i < inLen; ++i)
		if (in[i] == '\n') {
			eol = (i > 0 && in[i - 1] == '\r') ? "\r\n" : "\n";
			break;
		}
	size_t o = 0;
	bool overflow = false;
	bool found[8] = {false};
	if (n > 8)
		return 0;
	auto put = [&](const char *p, size_t len) {
		if (o + len > outSize) {
			overflow = true;
			return;
		}
		memcpy(out + o, p, len);
		o += len;
	};
	auto puts_ = [&](const char *p) { put(p, strlen(p)); };
	if (inLen == 0) {
		puts_("; RunCPM configuration (README, config.ini; example: config-example.ini)");
		puts_(eol);
	}
	size_t pos = 0;
	bool first = true;
	while (pos < inLen) {
		size_t start = pos, end = pos;
		while (end < inLen && in[end] != '\n')
			++end;
		size_t next = end < inLen ? end + 1 : end; // after the '\n'
		size_t body = end;                         // line without "\r\n"
		if (body > start && in[body - 1] == '\r')
			--body;
		size_t k = start;
		if (first && body - start >= 3 && (uint8_t)in[k] == 0xEF && (uint8_t)in[k + 1] == 0xBB &&
		    (uint8_t)in[k + 2] == 0xBF)
			k += 3; // UTF-8 BOM: kept, not part of the key
		first = false;
		size_t ks = k;
		while (ks < body && (in[ks] == ' ' || in[ks] == '\t'))
			++ks;
		int match = -1;
		if (ks < body && in[ks] != ';' && in[ks] != '#' && in[ks] != '[') {
			size_t eq = ks;
			while (eq < body && in[eq] != '=')
				++eq;
			if (eq < body) {
				size_t ke = eq;
				while (ke > ks && (in[ke - 1] == ' ' || in[ke - 1] == '\t'))
					--ke;
				char key[24];
				size_t kl = ke - ks;
				if (kl < sizeof key) {
					memcpy(key, in + ks, kl);
					key[kl] = 0;
					for (int i = 0; i < n; ++i)
						if (netCfgKeyIs(key, keys[i]))
							match = i;
				}
			}
		}
		if (match < 0) {
			put(in + start, next - start);
		} else {
			put(in + start, ks - start); // the BOM and the indent, if any
			puts_(keys[match]);
			puts_(" = ");
			puts_(values[match]);
			put(in + body, next - body); // the original line end ("" on the last line)
			found[match] = true;
		}
		pos = next;
	}
	for (int i = 0; i < n; ++i) {
		if (found[i])
			continue;
		if (o > 0 && out[o - 1] != '\n')
			puts_(eol); // last line had no line end
		puts_(keys[i]);
		puts_(" = ");
		puts_(values[i]);
		puts_(eol);
	}
	return overflow ? 0 : o;
}

#endif // NET_CONFIG_H
