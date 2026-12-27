#ifndef HTTP_FILES_H
#define HTTP_FILES_H

// HTTP file server for the SD card. On by default; #define DISABLE_HTTP in
// network_config.h to leave it out. Included by console_telnet.h.
//
//   GET /             list of drives, the display and disk LED settings forms
//   POST /            display settings (op=display, contrast, rotation, fg,
//                     bg): applied and saved in config.ini as this display
//                     type's lines (st7789.rotation = ...); disk LED
//                     (op=diskled, disk_led = on/off). Not with HTTP_READ_ONLY.
//   GET /A/           user areas of drive A:
//   GET /A/0/         files of A: user 0, with an upload form
//   GET /A/0/PIP.COM  download the file
//   POST /A/0/        upload a file to A: user 0 (multipart/form-data, field
//                     "file"; field "overwrite" to replace an existing file).
//                     Not with HTTP_READ_ONLY.
//   POST /A/0/        delete or rename files of A: user 0 (urlencoded form:
//                     "op" = del, delok, ren, renok; "f" = a file name, once
//                     per file; "to" = the new name). del and ren only show a
//                     confirmation page, delok and renok change the SD.
//                     Not with HTTP_READ_ONLY.
//
// Rules (enforced together with console_telnet.h, under its mutex):
//  1. telnet client attached   -> every request gets "503 telnet session active"
//  2. no telnet client         -> requests are served
//  3. request in progress      -> a new telnet client is accepted but waits,
//     with a notice, and is attached automatically when the request is over
//  4. a POST (upload, delete, rename, display settings) sent by a page of
//     another site is refused (403): its browser says so in the Origin
//     header. Without this, any web page opened on a PC of the LAN could
//     delete files on the SD with a hidden form (cross-site request forgery).
//     Requests with no Origin (curl, old browsers) are served.
//  A transfer is aborted if the browser stops reading for about 10 s
//  (NetworkClient::write gives up after 10 x 1 s without progress), so a
//  stalled browser cannot keep telnet suspended for long.
// - Served ONLY from the emulator task (httpPoll() is called from _kbhit,
//   _getch and the halted loop), so SdFat is never used by two tasks at once.
//   Consequences: requests are handled only while CP/M polls the console, and
//   CP/M is paused while a file is being sent.
// - Upload: only CP/M 8.3 names (upper-cased), at most HTTP_UPLOAD_MAX bytes,
//   into an existing user area. The data goes to HTTP_UPLOAD_TMP in the SD
//   root (CP/M never looks there), which is renamed to A/0/NAME.EXT only when
//   the whole file has arrived: an interrupted upload leaves nothing in the
//   CP/M drives. A file with the same name is replaced only if the form asks
//   for it.
// - Delete and rename: only files of the user area in the URL, only CP/M 8.3
//   names, always after a confirmation page; a rename never replaces a file.
//   Nothing else on the SD is ever written or deleted.
//   CP/M is paused while the file arrives, but a program that has the same
//   file open would not notice the change: upload, delete and rename from
//   the CP/M prompt.

// FS.h (pulled in by WebServer.h) redefines SdFat's FILE_READ/FILE_WRITE:
// keep SdFat's meaning for the RunCPM code that follows.
#pragma push_macro("FILE_READ")
#pragma push_macro("FILE_WRITE")
#undef FILE_READ
#undef FILE_WRITE
#include <WebServer.h>
#pragma pop_macro("FILE_READ")
#pragma pop_macro("FILE_WRITE")
#include "http_path.h"

namespace hfs {

static WebServer web(HTTP_PORT);
static uint32_t lastPoll = 0;

#ifndef HTTP_READ_ONLY
#ifndef HTTP_UPLOAD_MAX
#define HTTP_UPLOAD_MAX 8388608UL // largest CP/M 2.2 file: 8 MB
#endif
#ifndef HTTP_UPLOAD_TMP
#define HTTP_UPLOAD_TMP "UPLOAD.TMP" // in the SD root, outside the CP/M drives
#endif
#endif

static String htmlEsc(const char *s) {
	String o;
	for (; *s; ++s) {
		switch (*s) {
		case '&': o += "&amp;"; break;
		case '<': o += "&lt;"; break;
		case '>': o += "&gt;"; break;
		case '"': o += "&quot;"; break;
		case '\'': o += "&#39;"; break;
		default: o += *s;
		}
	}
	return o;
}

static String urlEnc(const char *s) {
	static const char hex[] = "0123456789ABCDEF";
	String o;
	for (; *s; ++s) {
		char c = *s;
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_' || c == '/') {
			o += c;
		} else {
			o += '%';
			o += hex[(uint8_t)c >> 4];
			o += hex[(uint8_t)c & 15];
		}
	}
	return o;
}

