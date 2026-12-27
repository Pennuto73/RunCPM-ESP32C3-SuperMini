#ifndef MODEM_CORE_H
#define MODEM_CORE_H

// Hayes-compatible WiFi modem for CP/M programs (phase 7).
//
// A CP/M program sees a serial port at four Z80 I/O ports (modem_port.h):
//   base+0  IN  status, like a Motorola 6850 ACIA:
//               bit 0 = a byte can be read, bit 1 = a byte can be written,
//               bit 2 = no carrier (no connection), bit 3 = not clear to send
//           OUT control (ignored, as the 6850 master reset that programs send)
//   base+1  IN  data: next received byte;  OUT data: byte to the modem
//   base+2  IN  modem lines: bit 7 = modem present (always 1), bit 0 = carrier,
//               bit 1 = on line (data mode), bit 2 = dialing
//           OUT bit 0 = DTR: writing 0 hangs up, like dropping DTR on a real modem
//   base+3  IN  a counter of 1/100 s (wraps at 256), for the program's timeouts
// Bytes written in command mode are AT commands; once connected they go to
// the remote host, through the telnet protocol (ATNET1, default) or raw
// (ATNET0). "+++" with one second of silence before and after returns to
// command mode (ATO goes back on line).
//
// AT commands (several in one line: ATE0V1):
//   ATDhost[:port]  dial (TCP, port 23 by default); ATDT/ATDP the same
//   ATDSn, ATDn     dial phonebook entry n (1-20)
//   ATH             hang up                ATO   back on line
//   ATZ             reload modem.ini       AT&F  factory settings
//   AT&W            save the settings in modem.ini
//   AT&V            settings and phonebook
//   AT&Zn=host[:port][,name]  store entry n;  AT&Zn=  delete it
//   AT&Z?           list the phonebook, one "&Zn=host:port,name" line each
//   ATEn ATVn ATQn  echo, verbal results, quiet
//   ATNETn          telnet protocol on (1) or off (0)
//   ATSn=v ATSn?    S7: seconds to wait for the connection (30),
//                   S12: escape guard time in 1/50 s (50)
//   ATI0 ATI1       name and version; network status
//   A/              repeat the last command
//   ATL ATM ATX ATB ATC ATP ATT  accepted and ignored (speaker, dial mode...)
// Results: OK CONNECT NO CARRIER ERROR NO DIALTONE BUSY NO ANSWER
// (ATV0: 0 1 3 4 6 7 8). No answer to incoming calls.
//
// modem.ini in the SD root keeps settings and phonebook (see modemIniParse);
// AT&W and AT&Z rewrite only their own lines (netConfigSet in net_config.h).
//
// Pure C++: the network and the file come from the Net and Store interfaces,
// the time in milliseconds from the caller. Unit tested on a PC (tests/modem).

#include <ctype.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net_config.h" // netConfigSet(), netCfgKeyIs(), netCfgNum()

#define MODEM_INI "modem.ini"
#define MODEM_INI_TMP "MODEM.TMP"
#define MODEM_INI_MAX 4096
#define MODEM_BOOK_MAX 20
#define MODEM_HOST_MAX 64
#define MODEM_NAME_MAX 32
#define MODEM_TTYPE_MAX 16
#define MODEM_RX_SIZE 2048 // power of 2
#define MODEM_TX_SIZE 1100 // an XMODEM-1K block, escaped, fits
#define MODEM_CMD_MAX 80
#define MODEM_VERSION "1.0"

