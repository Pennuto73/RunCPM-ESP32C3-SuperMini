// Host test for RunCPM/modem_core.h: AT commands, dialing, data, telnet,
// "+++", phonebook and modem.ini, with a fake network and a fake SD.
// Build and run:  make -C tests/modem
#include "../../RunCPM/modem_core.h"

#include <string>
#include <vector>

static int failures = 0, checks = 0;
static std::string lastOut;
static std::string esc(const std::string &s) {
	std::string r;
	for (unsigned char c : s) {
		char b[8];
		if (c >= 32 && c < 127)
			r += (char)c;
		else {
			snprintf(b, sizeof b, "\\x%02X", c);
			r += b;
		}
	}
	return r;
}
static std::string sentText(void);
static void check(bool ok, const char *what, int line) {
	++checks;
	if (!ok) {
		++failures;
		printf("FAIL line %d: %s\n   last output: \"%s\"  sent: \"%s\"\n", line, what, esc(lastOut).c_str(),
		       esc(sentText().substr(0, 80)).c_str());
	}
}
#define CHECK(c) check((c), #c, __LINE__)

static std::string logText;
static void fakeLog(const char *fmt, ...) {
	char b[256];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	logText += b;
	logText += "\n";
}

struct FakeNet : modem::Net {
	bool netUp = true;
	int openResult = 0;     // what open() returns
	int pollResult = 0;     // what pollOpen() returns
	bool isOpen = false, closedByPeer = false;
	std::string host;
	uint16_t port = 0;
	std::string sent;       // everything sent
	std::string incoming;   // to be received
	size_t sendLimit = 1u << 30;
	bool up() override { return netUp; }
	int open(const char *h, uint16_t p) override {
		host = h;
		port = p;
		if (openResult == 0)
			isOpen = true;
		return openResult;
	}
	int pollOpen() override { return pollResult; }
	int send(const uint8_t *b, size_t n) override {
		if (!isOpen || closedByPeer)
			return -1;
		if (n > sendLimit)
			n = sendLimit;
		sent.append((const char *)b, n);
		return (int)n;
	}
	int recv(uint8_t *b, size_t n) override {
		if (!isOpen)
			return -1;
		if (incoming.empty())
			return closedByPeer ? -1 : 0;
		if (n > incoming.size())
			n = incoming.size();
		memcpy(b, incoming.data(), n);
		incoming.erase(0, n);
		return (int)n;
	}
	void close() override { isOpen = false; }
	size_t given = 0;       // window given back (consumed)
	void consumed(size_t n) override { given += n; }
	void describe(char *b, size_t n) override { snprintf(b, n, "WiFi: test, IP 10.0.0.2"); }
	std::string why;        // what lastError() says
	const char *lastError() override { return why.c_str(); }
};

struct FakeStore : modem::Store {
	bool exists = false, failSave = false;
	std::string text;
	int saves = 0;
	long load(char *buf, size_t max) override {
		if (!exists)
			return -1;
		if (text.size() > max)
			return -2;
		memcpy(buf, text.data(), text.size());
		return (long)text.size();
	}
	bool save(const char *b, size_t n) override {
		if (failSave)
			return false;
		text.assign(b, n);
		exists = true;
		++saves;
		return true;
	}
};

static FakeNet net;
static FakeStore store;
static modem::Modem *m;
static uint32_t now = 1000;

static std::string drain() {
	std::string s;
	while (m->status(now) & 1)
		s += (char)m->read(now);
	lastOut = s;
	return s;
}
static std::string sentText(void) { return net.sent; }
static std::string type(const char *s) {
	for (; *s; ++s)
		m->write((uint8_t)*s, now);
	return drain();
}
static void tick(uint32_t ms) {
	for (uint32_t i = 0; i < ms; i += 10) {
		now += 10;
		m->status(now);
	}
}
static void fresh(void) {
	delete m;
	m = new modem::Modem;
	net = FakeNet();
	logText.clear();
	m->begin(&net, &store, fakeLog);
}
static void connect(const char *dial = "ATDbbs.example.com:2323\r") {
	type(dial);
	net.pollResult = 1;
	tick(10);
	drain();
	net.pollResult = 0;
	net.sent.clear();
}