static void pageStart(const char *title) {
	web.setContentLength(CONTENT_LENGTH_UNKNOWN);
	web.send(200, "text/html; charset=us-ascii", "");
	// The board's network name (config.ini: hostname) tells two boards apart.
	String head = htmlEsc(tcon::netHost) + " " + htmlEsc(title);
	web.sendContent("<!DOCTYPE html><html><head><title>");
	web.sendContent(head);
	web.sendContent("</title></head><body><h3>");
	web.sendContent(head);
	web.sendContent("</h3><pre>\n");
}

static void pageEnd(const char *after = "") {
	web.sendContent("</pre>");
	web.sendContent(after);
	web.sendContent("</body></html>\n");
	web.sendContent(""); // end of chunked response
}

#ifndef HTTP_READ_ONLY
static void resultPage(int code, const String &text, const char *back) {
	String page = String("<!DOCTYPE html><html><head><title>") + htmlEsc(tcon::netHost) + "</title></head><body><p>" +
	              text + "</p><p><a href=\"" + back + "\">back</a></p></body></html>\n";
	web.send(code, "text/html; charset=us-ascii", page);
}
#endif

#ifndef HTTP_READ_ONLY // read-only: no POST changes anything
// Rule 4: a POST from our own pages, or from no page at all.
static bool sameOrigin(void) {
	if (!web.hasHeader("Origin"))
		return true;
	String host = web.hostHeader();
	return host.length() > 0 && web.header("Origin").equalsIgnoreCase(String("http://") + host);
}

static void crossSiteLog(void) {
	SYSLOG("http: %s POST %s refused: sent by a page of another site (Origin %s)",
	       web.client().remoteIP().toString().c_str(), web.uri().c_str(), web.header("Origin").c_str());
}
#endif

static bool stillWanted(void) {
	return web.client().connected();
}

#if defined(DISPLAY_CONSOLE) && !defined(HTTP_READ_ONLY)
// <select> of the named colours (net_config.h); a colour without a name
// (0xRRRR in config.ini) is offered as it is.
static String colourSelect(const char *name, long cur) {
	String o = String("<select name=\"") + name + "\">";
	bool named = false;
	for (int i = 0; i < NETCFG_COLOURS; ++i) {
		bool sel = netCfgColours[i].rgb565 == cur;
		named = named || sel;
		o += String("<option") + (sel ? " selected" : "") + ">" + netCfgColours[i].name + "</option>";
	}
	if (!named && cur >= 0) {
		char b[12];
		o += String("<option selected>") + netCfgColourText((uint16_t)cur, b, sizeof b) + "</option>";
	}
	return o + "</select>";
}
#endif

static void listRoot(void) {
	pageStart("drives");
	for (char d = 'A'; d <= 'P'; ++d) {
		char p[2] = {d, 0};
		File32 f = SD.open(p);
		bool ok = f && f.isDirectory();
		f.close();
		if (ok) {
			char line[48];
			snprintf(line, sizeof line, "<a href=\"/%c/\">%c:</a>\n", d, d);
			web.sendContent(line);
		}
	}
#if !defined(HTTP_READ_ONLY)
	String f;
#if defined(DISPLAY_CONSOLE)
	// Display settings: applied at once and saved in config.ini, as the
	// settings of this display type ("st7789.rotation = 90")
	f = String("<form method=\"post\" action=\"/\"><p><b>Display</b> (") + displayName() +
	           ", saved in " NETCFG_FILE " as " + displayCfgName() + ".*):<br>";
	if (displayHasContrast())
		f += String("contrast <input type=\"number\" name=\"contrast\" min=\"0\" max=\"255\" value=\"") +
		     String(displayContrast()) + "\"> (0-255) ";
	f += "rotation <select name=\"rotation\">";
	for (int deg = 0; deg < 360; deg += 90) {
		if (!displayRotationOk(deg))
			continue;
		f += String("<option value=\"") + String(deg) + "\"" + (deg == displayRotation() ? " selected" : "") + ">" +
		     String(deg) + "</option>";
	}
	f += "</select> degrees ";
	if (displayHasColours())
		f += String("text ") + colourSelect("fg", displayFg()) + " background " + colourSelect("bg", displayBg()) + " ";
	f += "<button type=\"submit\" name=\"op\" value=\"display\">Apply and save</button></p></form>\n";
#endif
	// The disk LED: hooked to the disk activity or not (config.ini disk_led)
	f += String("<form method=\"post\" action=\"/\"><p><b>Disk LED</b> (the board's LED, saved in " NETCFG_FILE
	            " as disk_led): <select name=\"disk_led\"><option value=\"on\"") +
	     (diskLedOn ? " selected" : "") + ">on: shows the disk activity</option><option value=\"off\"" +
	     (diskLedOn ? "" : " selected") +
	     ">off: only CP/M programs drive it (port 1Ah)</option></select> "
	     "<button type=\"submit\" name=\"op\" value=\"diskled\">Apply and save</button></p></form>\n";
	pageEnd(f.c_str());
#else
	pageEnd();
#endif
}