namespace modem {

// Network: one outgoing TCP connection at a time. Non-blocking.
struct Net {
	virtual ~Net() {}
	virtual bool up() = 0;                                // WiFi (or host network) usable
	virtual int open(const char *host, uint16_t port) = 0; // 0 = connecting, -1 = name not found, -2 = other error
	virtual int pollOpen() = 0;                           // 1 = connected, 0 = still connecting, -2 = refused, -3 = failed
	virtual int send(const uint8_t *buf, size_t len) = 0; // bytes taken (0 = socket full), -1 = closed
	virtual int recv(uint8_t *buf, size_t len) = 0;       // bytes read (0 = none yet), -1 = closed
	virtual void close() = 0;
	virtual void describe(char *buf, size_t size) = 0;    // one line for ATI1
	// Why the last open()/pollOpen() failed, for the log ("" = not known)
	virtual const char *lastError() { return ""; }
	// The program has taken n more received bytes: an implementation that
	// does TCP flow control by hand would open the window by n (sockets do
	// it by themselves: no-op).
	virtual void consumed(size_t n) { (void)n; }
};

// modem.ini. load: bytes read, -1 = no file, -2 = error or larger than max.
struct Store {
	virtual ~Store() {}
	virtual long load(char *buf, size_t max) = 0;
	virtual bool save(const char *buf, size_t len) = 0;
};

typedef void (*LogFn)(const char *fmt, ...);

enum Result : uint8_t {
	MR_OK = 0,
	MR_CONNECT = 1,
	MR_NOCARRIER = 3,
	MR_ERROR = 4,
	MR_NODIALTONE = 6,
	MR_BUSY = 7,
	MR_NOANSWER = 8,
};

static inline const char *resultText(Result r) {
	switch (r) {
	case MR_OK: return "OK";
	case MR_CONNECT: return "CONNECT";
	case MR_NOCARRIER: return "NO CARRIER";
	case MR_ERROR: return "ERROR";
	case MR_NODIALTONE: return "NO DIALTONE";
	case MR_BUSY: return "BUSY";
	case MR_NOANSWER: return "NO ANSWER";
	}
	return "ERROR";
}

struct Entry {
	char host[MODEM_HOST_MAX]; // empty = no entry
	uint16_t port;
	char name[MODEM_NAME_MAX];
};

struct Settings {
	bool echo, verbose, quiet, telnet;
	uint8_t s7;  // seconds to wait for the connection
	uint8_t s12; // escape guard time, 1/50 s
	char ttype[MODEM_TTYPE_MAX];
};

static inline void defaults(Settings &s) {
	s.echo = true;
	s.verbose = true;
	s.quiet = false;
	s.telnet = true;
	s.s7 = 30;
	s.s12 = 50;
	strcpy(s.ttype, "ANSI");
}

// ---------------------------------------------------------------------------
// host[:port][,name] -> Entry. Host: letters, digits, '.', '-', '_'.
static inline bool parseTarget(const char *s, Entry &e) {
	while (*s == ' ' || *s == '"')
		++s;
	size_t n = 0;
	while (*s && *s != ':' && *s != ',' && *s != ' ' && *s != '"') {
		char c = *s++;
		if (!isalnum((unsigned char)c) && c != '.' && c != '-' && c != '_')
			return false;
		if (n + 1 >= sizeof e.host)
			return false;
		e.host[n++] = c;
	}
	e.host[n] = 0;
	if (!n)
		return false;
	e.port = 23;
	while (*s == ' ' || *s == '"')
		++s;
	if (*s == ':') {
		++s;
		long p = 0;
		int digits = 0;
		while (isdigit((unsigned char)*s) && digits < 6) {
			p = p * 10 + (*s++ - '0');
			++digits;
		}
		if (!digits || p < 1 || p > 65535)
			return false;
		e.port = (uint16_t)p;
	}
	while (*s == ' ' || *s == '"')
		++s;
	e.name[0] = 0;
	if (*s == ',') {
		++s;
		while (*s == ' ')
			++s;
		size_t m = 0;
		while (*s && *s != '"' && m + 1 < sizeof e.name) {
			unsigned char c = (unsigned char)*s++;
			e.name[m++] = (c >= 32 && c < 127) ? (char)c : '?';
		}
		while (m && e.name[m - 1] == ' ')
			--m;
		e.name[m] = 0;
		while (*s == '"' || *s == ' ')
			++s;
	}
	return *s == 0 || *s == '\r' || *s == '\n';
}

// modem.ini:
//   ; comment            [sections] ignored, keys case-insensitive
//   echo = 1             verbose = 1      quiet = 0      telnet = 1
//   s7 = 30              s12 = 50         ttype = ANSI
//   1 = bbs.example.com:23, Example BBS        (phonebook, 1-20)
// Wrong lines are reported with their number and ignored.
typedef void (*IniReport)(int line, const char *text);

static inline void modemIniParse(const char *text, size_t len, Settings &st, Entry *book, IniReport report) {
	size_t pos = 0;
	int line = 0;
	if (len >= 3 && (uint8_t)text[0] == 0xEF && (uint8_t)text[1] == 0xBB && (uint8_t)text[2] == 0xBF)
		pos = 3;
	while (pos < len) {
		++line;
		size_t start = pos;
		while (pos < len && text[pos] != '\n')
			++pos;
		size_t end = pos;
		if (pos < len)
			++pos;
		if (end > start && text[end - 1] == '\r')
			--end;
		char buf[160];
		size_t n = end - start;
		if (n >= sizeof buf) {
			if (report)
				report(line, "line too long, ignored");
			continue;
		}
		memcpy(buf, text + start, n);
		buf[n] = 0;
		char *p = buf;
		while (*p == ' ' || *p == '\t')
			++p;
		if (!*p || *p == ';' || *p == '#' || *p == '[')
			continue;
		char *eq = strchr(p, '=');
		if (!eq) {
			if (report)
				report(line, "no '=', ignored");
			continue;
		}
		char *ke = eq;
		while (ke > p && (ke[-1] == ' ' || ke[-1] == '\t'))
			--ke;
		*ke = 0;
		char *v = eq + 1;
		while (*v == ' ' || *v == '\t')
			++v;
		char *ve = v + strlen(v);
		while (ve > v && (ve[-1] == ' ' || ve[-1] == '\t'))
			--ve;
		*ve = 0;
		int num;
		if (netCfgKeyIs(p, "echo") || netCfgKeyIs(p, "verbose") || netCfgKeyIs(p, "quiet") ||
		    netCfgKeyIs(p, "telnet")) {
			if (strcmp(v, "0") && strcmp(v, "1")) {
				if (report)
					report(line, "0 or 1, ignored");
				continue;
			}
			bool on = v[0] == '1';
			if (netCfgKeyIs(p, "echo"))
				st.echo = on;
			else if (netCfgKeyIs(p, "verbose"))
				st.verbose = on;
			else if (netCfgKeyIs(p, "quiet"))
				st.quiet = on;
			else
				st.telnet = on;
		} else if (netCfgKeyIs(p, "s7") || netCfgKeyIs(p, "s12")) {
			if (!netCfgNum(v, 255, &num) || num < 1) {
				if (report)
					report(line, "a number 1-255, ignored");
				continue;
			}
			if (netCfgKeyIs(p, "s7"))
				st.s7 = (uint8_t)num;
			else
				st.s12 = (uint8_t)num;
		} else if (netCfgKeyIs(p, "ttype")) {
			size_t m = strlen(v);
			bool ok = m > 0 && m < MODEM_TTYPE_MAX;
			for (size_t i = 0; ok && i < m; ++i)
				ok = v[i] > 32 && v[i] < 127;
			if (!ok) {
				if (report)
					report(line, "ttype: 1-15 letters, ignored");
				continue;
			}
			strcpy(st.ttype, v);
		} else if (netCfgNum(p, MODEM_BOOK_MAX, &num) && num >= 1) {
			Entry e;
			if (!*v) {
				book[num - 1].host[0] = 0; // "5 =": no entry
				continue;
			}
			if (!parseTarget(v, e)) {
				if (report)
					report(line, "phonebook: host[:port][, name], ignored");
				continue;
			}
			book[num - 1] = e;
		} else if (report) {
			report(line, "unknown key (echo, verbose, quiet, telnet, s7, s12, ttype, 1-20), ignored");
		}
	}
}

// ---------------------------------------------------------------------------
// Telnet, client side. Accepts ECHO, SGA and BINARY from the server; offers
// SGA, BINARY, terminal type and window size (80x24); refuses the rest.
// No CR/LF translation: bytes other than IAC pass as they are.
class TelnetClient {
public:
	enum : uint8_t {
		SE = 240, SB = 250, WILL = 251, WONT = 252, DO = 253, DONT = 254, IAC = 255,
		O_BINARY = 0, O_ECHO = 1, O_SGA = 3, O_TTYPE = 24, O_NAWS = 31,
	};
	const char *ttype = "ANSI";

