// Host test for RunCPM/http_files.h: file list, upload, delete and rename,
// run against an in-memory SD and a fake WebServer (fake/WebServer.h).
// Build and run:  make -C tests/http
// Built four times: as is, with -DHTTP_READ_ONLY, with -DDISPLAY_CONSOLE
// (display form on the root page) and with both.
#include <WebServer.h>

#include <cstdarg>
#include <cstdio>
#include <string>

std::map<std::string, FakeNode> fakeSd;
FakeSdClass SD;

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
#define SYSLOG(...) fakeLog(__VA_ARGS__)
#define HTTP_PORT 80
#define LED 8
#define LEDinv 0
#define HIGH 1
#define LOW 0
static void digitalWrite(int, int) {}
static uint32_t millis(void) { return 0; }
static void _sys_cacheclose(void) {}

namespace tcon {
static bool telnet = false; // a telnet client is attached
static int busy = 0;        // httpTryBegin() without httpEnd()
static char netHost[33] = "runcpm2"; // config.ini: hostname
static bool httpTryBegin(void) {
	if (telnet)
		return false;
	++busy;
	return true;
}
static void httpEnd(void) { --busy; }
} // namespace tcon

#include "../../RunCPM/net_config.h"
// The disk LED of abstraction_arduino.h and tcon::cfgWrite, as stand-ins
static bool diskLedOn = true;
static void diskLedSet(bool on) { diskLedOn = on; }
static int diskLedCalls = 0; // the LED around SD accesses, as abstraction_arduino.h
static void diskLed(uint8_t) { ++diskLedCalls; }
static std::string written; // keys and values of the last cfgWrite
static const char *writeError = NULL;
namespace tcon {
static const char *cfgWrite(const char *const *keys, const char *const *vals, int n) {
	written.clear();
	for (int i = 0; i < n; ++i)
		written += std::string(keys[i]) + "=" + vals[i] + ";";
	return writeError;
}
} // namespace tcon

#ifdef DISPLAY_CONSOLE
// The display API of display_term.h and tcon::cfgSave, as stand-ins
static bool dispSquare = false; // ST7789: no contrast, four rotations, colours
static int dispContrast = 128, dispRot = 0, savedC = -2, savedR = -2;
static long dispFg = 0x07E0, dispBg = 0, savedFg = -2, savedBg = -2;
static std::string savedDisp;
static const char *saveError = NULL;
static bool displayRotationOk(int d) { return d == 0 || d == 180 || (dispSquare && (d == 90 || d == 270)); }
static bool displayHasContrast(void) { return !dispSquare; }
static bool displayHasColours(void) { return dispSquare; }
static int displayRotation(void) { return dispRot; }
static int displayContrast(void) { return dispSquare ? -1 : dispContrast; }
static long displayFg(void) { return dispSquare ? dispFg : -1; }
static long displayBg(void) { return dispSquare ? dispBg : -1; }
static const char *displayName(void) { return dispSquare ? "ST7789 240x240" : "Nokia 5110"; }
static const char *displayCfgName(void) { return dispSquare ? "st7789" : "nokia"; }
static void displaySet(int c, int r) {
	if (c >= 0)
		dispContrast = c;
	if (r >= 0)
		dispRot = r;
}
static void displaySetColours(long f, long b) {
	if (f >= 0)
		dispFg = f;
	if (b >= 0)
		dispBg = b;
}
namespace tcon {
static const char *cfgSave(const char *d, int c, int r, long f, long b) {
	savedDisp = d;
	savedC = c;
	savedR = r;
	savedFg = f;
	savedBg = b;
	return saveError;
}
} // namespace tcon
#endif

#include "../../RunCPM/http_files.h"

static int failures = 0, checks = 0;
static void check(bool ok, const char *what, int line) {
	++checks;
	if (!ok) {
		++failures;
		printf("FAIL line %d: %s\n", line, what);
	}
}
#define CHECK(c) check((c), #c, __LINE__)

static bool has(const std::string &s, const char *part) { return s.find(part) != std::string::npos; }
static bool exists(const char *p) { return fakeFind(p) != fakeSd.end(); }