#if !defined(HTTP_READ_ONLY)
// POST / with op=diskled: the disk LED on or off, applied and saved.
static void diskLedPost(void) {
	if (!sameOrigin()) {
		crossSiteLog();
		return resultPage(403, "Refused: the request came from a page of another site. Nothing changed.", "/");
	}
	bool on;
	if (!netCfgBool(web.arg("disk_led").c_str(), &on))
		return resultPage(400, "Disk LED: on or off. Nothing changed.", "/");
	diskLedSet(on); // abstraction_arduino.h
	static const char *const keys[] = {"disk_led"};
	const char *vals[] = {on ? "on" : "off"};
	const char *err = tcon::cfgWrite(keys, vals, 1);
	if (err) {
		SYSLOG("http: disk LED %s, NOT saved: %s", vals[0], err);
		return resultPage(500, String("Disk LED ") + vals[0] + ". Applied, but NOT saved in " NETCFG_FILE ": " +
		                            htmlEsc(err) + ". It is lost at the next reset.", "/");
	}
	SYSLOG("http: disk LED %s, saved in " NETCFG_FILE, vals[0]);
	resultPage(200, String("Disk LED ") + vals[0] + ". Saved in " NETCFG_FILE ".", "/");
}
#endif

#if defined(DISPLAY_CONSOLE) && !defined(HTTP_READ_ONLY)
// POST / with op=display: new contrast and rotation, applied and saved.
static void displayPost(void) {
	if (!sameOrigin()) {
		crossSiteLog();
		return resultPage(403, "Refused: the request came from a page of another site. Nothing changed.", "/");
	}
	int c = -1, r = -1;
	if (displayHasContrast() && web.hasArg("contrast")) {
		if (!netCfgNum(web.arg("contrast").c_str(), 255, &c))
			return resultPage(400, "Contrast: a number 0-255. Nothing changed.", "/");
	}
	if (web.hasArg("rotation")) {
		if (!netCfgNum(web.arg("rotation").c_str(), 270, &r) || !displayRotationOk(r))
			return resultPage(400, "This display cannot take that rotation. Nothing changed.", "/");
	}
	long fg = -1, bg = -1;
	if (displayHasColours()) {
		uint16_t v;
		if (web.hasArg("fg")) {
			if (!netCfgColour(web.arg("fg").c_str(), &v))
				return resultPage(400, "Text colour: a colour name, 0xRRRR or #RRGGBB. Nothing changed.", "/");
			fg = v;
		}
		if (web.hasArg("bg")) {
			if (!netCfgColour(web.arg("bg").c_str(), &v))
				return resultPage(400, "Background: a colour name, 0xRRRR or #RRGGBB. Nothing changed.", "/");
			bg = v;
		}
	}
	if (c < 0 && r < 0 && fg < 0 && bg < 0)
		return resultPage(400, "No setting in the request. Nothing changed.", "/");
	displaySet(c, r);
	displaySetColours(fg, bg);
	const char *err = tcon::cfgSave(displayCfgName(), c, r, fg, bg);
	String what = displayHasContrast() ? String("contrast ") + String(displayContrast()) + ", " : String();
	what += String("rotation ") + String(r >= 0 ? r : displayRotation()) + " degrees";
	if (displayHasColours()) {
		char fb[12], bb[12];
		what += String(", text ") + netCfgColourText((uint16_t)(fg >= 0 ? fg : displayFg()), fb, sizeof fb) + " on " +
		        netCfgColourText((uint16_t)(bg >= 0 ? bg : displayBg()), bb, sizeof bb);
	}
	if (err) {
		SYSLOG("http: display %s, NOT saved: %s", what.c_str(), err);
		return resultPage(500, String("Display: ") + what + ". Applied, but NOT saved in " NETCFG_FILE ": " +
		                            htmlEsc(err) + ". It is lost at the next reset.", "/");
	}
	SYSLOG("http: display %s, saved in " NETCFG_FILE, what.c_str());
	resultPage(200, String("Display: ") + what + ". Saved in " NETCFG_FILE ".", "/");
}
#endif