	void reset() {
		state_ = S_DATA;
		memset(us_, 0, sizeof us_);
		memset(him_, 0, sizeof him_);
		sbLen_ = 0;
	}
	// One byte from the network. Returns true with *data for the program;
	// writes the answer to send (up to 32 bytes) to reply[], *replyLen.
	bool feed(uint8_t b, uint8_t *data, uint8_t *reply, size_t *replyLen) {
		*replyLen = 0;
		switch (state_) {
		case S_DATA:
			if (b == IAC) {
				state_ = S_IAC;
				return false;
			}
			*data = b;
			return true;
		case S_IAC:
			state_ = S_DATA;
			switch (b) {
			case IAC: *data = IAC; return true;
			case WILL: state_ = S_WILL; return false;
			case WONT: state_ = S_WONT; return false;
			case DO: state_ = S_DO; return false;
			case DONT: state_ = S_DONT; return false;
			case SB: state_ = S_SB; sbLen_ = 0; return false;
			default: return false; // NOP, GA, DM, ...
			}
		case S_WILL:
			state_ = S_DATA;
			if (b == O_ECHO || b == O_SGA || b == O_BINARY) {
				if (!him_[b]) {
					him_[b] = true;
					put3(reply, replyLen, DO, b);
				}
			} else {
				put3(reply, replyLen, DONT, b);
			}
			return false;
		case S_WONT:
			state_ = S_DATA;
			if (b < NOPT && him_[b]) {
				him_[b] = false;
				put3(reply, replyLen, DONT, b);
			}
			return false;
		case S_DO:
			state_ = S_DATA;
			if (b == O_SGA || b == O_BINARY || b == O_TTYPE || b == O_NAWS) {
				if (!us_[b]) {
					us_[b] = true;
					put3(reply, replyLen, WILL, b);
					if (b == O_NAWS) {
						static const uint8_t naws[] = {IAC, SB, O_NAWS, 0, 80, 0, 24, IAC, SE};
						memcpy(reply + *replyLen, naws, sizeof naws);
						*replyLen += sizeof naws;
					}
				}
			} else {
				put3(reply, replyLen, WONT, b);
			}
			return false;
		case S_DONT:
			state_ = S_DATA;
			if (b < NOPT && us_[b]) {
				us_[b] = false;
				put3(reply, replyLen, WONT, b);
			}
			return false;
		case S_SB:
			if (b == IAC)
				state_ = S_SB_IAC;
			else if (sbLen_ < sizeof sb_)
				sb_[sbLen_++] = b;
			return false;
		case S_SB_IAC:
			if (b != SE) { // IAC IAC inside SB, or an error: keep collecting
				state_ = S_SB;
				return false;
			}
			state_ = S_DATA;
			if (sbLen_ >= 2 && sb_[0] == O_TTYPE && sb_[1] == 1 && us_[O_TTYPE]) { // SEND
				size_t n = 0;
				reply[n++] = IAC;
				reply[n++] = SB;
				reply[n++] = O_TTYPE;
				reply[n++] = 0; // IS
				for (const char *t = ttype; *t && n < 26; ++t)
					reply[n++] = (uint8_t)*t;
				reply[n++] = IAC;
				reply[n++] = SE;
				*replyLen = n;
			}
			return false;
		}
		state_ = S_DATA;
		return false;
	}
	bool binary() const { return us_[O_BINARY] && him_[O_BINARY]; }
	bool remoteEcho() const { return him_[O_ECHO]; }

private:
	enum State : uint8_t { S_DATA, S_IAC, S_WILL, S_WONT, S_DO, S_DONT, S_SB, S_SB_IAC };
	enum { NOPT = 40 };
	static void put3(uint8_t *r, size_t *n, uint8_t cmd, uint8_t opt) {
		r[*n] = IAC;
		r[*n + 1] = cmd;
		r[*n + 2] = opt;
		*n += 3;
	}
	State state_ = S_DATA;
	bool us_[NOPT] = {}, him_[NOPT] = {};
	uint8_t sb_[8];
	size_t sbLen_ = 0;
};

// ---------------------------------------------------------------------------
class Modem {
public:
	enum Mode : uint8_t { M_COMMAND, M_DIALING, M_ONLINE, M_ONLINE_COMMAND };

