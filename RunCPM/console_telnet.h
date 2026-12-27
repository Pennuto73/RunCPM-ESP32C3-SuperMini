#ifndef CONSOLE_TELNET_H
#define CONSOLE_TELNET_H

// CP/M console on a telnet server (ESP32, arduino-esp32 core 3.x/4.x).
//
// - One client at a time; a new connection replaces the current one, even
//   if the current one is a dead connection.
// - CP/M keeps running with no client: output goes only to a virtual 80x24
//   screen (vterm_core.h), input is empty. A new client attaches to the same
//   running session and gets that screen redrawn (ANSI), prompt included.
//   #define TELNET_NO_REPLAY for clients that are not ANSI terminals.
// - Input is filtered by telnet_proto.h (IAC, SB...SE, CR LF/CR NUL, IAC IP).
// - Output is buffered and flushed at end of line, when the buffer is full,
//   after TELNET_FLUSH_MS and before blocking for a key. 0xFF is doubled.
// - Serial (USB CDC) carries only debug logs and never blocks.
//
// Concurrency: the emulator runs in the Arduino loop task. A small service
// task (higher priority) accepts clients, reads the socket, flushes stale
// output and supervises WiFi. All client/buffer state is guarded by one mutex;
// socket writes are non-blocking, so the mutex is never held while waiting.

#include "network_config.h" // settings; the network ones also from config.ini on the SD
#include "net_config.h"     // config.ini parser

// HTTP file server (download and upload): on by default, #define DISABLE_HTTP to turn it off
#if !defined(DISABLE_HTTP) && !defined(ENABLE_HTTP)
#define ENABLE_HTTP
#endif

#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_system.h>    // esp_reset_reason
#include <esp_heap_caps.h> // failed-allocation hook
#include <lwip/api.h>            // netconn (memory diagnostics)
#include <lwip/tcpip.h>          // LOCK_TCPIP_CORE
#include <lwip/priv/tcp_priv.h>  // tcp_active_pcbs
#include <stdarg.h>
#include <esp_idf_version.h>
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH && ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 1, 0)
#include <esp_core_dump.h> // crash summary saved in the coredump partition
#define TCON_COREDUMP 1
#else
#define TCON_COREDUMP 0
#endif
#include <ESPmDNS.h>
#include <lwip/sockets.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "telnet_proto.h"
#include "vterm_core.h"
#include "cp437.h"

// ---------------------------------------------------------------------------
// Defaults (override in network_config.h)
// ---------------------------------------------------------------------------
// WiFi name and password: config.ini on the SD, else wifi_secrets.h
// (optional, see network_config.h). Both: wifi_secrets.h is the reserve.
#if defined(WIFI_SSID) && !defined(WIFI_PASSWORD)
#define WIFI_PASSWORD ""
#endif
#ifndef WIFI_FALLBACK_FAILS
#define WIFI_FALLBACK_FAILS 5 // failed attempts before trying the other WiFi settings
#endif
#ifndef NET_HOSTNAME
#define NET_HOSTNAME "runcpm"
#endif
#ifndef TELNET_PORT
#define TELNET_PORT 23
#endif
#ifndef TELNET_OUTBUF_SIZE
// Output buffer (bytes, after IAC doubling). One TCP segment (MSS 1436): a
// program that prints short lines then sends a few large segments instead of
// one small segment per line, so lwIP keeps fewer segments queued (each takes
// about 1.6 KB of heap) while the network is stalled.
#define TELNET_OUTBUF_SIZE 1436
#endif
#ifndef TELNET_LINE_FLUSH
// 1 = send every line at once (the behaviour up to Phase 3, one segment per
// line); 0 = send when the buffer is full or its oldest byte is
// TELNET_FLUSH_MS old (the service task checks every 10 ms).
#define TELNET_LINE_FLUSH 0
#endif
#ifndef TELNET_INBUF_SIZE
#define TELNET_INBUF_SIZE 256 // console input ring buffer (power of two)
#endif
#ifndef TELNET_FLUSH_MS
#define TELNET_FLUSH_MS 20 // max age of buffered output
#endif
#ifndef TELNET_STALL_MS
#define TELNET_STALL_MS 30000 // drop a client that accepts no data for this long
#endif
#ifndef TELNET_BREAK_MS
// ^C typed and not read by the running program for this long: back to the
// CP/M prompt (warm boot), as a reset would do but without rebooting the
// board. CP/M itself has no such thing: a program that never reads the
// keyboard cannot be stopped otherwise. 0 = off.
#define TELNET_BREAK_MS 2000
#endif
#ifndef TELNET_UTF8
// Console bytes 80h-FFh (8-bit programs such as WTERM: frames of the BBSes)
// are code page 437; the client gets them as UTF-8, and its UTF-8 keys come
// back as code page 437 (cp437.h). 0 = bytes sent and received as they are.
#define TELNET_UTF8 1
#endif
#ifndef TELNET_BLOCK_LOG_MS
#define TELNET_BLOCK_LOG_MS 500 // log output blocked by the network for this long
#endif
#ifndef WIFI_BOOT_DELAY_MS
// First connection attempt this long after the boot scan. 0 = at once.
// (Phase 8: 3 s, after the SD and CP/M start, did not change the failed
// first attempts: they come from the board's radio, not from the SD.)
#define WIFI_BOOT_DELAY_MS 0
#endif
#ifndef WIFI_RETRY_MS
#define WIFI_RETRY_MS 15000 // fixed AP (WIFI_BSSID): force a reconnect if down this long
#endif
// Access point choice. Without WIFI_BSSID the firmware scans before every
// connection attempt, joins the strongest AP with our SSID (a mesh or
// repeaters show several), skips for a while an AP that just failed, and
// while connected moves to a clearly stronger AP when the signal gets weak.
// #define WIFI_NO_ROAMING keeps the AP until the connection drops.
#if !defined(WIFI_BSSID)
#define WIFI_ROAMING 1
#ifndef WIFI_ROAM_RSSI
#define WIFI_ROAM_RSSI -70 // look for a better AP below this average signal (dBm)
#endif
#ifndef WIFI_ROAM_DELTA
#define WIFI_ROAM_DELTA 8 // move only to an AP at least this much stronger (dB)
#endif
#ifndef WIFI_ROAM_CHECK_MS
#define WIFI_ROAM_CHECK_MS 30000 // pause between searches; doubles up to 5 min if none is better
#endif
#ifndef WIFI_CONNECT_TIMEOUT_MS
#define WIFI_CONNECT_TIMEOUT_MS 12000 // give up on an attempt after this long
#endif
#ifndef WIFI_AP_SKIP_DB
#define WIFI_AP_SKIP_DB 10 // ...unless the alternatives are this much weaker (dB)
#endif
#ifndef WIFI_AP_SKIP_MS
#define WIFI_AP_SKIP_MS 60000 // skip an AP that failed for this long
#endif
#else
#define WIFI_ROAMING 0
#endif
#ifndef HTTP_PORT
#define HTTP_PORT 80 // file server (off with DISABLE_HTTP)
#endif
#ifndef SERIAL_LOG_BUFFER
#define SERIAL_LOG_BUFFER 4096 // USB CDC TX buffer for the debug log
#endif
#ifndef SERIAL_LOG_BAUD
#define SERIAL_LOG_BAUD 115200 // ignored by USB CDC, kept for clarity
#endif

#if (TELNET_INBUF_SIZE & (TELNET_INBUF_SIZE - 1)) != 0
#error "TELNET_INBUF_SIZE must be a power of two"
#endif

// Debug log on Serial (USB CDC). Never blocks: TX timeout is 0. Formatted
// on the stack: Serial.printf() allocates from the heap for lines over 64
// characters, and would drop exactly the lines that report a full heap.
static void syslogf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void syslogf(const char *fmt, ...) {
	char b[256];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	if (n < 0)
		return;
	if (n >= (int)sizeof b)
		n = (int)sizeof b - 1;
	Serial.write((const uint8_t *)"[RunCPM] ", 9);
	Serial.write((const uint8_t *)b, (size_t)n);
	Serial.write((const uint8_t *)"\r\n", 2);
}
#define SYSLOG(...) syslogf(__VA_ARGS__)

#ifdef SOUND_SPEAKER
static void soundBell(void); // sound_port.h, included after this file
void soundBegin(void);
#endif