// kind HPATH_DRIVE: list user-area folders; HPATH_USER: list files
static void listDir(const char *path, HttpPathKind kind) {
	_sys_cacheclose(); // files written by CP/M: sizes and data up to date on the SD
	File32 dir = SD.open(path);
	if (!dir || !dir.isDirectory()) {
		dir.close();
		web.send(404, "text/plain", "not found\n");
		return;
	}
	char title[16];
	if (kind == HPATH_DRIVE)
		snprintf(title, sizeof title, "%c:", path[0]);
	else
		snprintf(title, sizeof title, "%c: user %d", path[0], path[2] <= '9' ? path[2] - '0' : path[2] - 'A' + 10);
	pageStart(title);
	web.sendContent("<a href=\"../\">..</a>\n");
	char name[64];
	File32 f;
	diskLed(HIGH ^ LEDinv);
	while (stillWanted() && (f = dir.openNextFile())) {
		f.getName(name, sizeof name);
		bool isDir = f.isDirectory();
		uint32_t size = f.size();
		f.close();
		String line;
		if (kind == HPATH_DRIVE) {
			bool user = isDir && strlen(name) == 1 && isxdigit((unsigned char)name[0]);
			if (!user)
				continue;
			line = String("<a href=\"") + urlEnc(name) + "/\">user " + htmlEsc(name) + "</a>\n";
		} else {
			if (isDir)
				continue;
			char uri[96], sdpath[17];
			snprintf(uri, sizeof uri, "/%s/%s", path, name);
			char sizeStr[16];
			snprintf(sizeStr, sizeof sizeStr, "%10lu  ", (unsigned long)size);
			bool cpm = httpParsePath(uri, sdpath, sizeof sdpath) == HPATH_FILE;
#ifndef HTTP_READ_ONLY
			// form="ops": the checkboxes belong to the form after the list
			line = cpm ? String("<input type=\"checkbox\" name=\"f\" value=\"") + htmlEsc(name) + "\" form=\"ops\">"
			           : String("   ");
#endif
			if (cpm)
				line += String(sizeStr) + "<a href=\"" + urlEnc(name) + "\">" + htmlEsc(name) + "</a>\n";
			else
				line += String(sizeStr) + htmlEsc(name) + "  (not a CP/M 8.3 name)\n";
		}
		web.sendContent(line);
	}
	diskLed(LOW ^ LEDinv);
	dir.close();
#ifndef HTTP_READ_ONLY
	if (kind == HPATH_USER) {
		pageEnd("<form id=\"ops\" method=\"post\" action=\"./\"><p>Ticked files: "
		        "<button type=\"submit\" name=\"op\" value=\"del\">Delete...</button> "
		        "<button type=\"submit\" name=\"op\" value=\"ren\">Rename...</button> "
		        "(a confirmation page follows)</p></form>\n"
		        "<form method=\"post\" action=\"./\" enctype=\"multipart/form-data\"><p>"
		        "Upload a file here (CP/M 8.3 name, at most 8 MB; CP/M waits meanwhile):<br>"
		        "<input type=\"file\" name=\"file\"> "
		        "<label><input type=\"checkbox\" name=\"overwrite\" value=\"1\"> "
		        "replace a file with the same name</label> "
		        "<input type=\"submit\" value=\"Upload\"></p></form>\n");
		return;
	}
#endif
	pageEnd();
}

static void sendFile(const char *path) {
	_sys_cacheclose(); // files written by CP/M: sizes and data up to date on the SD
	diskLed(HIGH ^ LEDinv);
	File32 f = SD.open(path, O_RDONLY);
	if (!f || f.isDirectory()) {
		f.close();
		diskLed(LOW ^ LEDinv);
		web.send(404, "text/plain", "not found\n");
		return;
	}
	uint32_t size = f.size();
	const char *base = strrchr(path, '/') + 1;
	web.sendHeader("Content-Disposition", String("attachment; filename=\"") + base + "\"");
	web.setContentLength(size);
	web.send(200, "application/octet-stream", "");
	uint8_t buf[512];
	uint32_t sent = 0;
	int n;
	while (sent < size && stillWanted() && (n = f.read(buf, sizeof buf)) > 0) {
		// write() gives up after ~10 s without progress; short write = browser gone/stalled
		size_t w = web.client().write(buf, n);
		sent += w;
		if (w != (size_t)n)
			break;
	}
	f.close();
	diskLed(LOW ^ LEDinv);
	if (sent < size) {
		SYSLOG("http: %s aborted after %lu of %lu bytes", path, (unsigned long)sent, (unsigned long)size);
		web.client().stop(); // the browser sees an incomplete download
	}
}

#ifndef HTTP_READ_ONLY
// ---------------------------------------------------------------------------
// Upload. WebServer calls upload() while it reads the request body (START,
// WRITE for every 1436-byte block, END; ABORTED if the browser goes away or
// the request is malformed), then handle() once the whole request is read.
// ---------------------------------------------------------------------------

enum { UP_NONE, UP_TELNET, UP_FAILED, UP_WRITING, UP_DONE };
static int upState = UP_NONE;
static bool upBusy = false; // httpTryBegin() succeeded: httpEnd() still due
static File32 upFile;
static char upDir[4];   // "A/0"
static char upName[13]; // "NAME.EXT"
static uint32_t upSize, upStart;
static int upCode;        // HTTP status of a failure
static const char *upWhy; // its text

