#ifndef NETWORK_CONFIG_H
#define NETWORK_CONFIG_H

// RunCPM telnet console: network configuration (ready to use, part of the
// project: it is replaced as a whole when the project is updated).
//
// The network settings are normally in config.ini, a text file in the root
// of the SD card, read at every boot (README, "config.ini"):
//
//   ssid     = my-network
//   password = my-password
//   hostname = runcpm
//   ip       = dhcp            (or 192.168.1.50 with gateway = 192.168.1.1)
//
// A setting missing from config.ini keeps the value written here.
//
// wifi_secrets.h (optional) is the reserve WiFi: used when config.ini is
// missing or has no ssid, and tried in turn when the WiFi of config.ini does
// not connect (WIFI_FALLBACK_FAILS attempts). A file of yours that the
// project never contains, overwrites or sends; two lines:
//
//   #define WIFI_SSID "my-network"
//   #define WIFI_PASSWORD "my-password"
//
// It must be next to this file, in the sketch folder (RunCPM/wifi_secrets.h).
// The Arduino libraries folder no longer works: the build does not look
// there for a file that is optional.

// --- Reserve WiFi (optional) -----------------------------------------------
#if __has_include("wifi_secrets.h")
#include "wifi_secrets.h"
#endif
// #define WIFI_FALLBACK_FAILS 5 // failed attempts before trying the other WiFi

// --- Name and port (config.ini: hostname) ----------------------------------
#define NET_HOSTNAME "runcpm" // DHCP hostname, mDNS name (runcpm.local), web page titles
#define TELNET_PORT 23

// --- Static IP (optional; config.ini: ip, gateway, subnet, dns) ------------
// Leave NET_STATIC_IP undefined to use DHCP. Octets separated by commas.
// NET_SUBNET defaults to 255,255,255,0 and NET_DNS to the gateway.
// #define NET_STATIC_IP 192, 168, 1, 50
// #define NET_GATEWAY   192, 168, 1, 1
// #define NET_SUBNET    255, 255, 255, 0
// #define NET_DNS       192, 168, 1, 1

// --- WiFi TX power (optional) ----------------------------------------------
// Many ESP32-C3 SuperMini boards cannot connect at full power because of
// their antenna layout (log: "WiFi: disconnected (reason 2)"). 8.5 dBm is
// confirmed on this board; comment out for the default full power.
// Values: WIFI_POWER_19_5dBm, WIFI_POWER_15dBm, WIFI_POWER_11dBm,
// WIFI_POWER_8_5dBm, WIFI_POWER_5dBm, ...
#define WIFI_TXPOWER WIFI_POWER_8_5dBm
// Once connected the power goes up: at 8.5 dBm the access point misses many
// frames (telnet stalls of seconds, "MISSING_ACKS"); after the connection
// every power up to 19.5 dBm works on this board; in a short test with the
// "tx" command 17 and 19.5 dBm showed no telnet stalls (Phase 1, to be
// confirmed with the pause count of the "telnet: session" log line).
// Comment out to stay at WIFI_TXPOWER.
#define WIFI_TXPOWER_CONNECTED WIFI_POWER_19_5dBm

// WiFi receive buffers (2.3 KB each, taken from the heap as packets arrive).
// The Arduino core allows 32 (~74 KB): the first screens of a BBS used them
// all and the free heap fell to a few hundred bytes, with allocations
// failing. 16 (~37 KB) kept at least 12 KB free in the same call, at the
// same speed. Only with ESP-IDF 5.x (core 3.x); 0 = leave the core's 32.
// #define WIFI_RX_BUFFERS 16

// --- Access point choice (optional) ---------------------------------------
// By default (roaming) the board scans before every connection attempt and
// joins the strongest access point with WIFI_SSID (a mesh or repeaters show
// several); an AP that fails is skipped for a minute. While connected, if
// the signal stays below WIFI_ROAM_RSSI it searches in the background and
// moves to an AP at least WIFI_ROAM_DELTA dB stronger (telnet pauses ~1-2 s).
// #define WIFI_NO_ROAMING         // keep the AP until the connection drops
// #define WIFI_ROAM_RSSI -70      // search for a better AP below this (dBm)
// #define WIFI_ROAM_DELTA 8       // move only to an AP this much stronger (dB)
// #define WIFI_ROAM_CHECK_MS 30000 // pause between searches (doubles up to 5 min)
//
// Fixed access point: no scan, no roaming, always this AP. Take BSSID and
// channel from the "WiFi: AP ..." lines of the serial log at boot.
// WIFI_CHANNEL alone (without WIFI_BSSID): roaming, searching only that channel.
// #define WIFI_BSSID 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC
// #define WIFI_CHANNEL 6
// #define WIFI_NO_SCAN_LOG        // skip the list of APs in the log at boot

// --- Advanced (optional, defaults shown) -----------------------------------
// #define TELNET_FLUSH_MS 20      // max age of buffered console output
// #define TELNET_OUTBUF_SIZE 1436 // console output buffer (one TCP segment)
// #define TELNET_LINE_FLUSH 0     // 1 = send every line at once (old behaviour,
//                                 // with TELNET_OUTBUF_SIZE 256)
// #define TELNET_STALL_MS 30000   // drop a client that accepts no output this long
// #define TELNET_BREAK_MS 2000    // ^C unread this long stops the program (0 = off)
// #define TELNET_UTF8 1           // console bytes 80h-FFh = code page 437, sent as
//                                 // UTF-8 (0 = bytes as they are)
// #define WIFI_RETRY_MS 15000     // fixed AP: force a WiFi reconnect after this long down
// #define CONSOLE_MIRROR_SERIAL   // also copy console output to the USB serial log

// --- HTTP file server (default on) ----------------------------------------
// Browse, download and upload from a browser: http://runcpm.local/A/0/
// Telnet has priority: with a telnet client attached HTTP answers 503; while
// an HTTP transfer runs, a new telnet client waits (with a notice) and is
// attached when the transfer completes. Uploads: CP/M 8.3 names only, at most
// 8 MB, an existing file is replaced only when the form asks for it.
// No authentication (meant for a trusted LAN). About 37 KB of flash. See the README.
// #define DISABLE_HTTP    // turn the HTTP file server off (saves ~37 KB)
// #define HTTP_READ_ONLY  // download only: no upload, nothing written on the SD
// #define HTTP_PORT 80

#endif // NETWORK_CONFIG_H