	void begin(Net *net, Store *store, LogFn log) {
		net_ = net;
		store_ = store;
		log_ = log;
		reset();
	}

	// --- CPU side ----------------------------------------------------------
	uint8_t status(uint32_t now) {
		poll(now);
		uint8_t s = 0;
		if (rxCount())
			s |= 0x01;
		if (txRoom() >= 2)
			s |= 0x02;
		else
			s |= 0x08;
		if (!connected())
			s |= 0x04;
		return s;
	}
	uint8_t read(uint32_t now) {
		poll(now);
		if (!rxCount())
			return lastRead_;
		lastRead_ = rx_[rxTail_];
		rxTail_ = (rxTail_ + 1) & (MODEM_RX_SIZE - 1);
		return lastRead_;
	}
	void write(uint8_t b, uint32_t now) {
		poll(now);
		switch (mode_) {
		case M_COMMAND:
		case M_ONLINE_COMMAND:
			commandByte(b);
			break;
		case M_DIALING: // any key aborts the call, as on a real modem
			net_->close();
			log("modem: call to %s:%u aborted by a key", host_, (unsigned)port_);
			mode_ = M_COMMAND;
			result(MR_NOCARRIER);
			break;
		case M_ONLINE:
			onlineByte(b, now);
			break;
		}
	}
	uint8_t lines(uint32_t now) {
		poll(now);
		uint8_t v = 0x80;
		if (connected())
			v |= 0x01;
		if (mode_ == M_ONLINE)
			v |= 0x02;
		if (mode_ == M_DIALING)
			v |= 0x04;
		return v;
	}
	void setLines(uint8_t v, uint32_t now) {
		poll(now);
		bool dtr = v & 1;
		if (!dtr && (connected() || mode_ == M_DIALING)) {
			log("modem: DTR dropped");
			hangup(MR_NOCARRIER);
		}
	}