static bool upUserDir(const String &uri, char *dir) {
	char path[17];
	if (httpParsePath(uri.c_str(), path, sizeof path) != HPATH_USER)
		return false;
	memcpy(dir, path, 4);
	return true;
}

static void upFail(int code, const char *why) {
	if (upFile)
		upFile.close();
	if (upState == UP_WRITING || upState == UP_DONE)
		SD.remove(HTTP_UPLOAD_TMP);
	diskLed(LOW ^ LEDinv);
	upState = UP_FAILED;
	upCode = code;
	upWhy = why;
}

// Request over (answered or aborted): telnet may attach again.
static void upFinish(void) {
	if (upFile)
		upFile.close();
	diskLed(LOW ^ LEDinv);
	if (upBusy)
		tcon::httpEnd();
	upBusy = false;
	upState = UP_NONE;
}

static void upResult(int code, const char *text) {
	String page = String("<!DOCTYPE html><html><head><title>") + htmlEsc(tcon::netHost) + "</title></head><body><p>" + text +
	              "</p><p><a href=\"./\">back to the list</a></p></body></html>\n";
	web.send(code, "text/html; charset=us-ascii", page);
}

static void upStartFile(const HTTPUpload &up, const String &uri) {
	if (upState != UP_NONE)
		return; // only the first file of a form
	if (!sameOrigin()) { // rule 4: before anything is written
		crossSiteLog();
		upState = UP_FAILED;
		upCode = 403;
		upWhy = "the request came from a page of another site";
		return;
	}
	if (!tcon::httpTryBegin()) { // telnet has priority, as for downloads
		upState = UP_TELNET;
		return;
	}
	upBusy = true;
	if (!upUserDir(uri, upDir))
		return upFail(404, "no such user area");
	if (!httpUploadName(up.filename.c_str(), upName, sizeof upName)) {
		SYSLOG("http: upload of \"%s\" refused: not a CP/M 8.3 name", up.filename.c_str());
		return upFail(400, up.filename.length() ? "the name is not a CP/M 8.3 name (1-8 characters, a dot, "
		                                          "0-3 characters; no spaces or * ? . , ; : = [ ] < > | / \\)"
		                                        : "no file chosen");
	}
	if (web.clientContentLength() > (int)(HTTP_UPLOAD_MAX + 4096)) {
		SYSLOG("http: upload %s/%s refused: %d bytes, more than %lu", upDir, upName, web.clientContentLength(),
		       (unsigned long)HTTP_UPLOAD_MAX);
		upFail(413, "the file is larger than 8 MB, the largest CP/M file");
		upResult(413, "The file is larger than 8 MB, the largest CP/M file.");
		web.client().stop(); // do not read megabytes for nothing
		return;
	}
	_sys_cacheclose(); // files written by CP/M: closed and up to date on the SD
	File32 dir = SD.open(upDir);
	bool ok = dir && dir.isDirectory();
	dir.close();
	if (!ok)
		return upFail(404, "no such user area on the SD");
	upFile = SD.open(HTTP_UPLOAD_TMP, O_WRONLY | O_CREAT | O_TRUNC);
	if (!upFile)
		return upFail(500, "cannot write on the SD card");
	diskLed(HIGH ^ LEDinv);
	upState = UP_WRITING;
	upSize = 0;
	upStart = millis();
}

class UploadHandler : public RequestHandler {
public:
	// Old and new WebServer handler API (core 3.x and 4.x call the new one).
	bool canHandle(HTTPMethod method, const String &uri) {
		char dir[4];
		return method == HTTP_POST && upUserDir(uri, dir);
	}
	bool canHandle(WebServer &, HTTPMethod method, const String &uri) {
		return canHandle(method, uri);
	}
	bool canUpload(const String &uri) {
		char dir[4];
		return upUserDir(uri, dir);
	}
	bool canUpload(WebServer &, const String &uri) {
		return canUpload(uri);
	}