static void freshSd(void) {
	fakeSd.clear();
	fakeSd["A"] = FakeNode{true, false, ""};
	fakeSd["A/0"] = FakeNode{true, false, ""};
	fakeSd["A/0/PIP.COM"] = FakeNode{false, false, "pip"};
	fakeSd["A/0/STAT.COM"] = FakeNode{false, false, "stat"};
	fakeSd["A/0/PROVA.TXT"] = FakeNode{false, false, "prova upload\n"};
	fakeSd["A/0/RO.TXT"] = FakeNode{false, true, "read-only"};
	fakeSd["A/0/nome lungo.txt"] = FakeNode{false, false, "x"};
	fakeSd["A/0/SUB"] = FakeNode{true, false, ""};
	fakeSd["b"] = FakeNode{true, false, ""};
	fakeSd["b/0"] = FakeNode{true, false, ""};
	fakeSd["b/0/PIP.COM"] = FakeNode{false, false, "pip b"};
	logText.clear();
	tcon::telnet = false;
}

static const char *origin __attribute__((unused)) = NULL; // Origin header of the next POST, NULL = none

static void get(const char *uri) {
	hfs::web.reset(HTTP_GET, uri);
	hfs::onRequest();
}

#ifndef HTTP_READ_ONLY
static hfs::UploadHandler handler;

// POST of the list's form: args "op", then "f" for each name, then extra pairs.
static void post(const char *uri, const char *op, std::vector<const char *> files,
                 std::vector<std::pair<const char *, const char *>> extra = {}) {
	hfs::web.reset(HTTP_POST, uri);
	if (origin)
		hfs::web.addHeader("Origin", origin);
	hfs::web.addArg("op", op);
	for (auto f : files)
		hfs::web.addArg("f", f);
	for (auto &e : extra)
		hfs::web.addArg(e.first, e.second);
	if (handler.canHandle(HTTP_POST, hfs::web.uri()))
		handler.handle(hfs::web, HTTP_POST, hfs::web.uri());
	else
		hfs::onRequest();
}

static void upload(const char *uri, const char *name, const std::string &data, bool overwrite = false) {
	hfs::web.reset(HTTP_POST, uri);
	if (origin)
		hfs::web.addHeader("Origin", origin);
	hfs::web.contentLength = (int)data.size() + 300;
	HTTPUpload up;
	up.filename = name;
	up.status = UPLOAD_FILE_START;
	handler.upload(hfs::web, hfs::web.uri(), up);
	for (size_t i = 0; i < data.size(); i += sizeof up.buf) {
		up.status = UPLOAD_FILE_WRITE;
		up.currentSize = std::min(sizeof up.buf, data.size() - i);
		memcpy(up.buf, data.data() + i, up.currentSize);
		handler.upload(hfs::web, hfs::web.uri(), up);
	}
	up.status = UPLOAD_FILE_END;
	handler.upload(hfs::web, hfs::web.uri(), up);
	if (overwrite)
		hfs::web.addArg("overwrite", "1");
	handler.handle(hfs::web, HTTP_POST, hfs::web.uri());
}
#endif