namespace tcon {

static SemaphoreHandle_t mutex = NULL;
static WiFiServer server(TELNET_PORT);
static WiFiClient client;
static volatile bool active = false; // a client is attached
static char clientIp[16] = "";       // for the logs (remoteIP() is 0.0.0.0 once the link is down)
// HTTP file server hand-off (see http_files.h). Rules:
//  1. telnet client attached      -> HTTP requests are refused (503)
//  2. no telnet client            -> HTTP requests are served
//  3. HTTP request in progress    -> a new telnet client is accepted, told to
//     wait, and attached automatically when the request completes
static bool httpBusy = false;   // an HTTP request is being served
static WiFiClient waiting;      // telnet client waiting for the HTTP request to end
static bool hasWaiting = false;
static telnet::TelnetParser parser;
#if TELNET_UTF8
static cp437::FromUtf8 keysIn; // the client's UTF-8 keys to code page 437
#endif

static uint8_t outBuf[TELNET_OUTBUF_SIZE];
static size_t outLen = 0;
static uint32_t outSince = 0;     // millis() when outBuf became non-empty
static uint32_t outProgress = 0;  // millis() of the last successful send
static uint32_t outBlocked = 0;   // millis() when sends started returning 0, or 0
static uint32_t heapLogged = 0;  // heapWatch(): minimum at the last report, 0 = not connected yet
// Failed allocations (heap_caps_register_failed_alloc_callback): only
// counted here, inside the allocator; heapWatch() logs them from the service
// task.
static volatile uint32_t allocFails = 0, allocFailSize = 0;
static const char *volatile allocFailFunc = nullptr;
static TaskHandle_t serviceHandle = nullptr; // the telnet service task (serviceTask)
static void allocFailed(size_t size, uint32_t caps, const char *func) {
	(void)caps;
	allocFails = allocFails + 1;
	allocFailSize = (uint32_t)size;
	allocFailFunc = func;
	// wake the service task: it looks at the network right after (netDiag)
	if (serviceHandle) {
		if (xPortInIsrContext()) {
			BaseType_t woken = pdFALSE;
			vTaskNotifyGiveFromISR(serviceHandle, &woken);
		} else {
			xTaskNotifyGive(serviceHandle);
		}
	}
}
// Session statistics, logged when the client leaves
static uint32_t sessStart = 0;    // millis() at attach
static uint32_t sessSent = 0;     // bytes sent
static uint32_t sessRecv = 0;     // bytes received
static uint32_t sessMaxBlock = 0; // longest time the network accepted no data (ms)
static uint32_t sessStalls = 0;   // pauses of 200 ms or more (lost packets, retransmissions)
static int sessRssiMin = 0;       // weakest signal seen during the session

static vt::Term screen;           // what the client should see (all output)
#ifndef TELNET_NO_REPLAY
static char replayBuf[vt::REPLAY_MAX];
#endif

static uint8_t inBuf[TELNET_INBUF_SIZE];
static volatile uint16_t inHead = 0; // written by producer (under mutex)
static volatile uint16_t inTail = 0; // written by consumer (under mutex)
static volatile uint32_t ctrlCAt = 0; // millis() when an unread ^C arrived, 0 = none

static volatile uint32_t lastPollMs = 0;
static const char *haltMessage = NULL;

static volatile bool netUp = false;
static bool mdnsStarted = false;
static uint32_t wifiDownSince = 0;
static uint8_t lastReason = 0;    // last disconnect reason, 0 after GOT_IP
static uint16_t reasonRepeat = 0; // how many times in a row
static uint16_t wifiFailures = 0; // disconnects since the last GOT_IP
static uint32_t bootJoinAt = 0;   // millis() of the first attempt (WIFI_BOOT_DELAY_MS), 0 = done
#if WIFI_ROAMING
static int bootScanN = 0;         // boot scan result, kept for that attempt
#endif

// Network settings in use, chosen at boot by netConfigLoad() before the WiFi
// starts: config.ini in the SD root, else network_config.h/wifi_secrets.h.
struct Creds {
	char ssid[33];
	char pass[65];
	const char *from; // "config.ini" or "wifi_secrets.h"
};
static Creds creds[2];                   // config.ini first, wifi_secrets.h as the reserve
static int credCount = 0;                // 0 = no WiFi configured
static Creds *volatile cred = &creds[0]; // the one the WiFi uses now
static uint16_t credFailBase = 0;        // wifiFailures when `cred` was chosen
static char netHost[33] = NET_HOSTNAME;  // DHCP and mDNS name, HTTP page titles
static bool netStatic = false;           // static IP (else DHCP)
static uint8_t netIp[4], netGw[4], netMask[4], netDns[4];
static NetCfgDisplay cfgDisp[NETCFG_DISPLAYS + 1]; // display settings from config.ini, per display type
#if WIFI_ROAMING
struct ApSkip {
	uint8_t bssid[6];
	uint32_t until; // millis(), 0 = free slot
};
static ApSkip apSkip[4];                // APs that failed recently
static uint8_t tryBssid[6];             // AP of the attempt in progress (all 0 = any)
static bool trying = false;             // an attempt is in progress
static uint32_t tryDeadline = 0;        // millis() when the attempt is given up
static volatile uint32_t dropAt = 0;    // millis() of the last disconnect (not ours), 0 = none
static bool noApLogged = false;         // "no AP found" already logged in this outage
static int rssiAvg = 0;                 // smoothed signal while connected, 0 = unknown
static uint32_t rssiSampleAt = 0;
static uint32_t roamNextAt = 0;         // millis() of the next search allowed
static uint32_t roamPause = WIFI_ROAM_CHECK_MS;
static bool roamScanning = false;       // background scan running
#endif

static inline void lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
static inline void unlock() { xSemaphoreGive(mutex); }

static inline bool inEmpty() { return inHead == inTail; }
static inline uint16_t inCount() { return (uint16_t)(inHead - inTail) & (TELNET_INBUF_SIZE - 1); }
static inline uint16_t inRoom() { return (TELNET_INBUF_SIZE - 1) - inCount(); }

// --- everything below with an L suffix must be called with the mutex held ---

static void dropClientL(const char *why) {
	if (!active)
		return;
	uint32_t now = millis();
	if (outBlocked && now - outBlocked > sessMaxBlock)
		sessMaxBlock = now - outBlocked;
	int rssi = WiFi.RSSI();
	if (rssi < sessRssiMin)
		sessRssiMin = rssi;
	if (rssi < 0)
		SYSLOG("telnet: client %s dropped (%s), RSSI %d dBm", clientIp, why, rssi);
	else // 0: not connected (WiFi already off, e.g. reboot from EXIT)
		SYSLOG("telnet: client %s dropped (%s), WiFi not connected", clientIp, why);
	SYSLOG("telnet: session %u s, sent %u bytes, received %u, network pauses over 200 ms: %u, longest %u ms, "
	       "weakest RSSI %d dBm",
	       (unsigned)((now - sessStart) / 1000), (unsigned)sessSent, (unsigned)sessRecv, (unsigned)sessStalls,
	       (unsigned)sessMaxBlock, sessRssiMin);
	client.stop();
	active = false;
	outLen = 0;
}

// Non-blocking send. Returns bytes sent (0 if the socket buffer is full),
// or -1 if the connection is dead (the client is then dropped).
static int sendRawL(const uint8_t *buf, size_t len) {
	if (!active || len == 0)
		return 0;
	int n = ::send(client.fd(), buf, len, MSG_DONTWAIT);
	if (n >= 0) {
		sessSent += n;
		return n;
	}
	int e = errno;
	// Full buffers, or WiFi down for a moment: the TCP connection survives a
	// short outage (same IP after the reconnect), so wait like for a full
	// buffer; TELNET_STALL_MS still drops a client that never comes back.
	if (e == EAGAIN || e == EWOULDBLOCK || e == ENOMEM || e == ENOBUFS || e == EHOSTUNREACH ||
	    e == ENETUNREACH || e == ENETDOWN || e == EINPROGRESS)
		return 0;
	char why[24];
	snprintf(why, sizeof(why), "send error %d", e);
	dropClientL(why);
	return -1;
}

// Sends as much of outBuf as the socket accepts right now.
static void flushL(void) {
	if (!active) {
		outLen = 0;
		return;
	}
	if (outLen == 0)
		return;
	int n = sendRawL(outBuf, outLen);
	if (n < 0)
		return;
	uint32_t now = millis();
	if (n > 0) {
		if (outBlocked) {
			uint32_t blocked = now - outBlocked;
			if (blocked > sessMaxBlock)
				sessMaxBlock = blocked;
			if (blocked >= 200)
				++sessStalls;
			if (blocked >= TELNET_BLOCK_LOG_MS) {
				int rssi = WiFi.RSSI();
				if (rssi < sessRssiMin)
					sessRssiMin = rssi;
				SYSLOG("telnet: output blocked %u ms by the network, RSSI %d dBm", (unsigned)blocked, rssi);
			}
		}
		outBlocked = 0;
		outProgress = now;
		if ((size_t)n < outLen)
			memmove(outBuf, outBuf + n, outLen - n);
		outLen -= n;
		outSince = now;
	} else {
		if (!outBlocked)
			outBlocked = now ? now : 1;
		if (now - outProgress > TELNET_STALL_MS)
			dropClientL("output stalled");
	}
}

// Non-blocking send to a client that is not (yet) the attached one.
static void sendToL(WiFiClient &c, const char *msg) {
	::send(c.fd(), msg, strlen(msg), MSG_DONTWAIT);
}

static void attachL(WiFiClient &nc) {
	client = nc;
	active = true;
	client.setNoDelay(true);
	// Detect half-open (dead) idle connections: probe after 30 s, 3 x 10 s.
	int ka = 1, idle = 30, intvl = 10, cnt = 3;
	setsockopt(client.fd(), SOL_SOCKET, SO_KEEPALIVE, &ka, sizeof(ka));
	setsockopt(client.fd(), IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
	setsockopt(client.fd(), IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof(intvl));
	setsockopt(client.fd(), IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof(cnt));
	parser.reset();
#if TELNET_UTF8
	keysIn.reset();
#endif
	outLen = 0;
	outBlocked = 0;
	outProgress = millis();
	sessStart = outProgress;
	sessSent = sessRecv = sessMaxBlock = sessStalls = 0;
	sessRssiMin = WiFi.RSSI();
	strlcpy(clientIp, client.remoteIP().toString().c_str(), sizeof(clientIp));
	SYSLOG("telnet: client %s connected, RSSI %d dBm, AP %s channel %d", clientIp,
	       sessRssiMin, WiFi.BSSIDstr().c_str(), (int)WiFi.channel());
	sendRawL(telnet::kInitialNegotiation, sizeof(telnet::kInitialNegotiation));
#ifdef TELNET_NO_REPLAY
	if (haltMessage)
		sendRawL((const uint8_t *)haltMessage, strlen(haltMessage));
#else
	// Redraw the current screen: banner, prompt, running program. Up to ~2 KB,
	// normally accepted at once by the socket; give up after 2 s.
	// Bytes 80h-FFh go out as _putch() sends them (UTF-8, or 0xFF doubled).
	size_t len = vt::renderAnsi(screen, replayBuf, sizeof(replayBuf));
	size_t src = 0;
	uint8_t chunk[192];
	size_t clen = 0, coff = 0;
	uint32_t t0 = millis();
	while (active && (src < len || coff < clen)) {
		if (coff == clen) { // encode the next part
			clen = coff = 0;
			while (src < len && clen + 3 <= sizeof(chunk)) {
				uint8_t b = (uint8_t)replayBuf[src++];
#if TELNET_UTF8
				clen += cp437::toUtf8(b, chunk + clen);
#else
				clen += telnet::telnetEscape(b, chunk + clen);
#endif
			}
		}
		int n = sendRawL(chunk + coff, clen - coff);
		if (n < 0)
			return;
		if (n > 0) {
			coff += (size_t)n;
		} else if (millis() - t0 > 2000) {
			SYSLOG("telnet: screen redraw incomplete (%u of %u bytes)", (unsigned)src, (unsigned)len);
			break;
		} else {
			vTaskDelay(pdMS_TO_TICKS(5));
		}
	}
	outProgress = millis();
#endif
}

static void acceptL(void) {
	// Rule 3: the HTTP request is over, attach the client that was waiting.
	if (hasWaiting && !httpBusy) {
		hasWaiting = false;
		if (waiting.connected()) {
			sendToL(waiting, "RunCPM: transfer complete, telnet session starting.\r\n");
			attachL(waiting);
		} else {
			SYSLOG("telnet: waiting client left before the HTTP transfer ended");
		}
		waiting = WiFiClient();
	}
	if (!server.hasClient())
		return;
	WiFiClient nc = server.accept();
	if (!nc)
		return;
	if (httpBusy) {
		// Rule 3: telnet is suspended until the HTTP request completes.
		if (hasWaiting) {
			sendToL(waiting, "\r\n*** Replaced by another client ***\r\n");
			waiting.stop();
		}
		waiting = nc;
		hasWaiting = true;
		nc.setNoDelay(true);
		sendToL(nc, "\r\nRunCPM: HTTP file transfer in progress, telnet starts when it completes...\r\n");
		SYSLOG("telnet: client %s waiting for the HTTP transfer to end", nc.remoteIP().toString().c_str());
		return;
	}
	if (active) {
		static const char msg[] = "\r\n*** Session taken over by another client ***\r\n";
		sendRawL((const uint8_t *)msg, sizeof(msg) - 1); // best effort
		dropClientL("replaced by a new client");
	}
	attachL(nc);
}

#ifdef ENABLE_HTTP
// Called by the HTTP server (emulator task) before serving a request.
// Returns false when telnet has priority: a client is attached (rule 1) or
// one is waiting to be attached.
static bool httpTryBegin(void) {
	lock();
	bool ok = !active && !hasWaiting;
	if (ok)
		httpBusy = true;
	unlock();
	return ok;
}

// Called by the HTTP server when the request is over (served or aborted).
static void httpEnd(void) {
	lock();
	httpBusy = false;
	unlock(); // a waiting telnet client is attached by the next poll (<= 10 ms)
}
#endif // ENABLE_HTTP

static void readL(void) {
	if (!active)
		return;
	uint8_t tmp[64];
	while (inRoom() > 0) {
		int avail = client.available();
		if (avail <= 0)
			break;
		size_t want = avail;
		if (want > sizeof(tmp))
			want = sizeof(tmp);
		if (want > inRoom())
			want = inRoom();
		int n = client.read(tmp, want);
		if (n <= 0)
			break;
		sessRecv += n;
		for (int i = 0; i < n; ++i) {
			uint8_t d;
			uint8_t reply[3];
			size_t rlen;
			bool got = parser.feed(tmp[i], &d, reply, &rlen);
#if TELNET_UTF8
			if (got)
				got = keysIn.feed(d, &d);
#endif
			if (got) {
				inBuf[inHead] = d;
				inHead = (inHead + 1) & (TELNET_INBUF_SIZE - 1);
				if (d == 3 && !ctrlCAt)
					ctrlCAt = millis() | 1;
			}
			if (rlen && sendRawL(reply, rlen) < 0)
				return;
		}
	}
	if (active && !client.connected())
		dropClientL("closed by peer");
}

static void pollL(void) {
	acceptL();
	readL();
	if (outLen && (millis() - outSince) >= TELNET_FLUSH_MS)
		flushL();
	lastPollMs = millis();
}

static void poll(void) {
	lock();
	pollL();
	unlock();
}

// --- WiFi -------------------------------------------------------------------

static int8_t txPowerQ = 0; // TX power once connected, set from the serial monitor (0.25 dBm), 0 = none

// Two TX powers: WIFI_TXPOWER while connecting (the SuperMini fails to
// authenticate at full power) and WIFI_TXPOWER_CONNECTED once connected
// (at 8.5 dBm the access point misses our frames: long TCP stalls).
// Set before WiFi.begin() too: the STA is already started there (mode() and
// the scan), and begin() sends the first frames at once; set only after it,
// the first attempt at boot (and a roaming move, at the connected power)
// could start at full power. And again after begin(), as before.
static void setTxPower(void) { // for a connection attempt
#if defined(WIFI_TXPOWER)
	WiFi.setTxPower(WIFI_TXPOWER);
#endif
}

static void setTxPowerConnected(void) {
	if (txPowerQ) { // test value from the serial monitor ("tx 15")
		esp_wifi_set_max_tx_power(txPowerQ);
		return;
	}
#if defined(WIFI_TXPOWER_CONNECTED)
	WiFi.setTxPower(WIFI_TXPOWER_CONNECTED);
#endif
}

#if !WIFI_ROAMING
// Fixed access point (WIFI_BSSID, optional WIFI_CHANNEL)
static void wifiConnect(void) {
	static const uint8_t bssid[6] = {WIFI_BSSID};
#ifndef WIFI_CHANNEL
#define WIFI_CHANNEL 0
#endif
	setTxPower();
	WiFi.begin(cred->ssid, cred->pass, WIFI_CHANNEL, bssid);
	setTxPower();
}
#else
#ifdef WIFI_CHANNEL
#define WIFI_SCAN_CHANNEL WIFI_CHANNEL // search only this channel
#else
#define WIFI_SCAN_CHANNEL 0 // all channels
#endif

static const char *macStr(const uint8_t *m, char *buf) {
	snprintf(buf, 18, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
	return buf;
}

static bool apSkipped(const uint8_t *b, uint32_t now) {
	for (auto &k : apSkip)
		if (k.until && (int32_t)(k.until - now) > 0 && memcmp(k.bssid, b, 6) == 0)
			return true;
	return false;
}

static void apSkip_add(const uint8_t *b, uint32_t now) {
	ApSkip *slot = &apSkip[0];
	for (auto &k : apSkip) {
		if (!k.until || (int32_t)(k.until - now) <= 0 || memcmp(k.bssid, b, 6) == 0) {
			slot = &k;
			break;
		}
		if ((int32_t)(k.until - slot->until) < 0)
			slot = &k; // all busy: reuse the one that expires first
	}
	memcpy(slot->bssid, b, 6);
	slot->until = (now + WIFI_AP_SKIP_MS) | 1;
}

// Index of the AP to use among the scan results with our SSID (not
// `exclude`), -1 = none: the strongest one, unless it failed recently and
// another one is at most WIFI_AP_SKIP_DB weaker. A much weaker AP is not
// worth it: retrying the strong one after a one-off failure works better.
static int pickAP(int n, const uint8_t *exclude) {
	uint32_t now = millis();
	int best = -1, bestFree = -1;
	for (int i = 0; i < n; ++i) {
		if (WiFi.SSID(i) != cred->ssid)
			continue;
		const uint8_t *b = WiFi.BSSID(i);
		if (!b || (exclude && memcmp(b, exclude, 6) == 0))
			continue;
		if (best < 0 || WiFi.RSSI(i) > WiFi.RSSI(best))
			best = i;
		if (!apSkipped(b, now) && (bestFree < 0 || WiFi.RSSI(i) > WiFi.RSSI(bestFree)))
			bestFree = i;
	}
	if (bestFree >= 0 && WiFi.RSSI(bestFree) >= WiFi.RSSI(best) - WIFI_AP_SKIP_DB)
		return bestFree;
	return best;
}

// Joins AP `i` of the scan results (or any AP with our SSID if i < 0), then
// frees the results.
static void joinAP(int i, const char *why) {
	char m[18];
	int8_t q = 0;
	if (i >= 0) {
		memcpy(tryBssid, WiFi.BSSID(i), 6);
		int32_t ch = WiFi.channel(i);
		int rssi = (int)WiFi.RSSI(i);
		WiFi.scanDelete();
		setTxPower();
		esp_wifi_get_max_tx_power(&q);
		SYSLOG("WiFi: %s AP %s channel %d RSSI %d dBm, TX power %.2f dBm", why, macStr(tryBssid, m), (int)ch, rssi,
		       q / 4.0);
		WiFi.begin(cred->ssid, cred->pass, ch, tryBssid);
	} else {
		memset(tryBssid, 0, 6);
		WiFi.scanDelete();
		setTxPower();
		WiFi.begin(cred->ssid, cred->pass, WIFI_SCAN_CHANNEL);
	}
	setTxPower();
	trying = true;
	dropAt = 0;
	tryDeadline = millis() + WIFI_CONNECT_TIMEOUT_MS;
}

// New attempt from fresh scan results (`n` = scanNetworks() result).
static void connectFromScan(int n) {
	int i = n > 0 ? pickAP(n, NULL) : -1;
	if (i < 0 && !noApLogged) {
		if (n < 0)
			SYSLOG("WiFi: scan failed (%d), letting the WiFi driver choose the AP", n);
		else
			SYSLOG("WiFi: no AP with SSID \"%s\" in the scan, letting the WiFi driver search", cred->ssid);
		noApLogged = true;
	}
	joinAP(i, "joining");
}

// Scans (blocking, ~1.5 s) and starts a new attempt. `stop`: first stop
// whatever the WiFi driver is doing, or the scan cannot run.
static void connectBest(bool stop) {
	if (stop) {
		WiFi.disconnect(false, false);
		delay(50);
	}
	connectFromScan(WiFi.scanNetworks(false, false, false, 120, WIFI_SCAN_CHANNEL, cred->ssid));
}
#endif // WIFI_ROAMING

static void onWiFiEvent(arduino_event_id_t event, arduino_event_info_t info) {
	switch (event) {
	case ARDUINO_EVENT_WIFI_STA_GOT_IP:
		netUp = true;
		if (wifiFailures)
			SYSLOG("WiFi: connected after %u failed attempts", (unsigned)wifiFailures);
		lastReason = 0;
		reasonRepeat = 0;
		wifiFailures = 0;
		credFailBase = 0;
#if WIFI_ROAMING
		trying = false;
		dropAt = 0;
		noApLogged = false;
		rssiAvg = 0;
		roamPause = WIFI_ROAM_CHECK_MS;
		roamNextAt = millis() + WIFI_ROAM_CHECK_MS;
#endif
		WiFi.setSleep(false); // again: no modem sleep, it adds 100+ ms per packet
		setTxPowerConnected();
#if WIFI_ROAMING
		{
			// After the very first failure the core retries the previous AP by
			// itself (STA.cpp, first_connect), racing with our choice: say so.
			static const uint8_t none[6] = {0};
			uint8_t cur[6];
			char m1[18], m2[18];
			if (memcmp(tryBssid, none, 6) != 0 && WiFi.BSSID(cur) && memcmp(cur, tryBssid, 6) != 0)
				SYSLOG("WiFi: joined AP %s, not the chosen %s (retry by the WiFi core)", macStr(cur, m1),
				       macStr(tryBssid, m2));
		}
#endif
		SYSLOG("WiFi: connected to \"%s\" (%s), IP %s (telnet %s.local port %d)", cred->ssid, cred->from,
		       WiFi.localIP().toString().c_str(), netHost, TELNET_PORT);
		{
			int q = (int)WiFi.getTxPower(); // units of 0.25 dBm
			SYSLOG("WiFi: AP %s, RSSI %d dBm, channel %d, TX power %d.%02d dBm", WiFi.BSSIDstr().c_str(),
			       (int)WiFi.RSSI(), (int)WiFi.channel(), q / 4, (q % 4) * 25);
		}
		SYSLOG("heap: free %u, min free %u, largest block %u", (unsigned)ESP.getFreeHeap(),
		       (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
		heapLogged = ESP.getMinFreeHeap(); // heapWatch() reports from here on
		break;
	case ARDUINO_EVENT_WIFI_STA_LOST_IP:
		netUp = false;
		SYSLOG("WiFi: lost IP");
		break;
	case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: {
		netUp = false;
		setTxPower(); // the driver may reconnect by itself: low power again
		uint8_t rs = info.wifi_sta_disconnected.reason;
#if WIFI_ROAMING
		// ASSOC_LEAVE / STA_LEAVING: our own disconnect (new attempt or roaming)
		if (rs == WIFI_REASON_ASSOC_LEAVE || rs == WIFI_REASON_STA_LEAVING)
			break;
		uint32_t now = millis();
		dropAt = now ? now : 1;
#endif
		++wifiFailures;
		// Same reason over and over: log the first one and then every tenth.
		if (rs == lastReason && ++reasonRepeat % 10 != 0)
			break;
		if (rs != lastReason)
			reasonRepeat = 1;
		lastReason = rs;
		SYSLOG("WiFi: disconnected (reason %d %s, RSSI %d dBm)%s", rs, WiFi.disconnectReasonName((wifi_err_reason_t)rs),
		       (int)info.wifi_sta_disconnected.rssi, reasonRepeat > 1 ? " x10" : "");
		break;
	}
	default:
		break;
	}
}

static void mdnsMaintain(void) {
	if (mdnsStarted)
		return;
	if (MDNS.begin(netHost)) {
		MDNS.addService("telnet", "tcp", TELNET_PORT);
#ifdef ENABLE_HTTP
		MDNS.addService("http", "tcp", HTTP_PORT);
#endif
		SYSLOG("mDNS: %s.local", netHost);
	} else {
		SYSLOG("mDNS: start failed");
	}
	mdnsStarted = true;
}

#if WIFI_ROAMING
// Connected: watch the signal; when it stays weak, search in the background
// for a clearly stronger AP with our SSID and move to it.
static void roamMaintain(uint32_t now) {
	if (now - rssiSampleAt >= 2000) {
		rssiSampleAt = now;
		int r = WiFi.RSSI();
		if (r < 0)
			rssiAvg = rssiAvg ? (rssiAvg * 3 + r) / 4 : r;
	}
#ifndef WIFI_NO_ROAMING
	if (roamScanning) {
		int n = WiFi.scanComplete();
		if (n == WIFI_SCAN_RUNNING)
			return;
		roamScanning = false;
		uint8_t cur[6] = {0};
		WiFi.BSSID(cur);
		int i = n > 0 ? pickAP(n, cur) : -1;
		if (i >= 0 && WiFi.RSSI(i) >= rssiAvg + WIFI_ROAM_DELTA && !httpBusy) {
			char m[18];
			SYSLOG("WiFi: signal %d dBm from AP %s, moving to a stronger one", rssiAvg, macStr(cur, m));
			roamPause = WIFI_ROAM_CHECK_MS;
			roamNextAt = now + roamPause;
			joinAP(i, "roaming to");
			return;
		}
		WiFi.scanDelete();
		if (roamPause < 300000)
			roamPause *= 2; // nothing better here: search less often
		roamNextAt = now + roamPause;
		return;
	}
	if (rssiAvg == 0 || rssiAvg >= WIFI_ROAM_RSSI) {
		roamPause = WIFI_ROAM_CHECK_MS; // good signal: search soon once it gets weak
		return;
	}
	if ((int32_t)(now - roamNextAt) < 0 || httpBusy)
		return;
	if (WiFi.scanNetworks(true, false, false, 120, WIFI_SCAN_CHANNEL, cred->ssid) == WIFI_SCAN_RUNNING)
		roamScanning = true;
	else
		roamNextAt = now + roamPause;
#endif
}
#endif

// Free-memory watch: logs when the lowest free heap since boot has dropped by
// HEAP_LOG_STEP since the last report, and what was going on at that moment.
#ifndef HEAP_LOG_STEP
#define HEAP_LOG_STEP 8192
#endif

static void heapWatch(uint32_t now) {
	static uint32_t at = 0, failsLogged = 0;
	if (now - at < 2000)
		return;
	at = now;
	uint32_t fails = allocFails;
	if (fails != failsLogged) {
		const char *fn = allocFailFunc;
		SYSLOG("heap: %u allocation(s) failed (the last: %u bytes, in %s), free now %u, largest block %u",
		       (unsigned)(fails - failsLogged), (unsigned)allocFailSize, fn ? fn : "?", (unsigned)ESP.getFreeHeap(),
		       (unsigned)ESP.getMaxAllocHeap());
		failsLogged = fails;
	}
	if (!heapLogged)
		return;
	uint32_t m = ESP.getMinFreeHeap();
	if (m + HEAP_LOG_STEP > heapLogged)
		return;
	heapLogged = m;
	uint32_t blocked = outBlocked;
	SYSLOG("heap: min free down to %u (free now %u, largest block %u), telnet %s, uptime %u min", (unsigned)m,
	       (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap(),
	       !active ? "no client" : blocked ? "output blocked by the network" : "client connected",
	       (unsigned)(now / 60000));
}

// Why the chip restarted, as the first thing in the log: a crash or a
// watchdog shows here after the reboot. On the ESP32-C3 the RESET button
// counts as power on.
static void logResetReason(void) {
	static const char *const why[] = {
	    "unknown",           "power on or RESET button", "external pin",   "software restart (esp_restart)",
	    "crash (panic)",     "interrupt watchdog",       "task watchdog",  "other watchdog",
	    "deep sleep",        "brownout (supply voltage dropped)", "SDIO", "USB (firmware upload or reset from the PC)",
	    "JTAG",              "eFuse error",              "power glitch",   "CPU lock-up",
	};
	static_assert(ESP_RST_POWERON == 1 && ESP_RST_PANIC == 4 && ESP_RST_BROWNOUT == 9 && ESP_RST_USB == 11,
	              "esp_reset_reason_t changed: update why[]");
	unsigned r = (unsigned)esp_reset_reason();
	if (r < sizeof why / sizeof why[0])
		SYSLOG("boot: last reset: %s", why[r]);
	else
		SYSLOG("boot: last reset: code %u", r);
#if TCON_COREDUMP
	// A crash (panic, watchdog) leaves a core dump in the coredump partition
	// (Huge APP scheme): its summary once, then it is erased.
	if (esp_core_dump_image_check() != ESP_OK)
		return; // none saved (or no coredump partition)
	esp_core_dump_summary_t *d = (esp_core_dump_summary_t *)malloc(sizeof *d);
	if (d && esp_core_dump_get_summary(d) == ESP_OK) {
		char reason[64] = "";
		esp_core_dump_get_panic_reason(reason, sizeof reason);
		d->exc_task[sizeof d->exc_task - 1] = 0;
#if CONFIG_IDF_TARGET_ARCH_RISCV
		SYSLOG("boot: crash saved: task \"%s\", PC 0x%08lx, RA 0x%08lx, mcause %lu, mtval 0x%08lx%s%s", d->exc_task,
		       (unsigned long)d->exc_pc, (unsigned long)d->ex_info.ra, (unsigned long)d->ex_info.mcause,
		       (unsigned long)d->ex_info.mtval, reason[0] ? ": " : "", reason);
#else
		SYSLOG("boot: crash saved: task \"%s\", PC 0x%08lx%s%s", d->exc_task, (unsigned long)d->exc_pc,
		       reason[0] ? ": " : "", reason);
#endif
	}
	free(d);
	esp_core_dump_image_erase();
#endif
}

// Not connected after WIFI_FALLBACK_FAILS attempts with one set of WiFi
// settings: try the other one (config.ini <-> wifi_secrets.h), and so on.
static void credMaintain(void) {
	if (credCount < 2 || (uint16_t)(wifiFailures - credFailBase) < WIFI_FALLBACK_FAILS)
		return;
	credFailBase = wifiFailures;
	cred = cred == &creds[0] ? &creds[1] : &creds[0];
	SYSLOG("WiFi: %d failed attempts, now trying \"%s\" from %s", WIFI_FALLBACK_FAILS, cred->ssid, cred->from);
#if !WIFI_ROAMING
	wifiConnect(); // roaming: the next attempt uses the new settings by itself
#endif
}

static void wifiMaintain(void) {
	uint32_t now = millis();
	heapWatch(now);
	if (credCount == 0)
		return; // no WiFi configured
	if (bootJoinAt) { // first attempt, WIFI_BOOT_DELAY_MS after the boot scan
		if ((int32_t)(now - bootJoinAt) < 0)
			return;
		bootJoinAt = 0;
#if WIFI_ROAMING
		connectFromScan(bootScanN);
#else
		wifiConnect();
#endif
		return;
	}
	if (WiFi.status() == WL_CONNECTED) {
		wifiDownSince = 0;
		mdnsMaintain();
		static uint32_t sessSampleAt = 0; // weakest signal of the telnet session
		if (active && now - sessSampleAt >= 2000) {
			sessSampleAt = now;
			int r = WiFi.RSSI();
			if (r < 0 && r < sessRssiMin)
				sessRssiMin = r;
		}
#if WIFI_ROAMING
		if (!trying)
			roamMaintain(now);
#endif
		return;
	}
	credMaintain();
#if WIFI_ROAMING
	if (roamScanning) {
		roamScanning = false;
		WiFi.scanDelete();
	}
	uint32_t drop = dropAt;
	if (trying) {
		bool timedOut = (int32_t)(now - tryDeadline) >= 0;
		if (!drop && !timedOut)
			return; // attempt still running
		// The attempt failed: skip this AP for a while (any AP: nothing to skip).
		static const uint8_t none[6] = {0};
		if (memcmp(tryBssid, none, 6) != 0)
			apSkip_add(tryBssid, now);
		trying = false;
		if (!drop) {
			connectBest(true);
			return;
		}
	}
	// Link lost or attempt refused: try again (a new scan) 1 s later.
	if (!drop || now - drop >= 1000)
		connectBest(true);
#else
	if (wifiDownSince == 0) {
		wifiDownSince = now ? now : 1;
	} else if (now - wifiDownSince > WIFI_RETRY_MS) {
		// Auto-reconnect normally handles this; restart in case it gave up.
		SYSLOG("WiFi: still down after %u attempts, restarting the connection", (unsigned)wifiFailures);
		WiFi.disconnect(false, false);
		wifiConnect();
		wifiDownSince = now ? now : 1;
	}
#endif
}

#ifndef WIFI_NO_SCAN_LOG
// Names for the scan log
static const char *authName(wifi_auth_mode_t a) {
	switch (a) {
	case WIFI_AUTH_OPEN: return "open";
	case WIFI_AUTH_WEP: return "WEP";
	case WIFI_AUTH_WPA_PSK: return "WPA";
	case WIFI_AUTH_WPA2_PSK: return "WPA2";
	case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
	case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-Enterprise";
	case WIFI_AUTH_WPA3_PSK: return "WPA3";
	case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
	default: return "other";
	}
}

// Logs the access points with our SSID (a mesh or repeaters show several)
// and how crowded their channels are. Blocking, about 2 s, once at boot.
// Returns the scanNetworks() result and keeps the results for the caller.
static int wifiScanLog(void) {
	int n = WiFi.scanNetworks(false, true);
	if (n < 0) {
		SYSLOG("WiFi: scan failed (%d)", n);
		return n;
	}
	int found = 0;
	for (int i = 0; i < n; ++i) {
		if (WiFi.SSID(i) != cred->ssid)
			continue;
		++found;
		int ch = WiFi.channel(i), same = 0;
		for (int j = 0; j < n; ++j)
			if (j != i && WiFi.channel(j) == ch)
				++same;
		const wifi_ap_record_t *ap = (const wifi_ap_record_t *)WiFi.getScanInfoByIndex(i);
		SYSLOG("WiFi: AP %s channel %d RSSI %d dBm %s%s%s, %d other networks on this channel",
		       WiFi.BSSIDstr(i).c_str(), ch, (int)WiFi.RSSI(i), authName(WiFi.encryptionType(i)),
		       ap && ap->phy_11n ? " 11n" : "", ap && ap->phy_11ax ? " 11ax" : "", same);
	}
	SYSLOG("WiFi: scan: %d networks, %d with SSID \"%s\"", n, found, cred->ssid);
	return n;
}
#endif // WIFI_NO_SCAN_LOG

// Commands typed in the serial monitor (one per line), for tests:
//   tx <dBm>   TX power once connected (now and after every reconnect), until
//              reboot (2 - 21); connection attempts always use WIFI_TXPOWER
//   tx         current TX power
//   wifi       AP, signal, channel, TX power, IP, free memory, uptime
//   joy        joystick readings, their range, window steps and button
//              presses since the last 'joy' (with DISPLAY_CONSOLE)
static void wifiStatusLog(void) {
	int8_t q = 0;
	esp_wifi_get_max_tx_power(&q);
	if (WiFi.status() == WL_CONNECTED)
		SYSLOG("WiFi: AP %s, RSSI %d dBm, channel %d, TX power %.2f dBm, IP %s", WiFi.BSSIDstr().c_str(),
		       (int)WiFi.RSSI(), (int)WiFi.channel(), q / 4.0, WiFi.localIP().toString().c_str());
	else
		SYSLOG("WiFi: not connected, TX power %.2f dBm", q / 4.0);
	SYSLOG("heap: free %u, min free %u, largest block %u, uptime %u min", (unsigned)ESP.getFreeHeap(),
	       (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getMaxAllocHeap(), (unsigned)(millis() / 60000));
}

#ifdef DISPLAY_CONSOLE
} // namespace tcon
static void displayJoyLog(void); // display_term.h, included further down
namespace tcon {
#endif

static void serialCommand(char *line) {
	while (*line == ' ')
		++line;
	if (strncmp(line, "tx", 2) == 0 && (line[2] == 0 || line[2] == ' ')) {
		float dbm = atof(line + 2);
		if (line[2] && dbm >= 2 && dbm <= 21) {
			txPowerQ = (int8_t)(dbm * 4 + 0.5f);
			if (WiFi.status() == WL_CONNECTED)
				setTxPowerConnected();
			SYSLOG("WiFi: TX power once connected set to %.2f dBm (test value, until reboot)", txPowerQ / 4.0);
		} else if (line[2]) {
			SYSLOG("tx: value from 2 to 21 dBm, e.g. tx 11");
			return;
		}
		wifiStatusLog();
	} else if (strcmp(line, "wifi") == 0) {
		wifiStatusLog();
#ifdef DISPLAY_CONSOLE
	} else if (strcmp(line, "joy") == 0) {
		displayJoyLog();
#endif
	} else if (*line) {
		SYSLOG("commands: tx <dBm> (TX power once connected, until reboot), tx, wifi"
#ifdef DISPLAY_CONSOLE
		       ", joy"
#endif
		);
	}
}

static void serialPoll(void) {
	static char line[32];
	static uint8_t len = 0;
	while (Serial.available() > 0) {
		int c = Serial.read();
		if (c < 0)
			break;
		if (c == '\r' || c == '\n') {
			line[len] = 0;
			if (len)
				serialCommand(line);
			len = 0;
		} else if (len < sizeof(line) - 1) {
			line[len++] = (char)tolower(c);
		}
	}
}

// Extra work for the service task (the modem's receive drain, modem_port.h),
// and serviceWake() to run it at once instead of at the next 10 ms tick.
static void (*serviceHook)(void) = nullptr;
__attribute__((unused)) static void serviceWake(void) {
	if (serviceHandle)
		xTaskNotifyGive(serviceHandle);
}

// ---------------------------------------------------------------------------
// Network memory diagnostics (README §8): what lwIP holds for each TCP
// connection, right after a failed allocation and at the lowest free heap of
// a modem call. Read under the lwIP core lock (LWIP_TCPIP_CORE_LOCKING), in
// the service task.
// ---------------------------------------------------------------------------
namespace ndiag {

struct Conn {
	uint16_t lport, rport;
	uint8_t state;
	uint16_t queuelen;               // pbufs in the send queue
	uint32_t unsent, unacked;        // bytes queued, bytes sent and not acknowledged
	uint16_t ooseq;                  // segments received out of order
	uint32_t ooseqBytes, refused;    // their bytes; bytes refused by a full receive mailbox
	int unread;                      // bytes received, not read by the application
	uint32_t wnd;                    // receive window offered
};
struct Snap {
	uint32_t at, freeHeap, largest;
	size_t modemRing, telnetOut;
	bool blocked;
	int n;
	Conn c[5];
};

static uint32_t segBytes(const struct tcp_seg *seg, uint16_t *count) {
	uint32_t b = 0;
	for (; seg; seg = seg->next) {
		b += seg->len;
		if (count)
			++*count;
	}
	return b;
}

static void take(Snap &s, size_t modemRing) {
	s.at = millis();
	s.freeHeap = ESP.getFreeHeap();
	s.largest = ESP.getMaxAllocHeap();
	s.modemRing = modemRing;
	s.telnetOut = outLen;
	s.blocked = outBlocked != 0;
	s.n = 0;
#if LWIP_TCPIP_CORE_LOCKING
	LOCK_TCPIP_CORE();
	for (struct tcp_pcb *pcb = tcp_active_pcbs; pcb && s.n < (int)(sizeof s.c / sizeof s.c[0]); pcb = pcb->next) {
		Conn &c = s.c[s.n++];
		memset(&c, 0, sizeof c);
		c.lport = pcb->local_port;
		c.rport = pcb->remote_port;
		c.state = (uint8_t)pcb->state;
		c.queuelen = pcb->snd_queuelen;
		c.unsent = segBytes(pcb->unsent, nullptr);
		c.unacked = segBytes(pcb->unacked, nullptr);
#if TCP_QUEUE_OOSEQ
		c.ooseqBytes = segBytes(pcb->ooseq, &c.ooseq);
#endif
		c.refused = pcb->refused_data ? pcb->refused_data->tot_len : 0;
		const struct netconn *nc = (const struct netconn *)pcb->callback_arg; // sockets: the netconn
#if LWIP_SO_RCVBUF || LWIP_FIONREAD_LINUXMODE
		c.unread = nc ? nc->recv_avail : -1;
#else
		(void)nc;
		c.unread = -1;
#endif
		c.wnd = pcb->rcv_wnd;
	}
	UNLOCK_TCPIP_CORE();
#endif
}

static void print(const char *why, const Snap &s) {
	static const char *const st[] = {"closed", "listen",  "syn-sent", "syn-rcvd",  "established", "fin-wait-1",
	                                 "fin-wait-2", "close-wait", "closing", "last-ack", "time-wait"};
	SYSLOG("net: %s: free heap %u (largest block %u), modem buffer %u, telnet output %u%s, %d TCP connections",
	       why, (unsigned)s.freeHeap, (unsigned)s.largest, (unsigned)s.modemRing, (unsigned)s.telnetOut,
	       s.blocked ? " (blocked)" : "", s.n);
	for (int i = 0; i < s.n; ++i) {
		const Conn &c = s.c[i];
		SYSLOG("net:   port %u <-> %u %s: unread %d, send queue %u pbufs (%u unsent, %u unacked bytes), out of order "
		       "%u (%u bytes), refused %u, window %u",
		       (unsigned)c.lport, (unsigned)c.rport, c.state < 11 ? st[c.state] : "?", c.unread, (unsigned)c.queuelen,
		       (unsigned)c.unsent, (unsigned)c.unacked, (unsigned)c.ooseq, (unsigned)c.ooseqBytes,
		       (unsigned)c.refused, (unsigned)c.wnd);
	}
#if !LWIP_TCPIP_CORE_LOCKING
	SYSLOG("net:   (per-connection details need LWIP_TCPIP_CORE_LOCKING in the core)");
#endif
}

static uint32_t failsSeen = 0, lastFailLog = 0;
static bool inCall = false;
static uint32_t callStart = 0;
static uint8_t warned = 0;
static Snap low; // lowest free heap of the current modem call

// Service task, every pass: a failed allocation since the last pass, and
// (from the modem, modem_port.h) the lowest free heap of a call.
static void poll(bool modemOnline, size_t modemRing) {
	uint32_t now = millis();
	uint32_t f = allocFails;
	if (f != failsSeen) {
		failsSeen = f;
		if (now - lastFailLog >= 5000 || !lastFailLog) { // at most one picture every 5 s
			lastFailLog = now | 1;
			static Snap s;
			take(s, modemRing);
			char why[64];
			snprintf(why, sizeof why, "right after a failed allocation of %u bytes", (unsigned)allocFailSize);
			print(why, s);
		}
	}
	if (!modemOnline) {
		if (inCall) {
			inCall = false;
			char why[80];
			snprintf(why, sizeof why, "lowest free heap of the modem call, after %u s (lowest since boot %u)",
			         (unsigned)((low.at - callStart) / 1000), (unsigned)ESP.getMinFreeHeap());
			print(why, low);
		}
		return;
	}
	uint32_t free = ESP.getFreeHeap();
	if (!inCall) {
		inCall = true;
		callStart = now;
		warned = 0;
		low.freeHeap = UINT32_MAX;
	}
	if (free >= low.freeHeap)
		return;
	take(low, modemRing);
	static const uint32_t level[3] = {16384, 8192, 4096};
	uint8_t lvl = warned;
	while (lvl < 3 && low.freeHeap < level[lvl])
		++lvl;
	if (lvl > warned) {
		warned = lvl;
		print("low memory during the modem call", low);
	}
}

} // namespace ndiag

static void serviceTask(void *) {
	for (;;) {
		if (serviceHook)
			serviceHook();
		else
			ndiag::poll(false, 0);
		poll();
		wifiMaintain();
		serialPoll();
		ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(10)); // 10 ms, or sooner when woken
	}
}

// ---------------------------------------------------------------------------
// Network settings at boot: config.ini in the SD root (before the WiFi
// starts), else network_config.h and wifi_secrets.h. A setting missing from
// config.ini keeps the value of the .h files.
// ---------------------------------------------------------------------------

static void cfgReport(int line, const char *text) {
	if (line)
		SYSLOG("config: " NETCFG_FILE " line %d: %s", line, text);
	else
		SYSLOG("config: " NETCFG_FILE ": %s", text);
}

static void credAdd(const char *ssid, const char *pass, const char *from) {
	Creds &c = creds[credCount++];
	snprintf(c.ssid, sizeof c.ssid, "%s", ssid);
	snprintf(c.pass, sizeof c.pass, "%s", pass);
	c.from = from;
}

static const char *ipStr(const uint8_t *a, char *buf) {
	snprintf(buf, 16, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
	return buf;
}

// Reads config.ini (SD root). Returns true if the file was there and read.
static bool cfgRead(NetConfig &cfg) {
#if defined(SPIINIT) && defined(SDINIT)
	SPI.begin(SPIINIT); // no-op when the display has already done it
	if (!SD.begin(SDINIT)) {
		SYSLOG("config: SD card not readable at boot");
		return false;
	}
	// A save from the web page writes NETCFG_TMP, then replaces config.ini:
	// finish one that was interrupted, or drop a half-written NETCFG_TMP.
	if (SD.exists(NETCFG_TMP)) {
		if (!SD.exists(NETCFG_FILE)) {
			bool ok = SD.rename(NETCFG_TMP, NETCFG_FILE);
			SYSLOG("config: interrupted save, " NETCFG_TMP " %s", ok ? "renamed to " NETCFG_FILE : "could not be renamed");
		} else {
			SD.remove(NETCFG_TMP);
			SYSLOG("config: unfinished save, " NETCFG_TMP " removed, " NETCFG_FILE " unchanged");
		}
	}
	File32 f = SD.open(NETCFG_FILE, O_RDONLY);
	if (!f) {
		SYSLOG("config: no " NETCFG_FILE " in the SD root");
		return false;
	}
	uint32_t size = f.size();
	if (f.isDirectory() || size > NETCFG_MAX_SIZE) {
		f.close();
		SYSLOG("config: " NETCFG_FILE " is a folder or larger than %d bytes: not read", NETCFG_MAX_SIZE);
		return false;
	}
	char *text = (char *)malloc(size + 1);
	if (!text) {
		f.close();
		return false;
	}
	int n = f.read(text, size);
	f.close();
	bool ok = n == (int)size && netConfigParse(text, size, cfg, cfgReport);
	free(text);
	if (n != (int)size)
		SYSLOG("config: " NETCFG_FILE ": read error");
	else if (ok)
		SYSLOG("config: " NETCFG_FILE " read%s", cfg.problems ? ", the lines above are ignored" : "");
	return ok;
#else
	(void)cfg;
	return false;
#endif
}

static void netConfigLoad(void) {
	static NetConfig cfg; // ~200 bytes: not on the small boot stack
	bool file = cfgRead(cfg);
	if (file && cfg.hasSsid)
		credAdd(cfg.ssid, cfg.hasPass ? cfg.pass : "", NETCFG_FILE);
#ifdef WIFI_SSID
	if (strlen(WIFI_SSID) && !(credCount == 1 && !strcmp(creds[0].ssid, WIFI_SSID) && !strcmp(creds[0].pass, WIFI_PASSWORD)))
		credAdd(WIFI_SSID, WIFI_PASSWORD, "wifi_secrets.h");
#endif
	if (file && cfg.hasHost)
		snprintf(netHost, sizeof netHost, "%s", cfg.host);
	if (file)
		memcpy(cfgDisp, cfg.disp, sizeof cfgDisp);
	if (file && cfg.hasDiskLed) {
		diskLedSet(cfg.diskLed); // abstraction_arduino.h
		SYSLOG("config: disk LED %s", cfg.diskLed ? "on" : "off (not hooked to the disk activity)");
	}
	if (file && cfg.hasIp) {
		netStatic = !cfg.dhcp;
		memcpy(netIp, cfg.ip, 4);
		memcpy(netGw, cfg.gw, 4);
		memcpy(netMask, cfg.mask, 4);
		memcpy(netDns, cfg.dns, 4);
	} else {
#if defined(NET_STATIC_IP)
#ifndef NET_GATEWAY
#error "NET_STATIC_IP needs NET_GATEWAY"
#endif
#ifndef NET_SUBNET
#define NET_SUBNET 255, 255, 255, 0
#endif
#ifndef NET_DNS
#define NET_DNS NET_GATEWAY
#endif
		static const uint8_t ip[4] = {NET_STATIC_IP}, gw[4] = {NET_GATEWAY}, mask[4] = {NET_SUBNET},
		                     dns[4] = {NET_DNS};
		netStatic = true;
		memcpy(netIp, ip, 4);
		memcpy(netGw, gw, 4);
		memcpy(netMask, mask, 4);
		memcpy(netDns, dns, 4);
#endif
	}
	if (credCount == 0)
		SYSLOG("config: no WiFi network: write  ssid = ...  and  password = ...  in " NETCFG_FILE
		       " in the SD root (README, config.ini)");
	else if (credCount == 1)
		SYSLOG("config: WiFi \"%s\" from %s", creds[0].ssid, creds[0].from);
	else
		SYSLOG("config: WiFi \"%s\" from %s, reserve \"%s\" from %s", creds[0].ssid, creds[0].from, creds[1].ssid,
		       creds[1].from);
	char a[16], b[16], c[16], d[16];
	if (netStatic)
		SYSLOG("config: hostname %s, static IP %s, gateway %s, subnet %s, dns %s", netHost, ipStr(netIp, a),
		       ipStr(netGw, b), ipStr(netMask, c), ipStr(netDns, d));
	else
		SYSLOG("config: hostname %s, IP from DHCP", netHost);
}

#if defined(ENABLE_HTTP) && !defined(HTTP_READ_ONLY)
static const char *cfgWrite(const char *const *keys, const char *const *vals, int n);

#ifdef DISPLAY_CONSOLE
// Writes the display settings into config.ini (web page).
static const char *cfgSave(const char *disp, int contrast, int rotation, long fg, long bg) {
	// "<display>.<setting>": the same SD card keeps one set per display type
	char kc[24], kr[24], kf[24], kb[24], c[12], r[12], fgText[12], bgText[12];
	snprintf(kc, sizeof kc, "%s.contrast", disp);
	snprintf(kr, sizeof kr, "%s.rotation", disp);
	snprintf(kf, sizeof kf, "%s.fg", disp);
	snprintf(kb, sizeof kb, "%s.bg", disp);
	snprintf(c, sizeof c, "%d", contrast);
	snprintf(r, sizeof r, "%d", rotation);
	const char *keys[4], *vals[4];
	int n = 0;
	if (contrast >= 0) {
		keys[n] = kc;
		vals[n++] = c;
	}
	if (rotation >= 0) {
		keys[n] = kr;
		vals[n++] = r;
	}
	if (fg >= 0) {
		keys[n] = kf;
		vals[n++] = netCfgColourText((uint16_t)fg, fgText, sizeof fgText);
	}
	if (bg >= 0) {
		keys[n] = kb;
		vals[n++] = netCfgColourText((uint16_t)bg, bgText, sizeof bgText);
	}
	return cfgWrite(keys, vals, n);
}
#endif

// Writes keys into config.ini (web page), keeping every other line as it
// is. New text to NETCFG_TMP first, then it replaces config.ini. Emulator
// task only (SdFat). Returns NULL, or what went wrong.
static const char *cfgWrite(const char *const *keys, const char *const *vals, int n) {
	size_t oldLen = 0;
	char *old = NULL;
	File32 f = SD.open(NETCFG_FILE, O_RDONLY);
	if (f) {
		uint32_t size = f.size();
		if (f.isDirectory() || size > NETCFG_MAX_SIZE) {
			f.close();
			return NETCFG_FILE " is a folder or larger than 4096 bytes";
		}
		old = (char *)malloc(size + 1);
		if (!old || f.read(old, size) != (int)size) {
			f.close();
			free(old);
			return "cannot read " NETCFG_FILE;
		}
		f.close();
		oldLen = size;
	}
	size_t outSize = oldLen + 256;
	char *out = (char *)malloc(outSize);
	size_t len = out ? netConfigSet(old ? old : "", oldLen, out, outSize, keys, vals, n) : 0;
	free(old);
	if (!len) {
		free(out);
		return "out of memory";
	}
	File32 t = SD.open(NETCFG_TMP, O_WRONLY | O_CREAT | O_TRUNC);
	bool ok = t && t.write(out, len) == len;
	if (t)
		ok = t.close() && ok;
	free(out);
	if (!ok) {
		SD.remove(NETCFG_TMP);
		return "SD write error";
	}
	if (SD.exists(NETCFG_FILE) && !SD.remove(NETCFG_FILE)) {
		SD.remove(NETCFG_TMP);
		return "cannot replace " NETCFG_FILE " (read-only on the SD?)";
	}
	if (!SD.rename(NETCFG_TMP, NETCFG_FILE))
		return "SD error: the new file is " NETCFG_TMP " (renamed at the next boot)";
	return NULL;
}
#endif

// WiFi receive buffers (network_config.h, WIFI_RX_BUFFERS). The core starts
// the WiFi with 32 dynamic receive buffers of ~2.3 KB: a BBS's first screens
// in many small packets took them all (~74 KB) and the heap ran out. With
// ESP-IDF 5.x a second esp_wifi_init() returns ESP_OK and keeps the first
// one, so the WiFi is started here first with fewer buffers and the core then
// goes on as usual (its own settings otherwise: static TX 0, dynamic TX 32,
// cache TX 4, static RX 4). ESP-IDF 6 refuses a second init: there the core's
// 32 stay.
#ifndef WIFI_RX_BUFFERS
#define WIFI_RX_BUFFERS 16
#endif
static void wifiRxBuffers(void) {
#if WIFI_RX_BUFFERS > 0 && ESP_IDF_VERSION < ESP_IDF_VERSION_VAL(6, 0, 0)
	if (WiFiGenericClass::useStaticBuffers() || !Network.begin()) // Network.begin: event loop, netif
		return;
	wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
	cfg.static_tx_buf_num = 0;
	cfg.dynamic_tx_buf_num = 32;
	cfg.tx_buf_type = 1;
	cfg.cache_tx_buf_num = 4;
	cfg.static_rx_buf_num = 4;
	cfg.dynamic_rx_buf_num = WIFI_RX_BUFFERS < 4 ? 4 : WIFI_RX_BUFFERS;
	esp_err_t err = esp_wifi_init(&cfg);
	if (err == ESP_OK)
		SYSLOG("WiFi: %d receive buffers (WIFI_RX_BUFFERS)", (int)cfg.dynamic_rx_buf_num);
	else
		SYSLOG("WiFi: receive buffers left to the core (esp_wifi_init error 0x%x)", (unsigned)err);
#elif WIFI_RX_BUFFERS > 0
	SYSLOG("WiFi: receive buffers: the core's 32 (WIFI_RX_BUFFERS works with ESP-IDF 5.x, core 3.x)");
#endif
}

static void wifiBegin(void) {
	wifiRxBuffers(); // before the core starts the WiFi
	WiFi.persistent(false); // do not write credentials to NVS
	WiFi.onEvent(onWiFiEvent);
	WiFi.setHostname(netHost);
	WiFi.mode(WIFI_STA);
	WiFi.setSleep(false); // lowest latency
	// Fixed AP: the WiFi driver reconnects by itself. Roaming: wifiMaintain()
	// picks the AP for every attempt.
	WiFi.setAutoReconnect(!WIFI_ROAMING);
	if (netStatic && !WiFi.config(IPAddress(netIp), IPAddress(netGw), IPAddress(netMask), IPAddress(netDns)))
		SYSLOG("WiFi: static IP configuration failed");
	if (credCount == 0)
		return; // nothing to connect to (logged by netConfigLoad)
	// If the driver itself has to choose: all channels, strongest AP
	// (the default stops at the first one found, maybe a far mesh node).
	WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
	WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
	SYSLOG("WiFi: connecting to \"%s\" as %s", cred->ssid, netHost);
#if WIFI_ROAMING
#ifndef WIFI_NO_SCAN_LOG
	bootScanN = wifiScanLog(); // reused by the first attempt
#else
	bootScanN = WiFi.scanNetworks(false, false, false, 120, WIFI_SCAN_CHANNEL, cred->ssid);
#endif
#else
#ifndef WIFI_NO_SCAN_LOG
	wifiScanLog();
	WiFi.scanDelete();
#endif
#endif
#if WIFI_BOOT_DELAY_MS > 0
	SYSLOG("WiFi: first attempt in %u ms, after the SD and CP/M have started", (unsigned)WIFI_BOOT_DELAY_MS);
	bootJoinAt = (millis() + WIFI_BOOT_DELAY_MS) | 1;
#elif WIFI_ROAMING
	connectFromScan(bootScanN);
#else
	wifiConnect();
#endif
}

} // namespace tcon

#ifdef DISPLAY_CONSOLE
#include "display_term.h" // LCD console + joystick, configured in the board file
#else
static inline void displayPutch(uint8_t ch) { (void)ch; }
#endif

#ifdef ENABLE_HTTP
#include "http_files.h" // HTTP file server, served only without a telnet client
#else
static inline void httpBegin(void) {}
static inline void httpPoll(void) {}
#endif

// Display settings read from config.ini: checked here, where the display
// type is known, and handed to the display task. The lines of this display
// type ("st7789.rotation = 90") come first, then those without a display
// name ("rotation = 90", older files); what is in neither keeps the
// firmware's default (board file).
static void displayConfig(void) {
	using namespace tcon;
#ifdef DISPLAY_CONSOLE
	const NetCfgDisplay &own = cfgDisp[displayCfgIndex()], &any = cfgDisp[NETCFG_ANY];
	int c = -1, r = -1;
	long fg = -1, bg = -1;
	if (own.hasContrast) {
		c = own.contrast;
	} else if (any.hasContrast) {
		if (displayHasContrast())
			c = any.contrast;
		else
			SYSLOG("config: " NETCFG_FILE " line %d: the %s display has no contrast, ignored", any.contrastLine,
			       displayName());
	}
	if (own.hasRotation) {
		r = own.rotation;
	} else if (any.hasRotation) {
		if (displayRotationOk(any.rotation))
			r = any.rotation;
		else
			SYSLOG("config: " NETCFG_FILE " line %d: rotation %d does not fit the %s display (0 or 180), ignored",
			       any.rotationLine, any.rotation, displayName());
	}
	if (own.hasFg)
		fg = own.fg;
	else if (any.hasFg && displayHasColours())
		fg = any.fg;
	if (own.hasBg)
		bg = own.bg;
	else if (any.hasBg && displayHasColours())
		bg = any.bg;
	if (c >= 0 || r >= 0)
		displaySet(c, r);
	if (fg >= 0 || bg >= 0)
		displaySetColours(fg, bg);
	if (c >= 0 || r >= 0 || fg >= 0 || bg >= 0)
		SYSLOG("config: display settings for %s (%s.*) read from " NETCFG_FILE, displayName(), displayCfgName());
#else
	for (int i = 0; i <= NETCFG_DISPLAYS; ++i)
		if (cfgDisp[i].hasContrast || cfgDisp[i].hasRotation || cfgDisp[i].hasFg || cfgDisp[i].hasBg) {
			SYSLOG("config: " NETCFG_FILE ": display settings ignored, no display (DISPLAY_CONSOLE)");
			break;
		}
#endif
}

// ---------------------------------------------------------------------------
// Public API used by RunCPM.ino
// ---------------------------------------------------------------------------

// Starts Serial logging, WiFi (non-blocking), the telnet server and the
// service task. Returns immediately: CP/M boots without waiting for anything.
void consoleBegin(void) {
	// With the port closed the USB CDC keeps the most recent bytes: a larger
	// buffer keeps the whole boot log until a serial monitor is opened.
	Serial.setTxBufferSize(SERIAL_LOG_BUFFER);
	Serial.begin(SERIAL_LOG_BAUD);
	Serial.setTxTimeoutMs(0); // never block when no USB host is listening
	SYSLOG("RunCPM " VERSION " on " BOARD ", telnet console");
	tcon::logResetReason();
#ifndef DISPLAY_CONSOLE
	SYSLOG("Display: none (no DISPLAY_TYPE_ chosen), console on telnet only");
#endif
	heap_caps_register_failed_alloc_callback(tcon::allocFailed);
	tcon::mutex = xSemaphoreCreateMutex();
	tcon::netConfigLoad(); // config.ini on the SD, before the WiFi starts
	displayConfig();       // display settings from config.ini
	tcon::wifiBegin();
	tcon::server.begin();
	tcon::server.setNoDelay(true);
	httpBegin();
	// Priority above the Arduino loop task (1), below lwIP/WiFi tasks.
	xTaskCreate(tcon::serviceTask, "telnet", 4096, NULL, 2, &tcon::serviceHandle);
#ifdef SOUND_SPEAKER
	soundBegin(); // speaker pin and timer, before CP/M starts
#endif
}

/* Console abstraction functions */
/*===============================================================================*/

// SD card errors. SdFat keeps the last card error until it is cleared: each
// one is logged (with a count since boot) and cleared, to catch the next.
// With the CRC on (build_opt.h, USE_SD_CRC) a transfer garbled on the wires
// is refused by the card (or by SdFat on a read) instead of writing wrong
// data somewhere: "Read CRC error" or "Write data not accepted" here point
// to the wiring or the SPI speed (SDMHZ). Emulator task.
static uint32_t sdErrors = 0;
// Clear the card's error code: sdError() in the Adafruit fork of SdFat,
// error() in Greiman's SdFat (the one the other library lacks is skipped).
template <class C> static auto sdErrorClear(C *c, int) -> decltype(c->sdError(0), void()) {
	c->sdError(SD_CARD_ERROR_NONE);
}
template <class C> static auto sdErrorClear(C *c, long) -> decltype(c->error(0), void()) {
	c->error(SD_CARD_ERROR_NONE);
}
static void sdErrorPoll(void) {
	uint8_t e = SD.card()->errorCode();
	if (!e)
		return;
	struct Text : public Print {
		char b[48] = "";
		size_t n = 0;
		size_t write(uint8_t c) override {
			if (n < sizeof b - 1) {
				b[n++] = (char)c;
				b[n] = 0;
			}
			return 1;
		}
	} text;
	printSdErrorText(&text, e);
	++sdErrors;
	SYSLOG("SD: card error 0x%02X (%s), data 0x%02X; %lu since boot", e, text.b, (unsigned)SD.card()->errorData(),
	       (unsigned long)sdErrors);
	sdErrorClear(SD.card(), 0);
}

int _kbhit(void) {
	_sys_cacheidle(); // write open files back to the SD after a pause
	sdErrorPoll();
	if (!tcon::inEmpty())
		return 1;
	// Poll the socket at most once per ms: some programs call this in tight loops.
	if (millis() != tcon::lastPollMs) {
		tcon::poll();
		httpPoll(); // without the mutex held
	}
	return !tcon::inEmpty();
}

uint8 _getch(void) {
	for (;;) {
		tcon::lock();
		tcon::pollL();
		if (!tcon::inEmpty()) {
			uint8 ch = tcon::inBuf[tcon::inTail];
			tcon::inTail = (tcon::inTail + 1) & (TELNET_INBUF_SIZE - 1);
			if (ch == 3)
				tcon::ctrlCAt = 0; // the program read it: its business
			tcon::unlock();
			return ch;
		}
		tcon::flushL(); // show everything before waiting for a key
		tcon::unlock();
		_sys_cacheidle(); // write open files back to the SD after a pause
		sdErrorPoll();
		httpPoll();       // without the mutex held
		delay(1); // yield the CPU (WiFi, idle task) while waiting
	}
}

#if TELNET_BREAK_MS
extern int32 Status; // cpu1.h: STATUS_RESTART ends the program (warm boot)

// Emulator task: a ^C nobody read for TELNET_BREAK_MS stops the program.
// Checked on console output, which is where a runaway program spends its time.
void _putch(uint8 ch);
static void breakCheck(void) {
	uint32_t at = tcon::ctrlCAt;
	if (!at || millis() - at < TELNET_BREAK_MS)
		return;
	tcon::lock();
	tcon::inTail = tcon::inHead; // drop the ^C and anything typed after it
	tcon::ctrlCAt = 0;
	tcon::unlock();
	SYSLOG("telnet: ^C not read by the program for %u ms, back to the CP/M prompt", (unsigned)TELNET_BREAK_MS);
	Status = STATUS_RESTART; // the CPU loop stops after this BDOS call
	for (const char *p = "^C\r\n"; *p; ++p)
		_putch((uint8)*p); // no recursion: ctrlCAt is 0 now
}
#endif

void _putch(uint8 ch) {
#if TELNET_BREAK_MS
	breakCheck();
#endif
#ifdef SOUND_SPEAKER
	if (ch == 7)
		soundBell(); // BEL: system beep on the speaker (the telnet client gets it too)
#endif
	displayPutch(ch); // LCD virtual screen, with or without a telnet client
#ifdef CONSOLE_MIRROR_SERIAL
	Serial.write(ch);
#endif
	uint8_t esc[3];
#if TELNET_UTF8
	size_t n = cp437::toUtf8(ch, esc); // 80h-FFh: code page 437 as UTF-8
#else
	size_t n = telnet::telnetEscape(ch, esc);
#endif
	tcon::lock();
	tcon::screen.put(ch); // kept also with no client, for the redraw on connect
	// Back-pressure: wait (without holding the mutex) until there is room.
	while (tcon::active && tcon::outLen + n > sizeof(tcon::outBuf)) {
		tcon::flushL();
		if (!tcon::active || tcon::outLen + n <= sizeof(tcon::outBuf))
			break;
		tcon::unlock();
		delay(1);
		tcon::lock();
	}
	if (!tcon::active) { // no client: output is discarded
		tcon::unlock();
		return;
	}
	if (tcon::outLen == 0) {
		tcon::outSince = millis();
		tcon::outProgress = tcon::outSince;
	}
	memcpy(tcon::outBuf + tcon::outLen, esc, n);
	tcon::outLen += n;
#if TELNET_LINE_FLUSH
	if (ch == '\n')
		tcon::flushL();
#endif
	tcon::unlock();
}

uint8 _getche(void) {
	uint8 ch = _getch();
	_putch(ch);
	return (ch);
}

void _clrscr(void) {
	const char *s = "\e[H\e[J\r\n";
	while (*s)
		_putch((uint8)*s++);
}

// QUIT (internal CCP): closes the telnet connection after the pending output
// (at most 2 s). CP/M carries on; the next client gets the screen redrawn.
void consoleHangup(void) {
	tcon::lock();
	uint32_t t0 = millis();
	while (tcon::active && tcon::outLen && millis() - t0 < 2000) {
		tcon::flushL();
		if (!tcon::outLen)
			break;
		tcon::unlock();
		delay(5);
		tcon::lock();
	}
	tcon::dropClientL("QUIT command");
	tcon::inTail = tcon::inHead; // nothing typed by this client is left over
	tcon::ctrlCAt = 0;
	tcon::unlock();
}

// CP/M has stopped (EXIT, no SD, no CCP): tell the current and future clients
// and reboot on the next key press (see consoleHaltedPoll()).
void consoleHalted(bool sdOk) {
	static const char okMsg[] = "\r\nRunCPM halted, files written: safe to power off. Press any key to reboot.\r\n";
	static const char noSdMsg[] = "\r\nRunCPM halted: the SD card did not answer. Press any key to reboot.\r\n";
	const char *msg = sdOk ? okMsg : noSdMsg;
	if (sdOk)
		SYSLOG("CP/M halted, files written to the SD: safe to power off");
	else
		SYSLOG("CP/M halted: no SD card");
	for (const char *p = msg; *p; ++p)
		_putch((uint8)*p); // queued after any pending output
	tcon::lock();
	tcon::flushL();
	tcon::haltMessage = msg;     // sent to clients that connect from now on
	tcon::inTail = tcon::inHead; // only keys typed from now on trigger the reboot
	tcon::ctrlCAt = 0;
	tcon::unlock();
}

// Called from loop() after a halt.
void consoleHaltedPoll(void) {
	tcon::poll();
	httpPoll();
	if (!tcon::inEmpty()) {
		SYSLOG("Rebooting on user request");
		delay(100);
		ESP.restart();
	}
}

#endif // CONSOLE_TELNET_H