int main() {
	store = FakeStore();
	fresh();

	// --- command mode ---
	CHECK(type("AT\r") == "AT\r\r\nOK\r\n");
	CHECK(logText.find("no modem.ini in the SD root") != std::string::npos);
	CHECK(type("at\r") == "at\r\r\nOK\r\n");
	CHECK(type("ATE0\r") == "ATE0\r\r\nOK\r\n"); // echo of this line still on
	CHECK(type("AT\r") == "\r\nOK\r\n");
	CHECK(type("ATV0\r") == "0\r");
	CHECK(type("ATX9\r") == "0\r");
	CHECK(type("ATK\r") == "4\r");
	CHECK(type("ATV1Q1\r") == "");
	CHECK(type("ATQ0\r") == "\r\nOK\r\n");
	CHECK(type("hello\r") == ""); // not a command: ignored
	CHECK(type("ATI0\r") == "\r\nRunCPM WiFi modem " MODEM_VERSION "\r\n\r\nOK\r\n");
	CHECK(type("ATI1\r") == "\r\nWiFi: test, IP 10.0.0.2\r\n\r\nOK\r\n");
	CHECK(type("A/") == "\r\nWiFi: test, IP 10.0.0.2\r\n\r\nOK\r\n");
	CHECK(type("ATI9\r") == "\r\nERROR\r\n");
	CHECK(type("ATS7?\r") == "\r\n030\r\n\r\nOK\r\n");
	CHECK(type("ATS7=10\r") == "\r\nOK\r\n" && m->settings().s7 == 10);
	CHECK(type("ATS7=0\r") == "\r\nERROR\r\n");
	CHECK(type("ATS9=1\r") == "\r\nERROR\r\n");
	CHECK(type("ATNET0\r") == "\r\nOK\r\n" && !m->settings().telnet);
	CHECK(type("ATNET1\r") == "\r\nOK\r\n" && m->settings().telnet);
	CHECK(type("ATAT\x08\x08\r") == "\r\nOK\r\n"); // backspace
	CHECK(type("ATO\r") == "\r\nERROR\r\n");      // not connected
	CHECK(type("ATD\r") == "\r\nERROR\r\n");
	CHECK(type("ATDbad host!\r") == "\r\nERROR\r\n");
	CHECK(type("ATD host:70000\r") == "\r\nERROR\r\n");
	CHECK((m->status(now) & 0x06) == 0x06); // can write, no carrier
	CHECK(m->lines(now) == 0x80);

	// --- dialing ---
	net.netUp = false;
	CHECK(type("ATDTexample.com\r") == "\r\nNO DIALTONE\r\n");
	net.netUp = true;
	net.openResult = -1;
	CHECK(type("ATDTnowhere.invalid\r") == "\r\nNO ANSWER\r\n");
	CHECK(logText.find("name not found") != std::string::npos);
	net.openResult = 0;
	CHECK(type("ATDTexample.com\r") == "");
	CHECK(net.host == "example.com" && net.port == 23);
	CHECK(m->mode() == modem::Modem::M_DIALING && m->lines(now) == 0x84);
	net.pollResult = -2;
	tick(10);
	CHECK(drain() == "\r\nBUSY\r\n" && m->mode() == modem::Modem::M_COMMAND);
	// a failed connection: NO ANSWER, the log says why and after how long
	net.pollResult = -3;
	net.why = "error 113: Software caused connection abort";
	logText.clear();
	std::string out = type("ATDexample.com\r");
	tick(30);
	out += drain();
	CHECK(out == "\r\nNO ANSWER\r\n");
	CHECK(logText.find("call to example.com:23: failed after ") != std::string::npos &&
	      logText.find("ms (error 113: Software caused connection abort)") != std::string::npos);
	net.openResult = -1; // and the DNS error, when open() fails
	net.why = "DNS lookup error 202";
	type("ATDnowhere.invalid\r");
	CHECK(logText.find("name not found (DNS lookup error 202)") != std::string::npos);
	net.openResult = 0;
	net.why = "";
	net.pollResult = 0;
	type("ATDexample.com\r");
	tick(9000);
	CHECK(drain() == "");
	tick(1100); // S7 = 10 s
	CHECK(drain() == "\r\nNO ANSWER\r\n");
	type("ATDexample.com\r");
	tick(100);
	CHECK(type("x") == "\r\nNO CARRIER\r\n"); // a key aborts the call
	CHECK(logText.find("aborted by a key") != std::string::npos);

	// --- on line ---
	connect();
	CHECK(net.host == "bbs.example.com" && net.port == 2323);
	CHECK(m->mode() == modem::Modem::M_ONLINE && m->lines(now) == 0x83);
	CHECK((m->status(now) & 0x04) == 0);
	type("ATZ\r");
	tick(10);
	CHECK(net.sent == "ATZ\r"); // data, not a command
	net.sent.clear();
	m->write(0xFF, now);
	tick(10);
	CHECK(net.sent == "\xFF\xFF"); // IAC doubled
	net.sent.clear();
	net.incoming = std::string("Welcome\r\n\xFF\xFF!", 12);
	tick(10);
	CHECK(m->rxPending() == 11); // received, not read yet (memory diagnostics)
	CHECK(net.given == 0);       // window: nothing given back while the bytes wait
	CHECK(drain() == std::string("Welcome\r\n\xFF!", 11));
	CHECK(m->rxPending() == 0);
	CHECK(net.given == 12);      // all read: the 12 received bytes (IAC IAC too) given back
	// window given back in steps of 512 while the program reads, never ahead
	net.given = 0;
	net.incoming = std::string(1500, 'x');
	tick(100); // 256 bytes per poll
	CHECK(m->rxPending() == 1500 && net.given == 0);
	for (int i = 0; i < 600; ++i)
		m->read(now);
	m->status(now);
	CHECK(net.given == 512 && m->rxPending() == 900); // one step of 512
	for (int i = 0; i < 300; ++i)
		m->read(now);
	m->status(now);
	CHECK(net.given == 512);     // 388 more read: under 512, kept for later
	drain();
	CHECK(net.given == 1500);
	// negotiation: WILL ECHO, WILL SGA, DO TTYPE, SB TTYPE SEND, DO NAWS, DO LINEMODE(34), WILL STATUS(5)
	net.incoming = std::string("\xFF\xFB\x01\xFF\xFB\x03\xFF\xFD\x18\xFF\xFA\x18\x01\xFF\xF0\xFF\xFD\x1F\xFF\xFD\x22\xFF\xFB\x05"
	                           "ok",
	                           26);
	tick(10);
	CHECK(drain() == "ok");
	CHECK(net.sent == std::string("\xFF\xFD\x01\xFF\xFD\x03\xFF\xFB\x18\xFF\xFA\x18\x00"
	                              "ANSI\xFF\xF0\xFF\xFB\x1F\xFF\xFA\x1F\x00\x50\x00\x18\xFF\xF0\xFF\xFC\x22\xFF\xFE\x05",
	                              37));
	CHECK(m->telnet().remoteEcho());
	net.sent.clear();
	// binary both ways
	net.incoming = std::string("\xFF\xFB\x00\xFF\xFD\x00", 6);
	tick(10);
	CHECK(net.sent == std::string("\xFF\xFD\x00\xFF\xFB\x00", 6) && m->telnet().binary());
	net.sent.clear();

	// "+++": guard time, three '+', guard time
	tick(1100);
	type("+++");
	tick(500);
	CHECK(drain() == "" && m->mode() == modem::Modem::M_ONLINE);
	tick(600);
	CHECK(drain() == "\r\nOK\r\n" && m->mode() == modem::Modem::M_ONLINE_COMMAND);
	CHECK(net.sent == ""); // the '+' were not sent
	CHECK(m->lines(now) == 0x81);
	CHECK(type("ATI1\r").find("on line: bbs.example.com:2323") != std::string::npos);
	CHECK(type("ATO\r") == "\r\nCONNECT\r\n" && m->mode() == modem::Modem::M_ONLINE);
	// '+' without the guard before: data
	type("a+++");
	tick(1100);
	CHECK(net.sent == "a+++" && m->mode() == modem::Modem::M_ONLINE);
	net.sent.clear();
	// four '+': data
	tick(1100);
	type("++++");
	tick(1100);
	CHECK(net.sent == "++++" && m->mode() == modem::Modem::M_ONLINE);
	net.sent.clear();
	// "+++" followed by data within the guard: data
	tick(1100);
	type("+++x");
	tick(1100);
	CHECK(net.sent == "+++x");
	net.sent.clear();
	// back to command mode, ATH
	tick(1100);
	type("+++");
	tick(1100);
	drain();
	CHECK(type("ATH\r") == "\r\nOK\r\n" && !net.isOpen && m->mode() == modem::Modem::M_COMMAND);
	CHECK(logText.find("call ended after") != std::string::npos);

	// remote side closes
	connect();
	net.incoming = "bye";
	net.closedByPeer = true;
	tick(10);
	tick(10);
	CHECK(drain() == "bye\r\nNO CARRIER\r\n" && m->mode() == modem::Modem::M_COMMAND);
	CHECK(logText.find("closed by the remote side") != std::string::npos);
	net.closedByPeer = false;

	// DTR drop
	connect();
	m->setLines(1, now);
	CHECK(m->connected());
	m->setLines(0, now);
	CHECK(!m->connected() && drain() == "\r\nNO CARRIER\r\n");

	// raw mode: no IAC processing
	type("ATNET0\r");
	connect();
	net.incoming = "\xFF\xFB\x01";
	tick(10);
	CHECK(drain() == "\xFF\xFB\x01" && net.sent == "");
	m->write(0xFF, now);
	tick(10);
	CHECK(net.sent == "\xFF");
	m->setLines(0, now);
	drain();
	type("ATNET1\r");

	// back-pressure: socket full, status says "not ready" when the buffer is full
	connect();
	net.sendLimit = 0;
	int ready = 0;
	for (int i = 0; i < 2000 && (m->status(now) & 2); ++i, ++ready)
		m->write('x', now);
	CHECK(ready > 1000 && ready < 1100);
	CHECK((m->status(now) & 0x0A) == 0x08);
	net.sendLimit = 1u << 30;
	tick(10);
	CHECK((m->status(now) & 2) && net.sent.size() == (size_t)ready);
	m->setLines(0, now);
	drain();

	// --- phonebook and modem.ini ---
	CHECK(type("AT&Z1=bbs.one.org:23,One BBS\r") == "\r\nOK\r\n");
	CHECK(store.saves == 1);
	CHECK(store.text.find("[settings]\r\necho = 1\r\n") != std::string::npos);
	CHECK(store.text.find("[phonebook]\r\n1 = bbs.one.org:23, One BBS\r\n") != std::string::npos);
	CHECK(type("AT&Z2=two.net\r") == "\r\nOK\r\n");
	CHECK(type("AT&Z?\r") == "\r\n&Z1=bbs.one.org:23,One BBS\r\n&Z2=two.net:23,\r\n\r\nOK\r\n");
	CHECK(type("AT&Z2?\r") == "\r\n&Z2=two.net:23,\r\n\r\nOK\r\n");
	CHECK(type("AT&Z3?\r") == "\r\n&Z3=\r\n\r\nOK\r\n");
	CHECK(type("AT&Z21=x.org\r") == "\r\nERROR\r\n");
	CHECK(type("AT&Z3=bad host\r") == "\r\nERROR\r\n");
	CHECK(type("ATDS2\r") == "" && net.host == "two.net" && net.port == 23);
	type("x");
	drain();
	CHECK(type("ATD1\r") == "" && net.host == "bbs.one.org");
	type("x");
	drain();
	CHECK(type("ATDS3\r") == "\r\nERROR\r\n");
	CHECK(type("AT&Z2=\r") == "\r\nOK\r\n");
	CHECK(store.text.find("\r\n2 = \r\n") != std::string::npos);
	CHECK(type("AT&Z?\r") == "\r\n&Z1=bbs.one.org:23,One BBS\r\n\r\nOK\r\n");
	store.failSave = true;
	CHECK(type("AT&Z4=four.org\r") == "\r\nERROR\r\n");
	CHECK(type("AT&Z4?\r") == "\r\n&Z4=\r\n\r\nOK\r\n"); // not kept when not saved
	store.failSave = false;
	// AT&W, ATZ, AT&F
	type("ATS12=25V0\r");
	CHECK(type("AT&W\r") == "0\r");
	CHECK(store.text.find("echo = 0\r\nverbose = 0\r\n") != std::string::npos);
	CHECK(store.text.find("s12 = 25\r\n") != std::string::npos);
	type("AT&F\r");
	CHECK(m->settings().echo && m->settings().s12 == 50);
	CHECK(type("ATZ\r") == "ATZ\r0\r" && !m->settings().echo && m->settings().s12 == 25);
	CHECK(m->entry(1).port == 23 && std::string(m->entry(1).name) == "One BBS");
	CHECK(type("AT&V\r") ==
	      "\r\nE0 V0 Q0 NET1 S7=10 S12=25 TTYPE=ANSI\r\n&Z1=bbs.one.org:23,One BBS\r\n0\r");

	// a hand-written modem.ini: comments, other line ends, wrong lines
	store.text = "# mio\nEcho=1\nverbose = 2\n 5 = \"bbs.five.it:6400, Five \" \n7=bad host\nttype = VT100\n"
	             "colour = 1\n";
	fresh();
	CHECK(type("AT\r") == "AT\r\r\nOK\r\n");
	CHECK(m->entry(5).port == 6400 && std::string(m->entry(5).host) == "bbs.five.it" &&
	      std::string(m->entry(5).name) == "Five");
	CHECK(std::string(m->settings().ttype) == "VT100");
	CHECK(logText.find("modem.ini line 3: 0 or 1, ignored") != std::string::npos);
	CHECK(logText.find("modem.ini line 5: phonebook") != std::string::npos);
	CHECK(logText.find("modem.ini line 7: unknown key") != std::string::npos);
	CHECK(logText.find("modem.ini read, 1 phonebook entries") != std::string::npos);
	type("AT&Z1=one.org\r");
	CHECK(store.text == "# mio\nEcho=1\nverbose = 2\n 5 = \"bbs.five.it:6400, Five \" \n7=bad host\nttype = VT100\n"
	                    "colour = 1\n1 = one.org:23\n");
	connect("ATDS5\r");
	CHECK(net.port == 6400);

	// tools/sd/modem-example.ini: as shipped (all commented out) and with
	// every "; key = value" line turned on
	{
		FILE *f = fopen("../../tools/sd/modem-example.ini", "rb");
		CHECK(f != NULL);
		std::string ex;
		if (f) {
			char b[512];
			size_t n;
			while ((n = fread(b, 1, sizeof b, f)) > 0)
				ex.append(b, n);
			fclose(f);
		}
		static int reports;
		reports = 0;
		modem::IniReport count = [](int, const char *) { ++reports; };
		modem::Settings st;
		modem::defaults(st);
		modem::Entry book[MODEM_BOOK_MAX] = {};
		modem::modemIniParse(ex.data(), ex.size(), st, book, count);
		CHECK(reports == 0 && !book[0].host[0] && st.s7 == 30);
		std::string on, line;
		for (size_t i = 0; i < ex.size(); ++i) {
			line += ex[i];
			if (ex[i] == '\n' || i + 1 == ex.size()) {
				size_t eq = line.find(" = ");
				if (line.compare(0, 2, "; ") == 0 && eq != std::string::npos &&
				    line.find(' ', 2) == eq && line.compare(2, 6, "number") != 0)
					line = line.substr(2); // "; key = value", not the explanations

				on += line;
				line.clear();
			}
		}
		modem::modemIniParse(on.data(), on.size(), st, book, count);
		CHECK(reports == 0);
		CHECK(st.echo && st.verbose && !st.quiet && st.telnet && st.s7 == 30 && st.s12 == 50 &&
		      std::string(st.ttype) == "ANSI");
		CHECK(std::string(book[0].host) == "bbs.example.com" && book[0].port == 23 &&
		      std::string(book[0].name) == "Example BBS");
		CHECK(std::string(book[1].host) == "192.168.1.50" && book[1].port == 2323 && !book[2].host[0]);
	}

	delete m;
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