	// Network work: call often (every status/data access does it).
	void poll(uint32_t now) {
		now_ = now;
		if (!loaded_)
			load();
		if (mode_ == M_DIALING) {
			int r = net_->pollOpen();
			if (r == 1) {
				mode_ = M_ONLINE;
				telnet_.reset();
				telnet_.ttype = set_.ttype;
				sent_ = recvd_ = 0;
				owed_ = 0;
				connAt_ = now;
				lastTx_ = now;
				plus_ = 0;
				log("modem: connected to %s:%u%s", host_, (unsigned)port_, set_.telnet ? " (telnet)" : " (raw)");
				result(MR_CONNECT);
			} else if (r < 0 || now - dialAt_ >= (uint32_t)set_.s7 * 1000) {
				net_->close();
				Result res = r == -2 ? MR_BUSY : MR_NOANSWER;
				const char *why = r < 0 ? net_->lastError() : "";
				log("modem: call to %s:%u: %s after %lu ms%s%s%s", host_, (unsigned)port_,
				    r == -2 ? "refused" : r < 0 ? "failed" : "no answer in time (S7)",
				    (unsigned long)(now - dialAt_), *why ? " (" : "", why, *why ? ")" : "");
				mode_ = M_COMMAND;
				result(res);
			}
			return;
		}
		if (!connected())
			return;
		giveBack();
		// "+++" then the guard time: command mode, the call stays up
		uint32_t guard = (uint32_t)set_.s12 * 20;
		if (plus_ && now - lastTx_ >= guard) {
			if (plus_ == 3) {
				plus_ = 0;
				mode_ = M_ONLINE_COMMAND;
				cmdLen_ = 0;
				result(MR_OK);
			} else {
				flushPlus();
			}
		}
		if (now == lastIo_ && txLen_ < MODEM_TX_SIZE / 2)
			return; // the socket at most once per millisecond
		lastIo_ = now;
		if (txLen_ && !sendTx())
			return;
		uint8_t buf[256];
		size_t room = MODEM_RX_SIZE - 1 - rxCount();
		if (room < 64)
			return; // the program is behind: TCP holds the rest
		int n = net_->recv(buf, room < sizeof buf ? room : sizeof buf);
		if (n < 0) {
			log("modem: connection to %s:%u closed by the remote side", host_, (unsigned)port_);
			hangup(MR_NOCARRIER);
			return;
		}
		recvd_ += (uint32_t)n;
		owed_ += (size_t)n;
		for (int i = 0; i < n; ++i) {
			if (!set_.telnet) {
				rxPut(buf[i]);
				continue;
			}
			uint8_t d, rep[32];
			size_t rl;
			if (telnet_.feed(buf[i], &d, rep, &rl))
				rxPut(d);
			if (rl)
				txRaw(rep, rl);
		}
		if (txLen_)
			sendTx();
	}

	// --- state, for the glue and the tests -----------------------------------
	Mode mode() const { return mode_; }
	bool connected() const { return mode_ == M_ONLINE || mode_ == M_ONLINE_COMMAND; }
	size_t rxPending() const { return rxCount(); } // received, not yet read by the program
	const Settings &settings() const { return set_; }
	const Entry &entry(int n) const { return book_[n - 1]; }
	TelnetClient &telnet() { return telnet_; }

private:
	// --- receive ring and transmit buffer ---------------------------------
	size_t rxCount() const { return (rxHead_ - rxTail_) & (MODEM_RX_SIZE - 1); }
	// Received bytes no longer waiting in rx_ (read by the program, or telnet
	// negotiation) go back to the network as window (Net::consumed), in steps
	// of 512 or when rx_ is empty. rx_ may also hold result codes: then less
	// is given back for a while, never more.
	void giveBack() {
		size_t in = rxCount();
		if (owed_ <= in)
			return;
		size_t n = owed_ - in;
		if (n >= 512 || in == 0) {
			net_->consumed(n);
			owed_ = in;
		}
	}
	void rxPut(uint8_t b) {
		if (rxCount() < MODEM_RX_SIZE - 1) {
			rx_[rxHead_] = b;
			rxHead_ = (rxHead_ + 1) & (MODEM_RX_SIZE - 1);
		}
	}
	void rxStr(const char *s) {
		while (*s)
			rxPut((uint8_t)*s++);
	}
	size_t txRoom() const { return MODEM_TX_SIZE - txLen_; }
	void txRaw(const uint8_t *b, size_t n) {
		if (n > txRoom())
			n = txRoom();
		memcpy(tx_ + txLen_, b, n);
		txLen_ += n;
	}
	bool sendTx() { // false: the connection is gone
		int n = net_->send(tx_, txLen_);
		if (n < 0) {
			log("modem: connection to %s:%u lost while sending", host_, (unsigned)port_);
			hangup(MR_NOCARRIER);
			return false;
		}
		sent_ += (uint32_t)n;
		memmove(tx_, tx_ + n, txLen_ - n);
		txLen_ -= n;
		return true;
	}
	void dataOut(uint8_t b) {
		if (set_.telnet && b == TelnetClient::IAC) {
			uint8_t two[2] = {b, b};
			txRaw(two, 2);
		} else {
			txRaw(&b, 1);
		}
	}
	void flushPlus() {
		for (; plus_; --plus_)
			dataOut('+');
	}
	void onlineByte(uint8_t b, uint32_t now) {
		uint32_t guard = (uint32_t)set_.s12 * 20;
		if (b == '+' && (plus_ ? now - lastTx_ < guard : now - lastTx_ >= guard) && plus_ < 3) {
			++plus_; // held back: maybe the escape
			lastTx_ = now;
			return;
		}
		flushPlus();
		dataOut(b);
		lastTx_ = now;
		if (txLen_ >= MODEM_TX_SIZE / 2)
			sendTx();
	}

