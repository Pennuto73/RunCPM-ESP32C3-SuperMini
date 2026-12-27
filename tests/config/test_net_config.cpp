// Host test for RunCPM/net_config.h (config.ini parser).
// Build and run:  make -C tests/config
#include "../../RunCPM/net_config.h"

#include <string>

static int failures = 0, checks = 0;
static std::string said;
static void report(int line, const char *text) {
	char b[300];
	snprintf(b, sizeof b, "%d:%s\n", line, text);
	said += b;
}
static void check(bool ok, const char *what, int line) {
	++checks;
	if (!ok) {
		++failures;
		printf("FAIL line %d: %s\n  reports: %s", line, what, said.c_str());
	}
}
#define CHECK(c) check((c), #c, __LINE__)

static NetConfig cfg;
static bool parse(const std::string &s) {
	said.clear();
	return netConfigParse(s.data(), s.size(), cfg, report);
}
static bool ipIs(const uint8_t *a, int b0, int b1, int b2, int b3) {
	return a[0] == b0 && a[1] == b1 && a[2] == b2 && a[3] == b3;
}
static bool saidHas(const char *t) { return said.find(t) != std::string::npos; }

int main() {
	// A complete file, Windows line ends, comments, section, spaces
	CHECK(parse("; RunCPM\r\n[rete]\r\n  SSID = Casa Rossi \r\npassword=pa ss;#=word\r\n"
	            "hostname = runcpm2\r\nip = 192.168.1.161\r\ngateway = 192.168.1.1\r\n# end\r\n"));
	CHECK(cfg.problems == 0);
	CHECK(cfg.hasSsid && !strcmp(cfg.ssid, "Casa Rossi"));
	CHECK(cfg.hasPass && !strcmp(cfg.pass, "pa ss;#=word"));
	CHECK(cfg.hasHost && !strcmp(cfg.host, "runcpm2"));
	CHECK(cfg.hasIp && !cfg.dhcp && ipIs(cfg.ip, 192, 168, 1, 161));
	CHECK(ipIs(cfg.gw, 192, 168, 1, 1) && ipIs(cfg.mask, 255, 255, 255, 0) && ipIs(cfg.dns, 192, 168, 1, 1));

	// Quotes keep spaces; last line without '\n'; UTF-8 BOM
	CHECK(parse("\xEF\xBB\xBFssid=\" net \"\npassword = \"  12345678\""));
	CHECK(cfg.problems == 0 && !strcmp(cfg.ssid, " net ") && !strcmp(cfg.pass, "  12345678"));

	// Explicit subnet/netmask and dns
	CHECK(parse("ip=10.0.0.5\ngateway=10.0.0.1\nnetmask=255.0.0.0\ndns=1.1.1.1\n"));
	CHECK(cfg.problems == 0 && ipIs(cfg.mask, 255, 0, 0, 0) && ipIs(cfg.dns, 1, 1, 1, 1));
	CHECK(parse("ip=10.0.0.5\ngateway=10.0.0.1\nSubnet=255.255.0.0\n"));
	CHECK(ipIs(cfg.mask, 255, 255, 0, 0) && ipIs(cfg.dns, 10, 0, 0, 1));

	// DHCP
	CHECK(parse("ip = dhcp\n"));
	CHECK(cfg.hasIp && cfg.dhcp && cfg.problems == 0);
	CHECK(parse("ip =\n"));
	CHECK(cfg.hasIp && cfg.dhcp && cfg.problems == 0);
	CHECK(parse("ssid=x\n"));
	CHECK(!cfg.hasIp && !cfg.hasHost && !cfg.hasPass);

	// Static IP without gateway: DHCP, reported on the ip line
	CHECK(parse("ssid=x\n\nip=192.168.1.9\n"));
	CHECK(cfg.dhcp && cfg.problems == 1 && saidHas("3:a static ip needs"));

	// Wrong values: reported with the line number, ignored
	CHECK(parse("ssid=\npassword=1234567\nhostname=run_cpm\nip=192.168.1.256\ngateway=1.2.3\n"
	            "dns=a.b.c.d\nport=23\njust text\n"));
	CHECK(!cfg.hasSsid && !cfg.hasPass && !cfg.hasHost && !cfg.hasIp && !cfg.hasGw && !cfg.hasDns);
	CHECK(cfg.problems == 8);
	CHECK(saidHas("1:empty ssid") && saidHas("2:password must be") && saidHas("3:hostname:") && saidHas("4:ip:"));
	CHECK(saidHas("5:expected four numbers") && saidHas("6:expected four numbers") && saidHas("7:unknown key"));
	CHECK(saidHas("8:no '='"));

	CHECK(parse("ssid=123456789012345678901234567890123\n"));
	CHECK(!cfg.hasSsid && saidHas("longer than 32"));
	CHECK(parse("ssid=12345678901234567890123456789012\n"));
	CHECK(cfg.hasSsid && cfg.problems == 0);
	CHECK(parse("hostname=-abc\nhostname=abc-\nhostname=123456789012345678901234567890123\n"));
	CHECK(!cfg.hasHost && cfg.problems == 3);
	CHECK(parse("hostname=Run-CPM-2\n"));
	CHECK(cfg.hasHost && !strcmp(cfg.host, "Run-CPM-2"));

	// Passwords: empty = open network; 63 characters; 64 hex digits; 64 non-hex
	CHECK(parse("ssid=x\npassword=\n"));
	CHECK(cfg.hasPass && cfg.pass[0] == 0 && cfg.problems == 0);
	std::string p63(63, 'a'), hex64(64, 'f'), bad64(64, 'z');
	CHECK(parse("ssid=x\npassword=" + p63 + "\n") && cfg.hasPass && cfg.problems == 0);
	CHECK(parse("ssid=x\npassword=" + hex64 + "\n") && cfg.hasPass && cfg.problems == 0);
	CHECK(parse("ssid=x\npassword=" + bad64 + "\n") && !cfg.hasPass && cfg.problems == 1);

	// IP syntax
	CHECK(parse("ip=1.2.3.4.5\n") && !cfg.hasIp);
	CHECK(parse("ip=1.2.3.\n") && !cfg.hasIp);
	CHECK(parse("ip=01.2.3.4 \ngateway=1.2.3.1\n") && cfg.hasIp && ipIs(cfg.ip, 1, 2, 3, 4));
	CHECK(parse("ip=1234.2.3.4\n") && !cfg.hasIp);
	CHECK(parse("ip= 1.2.3.4x\n") && !cfg.hasIp);

	// The last of a repeated key counts
	CHECK(parse("ssid=uno\nssid=due\n") && !strcmp(cfg.ssid, "due"));

	// Password without ssid
	CHECK(parse("password=12345678\n") && cfg.problems == 1 && saidHas("0:password without ssid"));

	// A long line is reported, the next one still read
	CHECK(parse(std::string("ssid=") + std::string(300, 'a') + "\nhostname=ok\n"));
	CHECK(saidHas("1:line too long") && cfg.hasHost && !cfg.hasSsid);

	// UTF-16 file: not read
	CHECK(!parse(std::string("\xFF\xFEs\0s\0", 6)) && saidHas("UTF-16"));

	// Empty file
	CHECK(parse("") && cfg.problems == 0 && !cfg.hasSsid);

	// Display keys
	CHECK(parse("contrast = 140\nrotation = 180\n"));
	CHECK(cfg.problems == 0 && cfg.disp[NETCFG_ANY].hasContrast && cfg.disp[NETCFG_ANY].contrast == 140 && cfg.disp[NETCFG_ANY].hasRotation && cfg.disp[NETCFG_ANY].rotation == 180);
	CHECK(parse("Contrast=0\nROTATION=0\n") && cfg.disp[NETCFG_ANY].contrast == 0 && cfg.disp[NETCFG_ANY].rotation == 0 && cfg.problems == 0);
	CHECK(parse("contrast=255\nrotation=270\n") && cfg.disp[NETCFG_ANY].contrast == 255 && cfg.disp[NETCFG_ANY].rotation == 270);
	CHECK(parse("contrast=256\ncontrast=-1\ncontrast=1a\ncontrast=\nrotation=45\nrotation=360\nrotation=x\n"));
	CHECK(!cfg.disp[NETCFG_ANY].hasContrast && !cfg.disp[NETCFG_ANY].hasRotation && cfg.problems == 7);
	CHECK(saidHas("1:contrast: a number 0-255") && saidHas("5:rotation: 0, 90, 180 or 270"));

	// Display settings per display type
	CHECK(parse("st7789.rotation = 90\nST7789.FG = amber\nst7789.bg = #000080\nnokia.contrast = 60\n"
	            "nokia.rotation = 180\n12864.contrast=40\noled.contrast = 200\nst7735.fg = 0x7E0\nrotation = 0\n"));
	CHECK(cfg.problems == 0);
	{
		const NetCfgDisplay &t = cfg.disp[NETCFG_ST7789], &n = cfg.disp[NETCFG_NOKIA], &a = cfg.disp[NETCFG_ANY];
		CHECK(t.hasRotation && t.rotation == 90 && t.hasFg && t.fg == 0xFD20 && t.hasBg && t.bg == 0x0010);
		CHECK(!t.hasContrast && t.rotationLine == 1 && t.fgLine == 2);
		CHECK(n.hasContrast && n.contrast == 60 && n.hasRotation && n.rotation == 180 && !n.hasFg);
		CHECK(cfg.disp[NETCFG_12864].contrast == 40 && cfg.disp[NETCFG_OLED].contrast == 200);
		CHECK(cfg.disp[NETCFG_ST7735].hasFg && cfg.disp[NETCFG_ST7735].fg == 0x07E0 && !cfg.disp[NETCFG_ST7735].hasBg);
		CHECK(!cfg.disp[NETCFG_ILI9163].hasRotation && !cfg.disp[NETCFG_ILI9163].hasFg);
		CHECK(a.hasRotation && a.rotation == 0 && !a.hasContrast);
	}
	// The ILI9163C has its own lines, separate from the ST7735's
	CHECK(parse("ili9163.rotation = 180\nILI9163.fg = white\nst7735.rotation = 90\n") && cfg.problems == 0);
	CHECK(cfg.disp[NETCFG_ILI9163].rotation == 180 && cfg.disp[NETCFG_ILI9163].fg == 0xFFFF &&
	      cfg.disp[NETCFG_ST7735].rotation == 90 && !cfg.disp[NETCFG_ST7735].hasFg);
	CHECK(parse("ili9163.contrast = 5\n") && cfg.problems == 1 && saidHas("ili9163.contrast: this display has no contrast"));
	// What a display cannot take is reported and ignored
	CHECK(parse("nokia.rotation = 90\nst7789.contrast = 10\nnokia.fg = green\nvga.rotation = 0\n"
	            "st7789.size = 3\nst7735.bg = pink\nst7735.fg = 0x12345\nst7789.rotation = 45\n"));
	CHECK(cfg.problems == 8 && !cfg.disp[NETCFG_NOKIA].hasRotation && !cfg.disp[NETCFG_ST7789].hasContrast);
	CHECK(saidHas("1:nokia.rotation: 0 or 180 on this display") && saidHas("2:st7789.contrast: this display has no contrast"));
	CHECK(saidHas("3:nokia.fg: this display has no colours") && saidHas("4:vga.rotation: unknown display"));
	CHECK(saidHas("5:unknown display setting") && saidHas("6:st7735.bg: a colour name"));
	CHECK(saidHas("7:st7735.fg: a colour name") && saidHas("8:st7789.rotation: 0, 90, 180 or 270"));
	// Colours
	{
		uint16_t c = 1;
		CHECK(netCfgColour("Green", &c) && c == 0x07E0 && netCfgColour("darkblue", &c) && c == 0x0010);
		CHECK(netCfgColour("0xFFFF", &c) && c == 0xFFFF && netCfgColour("0X1f", &c) && c == 0x001F);
		CHECK(netCfgColour("#FF8000", &c) && c == 0xFC00 && netCfgColour("#ffffff", &c) && c == 0xFFFF);
		CHECK(!netCfgColour("0x", &c) && !netCfgColour("#FFF", &c) && !netCfgColour("0xG000", &c) && !netCfgColour("", &c));
		char b[12];
		CHECK(!strcmp(netCfgColourText(0xFD20, b, sizeof b), "amber"));
		CHECK(!strcmp(netCfgColourText(0x1234, b, sizeof b), "0x1234"));
	}

	// netConfigSet: replace, add, keep everything else
	{
		static const char *const keys[] = {"contrast", "rotation"};
		static const char *const vals[] = {"140", "180"};
		char out[2048];
		auto set = [&](const std::string &in) {
			size_t n = netConfigSet(in.data(), in.size(), out, sizeof out, keys, vals, 2);
			return std::string(out, n);
		};
		// New file: a comment and the keys, Windows line ends
		std::string r = set("");
		CHECK(r == "; RunCPM configuration (README, config.ini; example: config-example.ini)\r\n"
		           "contrast = 140\r\nrotation = 180\r\n");
		CHECK(parse(r) && cfg.disp[NETCFG_ANY].contrast == 140 && cfg.disp[NETCFG_ANY].rotation == 180 && cfg.problems == 0);
		// Existing values replaced in place; password and comments untouched
		std::string in = "; mio\r\nssid = Home\r\npassword = a=b ; #c \r\n  Contrast= 90\r\n"
		                 "; rotation = 0\r\nhostname = myboard\r\nrotation =0\r\n";
		r = set(in);
		CHECK(r == "; mio\r\nssid = Home\r\npassword = a=b ; #c \r\n  contrast = 140\r\n"
		           "; rotation = 0\r\nhostname = myboard\r\nrotation = 180\r\n");
		CHECK(parse(r) && !strcmp(cfg.pass, "a=b ; #c") && cfg.disp[NETCFG_ANY].contrast == 140 && cfg.disp[NETCFG_ANY].rotation == 180);
		// Missing keys added at the end; Unix line ends kept; last line without '\n'
		r = set("ssid = x\nhostname = y");
		CHECK(r == "ssid = x\nhostname = y\ncontrast = 140\nrotation = 180\n");
		r = set("ssid = x\ncontrast = 1\n");
		CHECK(r == "ssid = x\ncontrast = 140\nrotation = 180\n");
		// The same key twice: both lines get the value
		r = set("contrast = 1\r\ncontrast = 2\r\n");
		CHECK(r == "contrast = 140\r\ncontrast = 140\r\nrotation = 180\r\n");
		// BOM kept, key after it found
		r = set("\xEF\xBB\xBF" "contrast = 1\r\n");
		CHECK(r == "\xEF\xBB\xBF" "contrast = 140\r\nrotation = 180\r\n");
		// Saving twice gives the same file
		CHECK(set(set(in)) == set(in));
		// Too small an output buffer: 0
		CHECK(netConfigSet(in.data(), in.size(), out, 20, keys, vals, 2) == 0);
		// Only one key
		CHECK(netConfigSet("rotation = 0\n", 13, out, sizeof out, keys + 1, vals + 1, 1) == 15 &&
		      !memcmp(out, "rotation = 180\n", 15));
	}
	// netConfigSet with per-display keys: only that display's lines change
	{
		static const char *const keys[] = {"st7789.rotation", "st7789.fg", "st7789.bg"};
		static const char *const vals[] = {"90", "amber", "black"};
		char out[2048];
		std::string in = "ssid = x\nnokia.rotation = 180\nrotation = 0\nST7789.Rotation = 270\n";
		size_t n = netConfigSet(in.data(), in.size(), out, sizeof out, keys, vals, 3);
		std::string r(out, n);
		CHECK(r == "ssid = x\nnokia.rotation = 180\nrotation = 0\nst7789.rotation = 90\nst7789.fg = amber\n"
		           "st7789.bg = black\n");
		CHECK(parse(r) && cfg.problems == 0 && cfg.disp[NETCFG_ST7789].rotation == 90 &&
		      cfg.disp[NETCFG_NOKIA].rotation == 180 && cfg.disp[NETCFG_ANY].rotation == 0 &&
		      cfg.disp[NETCFG_ST7789].fg == 0xFD20);
	}

	// disk_led: on / off and their synonyms; a wrong value is reported, the default stays
	CHECK(parse("ssid = x\n") && !cfg.hasDiskLed);
	CHECK(parse("disk_led = off\n") && cfg.hasDiskLed && !cfg.diskLed && cfg.problems == 0);
	CHECK(parse("DISK_LED=On\n") && cfg.hasDiskLed && cfg.diskLed);
	CHECK(parse("disk_led = no\n") && !cfg.diskLed && parse("disk_led = 1\n") && cfg.diskLed &&
	      parse("disk_led = FALSE\n") && !cfg.diskLed && parse("disk_led = yes\n") && cfg.diskLed);
	CHECK(parse("disk_led = maybe\ndisk_led =\n") && !cfg.hasDiskLed && cfg.problems == 2 &&
	      saidHas("1:disk_led: on or off") && saidHas("2:disk_led: on or off"));
	{
		static const char *const keys[] = {"disk_led"};
		static const char *const vals[] = {"off"};
		char out[512];
		std::string in = "ssid = x\r\nDisk_LED = on\r\n";
		size_t n = netConfigSet(in.data(), in.size(), out, sizeof out, keys, vals, 1);
		CHECK(std::string(out, n) == "ssid = x\r\ndisk_led = off\r\n");
	}

	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