	void upload(WebServer &, const String &uri, HTTPUpload &up) {
		switch (up.status) {
		case UPLOAD_FILE_START:
			upStartFile(up, uri);
			break;
		case UPLOAD_FILE_WRITE:
			if (upState != UP_WRITING)
				break;
			if (upSize + up.currentSize > HTTP_UPLOAD_MAX) {
				SYSLOG("http: upload %s/%s refused: more than %lu bytes", upDir, upName, (unsigned long)HTTP_UPLOAD_MAX);
				upFail(413, "the file is larger than 8 MB, the largest CP/M file");
				upResult(413, "The file is larger than 8 MB, the largest CP/M file.");
				web.client().stop();
				break;
			}
			if (upFile.write(up.buf, up.currentSize) != up.currentSize) {
				SYSLOG("http: upload %s/%s: SD write error after %lu bytes", upDir, upName, (unsigned long)upSize);
				upFail(500, "SD write error (card full?)");
				break;
			}
			upSize += up.currentSize;
			break;
		case UPLOAD_FILE_END:
			if (upState != UP_WRITING)
				break;
			if (!upFile.close()) {
				upFail(500, "SD write error (card full?)");
				break;
			}
			upState = UP_DONE;
			break;
		case UPLOAD_FILE_ABORTED:
			if (upState == UP_WRITING || upState == UP_DONE)
				SYSLOG("http: upload %s/%s aborted after %lu bytes, nothing saved", upDir, upName, (unsigned long)upSize);
			if (upState == UP_WRITING || upState == UP_DONE)
				upFail(400, "aborted");
			upFinish(); // no handle() call follows an aborted request
			break;
		default:
			break;
		}
	}

	bool handle(WebServer &, HTTPMethod, const String &) {
		SYSLOG("http: %s POST %s", web.client().remoteIP().toString().c_str(), web.uri().c_str());
		switch (upState) {
		case UP_NONE:
			if (web.hasArg("op"))
				fileOp(); // delete or rename
			else
				upResult(400, "No file in the request.");
			break;
		case UP_TELNET:
			web.send(503, "text/plain", "RunCPM: a telnet session is active, HTTP is paused.\n");
			break;
		case UP_FAILED: {
			String t = String("Upload refused: ") + htmlEsc(upWhy) + ".";
			upResult(upCode, t.c_str());
			break;
		}
		case UP_DONE:
			upSave();
			break;
		default: // UP_WRITING: the form ended without the end of the file
			upFail(400, "incomplete file");
			upResult(400, "Upload refused: incomplete file.");
			break;
		}
		upFinish();
		return true;
	}

private:
	// ---------------------------------------------------------------------
	// Delete and rename (urlencoded form from the file list).
	// ---------------------------------------------------------------------

	// Ticked file i (0-based) of the request, checked and upper-cased.
	// Returns 0 when there is none, -1 when it is not a CP/M 8.3 name.
	static int opFile(int i, char *name) {
		for (int a = 0; a < web.args(); ++a) {
			if (web.argName(a) != "f")
				continue;
			if (i-- == 0)
				return httpCpmName(web.arg(a).c_str(), name, 13) ? 1 : -1;
		}
		return 0;
	}

	// 1 = a file, 0 = nothing with that name, -1 = a folder
	static int opExists(const char *path) {
		File32 f = SD.open(path);
		if (!f)
			return 0;
		int r = f.isDirectory() ? -1 : 1;
		f.close();
		return r;
	}

	static void fileOp(void) {
		if (!sameOrigin()) { // rule 4
			crossSiteLog();
			return upResult(403, "Refused: the request came from a page of another site. Nothing changed.");
		}
		if (!tcon::httpTryBegin()) { // telnet has priority, as for downloads
			web.send(503, "text/plain", "RunCPM: a telnet session is active, HTTP is paused.\n");
			return;
		}
		upBusy = true; // upFinish() calls httpEnd()
		if (!upUserDir(web.uri(), upDir))
			return upResult(404, "No such user area.");
		File32 dir = SD.open(upDir);
		bool isDir = dir && dir.isDirectory();
		dir.close();
		if (!isDir)
			return upResult(404, "No such user area on the SD. Nothing changed.");
		char name[13];
		int n = 0, r;
		while ((r = opFile(n, name)) > 0)
			++n;
		if (r < 0)
			return upResult(400, "A file name in the request is not a CP/M 8.3 name. Nothing changed.");
		if (n == 0)
			return upResult(400, "No file ticked. Tick the box in front of a file, then press the button.");
		_sys_cacheclose(); // files written by CP/M: closed and up to date on the SD
		String op = web.arg("op");
		if (op == "del")
			opDeleteAsk(n);
		else if (op == "delok")
			opDelete(n);
		else if (op == "ren" || op == "renok") {
			if (n != 1)
				return upResult(400, "Tick exactly one file to rename it. Nothing changed.");
			opFile(0, name);
			if (op == "ren")
				opRenameAsk(name);
			else
				opRename(name);
		} else
			upResult(400, "Unknown operation. Nothing changed.");
	}

	static void opTitle(char *title, size_t size, const char *what) {
		snprintf(title, size, "%c: user %c - %s", upDir[0], upDir[2], what);
	}