	// --- results and command lines ------------------------------------------
	void result(Result r) {
		if (set_.quiet)
			return;
		char b[24];
		if (set_.verbose)
			snprintf(b, sizeof b, "\r\n%s\r\n", resultText(r));
		else
			snprintf(b, sizeof b, "%d\r", (int)r);
		rxStr(b);
	}
	void infoLine(const char *s) { // ATI, AT&V, AT&Z?: text before the OK
		if (!infoStarted_) {
			rxStr("\r\n");
			infoStarted_ = true;
		}
		rxStr(s);
		rxStr("\r\n");
	}
	void commandByte(uint8_t b) {
		if (set_.echo)
			rxPut(b);
		if (b == '\r') {
			cmd_[cmdLen_] = 0;
			if (cmdLen_ <= MODEM_CMD_MAX)
				execute(cmd_);
			else
				result(MR_ERROR);
			cmdLen_ = 0;
			return;
		}
		if (b == '\n')
			return;
		if (b == 8 || b == 127) {
			if (cmdLen_)
				--cmdLen_;
			return;
		}
		if (cmdLen_ < MODEM_CMD_MAX + 1)
			cmd_[cmdLen_++] = (char)b;
		if (cmdLen_ == 2 && toupper((unsigned char)cmd_[0]) == 'A' && cmd_[1] == '/') {
			cmdLen_ = 0; // A/ : the last command again, without CR
			if (set_.echo)
				rxPut('\r');
			execute(last_);
		}
	}
	void execute(const char *line) {
		while (*line == ' ')
			++line;
		if (toupper((unsigned char)line[0]) != 'A' || toupper((unsigned char)line[1]) != 'T')
			return; // not a command: ignored, as on a real modem
		if (line != last_)
			snprintf(last_, sizeof last_, "%s", line);
		infoStarted_ = false;
		Result r = run(line + 2);
		if (r != (Result)0xFF)
			result(r);
	}
	static int num(const char *&p, int dflt) {
		if (!isdigit((unsigned char)*p))
			return dflt;
		int v = 0;
		while (isdigit((unsigned char)*p) && v < 1000)
			v = v * 10 + (*p++ - '0');
		return v;
	}
	// Returns the result, or 0xFF when it has been given already (CONNECT later).
	Result run(const char *p) {
		for (;;) {
			char c = (char)toupper((unsigned char)*p);
			if (!c)
				return MR_OK;
			++p;
			int n;
			switch (c) {
			case ' ':
				break;
			case 'E':
			case 'V':
			case 'Q':
				n = num(p, 0);
				if (n > 1)
					return MR_ERROR;
				if (c == 'E')
					set_.echo = n;
				else if (c == 'V')
					set_.verbose = n;
				else
					set_.quiet = n;
				break;
			case 'H':
				num(p, 0);
				if (connected() || mode_ == M_DIALING) {
					log("modem: hung up (ATH)");
					hangup((Result)0xFF);
				}
				break;
			case 'Z':
				num(p, 0);
				if (connected())
					hangup((Result)0xFF);
				loaded_ = false;
				load();
				break;
			case 'I':
				n = num(p, 0);
				if (n == 0) {
					infoLine("RunCPM WiFi modem " MODEM_VERSION);
				} else if (n == 1) {
					char b[160];
					net_->describe(b, sizeof b);
					infoLine(b);
					if (connected()) {
						snprintf(b, sizeof b, "on line: %s:%u, %lu bytes sent, %lu received", host_,
						         (unsigned)port_, (unsigned long)sent_, (unsigned long)recvd_);
						infoLine(b);
					}
				} else {
					return MR_ERROR;
				}
				break;
			case 'O':
				num(p, 0);
				if (!connected())
					return MR_ERROR;
				mode_ = M_ONLINE;
				lastTx_ = now_;
				return MR_CONNECT;
			case 'D':
				return dial(p);
			case 'S': {
				int reg = num(p, -1);
				if (reg != 7 && reg != 12)
					return MR_ERROR;
				uint8_t &r = reg == 7 ? set_.s7 : set_.s12;
				if (*p == '?') {
					++p;
					char b[8];
					snprintf(b, sizeof b, "%03u", (unsigned)r);
					infoLine(b);
				} else if (*p == '=') {
					++p;
					n = num(p, -1);
					if (n < 1 || n > 255)
						return MR_ERROR;
					r = (uint8_t)n;
				} else {
					return MR_ERROR;
				}
				break;
			}
			case 'N':
				if (toupper((unsigned char)p[0]) != 'E' || toupper((unsigned char)p[1]) != 'T')
					return MR_ERROR;
				p += 2;
				n = num(p, 1);
				if (n > 1)
					return MR_ERROR;
				set_.telnet = n;
				break;
			case '&': {
				char c2 = (char)toupper((unsigned char)*p);
				if (c2)
					++p;
				if (c2 == 'F') {
					defaults(set_);
				} else if (c2 == 'W') {
					if (!saveSettings())
						return MR_ERROR;
				} else if (c2 == 'V') {
					view();
				} else if (c2 == 'Z') {
					return phonebook(p);
				} else {
					return MR_ERROR;
				}
				break;
			}
			case 'L': case 'M': case 'X': case 'B': case 'C': case 'P': case 'T':
				num(p, 0); // speaker, result set, dial mode: nothing to do
				break;
			default:
				return MR_ERROR;
			}
		}
	}
	void view() {
		char b[96];
		snprintf(b, sizeof b, "E%d V%d Q%d NET%d S7=%u S12=%u TTYPE=%s", set_.echo, set_.verbose, set_.quiet,
		         set_.telnet, (unsigned)set_.s7, (unsigned)set_.s12, set_.ttype);
		infoLine(b);
		listBook();
	}
	void listBook() {
		for (int i = 1; i <= MODEM_BOOK_MAX; ++i) {
			const Entry &e = book_[i - 1];
			if (!e.host[0])
				continue;
			char b[120];
			snprintf(b, sizeof b, "&Z%d=%s:%u,%s", i, e.host, (unsigned)e.port, e.name);
			infoLine(b);
		}
	}
	Result phonebook(const char *p) {
		if (*p == '?') {
			listBook();
			return MR_OK;
		}
		int n = num(p, -1);
		if (n < 1 || n > MODEM_BOOK_MAX)
			return MR_ERROR;
		if (*p == '?') {
			const Entry &e = book_[n - 1];
			char b[120];
			if (e.host[0])
				snprintf(b, sizeof b, "&Z%d=%s:%u,%s", n, e.host, (unsigned)e.port, e.name);
			else
				snprintf(b, sizeof b, "&Z%d=", n);
			infoLine(b);
			return MR_OK;
		}
		if (*p != '=')
			return MR_ERROR;
		++p;
		Entry e;
		while (*p == ' ')
			++p;
		if (!*p) {
			e.host[0] = 0;
			e.port = 0;
			e.name[0] = 0;
		} else if (!parseTarget(p, e)) {
			return MR_ERROR;
		}
		Entry old = book_[n - 1];
		book_[n - 1] = e;
		char key[4], val[MODEM_HOST_MAX + MODEM_NAME_MAX + 12];
		snprintf(key, sizeof key, "%d", n);
		if (e.host[0])
			snprintf(val, sizeof val, "%s:%u%s%s", e.host, (unsigned)e.port, e.name[0] ? ", " : "", e.name);
		else
			val[0] = 0;
		const char *keys[1] = {key}, *vals[1] = {val};
		if (!rewrite(keys, vals, 1)) {
			book_[n - 1] = old;
			return MR_ERROR;
		}
		log("modem: phonebook %d = %s", n, val[0] ? val : "(deleted)");
		return MR_OK;
	}
	Result dial(const char *p) {
		char c = (char)toupper((unsigned char)*p);
		if (c == 'T' || c == 'P')
			c = (char)toupper((unsigned char)*++p);
		Entry e;
		if (c == 'S') {
			++p;
			int n = num(p, -1);
			while (*p == ' ')
				++p;
			if (n < 1 || n > MODEM_BOOK_MAX || *p || !book_[n - 1].host[0])
				return MR_ERROR;
			e = book_[n - 1];
		} else {
			while (*p == ' ')
				++p;
			const char *q = p;
			int n = num(q, -1);
			while (*q == ' ')
				++q;
			if (n >= 1 && n <= MODEM_BOOK_MAX && !*q && book_[n - 1].host[0])
				e = book_[n - 1]; // ATD5: phonebook entry 5
			else if (!parseTarget(p, e))
				return MR_ERROR;
		}
		if (connected())
			return MR_ERROR; // ATH first
		if (!net_->up()) {
			log("modem: dial %s:%u: no network", e.host, (unsigned)e.port);
			return MR_NODIALTONE;
		}
		snprintf(host_, sizeof host_, "%s", e.host);
		port_ = e.port;
		log("modem: dialing %s:%u", host_, (unsigned)port_);
		int r = net_->open(host_, port_);
		if (r < 0) {
			const char *why = net_->lastError();
			log("modem: call to %s:%u: %s%s%s%s", host_, (unsigned)port_, r == -1 ? "name not found" : "failed",
			    *why ? " (" : "", why, *why ? ")" : "");
			return r == -1 ? MR_NOANSWER : MR_NOCARRIER;
		}
		mode_ = M_DIALING;
		dialAt_ = now_;
		return (Result)0xFF; // CONNECT or a failure, later
	}
	void hangup(Result r) {
		bool was = connected();
		net_->close();
		owed_ = 0;
		if (was)
			log("modem: call ended after %lu s, %lu bytes sent, %lu received", (unsigned long)((now_ - connAt_) / 1000),
			    (unsigned long)sent_, (unsigned long)recvd_);
		mode_ = M_COMMAND;
		txLen_ = 0;
		plus_ = 0;
		cmdLen_ = 0;
		if (r != (Result)0xFF)
			result(r);
	}

