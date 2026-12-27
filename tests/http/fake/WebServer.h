// Minimal stand-ins for Arduino String, SdFat File32/SD and the ESP32
// WebServer, just enough to run RunCPM/http_files.h on a PC (test_http_ops).
// The SD is an in-memory map; file names are compared case-insensitively,
// as FAT does.
#ifndef FAKE_WEBSERVER_H
#define FAKE_WEBSERVER_H

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <string>
#include <utility>
#include <vector>

class String {
public:
	std::string s;
	String() {}
	String(const char *c) : s(c ? c : "") {}
	String(const std::string &x) : s(x) {}
	explicit String(char c) : s(1, c) {}
	explicit String(int v) : s(std::to_string(v)) {}
	const char *c_str() const { return s.c_str(); }
	unsigned length() const { return (unsigned)s.size(); }
	String &operator+=(const String &o) { s += o.s; return *this; }
	String &operator+=(const char *o) { s += o; return *this; }
	String &operator+=(char c) { s += c; return *this; }
	bool operator==(const char *o) const { return s == o; }
	bool equalsIgnoreCase(const String &o) const {
		if (s.size() != o.s.size())
			return false;
		for (size_t i = 0; i < s.size(); ++i)
			if (tolower((unsigned char)s[i]) != tolower((unsigned char)o.s[i]))
				return false;
		return true;
	}
	bool operator!=(const char *o) const { return s != o; }
	bool endsWith(const char *e) const {
		size_t n = strlen(e);
		return s.size() >= n && s.compare(s.size() - n, n, e) == 0;
	}
	void trim() {
		size_t a = s.find_first_not_of(" \t\r\n");
		size_t b = s.find_last_not_of(" \t\r\n");
		s = a == std::string::npos ? "" : s.substr(a, b - a + 1);
	}
};
inline String operator+(const String &a, const String &b) { return String(a.s + b.s); }
inline String operator+(const String &a, const char *b) { return String(a.s + b); }
inline String operator+(const String &a, char c) { return String(a.s + c); }

// ---- SD -------------------------------------------------------------------
struct FakeNode {
	bool dir;
	bool readOnly;
	std::string data;
};
extern std::map<std::string, FakeNode> fakeSd;

inline std::string fakeLower(const std::string &p) {
	std::string o = p;
	for (auto &c : o)
		c = (char)tolower((unsigned char)c);
	return o;
}
inline std::map<std::string, FakeNode>::iterator fakeFind(const char *path) {
	std::string want = fakeLower(path);
	for (auto it = fakeSd.begin(); it != fakeSd.end(); ++it)
		if (fakeLower(it->first) == want)
			return it;
	return fakeSd.end();
}

class File32 {
public:
	std::string path;
	bool open = false;
	size_t pos = 0;
	std::vector<std::string> kids;
	size_t kid = 0;
	explicit operator bool() const { return open; }
	bool isDirectory() const {
		auto it = fakeFind(path.c_str());
		return open && it != fakeSd.end() && it->second.dir;
	}
	uint32_t size() const {
		auto it = fakeFind(path.c_str());
		return it == fakeSd.end() ? 0 : (uint32_t)it->second.data.size();
	}
	bool close() { open = false; return true; }
	void getName(char *out, size_t n) {
		size_t s = path.rfind('/');
		snprintf(out, n, "%s", s == std::string::npos ? path.c_str() : path.c_str() + s + 1);
	}
	File32 openNextFile() {
		File32 f;
		if (kid < kids.size()) {
			f.path = kids[kid++];
			f.open = true;
		}
		return f;
	}
	int read(uint8_t *buf, size_t n) {
		auto &d = fakeFind(path.c_str())->second.data;
		size_t k = std::min(n, d.size() - pos);
		memcpy(buf, d.data() + pos, k);
		pos += k;
		return (int)k;
	}
	size_t write(const uint8_t *buf, size_t n) {
		fakeFind(path.c_str())->second.data.append((const char *)buf, n);
		return n;
	}
};