	static void opDeleteAsk(int n) {
		char title[32], name[13], path[17];
		opTitle(title, sizeof title, "delete");
		pageStart(title);
		String hidden;
		for (int i = 0; i < n; ++i) {
			opFile(i, name);
			snprintf(path, sizeof path, "%s/%s", upDir, name);
			int e = opExists(path);
			web.sendContent(String(htmlEsc(name)) + (e > 0 ? "\n" : "  (not found, will be skipped)\n"));
			hidden += String("<input type=\"hidden\" name=\"f\" value=\"") + htmlEsc(name) + "\">";
		}
		web.sendContent(String("</pre><form method=\"post\" action=\"./\">") + hidden);
		char t[96];
		snprintf(t, sizeof t, "<p>Delete %d file%s from %c: user %c? This cannot be undone.</p>", n, n == 1 ? "" : "s",
		         upDir[0], upDir[2]);
		web.sendContent(t);
		web.sendContent("<p><button type=\"submit\" name=\"op\" value=\"delok\">Yes, delete</button> "
		                "<a href=\"./\">Cancel</a></p></form><pre>");
		pageEnd();
	}

	static void opDelete(int n) {
		char title[32], name[13], path[17];
		opTitle(title, sizeof title, "delete");
		pageStart(title);
		int done = 0;
		diskLed(HIGH ^ LEDinv);
		for (int i = 0; i < n; ++i) {
			opFile(i, name);
			snprintf(path, sizeof path, "%s/%s", upDir, name);
			int e = opExists(path);
			const char *res;
			if (e == 0)
				res = "not found";
			else if (e < 0)
				res = "is a folder, not deleted";
			else if (SD.remove(path)) {
				res = "deleted";
				++done;
			} else
				res = "SD error, not deleted (read-only on the SD?)";
			SYSLOG("http: delete %s: %s", path, res);
			web.sendContent(String(htmlEsc(name)) + "  " + res + "\n");
		}
		diskLed(LOW ^ LEDinv);
		char t[64];
		snprintf(t, sizeof t, "\n%d of %d deleted.\n", done, n);
		web.sendContent(t);
		pageEnd("<p><a href=\"./\">back to the list</a></p>\n");
	}

	static void opRenameAsk(const char *name) {
		char title[32], path[17];
		snprintf(path, sizeof path, "%s/%s", upDir, name);
		if (opExists(path) <= 0)
			return upResult(404, (String(htmlEsc(name)) + " not found. Nothing changed.").c_str());
		opTitle(title, sizeof title, "rename");
		pageStart(title);
		String n = htmlEsc(name);
		web.sendContent(String("</pre><form method=\"post\" action=\"./\">"
		                       "<input type=\"hidden\" name=\"f\" value=\"") + n + "\"><p>New name for " + n +
		                " (CP/M 8.3 name): <input type=\"text\" name=\"to\" value=\"" + n +
		                "\" size=\"13\" maxlength=\"12\" autofocus> "
		                "<button type=\"submit\" name=\"op\" value=\"renok\">Rename</button> "
		                "<a href=\"./\">Cancel</a></p></form><pre>");
		pageEnd();
	}

	static void opRename(const char *name) {
		char to[13], path[17], newPath[17];
		String want = web.arg("to");
		want.trim();
		if (!httpCpmName(want.c_str(), to, sizeof to))
			return upResult(400, (String("\"") + htmlEsc(want.c_str()) +
			                      "\" is not a CP/M 8.3 name (1-8 characters, a dot, 0-3 characters; no spaces or "
			                      "* ? . , ; : = [ ] &lt; &gt; | / \\). Nothing changed.").c_str());
		snprintf(path, sizeof path, "%s/%s", upDir, name);
		snprintf(newPath, sizeof newPath, "%s/%s", upDir, to);
		if (opExists(path) <= 0)
			return upResult(404, (String(htmlEsc(name)) + " not found. Nothing changed.").c_str());
		if (!strcmp(name, to))
			return upResult(200, "Same name. Nothing changed.");
		if (opExists(newPath) != 0) {
			SYSLOG("http: rename %s to %s refused: the name exists", path, to);
			return upResult(409, (String(htmlEsc(to)) + " already exists. Nothing changed.").c_str());
		}
		if (!SD.rename(path, newPath)) {
			SYSLOG("http: rename %s to %s: SD error", path, to);
			return upResult(500, "SD error: the file was not renamed (read-only on the SD?).");
		}
		SYSLOG("http: renamed %s to %s", path, to);
		upResult(200, (String(htmlEsc(name)) + " renamed to " + htmlEsc(to) + ".").c_str());
	}