	// --- modem.ini -----------------------------------------------------------
	static void iniReport(int line, const char *text) {
		if (logRef())
			logRef()("modem: " MODEM_INI " line %d: %s", line, text);
	}
	void load() {
		loaded_ = true;
		defaults(set_);
		memset(book_, 0, sizeof book_);
		char *buf = (char *)malloc(MODEM_INI_MAX + 1);
		if (!buf)
			return;
		long n = store_->load(buf, MODEM_INI_MAX);
		if (n == -1)
			log("modem: no " MODEM_INI " in the SD root, factory settings");
		else if (n < 0)
			log("modem: " MODEM_INI " not readable or larger than %d bytes, factory settings", MODEM_INI_MAX);
		if (n > 0) {
			logRef() = log_;
			modemIniParse(buf, (size_t)n, set_, book_, iniReport);
			int entries = 0;
			for (int i = 0; i < MODEM_BOOK_MAX; ++i)
				entries += book_[i].host[0] != 0;
			log("modem: " MODEM_INI " read, %d phonebook entries", entries);
		}
		free(buf);
	}
	bool saveSettings() {
		char s7[4], s12[4];
		snprintf(s7, sizeof s7, "%u", (unsigned)set_.s7);
		snprintf(s12, sizeof s12, "%u", (unsigned)set_.s12);
		const char *keys[] = {"echo", "verbose", "quiet", "telnet", "s7", "s12", "ttype"};
		const char *vals[] = {set_.echo ? "1" : "0", set_.verbose ? "1" : "0", set_.quiet ? "1" : "0",
		                      set_.telnet ? "1" : "0", s7, s12, set_.ttype};
		if (!rewrite(keys, vals, 7))
			return false;
		log("modem: settings saved in " MODEM_INI " (AT&W)");
		return true;
	}
	// New text of modem.ini with these keys changed, every other line kept.
	bool rewrite(const char *const *keys, const char *const *vals, int n) {
		static const char tmpl[] =
		    "; RunCPM WiFi modem: settings (AT&W) and phonebook (AT&Z). README, modem.ini\r\n"
		    "[settings]\r\n"
		    "echo = 1\r\nverbose = 1\r\nquiet = 0\r\ntelnet = 1\r\ns7 = 30\r\ns12 = 50\r\nttype = ANSI\r\n"
		    "\r\n[phonebook]\r\n";
		char *in = (char *)malloc(MODEM_INI_MAX + 1);
		size_t outSize = MODEM_INI_MAX + 512;
		char *out = (char *)malloc(outSize);
		bool ok = false;
		if (in && out) {
			long len = store_->load(in, MODEM_INI_MAX);
			if (len == -1) { // no file yet: start from the template
				len = (long)strlen(tmpl);
				memcpy(in, tmpl, (size_t)len);
			}
			if (len >= 0) {
				size_t m = netConfigSet(in, (size_t)len, out, outSize, keys, vals, n);
				if (m && m <= MODEM_INI_MAX)
					ok = store_->save(out, m);
				if (!ok)
					log("modem: " MODEM_INI " not saved (SD error or file too large)");
			} else {
				log("modem: " MODEM_INI " not readable or too large, not changed");
			}
		} else {
			log("modem: " MODEM_INI " not saved (no memory)");
		}
		free(in);
		free(out);
		return ok;
	}