struct FakeSdClass {
	File32 open(const char *path, int flags = O_RDONLY) {
		File32 f;
		auto it = fakeFind(path);
		if (it == fakeSd.end()) {
			if (!(flags & O_CREAT))
				return f;
			fakeSd[path] = FakeNode{false, false, ""};
			it = fakeFind(path);
		} else if (flags & O_TRUNC) {
			it->second.data.clear();
		}
		f.path = it->first;
		f.open = true;
		if (it->second.dir) {
			std::string pre = fakeLower(it->first) + "/";
			for (auto &e : fakeSd)
				if (fakeLower(e.first).compare(0, pre.size(), pre) == 0 && e.first.find('/', pre.size()) == std::string::npos)
					f.kids.push_back(e.first);
		}
		return f;
	}
	bool remove(const char *path) {
		auto it = fakeFind(path);
		if (it == fakeSd.end() || it->second.dir || it->second.readOnly)
			return false;
		fakeSd.erase(it);
		return true;
	}
	bool rename(const char *from, const char *to) {
		auto it = fakeFind(from);
		if (it == fakeSd.end() || fakeFind(to) != fakeSd.end() || it->second.readOnly)
			return false;
		FakeNode n = it->second;
		fakeSd.erase(it);
		fakeSd[to] = n;
		return true;
	}
};
extern FakeSdClass SD;

// ---- WebServer ------------------------------------------------------------
enum HTTPMethod { HTTP_ANY, HTTP_GET, HTTP_POST };
enum HTTPUploadStatus { UPLOAD_FILE_START, UPLOAD_FILE_WRITE, UPLOAD_FILE_END, UPLOAD_FILE_ABORTED };
struct HTTPUpload {
	HTTPUploadStatus status;
	String filename;
	size_t currentSize;
	uint8_t buf[1436];
};
#define CONTENT_LENGTH_UNKNOWN ((size_t)-1)

struct FakeIP {
	String toString() const { return String("192.168.1.100"); }
};
struct FakeClient {
	bool connected() { return true; }
	void stop() {}
	FakeIP remoteIP() { return FakeIP(); }
	size_t write(const uint8_t *, size_t n) { return n; }
};

class WebServer;
class RequestHandler {
public:
	virtual ~RequestHandler() {}
};

class WebServer {
public:
	// request
	HTTPMethod reqMethod = HTTP_GET;
	String reqUri;
	std::vector<std::pair<String, String>> reqArgs;
	std::vector<std::pair<String, String>> reqHeaders;
	String reqHost = "runcpm2.local";
	int collected = 0; // collectHeaders() called with this many names
	int contentLength = 0;
	// response
	int code = 0;
	std::string body;
	FakeClient fakeClient;

	explicit WebServer(int) {}
	void reset(HTTPMethod m, const char *uri) {
		reqMethod = m;
		reqUri = uri;
		reqArgs.clear();
		reqHeaders.clear();
		reqHost = "runcpm2.local";
		code = 0;
		body.clear();
	}
	void addArg(const char *k, const char *v) { reqArgs.push_back(std::make_pair(String(k), String(v))); }

	void addHeader(const char *k, const char *v) { reqHeaders.push_back(std::make_pair(String(k), String(v))); }
	void collectHeaders(const char *[], size_t n) { collected = (int)n; }
	String hostHeader() { return reqHost; }
	bool hasHeader(const char *k) {
		for (auto &h : reqHeaders)
			if (h.first.equalsIgnoreCase(String(k)))
				return true;
		return false;
	}
	String header(const char *k) {
		for (auto &h : reqHeaders)
			if (h.first.equalsIgnoreCase(String(k)))
				return h.second;
		return String();
	}

	HTTPMethod method() { return reqMethod; }
	String uri() { return reqUri; }
	int args() { return (int)reqArgs.size(); }
	String argName(int i) { return reqArgs[i].first; }
	String arg(int i) { return reqArgs[i].second; }
	String arg(const char *k) {
		for (auto &a : reqArgs)
			if (a.first == k)
				return a.second;
		return String();
	}
	bool hasArg(const char *k) {
		for (auto &a : reqArgs)
			if (a.first == k)
				return true;
		return false;
	}
	int clientContentLength() { return contentLength; }
	FakeClient &client() { return fakeClient; }
	void setContentLength(size_t) {}
	void sendHeader(const char *, const String &) {}
	void send(int c, const char *, const String &content) {
		code = c;
		body += content.s;
	}
	void send(int c, const char *t, const char *content) { send(c, t, String(content)); }
	void sendContent(const String &c) { body += c.s; }
	void sendContent(const char *c) { body += c; }
	void onNotFound(void (*)(void)) {}
	void enableDelay(bool) {}
	void begin() {}
	void addHandler(RequestHandler *) {}
	void handleClient() {}
};

#endif