	// Moves the complete file from HTTP_UPLOAD_TMP to its user area.
	static void upSave(void) {
		char path[17];
		snprintf(path, sizeof path, "%s/%s", upDir, upName);
		bool replace = web.hasArg("overwrite");
		bool existed = false;
		File32 old = SD.open(path);
		if (old) {
			bool isDir = old.isDirectory();
			old.close();
			if (isDir || !replace) {
				SD.remove(HTTP_UPLOAD_TMP);
				SYSLOG("http: upload %s refused: the file exists", path);
				String t = String(upName) + " already exists in " + upDir[0] + ": user " + upDir[2] +
				           ". Nothing changed. To replace it, tick \"replace a file with the same name\" and upload again.";
				upResult(409, t.c_str());
				return;
			}
			if (!SD.remove(path)) {
				SD.remove(HTTP_UPLOAD_TMP);
				upResult(500, "Cannot replace the old file on the SD card. Nothing changed.");
				return;
			}
			existed = true;
		}
		if (!SD.rename(HTTP_UPLOAD_TMP, path)) {
			SD.remove(HTTP_UPLOAD_TMP);
			SYSLOG("http: upload %s: rename failed", path);
			upResult(500, existed ? "SD error: the old file is deleted and the new one could not be saved."
			                      : "SD error: the file could not be saved.");
			return;
		}
		uint32_t ms = millis() - upStart;
		SYSLOG("http: upload %s, %lu bytes in %lu ms%s", path, (unsigned long)upSize, (unsigned long)ms,
		       existed ? ", old file replaced" : "");
		char t[128];
		snprintf(t, sizeof t, "%s saved in %c: user %c, %lu bytes%s.", upName, upDir[0], upDir[2],
		         (unsigned long)upSize, existed ? " (old file replaced)" : "");
		upResult(200, t);
	}
};
#endif // HTTP_READ_ONLY

static void serveRequest(void);

static void onRequest(void) {
	if (!tcon::httpTryBegin()) { // rule 1: telnet has priority
		web.send(503, "text/plain", "RunCPM: a telnet session is active, HTTP is paused.\n");
		return;
	}
	serveRequest(); // rule 3: telnet clients wait until this returns
	tcon::httpEnd();
}

static void serveRequest(void) {
#if defined(DISPLAY_CONSOLE) && !defined(HTTP_READ_ONLY)
	if (web.method() == HTTP_POST && web.uri() == "/" && web.arg("op") == "display") {
		SYSLOG("http: %s POST /", web.client().remoteIP().toString().c_str());
		displayPost();
		return;
	}
#endif
#if !defined(HTTP_READ_ONLY)
	if (web.method() == HTTP_POST && web.uri() == "/" && web.arg("op") == "diskled") {
		SYSLOG("http: %s POST /", web.client().remoteIP().toString().c_str());
		diskLedPost();
		return;
	}
#endif
	if (web.method() != HTTP_GET) {
		web.send(405, "text/plain", "only GET, and POST to a user area (upload, delete, rename)\n");
		return;
	}
	char path[17];
	HttpPathKind kind = httpParsePath(web.uri().c_str(), path, sizeof path);
	SYSLOG("http: %s %s", web.client().remoteIP().toString().c_str(), web.uri().c_str());
	switch (kind) {
	case HPATH_ROOT:
		listRoot();
		break;
	case HPATH_DRIVE:
	case HPATH_USER:
		if (!web.uri().endsWith("/")) { // relative links need the trailing '/'
			web.sendHeader("Location", web.uri() + "/");
			web.send(301, "text/plain", "");
		} else {
			listDir(path, kind);
		}
		break;
	case HPATH_FILE:
		sendFile(path);
		break;
	default:
		web.send(404, "text/plain", "not found\n");
		break;
	}
}

} // namespace hfs

void httpBegin(void) {
	static const char *headers[] = {"Origin"}; // rule 4 (Host is always kept)
	hfs::web.collectHeaders(headers, 1);
	hfs::web.onNotFound(hfs::onRequest);
	hfs::web.enableDelay(false); // default would delay(1) on every idle call
#ifdef HTTP_READ_ONLY
	hfs::web.begin();
	SYSLOG("http: read-only file server on port %d (only while no telnet client)", HTTP_PORT);
#else
	hfs::web.addHandler(new hfs::UploadHandler());
	hfs::web.begin();
	SYSLOG("http: file server on port %d, download, upload, delete, rename (only while no telnet client)", HTTP_PORT);
#endif
}

// Emulator task only, never with the telnet mutex held.
void httpPoll(void) {
	uint32_t now = millis();
	if (now - hfs::lastPoll < 5)
		return;
	hfs::lastPoll = now;
#ifndef HTTP_READ_ONLY
	// WebServer reads a request and answers it in the same handleClient()
	// call, so no upload can be in progress here. If one is, the request
	// ended in a way that called neither handle() nor ABORTED: clean up, or
	// telnet would wait forever.
	if (hfs::upState != hfs::UP_NONE) {
		SYSLOG("http: upload %s/%s left unfinished, nothing saved", hfs::upDir, hfs::upName);
		hfs::upFail(400, "unfinished");
		hfs::upFinish();
	}
#endif
	hfs::web.handleClient();
}

#endif // HTTP_FILES_H