	void reset() {
		mode_ = M_COMMAND;
		rxHead_ = rxTail_ = 0;
		txLen_ = 0;
		cmdLen_ = 0;
		plus_ = 0;
		last_[0] = 0;
		lastRead_ = 0;
		loaded_ = false;
		defaults(set_);
		memset(book_, 0, sizeof book_);
	}
	void log(const char *fmt, ...) {
		if (!log_)
			return;
		char b[160];
		va_list ap;
		va_start(ap, fmt);
		vsnprintf(b, sizeof b, fmt, ap);
		va_end(ap);
		log_("%s", b);
	}

	static LogFn &logRef() { // for iniReport, a plain function
		static LogFn f = nullptr;
		return f;
	}
	Net *net_ = nullptr;
	Store *store_ = nullptr;
	LogFn log_ = nullptr;
	Mode mode_ = M_COMMAND;
	Settings set_;
	Entry book_[MODEM_BOOK_MAX];
	bool loaded_ = false;
	TelnetClient telnet_;
	uint8_t rx_[MODEM_RX_SIZE];
	size_t rxHead_ = 0, rxTail_ = 0;
	uint8_t tx_[MODEM_TX_SIZE];
	size_t txLen_ = 0;
	char cmd_[MODEM_CMD_MAX + 2];
	size_t cmdLen_ = 0;
	char last_[MODEM_CMD_MAX + 2];
	bool infoStarted_ = false;
	uint8_t lastRead_ = 0;
	uint8_t plus_ = 0;
	uint32_t now_ = 0, lastTx_ = 0, lastIo_ = 0xFFFFFFFF, dialAt_ = 0, connAt_ = 0;
	uint32_t sent_ = 0, recvd_ = 0;
	size_t owed_ = 0; // received from the network, not yet given back (giveBack)
	char host_[MODEM_HOST_MAX];
	uint16_t port_ = 0;
};

} // namespace modem

#endif // MODEM_CORE_H