int main() {
	const std::string &body = hfs::web.body;
	const int &code = hfs::web.code;

	// Root page: drives, and the display form (display, not read-only)
	freshSd();
	get("/");
	CHECK(code == 200);
	CHECK(has(body, "<a href=\"/A/\">A:</a>"));
#if defined(DISPLAY_CONSOLE) && !defined(HTTP_READ_ONLY)
	CHECK(has(body, "<b>Display</b> (Nokia 5110, saved in config.ini as nokia.*)"));
	CHECK(!has(body, "name=\"fg\""));
	CHECK(has(body, "name=\"contrast\" min=\"0\" max=\"255\" value=\"128\""));
	CHECK(has(body, "<option value=\"0\" selected>0</option><option value=\"180\">180</option></select>"));
	CHECK(!has(body, "value=\"90\""));
	CHECK(has(body, "name=\"op\" value=\"display\">Apply and save</button>"));

	auto disp = [](std::vector<std::pair<const char *, const char *>> args) {
		hfs::web.reset(HTTP_POST, "/");
		if (origin)
			hfs::web.addHeader("Origin", origin);
		hfs::web.addArg("op", "display");
		for (auto &a : args)
			hfs::web.addArg(a.first, a.second);
		hfs::onRequest();
	};
	savedC = savedR = -2;
	disp({{"contrast", "150"}, {"rotation", "180"}});
	CHECK(code == 200);
	CHECK(dispContrast == 150 && dispRot == 180);
	CHECK(savedC == 150 && savedR == 180 && savedDisp == "nokia" && savedFg == -1 && savedBg == -1);
	CHECK(has(body, "Display: contrast 150, rotation 180 degrees. Saved in config.ini."));
	CHECK(has(body, "<title>runcpm2</title>"));
	CHECK(has(logText, "http: display contrast 150, rotation 180 degrees, saved in config.ini"));
	CHECK(tcon::busy == 0);
	get("/");
	CHECK(has(body, "value=\"150\""));
	CHECK(has(body, "<option value=\"180\" selected>"));

	// Refused values change nothing
	savedC = savedR = -2;
	disp({{"contrast", "256"}, {"rotation", "0"}});
	CHECK(code == 400 && has(body, "Contrast: a number 0-255. Nothing changed."));
	disp({{"contrast", "-1"}});
	CHECK(code == 400);
	disp({{"contrast", "12a"}});
	CHECK(code == 400);
	disp({{"contrast", "100"}, {"rotation", "90"}});
	CHECK(code == 400 && has(body, "cannot take that rotation"));
	disp({{"rotation", "45"}});
	CHECK(code == 400);
	disp({});
	CHECK(code == 400 && has(body, "No setting in the request"));
	CHECK(dispContrast == 150 && dispRot == 180 && savedC == -2 && savedR == -2);

	// Applied but not saved
	saveError = "SD write error";
	disp({{"contrast", "90"}});
	CHECK(code == 500 && dispContrast == 90);
	CHECK(has(body, "Applied, but NOT saved in config.ini: SD write error. It is lost at the next reset."));
	CHECK(has(logText, "NOT saved: SD write error"));
	saveError = NULL;

	// While telnet is attached: 503, nothing applied
	tcon::telnet = true;
	disp({{"contrast", "10"}});
	CHECK(code == 503 && dispContrast == 90);
	tcon::telnet = false;

	// ST7789: no contrast field, four rotations; a contrast sent is ignored
	dispSquare = true;
	dispRot = 0;
	get("/");
	CHECK(has(body, "<b>Display</b> (ST7789"));
	CHECK(!has(body, "name=\"contrast\""));
	CHECK(has(body, "<option value=\"90\">90</option><option value=\"180\">180</option>"
	                "<option value=\"270\">270</option>"));
	savedC = savedR = -2;
	disp({{"contrast", "50"}, {"rotation", "270"}});
	CHECK(code == 200 && dispRot == 270 && savedC == -1 && savedR == 270 && savedDisp == "st7789");
	// Colours: selects with the named colours, the current one selected
	get("/");
	CHECK(has(body, "saved in config.ini as st7789.*"));
	CHECK(has(body, "text <select name=\"fg\"><option selected>green</option><option>amber</option>"));
	CHECK(has(body, "background <select name=\"bg\"><option>green</option>"));
	CHECK(has(body, "<option selected>black</option>"));
	disp({{"rotation", "0"}, {"fg", "amber"}, {"bg", "darkblue"}});
	CHECK(code == 200 && dispFg == 0xFD20 && dispBg == 0x0010 && savedFg == 0xFD20 && savedBg == 0x0010);
	CHECK(has(body, "Display: rotation 0 degrees, text amber on darkblue. Saved in config.ini."));
	disp({{"fg", "#FFFFFF"}});
	CHECK(code == 200 && dispFg == 0xFFFF && savedFg == 0xFFFF && savedBg == -1 && savedR == -1);
	dispFg = 0x1234; // a colour without a name (0x1234 in config.ini): offered as it is
	get("/");
	CHECK(has(body, "<option selected>0x1234</option></select>"));
	savedFg = -2;
	disp({{"fg", "pink"}});
	CHECK(code == 400 && has(body, "Text colour: a colour name") && dispFg == 0x1234 && savedFg == -2);
	dispSquare = false;
#else
	CHECK(!has(body, "<b>Display</b>"));
	hfs::web.reset(HTTP_POST, "/");
	hfs::web.addArg("op", "display");
	hfs::web.addArg("contrast", "100");
	hfs::onRequest();
	CHECK(code == 405);
#endif

	// Disk LED form: with or without a display, not read-only
	get("/");
#ifndef HTTP_READ_ONLY
	CHECK(has(body, "<b>Disk LED</b> (the board's LED, saved in config.ini as disk_led)"));
	CHECK(has(body, "<option value=\"on\" selected>on: shows the disk activity</option>"));
	CHECK(has(body, "name=\"op\" value=\"diskled\">Apply and save</button>"));
	auto led = [](const char *v) {
		hfs::web.reset(HTTP_POST, "/");
		if (origin)
			hfs::web.addHeader("Origin", origin);
		hfs::web.addArg("op", "diskled");
		hfs::web.addArg("disk_led", v);
		hfs::onRequest();
	};
	written.clear();
	led("off");
	CHECK(code == 200 && !diskLedOn && written == "disk_led=off;" && has(body, "Disk LED off. Saved in config.ini."));
	CHECK(has(logText, "http: disk LED off, saved in config.ini") && tcon::busy == 0);
	get("/");
	CHECK(has(body, "<option value=\"off\" selected>off: only CP/M programs drive it (port 1Ah)</option>"));
	written.clear();
	led("maybe");
	CHECK(code == 400 && !diskLedOn && written.empty() && has(body, "Disk LED: on or off. Nothing changed."));
	writeError = "SD write error";
	led("on");
	CHECK(code == 500 && diskLedOn && has(body, "Applied, but NOT saved in config.ini: SD write error"));
	writeError = NULL;
	origin = "http://evil.example";
	written.clear();
	led("off");
	CHECK(code == 403 && diskLedOn && written.empty());
	origin = NULL;
#else
	CHECK(!has(body, "<form") && !has(body, "Disk LED"));
	hfs::web.reset(HTTP_POST, "/");
	hfs::web.addArg("op", "diskled");
	hfs::web.addArg("disk_led", "off");
	hfs::onRequest();
	CHECK(code == 405 && diskLedOn);
#endif

	// File list (the LED goes through diskLed(): disk_led = off is kept)
	freshSd();
	diskLedCalls = 0;
	get("/A/0/");
	CHECK(code == 200 && diskLedCalls >= 2);
	CHECK(has(body, "<title>runcpm2 A: user 0</title>"));
	CHECK(has(body, "<h3>runcpm2 A: user 0</h3>"));
	CHECK(has(body, "PIP.COM</a>"));
	CHECK(has(body, "nome lungo.txt  (not a CP/M 8.3 name)"));
	CHECK(!has(body, ">SUB<"));
#ifdef HTTP_READ_ONLY
	CHECK(!has(body, "checkbox"));
	CHECK(!has(body, "<form"));
	CHECK(!has(body, "value=\"del\""));
#else
	CHECK(has(body, "<input type=\"checkbox\" name=\"f\" value=\"PIP.COM\" form=\"ops\">"));
	CHECK(!has(body, "value=\"nome lungo.txt\""));
	CHECK(has(body, "<form id=\"ops\" method=\"post\" action=\"./\">"));
	CHECK(has(body, "name=\"op\" value=\"del\">Delete...</button>"));
	CHECK(has(body, "name=\"op\" value=\"ren\">Rename...</button>"));
	CHECK(has(body, "enctype=\"multipart/form-data\""));

	// Delete: the first step only asks
	post("/A/0/", "del", {"PIP.COM", "stat.com"});
	CHECK(code == 200);
	CHECK(exists("A/0/PIP.COM") && exists("A/0/STAT.COM"));
	CHECK(has(body, "Delete 2 files from A: user 0? This cannot be undone."));
	CHECK(has(body, "<input type=\"hidden\" name=\"f\" value=\"PIP.COM\">"));
	CHECK(has(body, "<input type=\"hidden\" name=\"f\" value=\"STAT.COM\">"));
	CHECK(has(body, "value=\"delok\">Yes, delete</button>"));
	CHECK(tcon::busy == 0);

	post("/A/0/", "del", {"GONE.TXT"});
	CHECK(has(body, "GONE.TXT  (not found, will be skipped)"));
	CHECK(has(body, "Delete 1 file from A: user 0?"));

	// Delete: the confirmed step
	post("/A/0/", "delok", {"PIP.COM", "STAT.COM", "GONE.TXT", "RO.TXT"});
	CHECK(code == 200);
	CHECK(!exists("A/0/PIP.COM") && !exists("A/0/STAT.COM"));
	CHECK(exists("A/0/RO.TXT"));
	CHECK(exists("b/0/PIP.COM")); // same name in another drive: untouched
	CHECK(has(body, "PIP.COM  deleted"));
	CHECK(has(body, "GONE.TXT  not found"));
	CHECK(has(body, "RO.TXT  SD error, not deleted"));
	CHECK(has(body, "2 of 4 deleted."));
	CHECK(has(logText, "http: delete A/0/PIP.COM: deleted"));
	CHECK(has(logText, "http: delete A/0/GONE.TXT: not found"));
	CHECK(tcon::busy == 0);

	// A folder with a CP/M name is never deleted
	freshSd();
	post("/A/0/", "delok", {"SUB"});
	CHECK(exists("A/0/SUB"));
	CHECK(has(body, "SUB  is a folder, not deleted"));

	// Drive B: with its folder in lowercase
	freshSd();
	post("/B/0/", "delok", {"PIP.COM"});
	CHECK(!exists("b/0/PIP.COM"));
	CHECK(exists("A/0/PIP.COM"));
	CHECK(has(logText, "http: delete B/0/PIP.COM: deleted"));

	// Refused requests change nothing
	freshSd();
	size_t files = fakeSd.size();
	post("/A/0/", "delok", {});
	CHECK(code == 400 && has(body, "No file ticked"));
	post("/A/0/", "delok", {"../B/0/PIP.COM"});
	CHECK(code == 400 && has(body, "not a CP/M 8.3 name"));
	post("/A/0/", "delok", {"PIP.COM", "nome lungo.txt"});
	CHECK(code == 400 && has(body, "not a CP/M 8.3 name"));
	post("/A/0/", "delok", {"*.COM"});
	CHECK(code == 400);
	post("/A/0/", "wipe", {"PIP.COM"});
	CHECK(code == 400 && has(body, "Unknown operation"));
	post("/A/7/", "delok", {"PIP.COM"});
	CHECK(code == 404);
	tcon::telnet = true;
	post("/A/0/", "delok", {"PIP.COM"});
	CHECK(code == 503);
	tcon::telnet = false;
	CHECK(fakeSd.size() == files);
	CHECK(exists("A/0/PIP.COM"));
	CHECK(tcon::busy == 0);

	// Rename: the first step only asks
	freshSd();
	post("/A/0/", "ren", {"PIP.COM", "STAT.COM"});
	CHECK(code == 400 && has(body, "Tick exactly one file"));
	post("/A/0/", "ren", {"PIP.COM"});
	CHECK(code == 200);
	CHECK(has(body, "<input type=\"hidden\" name=\"f\" value=\"PIP.COM\">"));
	CHECK(has(body, "name=\"to\" value=\"PIP.COM\""));
	CHECK(has(body, "value=\"renok\">Rename</button>"));
	post("/A/0/", "ren", {"GONE.TXT"});
	CHECK(code == 404);

	// Rename: the confirmed step
	post("/A/0/", "renok", {"PIP.COM"}, {{"to", " pip2.com "}});
	CHECK(code == 200 && has(body, "PIP.COM renamed to PIP2.COM."));
	CHECK(has(body, "<title>runcpm2</title>"));
	CHECK(!exists("A/0/PIP.COM") && exists("A/0/PIP2.COM"));
	CHECK(fakeFind("A/0/PIP2.COM")->second.data == "pip");
	CHECK(has(logText, "http: renamed A/0/PIP.COM to PIP2.COM"));

	post("/A/0/", "renok", {"PIP2.COM"}, {{"to", "STAT.COM"}});
	CHECK(code == 409 && has(body, "STAT.COM already exists. Nothing changed."));
	CHECK(fakeFind("A/0/STAT.COM")->second.data == "stat" && exists("A/0/PIP2.COM"));
	post("/A/0/", "renok", {"PIP2.COM"}, {{"to", "SUB"}});
	CHECK(code == 409 && exists("A/0/PIP2.COM"));
	post("/A/0/", "renok", {"PIP2.COM"}, {{"to", "nuovo nome.txt"}});
	CHECK(code == 400 && has(body, "\"nuovo nome.txt\" is not a CP/M 8.3 name"));
	post("/A/0/", "renok", {"PIP2.COM"}, {{"to", "<b>.TXT"}});
	CHECK(code == 400 && !has(body, "<b>"));
	post("/A/0/", "renok", {"PIP2.COM"}, {{"to", "../B/0/X.COM"}});
	CHECK(code == 400 && exists("A/0/PIP2.COM"));
	post("/A/0/", "renok", {"PIP2.COM"}, {{"to", "pip2.com"}});
	CHECK(code == 200 && has(body, "Same name. Nothing changed."));
	post("/A/0/", "renok", {"RO.TXT"}, {{"to", "RW.TXT"}});
	CHECK(code == 500 && exists("A/0/RO.TXT") && !exists("A/0/RW.TXT"));
	post("/A/0/", "renok", {"GONE.TXT"}, {{"to", "NEW.TXT"}});
	CHECK(code == 404 && !exists("A/0/NEW.TXT"));
	post("/A/0/", "renok", {"PIP2.COM"});
	CHECK(code == 400 && exists("A/0/PIP2.COM")); // no new name
	CHECK(tcon::busy == 0);

	// Upload still works next to the new operations
	freshSd();
	upload("/A/0/", "conta.bas", std::string(5000, 'x'));
	CHECK(code == 200 && has(body, "CONTA.BAS saved in A: user 0, 5000 bytes."));
	CHECK(exists("A/0/CONTA.BAS") && fakeFind("A/0/CONTA.BAS")->second.data.size() == 5000);
	CHECK(!exists(HTTP_UPLOAD_TMP));
	upload("/A/0/", "PROVA.TXT", "seconda\n");
	CHECK(code == 409 && fakeFind("A/0/PROVA.TXT")->second.data == "prova upload\n");
	upload("/A/0/", "PROVA.TXT", "seconda\n", true);
	CHECK(code == 200 && fakeFind("A/0/PROVA.TXT")->second.data == "seconda\n");
	upload("/A/0/", "abcdefghi.txt", "x");
	CHECK(code == 400 && !exists(HTTP_UPLOAD_TMP));
	CHECK(tcon::busy == 0);

	// POST outside a user area
	post("/A/", "delok", {"PIP.COM"});
	CHECK(code == 405);

	// Rule 4: POSTs sent by a page of another site are refused (CSRF)
	CHECK(hfs::web.collected == 0); // httpBegin() not called in this test
	httpBegin();
	CHECK(hfs::web.collected == 1);
	freshSd();
	origin = "http://evil.example";
	post("/A/0/", "delok", {"PIP.COM"});
	CHECK(code == 403 && exists("A/0/PIP.COM") && has(logText, "refused: sent by a page of another site"));
	post("/A/0/", "renok", {"PIP.COM"}, {{"to", "X.COM"}});
	CHECK(code == 403 && exists("A/0/PIP.COM") && !exists("A/0/X.COM"));
	upload("/A/0/", "EVIL.COM", "x");
	CHECK(code == 403 && !exists("A/0/EVIL.COM") && !exists(HTTP_UPLOAD_TMP));
	upload("/A/0/", "PIP.COM", "x", true);
	CHECK(code == 403 && fakeFind("A/0/PIP.COM")->second.data == "pip");
	origin = "null"; // sandboxed page or local file
	post("/A/0/", "delok", {"PIP.COM"});
	CHECK(code == 403 && exists("A/0/PIP.COM"));
	origin = "http://runcpm2.local:8080"; // another port is another site
	post("/A/0/", "delok", {"PIP.COM"});
	CHECK(code == 403 && exists("A/0/PIP.COM"));
	CHECK(tcon::busy == 0);
	origin = "HTTP://RunCPM2.local"; // our own page (any case)
	post("/A/0/", "delok", {"PIP.COM"});
	CHECK(code == 200 && !exists("A/0/PIP.COM"));
	upload("/A/0/", "OK.COM", "x");
	CHECK(code == 200 && exists("A/0/OK.COM"));
	origin = NULL; // no Origin (curl): served
	post("/A/0/", "delok", {"STAT.COM"});
	CHECK(code == 200 && !exists("A/0/STAT.COM"));
	CHECK(tcon::busy == 0);
#ifdef DISPLAY_CONSOLE
	origin = "http://evil.example";
	savedC = savedR = -2;
	dispContrast = 100;
	disp({{"contrast", "10"}});
	CHECK(code == 403 && dispContrast == 100 && savedC == -2);
	origin = "http://runcpm2.local";
	disp({{"contrast", "10"}});
	CHECK(code == 200 && dispContrast == 10 && savedC == 10);
	origin = NULL;
#endif
#endif

	printf("%d checks, %d failures%s\n", checks, failures,
#ifdef HTTP_READ_ONLY
	       " (HTTP_READ_ONLY)"
#else
	       ""
#endif
	);
	return failures ? 1 : 0;
}
