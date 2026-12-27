/*
 * WTERM - terminal and file transfer program for CP/M 2.2
 * for the WiFi modem of the RunCPM ESP32-C3 port (Z80 ports 10h-13h).
 *
 * Terminal with a menu key (^\), dialing and phonebook through the modem,
 * XMODEM (checksum, CRC, 1K) and YMODEM batch send and receive, capture to
 * file, text file upload, scripts, disk commands, local echo, hang up.
 *
 * Build: z88dk, zcc +cpm -compiler=sdcc -SO3 wterm.c -o WTERM.COM
 * (esp32c3/wterm/build.sh). Copyright (c) 2026 Paolo Iocco; MIT licence
 * (LICENSE.txt).
 */
#include <string.h>
#include <cpm.h>

typedef unsigned char u8;
typedef unsigned int u16;
typedef unsigned long u32;

#define VERSION "1.0"

/* ---- the modem (modem_core.h in the firmware) ---------------------------- */
__sfr __at 0x10 MSTAT;  /* bit 0 byte ready, bit 1 can write, bit 2 no carrier */
__sfr __at 0x11 MDATA;
__sfr __at 0x12 MLINES; /* bit 7 present, 0 carrier, 1 data mode, 2 dialing; OUT bit 0 DTR */
__sfr __at 0x13 MTICK;  /* 1/100 s counter */

#define SOH 0x01
#define STX 0x02
#define EOT 0x04
#define ACK 0x06
#define NAK 0x15
#define CAN 0x18
#define ESC 0x1B
#define CPMEOF 0x1A
#define MENUKEY 0x1C /* ^\ */

static u8 tlast;
static u16 tnow;

static u16 ticks(void) {
	u8 t = MTICK;
	tnow += (u8)(t - tlast);
	tlast = t;
	return tnow;
}

static int mget(void) {
	if (MSTAT & 1)
		return MDATA;
	return -1;
}

static void mput(u8 c) {
	while (!(MSTAT & 2))
		;
	MDATA = c;
}

static void mputs(const char *s) {
	while (*s)
		mput((u8)*s++);
}

/* A byte from the modem within cs hundredths of a second, or -1. */
static int mwait(u16 cs) {
	u16 t0;
	if (MSTAT & 1)
		return MDATA;
	t0 = ticks();
	for (;;) {
		if (MSTAT & 1)
			return MDATA;
		if ((u16)(ticks() - t0) >= cs)
			return -1;
	}
}

/* Drops what arrives until cs of silence. */
static void purge(u16 cs) {
	while (mwait(cs) >= 0)
		;
}

static u8 online(void) { return MLINES & 1; }
static u8 datamode(void) { return MLINES & 2; }

static void hangup(void) {
	MLINES = 0; /* DTR off: the modem hangs up */
	MLINES = 1;
}

/* ---- console, through the BIOS (no ^S/^C processing by the BDOS) -------- */
static int kget(void) {
	if (bios(BIOS_CONST, 0, 0) & 0xFF)
		return bios(BIOS_CONIN, 0, 0) & 0xFF;
	return -1;
}

static void kput(u8 c) { bios(BIOS_CONOUT, c, 0); }

static void kputs(const char *s) {
	while (*s)
		kput((u8)*s++);
}

static void knl(void) { kputs("\r\n"); }

static void kputu(u32 v) {
	char b[11];
	u8 i = 10;
	b[10] = 0;
	do {
		b[--i] = '0' + (u8)(v % 10);
		v /= 10;
	} while (v && i);
	kputs(b + i);
}

static void msg(const char *s) { /* a line of ours, on its own line */
	kputs("\r\n[");
	kputs(s);
	kputs("]\r\n");
}

static u8 upc(u8 c) { return (c >= 'a' && c <= 'z') ? c - 32 : c; }

/* ESC, ^X or ^C: stop. Read here, the ^C does not reach the firmware's
 * "^C not read for 2 s" break, which would end WTERM in the middle. */
static u8 escpressed(void) {
	int k = kget();
	return k == ESC || k == CAN || k == 3;
}

/* Line input with BS/DEL; ESC cancels (-1). The modem keeps its data meanwhile. */
static int readline(const char *prompt, char *buf, u8 max) {
	u8 n = 0;
	int k;
	kputs(prompt);
	for (;;) {
		k = kget();
		if (k < 0)
			continue;
		if (k == '\r' || k == '\n')
			break;
		if (k == ESC || k == 3) {
			kputs(" (cancelled)\r\n");
			return -1;
		}
		if (k == 8 || k == 127) {
			if (n) {
				--n;
				kputs("\b \b");
			}
			continue;
		}
		if (k >= 32 && k < 127 && n + 1 < max) {
			buf[n++] = (char)k;
			kput((u8)k);
		}
	}
	buf[n] = 0;
	knl();
	return n;
}

static int askkey(const char *prompt) {
	int k;
	kputs(prompt);
	while ((k = kget()) < 0)
		;
	if (k >= 32 && k < 127)
		kput((u8)k);
	knl();
	return upc((u8)k);
}

static const char *skipsp(const char *p) {
	while (*p == ' ')
		++p;
	return p;
}

static int atoi16(const char *p) {
	int v = -1;
	while (*p >= '0' && *p <= '9') {
		v = (v < 0 ? 0 : v * 10) + (*p++ - '0');
		if (v > 9999)
			return -1;
	}
	return v;
}

/* ---- files: plain BDOS with our own FCBs --------------------------------- */
typedef struct {
	u8 dr;
	char fn[8];
	char ft[3];
	u8 ex, s1, s2, rc;
	u8 d[16];
	u8 cr, r0, r1, r2;
} FCB;

static u8 dirbuf[128];

static void setdma(void *p) { bdos(26, (int)p); }

/* "B:NAME.EXT" (wildcards * and ?) to an FCB. 0 = not a valid name. */
static u8 mkfcb(FCB *f, const char *s) {
	u8 i, c;
	memset(f, 0, sizeof(FCB));
	memset(f->fn, ' ', 11);
	s = skipsp(s);
	if (s[0] && s[1] == ':') {
		c = upc((u8)s[0]);
		if (c < 'A' || c > 'P')
			return 0;
		f->dr = c - 'A' + 1;
		s += 2;
	}
	for (i = 0; i < 8 && *s && *s != '.' && *s != ' '; ++s) {
		c = upc((u8)*s);
		if (c == '*') {
			while (i < 8)
				f->fn[i++] = '?';
			continue;
		}
		if (c <= ' ' || strchr("<>,;:=[]|/\\", c))
			return 0;
		f->fn[i++] = (char)c;
	}
	if (!i)
		return 0;
	while (*s && *s != '.' && *s != ' ')
		++s; /* longer than 8: cut */
	if (*s == '.') {
		++s;
		for (i = 0; i < 3 && *s && *s != ' '; ++s) {
			c = upc((u8)*s);
			if (c == '*') {
				while (i < 3)
					f->ft[i++] = '?';
				continue;
			}
			if (c <= ' ' || strchr("<>,;:=[]|/\\.", c))
				return 0;
			f->ft[i++] = (char)c;
		}
	}
	return 1;
}

static u8 haswild(FCB *f) { return memchr(f->fn, '?', 11) != 0; }

/* "NAME.EXT" of an FCB (no drive), into b (13 bytes). */
static void fcbname(const u8 *f, char *b) {
	u8 i, n = 0;
	for (i = 1; i < 9; ++i)
		if ((f[i] & 0x7F) != ' ')
			b[n++] = f[i] & 0x7F;
	if ((f[9] & 0x7F) != ' ') {
		b[n++] = '.';
		for (i = 9; i < 12; ++i)
			if ((f[i] & 0x7F) != ' ')
				b[n++] = f[i] & 0x7F;
	}
	b[n] = 0;
}

static u8 fopenr(FCB *f) { return (bdos(15, (int)f) & 0xFF) != 0xFF; }

static u8 fcreate(FCB *f) {
	bdos(19, (int)f);
	f->ex = f->s2 = f->cr = 0;
	return (bdos(22, (int)f) & 0xFF) != 0xFF;
}

static void fclose(FCB *f) { bdos(16, (int)f); }

/* One record (128 bytes) at p. 0 = done, else end of file / error. */
static u8 fread(FCB *f, void *p) {
	setdma(p);
	return bdos(20, (int)f) & 0xFF;
}

static u8 fwrite(FCB *f, void *p) {
	setdma(p);
	return bdos(21, (int)f) & 0xFF;
}

static u32 frecords(FCB *f) {
	bdos(35, (int)f);
	return (u32)f->r0 | ((u32)f->r1 << 8) | ((u32)f->r2 << 16);
}

/* ---- capture ----------------------------------------------------------- */
#define CAPSIZE 2048
static FCB capf;
static u8 capon, capbuf[CAPSIZE];
static u16 caplen;
static u32 capbytes;

static void capflush(u8 all) {
	u16 i, n = caplen & ~127u;
	if (all && (caplen & 127)) {
		memset(capbuf + caplen, CPMEOF, 128 - (caplen & 127));
		n = (caplen + 127) & ~127u;
	}
	for (i = 0; i < n; i += 128)
		if (fwrite(&capf, capbuf + i)) {
			msg("capture: disk full, capture closed");
			capon = 0;
			fclose(&capf);
			return;
		}
	if (caplen > n) {
		memmove(capbuf, capbuf + n, caplen - n);
		caplen -= n;
	} else {
		caplen = 0;
	}
}

static void capput(u8 c) {
	capbuf[caplen++] = c;
	++capbytes;
	if (caplen == CAPSIZE)
		capflush(0);
}

static void capclose(void) {
	if (!capon)
		return;
	capflush(1);
	if (capon) {
		fclose(&capf);
		capon = 0;
		kputs("\r\n[capture closed, ");
		kputu(capbytes);
		kputs(" bytes]\r\n");
	}
}

static void capopen(const char *name) {
	u32 recs;
	u8 i;
	int k;
	if (!mkfcb(&capf, name) || haswild(&capf)) {
		msg("not a valid file name");
		return;
	}
	caplen = 0;
	capbytes = 0;
	if (fopenr(&capf)) {
		k = askkey("File exists: A=append, O=overwrite, ESC=cancel: ");
		if (k == 'A') {
			recs = frecords(&capf);
			if (recs) { /* read the last record back, continue after its ^Z */
				--recs;
				capf.r0 = (u8)recs;
				capf.r1 = (u8)(recs >> 8);
				capf.r2 = (u8)(recs >> 16);
				setdma(capbuf);
				bdos(33, (int)&capf);
				for (i = 0; i < 128 && capbuf[i] != CPMEOF; ++i)
					;
				caplen = i; /* the next sequential write rewrites that record */
			}
			capon = 1;
			msg("capture on (append)");
			return;
		}
		if (k != 'O') {
			fclose(&capf);
			return;
		}
	}
	if (!mkfcb(&capf, name) || !fcreate(&capf)) {
		msg("cannot create the file (directory full?)");
		return;
	}
	capon = 1;
	msg("capture on");
}

/* ---- terminal state ------------------------------------------------------ */
static u8 lecho, sendlf;

static void showbyte(u8 c) {
	kput(c);
	if (capon)
		capput(c);
}

/* Shows what the modem has, up to n bytes. */
static void drain(u16 n) {
	int c;
	while (n-- && (c = mget()) >= 0)
		showbyte((u8)c);
}

/* ---- AT commands (command mode only) ------------------------------------ */
static char reply[1200]; /* information lines of the last command, '\n' after each */

/* Sends AT<cmd>, collects the answer. 1 = OK, 0 = ERROR, -1 = no answer. */
static int atcmd(const char *cmd) {
	char line[100];
	u8 n = 0;
	u16 rl = 0;
	int c;
	purge(5);
	mputs("AT");
	mputs(cmd);
	mput('\r');
	reply[0] = 0;
	for (;;) {
		c = mwait(500);
		if (c < 0)
			return -1;
		if (c != '\r' && c != '\n') {
			if (n + 1 < sizeof line)
				line[n++] = (char)c;
			continue;
		}
		line[n] = 0;
		if (!n)
			continue;
		n = 0;
		if ((upc(line[0]) == 'A' && upc(line[1]) == 'T'))
			continue; /* echo of the command */
		if (!strcmp(line, "OK") || !strcmp(line, "0"))
			return 1;
		if (!strcmp(line, "ERROR") || !strcmp(line, "4"))
			return 0;
		if (rl + strlen(line) + 2 < sizeof reply) {
			strcpy(reply + rl, line);
			rl += strlen(line);
			reply[rl++] = '\n';
			reply[rl] = 0;
		}
	}
}

static u8 needcmdmode(void) {
	if (datamode()) {
		msg("on line: hang up first (^\\ H)");
		return 0;
	}
	return 1;
}

/* ---- dialing and phonebook ----------------------------------------------- */
static char lastdial[70];

static void dial(const char *what) {
	const char *p = skipsp(what);
	if (!needcmdmode())
		return;
	strcpy(lastdial, p);
	mputs("ATD");
	{ /* only digits, 1-20: a phonebook entry */
		const char *q = p;
		while (*q >= '0' && *q <= '9')
			++q;
		if (!*q && atoi16(p) > 0 && atoi16(p) <= 20)
			mput('S');
	}
	mputs(p);
	mput('\r');
	/* the result (CONNECT, BUSY...) appears in the terminal */
}

static void showbook(void) {
	char *p = reply, *e;
	u8 any = 0;
	knl();
	while (*p) {
		e = strchr(p, '\n');
		*e = 0;
		if (p[0] == '&' && upc(p[1]) == 'Z') { /* &Zn=host:port,name */
			char *eq = strchr(p, '='), *comma;
			if (eq) {
				*eq = 0;
				comma = strchr(eq + 1, ',');
				if (comma)
					*comma = 0;
				kputs(" ");
				if (strlen(p + 2) < 2)
					kput(' ');
				kputs(p + 2);
				kputs("  ");
				if (comma && comma[1]) {
					kputs(comma + 1);
					kputs("  (");
					kputs(eq + 1);
					kputs(")");
				} else {
					kputs(eq + 1);
				}
				knl();
				any = 1;
			}
		}
		p = e + 1;
	}
	if (!any)
		kputs(" (empty phonebook)\r\n");
}

static void phonebook(void) {
	char in[70], host[70], name[40], cmd[120];
	int n, r;
	if (!needcmdmode())
		return;
	for (;;) {
		r = atcmd("&Z?");
		if (r < 0) {
			msg("the modem does not answer");
			return;
		}
		kputs("\r\nPhonebook");
		showbook();
		kputs("Number or host[:port] to dial; A add/change, X delete, Enter = ");
		kputs(lastdial[0] ? lastdial : "back");
		if (readline("\r\n> ", in, sizeof in) < 0)
			return;
		if (!in[0]) {
			if (lastdial[0])
				dial(lastdial);
			return;
		}
		if ((upc(in[0]) == 'A' || upc(in[0]) == 'X') && (!in[1] || in[1] == ' ')) {
			if (readline("Entry number (1-20): ", cmd, 4) <= 0)
				continue;
			n = atoi16(cmd);
			if (n < 1 || n > 20) {
				msg("1 to 20");
				continue;
			}
			strcpy(cmd, "&Z");
			{
				char num[4];
				num[0] = (char)('0' + n / 10);
				num[1] = (char)('0' + n % 10);
				num[2] = 0;
				strcat(cmd, n < 10 ? num + 1 : num);
			}
			strcat(cmd, "=");
			if (upc(in[0]) == 'A') {
				if (readline("Host[:port]: ", host, 65) <= 0)
					continue;
				if (readline("Name: ", name, 31) < 0)
					continue;
				strcat(cmd, host);
				if (name[0]) {
					strcat(cmd, ",");
					strcat(cmd, name);
				}
			}
			r = atcmd(cmd);
			if (r != 1)
				msg("not accepted (host name, or modem.ini not writable)");
			continue;
		}
		dial(in);
		return;
	}
}

/* ---- XMODEM / YMODEM ------------------------------------------------------ */
static const u16 crctab[256] = {
    0x0000, 0x1021, 0x2042, 0x3063, 0x4084, 0x50a5, 0x60c6, 0x70e7, 0x8108, 0x9129, 0xa14a, 0xb16b, 0xc18c, 0xd1ad,
    0xe1ce, 0xf1ef, 0x1231, 0x0210, 0x3273, 0x2252, 0x52b5, 0x4294, 0x72f7, 0x62d6, 0x9339, 0x8318, 0xb37b, 0xa35a,
    0xd3bd, 0xc39c, 0xf3ff, 0xe3de, 0x2462, 0x3443, 0x0420, 0x1401, 0x64e6, 0x74c7, 0x44a4, 0x5485, 0xa56a, 0xb54b,
    0x8528, 0x9509, 0xe5ee, 0xf5cf, 0xc5ac, 0xd58d, 0x3653, 0x2672, 0x1611, 0x0630, 0x76d7, 0x66f6, 0x5695, 0x46b4,
    0xb75b, 0xa77a, 0x9719, 0x8738, 0xf7df, 0xe7fe, 0xd79d, 0xc7bc, 0x48c4, 0x58e5, 0x6886, 0x78a7, 0x0840, 0x1861,
    0x2802, 0x3823, 0xc9cc, 0xd9ed, 0xe98e, 0xf9af, 0x8948, 0x9969, 0xa90a, 0xb92b, 0x5af5, 0x4ad4, 0x7ab7, 0x6a96,
    0x1a71, 0x0a50, 0x3a33, 0x2a12, 0xdbfd, 0xcbdc, 0xfbbf, 0xeb9e, 0x9b79, 0x8b58, 0xbb3b, 0xab1a, 0x6ca6, 0x7c87,
    0x4ce4, 0x5cc5, 0x2c22, 0x3c03, 0x0c60, 0x1c41, 0xedae, 0xfd8f, 0xcdec, 0xddcd, 0xad2a, 0xbd0b, 0x8d68, 0x9d49,
    0x7e97, 0x6eb6, 0x5ed5, 0x4ef4, 0x3e13, 0x2e32, 0x1e51, 0x0e70, 0xff9f, 0xefbe, 0xdfdd, 0xcffc, 0xbf1b, 0xaf3a,
    0x9f59, 0x8f78, 0x9188, 0x81a9, 0xb1ca, 0xa1eb, 0xd10c, 0xc12d, 0xf14e, 0xe16f, 0x1080, 0x00a1, 0x30c2, 0x20e3,
    0x5004, 0x4025, 0x7046, 0x6067, 0x83b9, 0x9398, 0xa3fb, 0xb3da, 0xc33d, 0xd31c, 0xe37f, 0xf35e, 0x02b1, 0x1290,
    0x22f3, 0x32d2, 0x4235, 0x5214, 0x6277, 0x7256, 0xb5ea, 0xa5cb, 0x95a8, 0x8589, 0xf56e, 0xe54f, 0xd52c, 0xc50d,
    0x34e2, 0x24c3, 0x14a0, 0x0481, 0x7466, 0x6447, 0x5424, 0x4405, 0xa7db, 0xb7fa, 0x8799, 0x97b8, 0xe75f, 0xf77e,
    0xc71d, 0xd73c, 0x26d3, 0x36f2, 0x0691, 0x16b0, 0x6657, 0x7676, 0x4615, 0x5634, 0xd94c, 0xc96d, 0xf90e, 0xe92f,
    0x99c8, 0x89e9, 0xb98a, 0xa9ab, 0x5844, 0x4865, 0x7806, 0x6827, 0x18c0, 0x08e1, 0x3882, 0x28a3, 0xcb7d, 0xdb5c,
    0xeb3f, 0xfb1e, 0x8bf9, 0x9bd8, 0xabbb, 0xbb9a, 0x4a75, 0x5a54, 0x6a37, 0x7a16, 0x0af1, 0x1ad0, 0x2ab3, 0x3a92,
    0xfd2e, 0xed0f, 0xdd6c, 0xcd4d, 0xbdaa, 0xad8b, 0x9de8, 0x8dc9, 0x7c26, 0x6c07, 0x5c64, 0x4c45, 0x3ca2, 0x2c83,
    0x1ce0, 0x0cc1, 0xef1f, 0xff3e, 0xcf5d, 0xdf7c, 0xaf9b, 0xbfba, 0x8fd9, 0x9ff8, 0x6e17, 0x7e36, 0x4e55, 0x5e74,
    0x2e93, 0x3eb2, 0x0ed1, 0x1ef0};

static u16 crc16(const u8 *p, u16 n) {
	u16 crc = 0;
	while (n--)
		crc = (crc << 8) ^ crctab[(u8)(crc >> 8) ^ *p++];
	return crc;
}

static u8 xbuf[1024];
static FCB xf;
static u8 xblk;    /* block number of the last block received */
static u8 xcrc;    /* CRC (else checksum) */
static u32 xbytes; /* bytes moved in this file */
static u16 xerrs;

static void xcancel(void) {
	u8 i;
	for (i = 0; i < 8; ++i)
		mput(CAN);
	for (i = 0; i < 8; ++i)
		mput(8);
	purge(100);
}

static void xprogress(u32 bytes) {
	kputs("\r  ");
	kputu(bytes);
	kputs(" bytes");
	if (xerrs) {
		kputs(", ");
		kputu(xerrs);
		kputs(" retries");
	}
	kputs("   ");
}

/* Receives one block. >0: its length (data in xbuf, number in xblk);
 * 0: EOT; -1: timeout or bad block; -2: cancelled by the other side or ESC. */
static int rxblock(u16 firstwait) {
	int c, b1, b2;
	u16 len, i, ck;
	u8 sum;
	c = mwait(firstwait);
	if (c < 0)
		return escpressed() ? -2 : -1;
	if (c == EOT)
		return 0;
	if (c == CAN) {
		if (mwait(200) == CAN)
			return -2;
		return -1;
	}
	if (c != SOH && c != STX) {
		purge(30);
		return -1;
	}
	len = c == SOH ? 128 : 1024;
	b1 = mwait(200);
	b2 = mwait(200);
	if (b1 < 0 || b2 < 0)
		return -1;
	for (i = 0; i < len; ++i) {
		if (MSTAT & 1) {
			xbuf[i] = MDATA;
			continue;
		}
		c = mwait(200);
		if (c < 0)
			return -1;
		xbuf[i] = (u8)c;
	}
	if (xcrc) {
		int lo;
		c = mwait(200);
		lo = mwait(200);
		if (c < 0 || lo < 0)
			return -1;
		ck = ((u16)c << 8) | (u8)lo;
		if (crc16(xbuf, len) != ck)
			return -1;
	} else {
		c = mwait(200);
		if (c < 0)
			return -1;
		for (sum = 0, i = 0; i < len; ++i)
			sum += xbuf[i];
		if (sum != (u8)c)
			return -1;
	}
	if ((u8)b1 != (u8)~(u8)b2)
		return -1;
	xblk = (u8)b1;
	return (int)len;
}

/* Writes len bytes of xbuf, at most 'left' of them (YMODEM size); the last
 * partial record is padded with ^Z. 0 = disk full. */
static u8 xwrite(u16 len, u32 *left) {
	u16 i;
	if (*left < len) {
		memset(xbuf + (u16)*left, CPMEOF, len - (u16)*left);
		len = ((u16)*left + 127) & ~127u;
	}
	for (i = 0; i < len; i += 128)
		if (fwrite(&xf, xbuf + i))
			return 0;
	*left -= *left < len ? *left : len;
	return 1;
}

/* Receives the data of one file into xf (already created).
 * 1 = done, 0 = failed (cancel sent). */
static u8 rxdata(u32 size, u8 start) {
	u8 expect = 1, tries = 0;
	int r;
	u32 left = size;
	xbytes = 0;
	xerrs = 0;
	if (start)
		mput(start);
	for (;;) {
		r = rxblock(start == 'C' && !xbytes && expect == 1 ? 300 : 1000);
		if (r > 0) {
			if (xblk == expect) {
				if (!xwrite((u16)r, &left)) {
					xcancel();
					msg("disk full");
					return 0;
				}
				++expect;
				xbytes += (u16)r;
				tries = 0;
				if (escpressed()) {
					xcancel();
					msg("cancelled");
					return 0;
				}
				mput(ACK);
				xprogress(xbytes);
				continue;
			}
			if (xblk == (u8)(expect - 1)) { /* our ACK was lost: again */
				mput(ACK);
				continue;
			}
			xcancel();
			msg("blocks out of sequence");
			return 0;
		}
		if (r == 0) {
			mput(ACK);
			return 1;
		}
		if (r == -2) {
			xcancel();
			msg("cancelled");
			return 0;
		}
		if (++tries > 10) {
			xcancel();
			msg("too many errors");
			return 0;
		}
		++xerrs;
		if (start == 'C' && !xbytes && expect == 1) {
			if (tries == 4 && xcrc == 1 && size == 0xFFFFFFFFul) {
				xcrc = 0; /* no answer to 'C': checksum XMODEM */
				start = NAK;
			}
			mput(start);
		} else {
			purge(50);
			mput(NAK);
		}
	}
}

static void recvxmodem(const char *name) {
	if (!mkfcb(&xf, name) || haswild(&xf)) {
		msg("not a valid file name");
		return;
	}
	if (fopenr(&xf) && askkey("File exists. Overwrite? (Y/N) ") != 'Y')
		return;
	if (!fcreate(&xf)) {
		msg("cannot create the file");
		return;
	}
	kputs("Receiving ");
	kputs(name);
	kputs(" (XMODEM); ESC cancels\r\n");
	xcrc = 1;
	if (rxdata(0xFFFFFFFFul, 'C')) {
		fclose(&xf);
		kputs("\r\n[received ");
		kputu(xbytes);
		kputs(" bytes]\r\n");
	} else {
		fclose(&xf);
	}
}

/* Long name from YMODEM to an 8.3 FCB on the current drive. */
static void ymodemname(const char *in, char *out) {
	const char *p, *dot;
	u8 n = 0, i;
	for (p = in; *p; ++p)
		if (*p == '/' || *p == '\\' || *p == ':')
			in = p + 1;
	dot = strrchr(in, '.');
	for (p = in; *p && p != dot && n < 8; ++p) {
		u8 c = upc((u8)*p);
		if (c > ' ' && c < 127 && !strchr("<>,;:=[]|*?.", c))
			out[n++] = (char)c;
		else if (c != '.')
			out[n++] = '_';
	}
	if (!n)
		out[n++] = 'X';
	if (dot) {
		out[n++] = '.';
		for (i = 0, p = dot + 1; *p && i < 3; ++p, ++i) {
			u8 c = upc((u8)*p);
			out[n++] = (c > ' ' && c < 127 && !strchr("<>,;:=[]|*?.", c)) ? (char)c : '_';
		}
	}
	out[n] = 0;
}

static void recvymodem(void) {
	char name[16];
	u32 size;
	const char *p;
	int r;
	u8 tries, files = 0;
	kputs("Receiving with YMODEM batch; ESC cancels\r\n");
	xcrc = 1;
	for (;;) {
		for (tries = 0;; ++tries) { /* header block 0 */
			if (tries > 20) {
				xcancel();
				msg("no answer from the sender");
				return;
			}
			mput('C');
			r = rxblock(300);
			if (r == -2) {
				xcancel();
				msg("cancelled");
				return;
			}
			if (r > 0 && xblk == 0)
				break;
			if (r == 0)
				mput(ACK); /* a late EOT */
		}
		if (!xbuf[0]) { /* empty name: end of the batch */
			mput(ACK);
			kputs("\r\n[");
			kputu(files);
			kputs(" file(s) received]\r\n");
			return;
		}
		ymodemname((const char *)xbuf, name);
		p = (const char *)xbuf + strlen((const char *)xbuf) + 1;
		size = 0;
		if (*p >= '0' && *p <= '9')
			while (*p >= '0' && *p <= '9')
				size = size * 10 + (u8)(*p++ - '0');
		else
			size = 0xFFFFFFFFul;
		if (!mkfcb(&xf, name) || !fcreate(&xf)) {
			xcancel();
			msg("cannot create the file");
			return;
		}
		kputs("\r\n");
		kputs(name);
		if (size != 0xFFFFFFFFul) {
			kputs(", ");
			kputu(size);
			kputs(" bytes");
		}
		knl();
		mput(ACK);
		if (!rxdata(size, 'C')) {
			fclose(&xf);
			return;
		}
		fclose(&xf);
		++files;
	}
}

/* Sends one block (128 or 1024 bytes of xbuf) until ACK.
 * 1 = sent, 0 = failed (cancel sent or received). */
static u8 txblock(u8 num, u16 len) {
	u8 tries, sum = 0;
	u16 i, crc = 0;
	int c;
	if (xcrc)
		crc = crc16(xbuf, len);
	else
		for (i = 0; i < len; ++i)
			sum += xbuf[i];
	for (tries = 0; tries < 10; ++tries) {
		if (escpressed()) {
			xcancel();
			msg("cancelled");
			return 0;
		}
		mput(len == 1024 ? STX : SOH);
		mput(num);
		mput((u8)~num);
		for (i = 0; i < len; ++i)
			mput(xbuf[i]);
		if (xcrc) {
			mput((u8)(crc >> 8));
			mput((u8)crc);
		} else {
			mput(sum);
		}
		for (;;) {
			c = mwait(1000);
			if (c == ACK)
				return 1;
			if (c == CAN) {
				if (mwait(200) == CAN) {
					msg("cancelled by the receiver");
					return 0;
				}
				continue;
			}
			if (c < 0 || c == NAK || c == 'C')
				break;
			/* other bytes: noise, keep waiting */
		}
		++xerrs;
		xprogress(xbytes);
	}
	xcancel();
	msg("too many errors");
	return 0;
}

/* Waits for the receiver's start ('C' or NAK). 0 = gave up. */
static u8 waitstart(void) {
	u16 t0 = ticks();
	int c;
	u8 k;
	for (;;) {
		c = mwait(100);
		if (c == 'C') {
			xcrc = 1;
			return 1;
		}
		if (c == NAK) {
			xcrc = 0;
			return 1;
		}
		if (c == CAN && mwait(200) == CAN) {
			msg("cancelled by the receiver");
			return 0;
		}
		k = escpressed();
		if (k || (u16)(ticks() - t0) > 6000) {
			xcancel();
			msg(k ? "cancelled" : "the receiver did not start in 60 s");
			return 0;
		}
	}
}

/* Sends the open file xf. 1k: blocks of 1024 when possible. */
static u8 txdata(u8 use1k) {
	u8 num = 1, n, i;
	u16 len;
	int c;
	xbytes = 0;
	xerrs = 0;
	for (;;) {
		n = 0;
		for (i = 0; i < (use1k && xcrc ? 8 : 1); ++i) {
			if (fread(&xf, xbuf + 128 * i))
				break;
			++n;
		}
		if (!n)
			break;
		if (n == 8) {
			len = 1024;
			if (!txblock(num++, len))
				return 0;
			xbytes += len;
		} else {
			for (i = 0; i < n; ++i) { /* the tail in 128-byte blocks */
				if (i)
					memcpy(xbuf, xbuf + 128 * i, 128);
				if (!txblock(num++, 128))
					return 0;
				xbytes += 128;
			}
		}
		xprogress(xbytes);
	}
	for (i = 0; i < 10; ++i) {
		mput(EOT);
		c = mwait(1000);
		if (c == ACK)
			return 1;
	}
	msg("no answer to the end of file");
	return 0;
}

static void sendxmodem(const char *name, u8 use1k) {
	if (!mkfcb(&xf, name) || haswild(&xf) || !fopenr(&xf)) {
		msg("file not found");
		return;
	}
	kputs("Sending ");
	kputs(name);
	kputs(use1k ? " (XMODEM-1K)" : " (XMODEM)");
	kputs("; start the receiver. ESC cancels\r\n");
	if (waitstart() && txdata(use1k)) {
		kputs("\r\n[sent ");
		kputu(xbytes);
		kputs(" bytes]\r\n");
	}
	fclose(&xf);
}

/* YMODEM block 0: name and size, or empty to end the batch. */
static u8 txheader(const char *name, u32 size) {
	u8 n;
	char *p;
	memset(xbuf, 0, 128);
	if (name) {
		for (n = 0; name[n]; ++n)
			xbuf[n] = (name[n] >= 'A' && name[n] <= 'Z') ? name[n] + 32 : name[n];
		p = (char *)xbuf + n + 1;
		{ /* size in decimal */
			char b[11];
			u8 i = 10;
			b[10] = 0;
			do {
				b[--i] = '0' + (u8)(size % 10);
				size /= 10;
			} while (size);
			strcpy(p, b + i);
		}
	}
	xcrc = 1;
	return txblock(0, 128);
}

#define MAXBATCH 64
static char batch[MAXBATCH][13];

static void sendymodem(const char *spec) {
	FCB pat;
	u8 n = 0, i, drive;
	int r;
	char path[16];
	const char *s = spec;
	/* the files: one or more names, wildcards allowed */
	while (*(s = skipsp(s))) {
		char one[20];
		u8 k = 0;
		while (*s && *s != ' ' && k < 19)
			one[k++] = *s++;
		one[k] = 0;
		if (!mkfcb(&pat, one)) {
			msg("not a valid file name");
			return;
		}
		drive = pat.dr;
		setdma(dirbuf);
		r = bdos(17, (int)&pat) & 0xFF;
		while (r != 0xFF && n < MAXBATCH) {
			fcbname(dirbuf + 32 * r, batch[n]);
			if (drive) { /* keep the drive: B:NAME.EXT */
				memmove(batch[n] + 2, batch[n], 11);
				batch[n][0] = (char)('A' + drive - 1);
				batch[n][1] = ':';
				batch[n][12] = 0;
			}
			++n;
			r = bdos(18, 0) & 0xFF;
		}
	}
	if (!n) {
		msg("no file found");
		return;
	}
	kputs("Sending ");
	kputu(n);
	kputs(" file(s) with YMODEM batch; start the receiver. ESC cancels\r\n");
	for (i = 0; i < n; ++i) {
		strcpy(path, batch[i]);
		if (!mkfcb(&xf, path) || !fopenr(&xf)) {
			msg("file vanished");
			continue;
		}
		kputs(path);
		knl();
		if (!waitstart())
			goto out;
		{
			const char *bare = path[1] == ':' ? path + 2 : path;
			if (!txheader(bare, frecords(&xf) * 128))
				goto out;
		}
		xf.cr = 0; /* frecords moved nothing, but be sure */
		if (!waitstart() || !txdata(1))
			goto out;
		fclose(&xf);
		kputs("\r\n");
	}
	if (waitstart() && txheader(0, 0)) {
		kputs("[");
		kputu(n);
		kputs(" file(s) sent]\r\n");
	}
	return;
out:
	fclose(&xf);
}

static void transfer(u8 send) {
	char in[80];
	int p = askkey(send ? "Send with X=XMODEM, K=XMODEM-1K, Y=YMODEM batch: "
	                    : "Receive with X=XMODEM, K=XMODEM-1K, Y=YMODEM batch: ");
	u8 wascap = capon;
	if (p != 'X' && p != 'K' && p != 'Y')
		return;
	if (!online())
		msg("note: no connection");
	if (send || p != 'Y')
		if (readline(send && p == 'Y' ? "File(s), wildcards allowed: " : "File: ", in, sizeof in) <= 0)
			return;
	capon = 0; /* the protocol is not captured */
	if (send) {
		if (p == 'Y')
			sendymodem(in);
		else
			sendxmodem(skipsp(in), p == 'K');
	} else {
		if (p == 'Y')
			recvymodem();
		else
			recvxmodem(skipsp(in));
	}
	capon = wascap;
}

/* ---- text upload ----------------------------------------------------------- */
static void wait_cs(u16 cs) {
	u16 t0 = ticks();
	while ((u16)(ticks() - t0) < cs)
		drain(64);
}

static void sendtext(const char *name, u8 striplf, u16 linedelay) {
	u8 i, c;
	u32 n = 0;
	if (!mkfcb(&xf, name) || haswild(&xf) || !fopenr(&xf)) {
		msg("file not found");
		return;
	}
	kputs("[sending the text; ESC stops]\r\n");
	while (!fread(&xf, xbuf)) {
		for (i = 0; i < 128; ++i) {
			c = xbuf[i];
			if (c == CPMEOF)
				goto done;
			if (c == '\n' && striplf)
				continue;
			mput(c);
			++n;
			drain(32);
			if (c == '\r' && linedelay)
				wait_cs(linedelay);
			if (escpressed()) {
				msg("stopped");
				goto done;
			}
		}
	}
done:
	fclose(&xf);
	kputs("\r\n[");
	kputu(n);
	kputs(" bytes sent]\r\n");
}

static void textupload(void) {
	char in[80], d[8];
	int k, delay;
	if (readline("Text file to send: ", in, sizeof in) <= 0)
		return;
	k = askkey("Send line feeds too? (Y/N, N = only CR, for BBS editors) ");
	if (readline("Pause after each line, 1/100 s (Enter = 0): ", d, sizeof d) < 0)
		return;
	delay = d[0] ? atoi16(d) : 0;
	sendtext(skipsp(in), k != 'Y', delay < 0 ? 0 : (u16)delay);
}

/* ---- disk commands --------------------------------------------------------- */
static void dodir(const char *spec) {
	FCB pat;
	u8 n = 0;
	int r;
	char b[13];
	if (!mkfcb(&pat, *spec ? spec : "*.*")) {
		msg("not a valid file name");
		return;
	}
	setdma(dirbuf);
	r = bdos(17, (int)&pat) & 0xFF;
	while (r != 0xFF) {
		u8 l;
		fcbname(dirbuf + 32 * r, b);
		kputs(b);
		for (l = (u8)strlen(b); l < 14; ++l)
			kput(' ');
		if (++n % 5 == 0)
			knl();
		r = bdos(18, 0) & 0xFF;
	}
	if (n % 5)
		knl();
	if (!n)
		kputs("No file\r\n");
}

static void disk(void) {
	char in[60], *p;
	FCB a, b;
	int u;
	for (;;) {
		kputs("\r\nDisk: DIR [spec], ERA spec, REN new=old, A:...P:, USER n; Enter = back\r\n");
		{
			u8 cur = bdos(25, 0) & 0xFF, usr = bdos(32, 0xFF) & 0xFF;
			kput('A' + cur);
			kputu(usr);
		}
		if (readline("> ", in, sizeof in) <= 0)
			return;
		for (p = in; *p; ++p)
			*p = (char)upc((u8)*p);
		p = in;
		if (p[1] == ':' && !p[2]) {
			if (p[0] < 'A' || p[0] > 'P')
				continue;
			bdos(14, p[0] - 'A');
		} else if (!strncmp(p, "DIR", 3)) {
			dodir(skipsp(p + 3));
		} else if (!strncmp(p, "ERA ", 4)) {
			if (!mkfcb(&a, p + 4)) {
				msg("not a valid file name");
				continue;
			}
			if (haswild(&a) && askkey("Erase all matching files? (Y/N) ") != 'Y')
				continue;
			kputs((bdos(19, (int)&a) & 0xFF) == 0xFF ? "No file\r\n" : "Erased\r\n");
		} else if (!strncmp(p, "REN ", 4)) {
			char *eq = strchr(p, '=');
			if (!eq) {
				msg("REN new=old");
				continue;
			}
			*eq = 0;
			if (!mkfcb(&a, eq + 1) || !mkfcb(&b, p + 4) || haswild(&a) || haswild(&b)) {
				msg("not a valid file name");
				continue;
			}
			if (fopenr(&b)) {
				msg("the new name exists");
				continue;
			}
			memcpy((u8 *)&a + 16, (u8 *)&b, 12); /* new name in the second half */
			((u8 *)&a)[16] = a.dr;
			kputs((bdos(23, (int)&a) & 0xFF) == 0xFF ? "No file\r\n" : "Renamed\r\n");
		} else if (!strncmp(p, "USER ", 5)) {
			u = atoi16(skipsp(p + 5));
			if (u < 0 || u > 15)
				continue;
			bdos(32, u);
		} else {
			msg("DIR, ERA, REN, A:-P: or USER");
		}
	}
}

/* ---- scripts ---------------------------------------------------------------- */
#define SCRMAX 4096
static char scr[SCRMAX + 1];

/* Quoted string with ^X, \r \n \\ \" into out. Returns after it. */
static const char *qstring(const char *p, char *out, u8 max) {
	u8 n = 0;
	p = skipsp(p);
	if (*p != '"') { /* bare word */
		while (*p && *p != ' ' && n + 1 < max)
			out[n++] = *p++;
		out[n] = 0;
		return p;
	}
	++p;
	while (*p && *p != '"' && n + 1 < max) {
		char c = *p++;
		if (c == '^' && *p) {
			c = (char)(upc((u8)*p++) & 0x1F);
		} else if (c == '\\' && *p) {
			c = *p++;
			if (c == 'r')
				c = '\r';
			else if (c == 'n')
				c = '\n';
		}
		out[n++] = c;
	}
	out[n] = 0;
	if (*p == '"')
		++p;
	return p;
}

/* Line number of ":label", or 0. */
static const char *findlabel(const char *name) {
	const char *p = scr;
	u8 n = (u8)strlen(name);
	while (*p) {
		const char *s = skipsp(p);
		if (*s == ':' && !strncmp(s + 1, name, n) && (s[n + 1] <= ' '))
			return p;
		p = strchr(p, '\n');
		if (!p)
			break;
		++p;
	}
	return 0;
}

/* Waits for text from the modem, showing everything. 1 = seen. */
static u8 waitfor(const char *text, u16 secs) {
	u8 n = (u8)strlen(text), got = 0;
	char win[64];
	u16 t0 = ticks(), left = secs, sec0 = t0;
	int c;
	if (n > sizeof win)
		n = sizeof win;
	for (;;) {
		c = mget();
		if (c >= 0) {
			showbyte((u8)c);
			if (got == n) {
				memmove(win, win + 1, n - 1);
				--got;
			}
			win[got++] = (char)c;
			if (got == n && !memcmp(win, text, n))
				return 1;
			continue;
		}
		if (escpressed())
			return 0;
		if ((u16)(ticks() - sec0) >= 100) {
			sec0 += 100;
			if (!left--)
				return 0;
		}
	}
}

static u8 scriptaborted;

/* DIAL in a script: waits for the result. 1 = CONNECT. */
static u8 scriptdial(const char *what) {
	if (!needcmdmode())
		return 0;
	dial(what);
	{
		char line[40];
		u8 n = 0;
		u16 t0 = ticks();
		int c;
		for (;;) {
			c = mget();
			if (c < 0) {
				if (escpressed() || (u16)(ticks() - t0) > 6000)
					return 0;
				continue;
			}
			showbyte((u8)c);
			if (c != '\r' && c != '\n') {
				if (n + 1 < sizeof line)
					line[n++] = (char)c;
				continue;
			}
			line[n] = 0;
			n = 0;
			if (!strncmp(line, "CONNECT", 7) || !strcmp(line, "1"))
				return 1;
			if (!strcmp(line, "NO CARRIER") || !strcmp(line, "BUSY") || !strcmp(line, "NO ANSWER") ||
			    !strcmp(line, "NO DIALTONE") || !strcmp(line, "ERROR") || (line[0] >= '3' && line[0] <= '8' && !line[1]))
				return 0;
		}
	}
}

static void runscript(const char *name) {
	FCB f;
	u16 len = 0;
	const char *p, *next;
	char word[12], arg[80], lbl[20];
	u8 i;
	if (!mkfcb(&f, name) || haswild(&f)) {
		msg("not a valid file name");
		return;
	}
	if (!memcmp(f.ft, "   ", 3))
		memcpy(f.ft, "SCR", 3);
	if (!fopenr(&f)) {
		msg("script not found");
		return;
	}
	while (len + 128 <= SCRMAX && !fread(&f, scr + len))
		len += 128;
	fclose(&f);
	scr[len] = 0;
	{ /* cut at ^Z */
		char *z = memchr(scr, CPMEOF, len);
		if (z)
			*z = 0;
	}
	for (p = scr; *p; ++p)
		if (*p == '\r')
			*(char *)p = ' ';
	msg("script running; ESC stops it");
	scriptaborted = 0;
	for (p = scr; p && *p;) {
		next = strchr(p, '\n');
		if (next)
			*(char *)next++ = 0;
		p = skipsp(p);
		if (!*p || *p == ';' || *p == ':') {
			p = next;
			continue;
		}
		for (i = 0; i + 1 < sizeof word && *p > ' '; ++p)
			word[i++] = (char)upc((u8)*p);
		word[i] = 0;
		p = skipsp(p);
		if (escpressed()) {
			msg("script stopped");
			return;
		}
		if (!strcmp(word, "SEND")) {
			qstring(p, arg, sizeof arg);
			mputs(arg);
		} else if (!strcmp(word, "ECHO")) {
			qstring(p, arg, sizeof arg);
			kputs(arg);
			knl();
		} else if (!strcmp(word, "WAIT") || !strcmp(word, "DIAL")) {
			u8 ok;
			int secs;
			p = qstring(p, arg, sizeof arg);
			p = skipsp(p);
			secs = word[0] == 'W' ? 30 : 0;
			if (*p >= '0' && *p <= '9' && word[0] == 'W') {
				secs = atoi16(p);
				while (*p >= '0' && *p <= '9')
					++p;
			}
			qstring(p, lbl, sizeof lbl);
			ok = word[0] == 'W' ? waitfor(arg, (u16)secs) : scriptdial(arg);
			if (!ok) {
				const char *at = lbl[0] ? findlabel(lbl) : 0;
				if (!at) {
					msg(word[0] == 'W' ? "script: text not seen in time, script ended" : "script: no connection, script ended");
					return;
				}
				next = at;
			}
		} else if (!strcmp(word, "PAUSE")) {
			int s = atoi16(p);
			while (s-- > 0)
				wait_cs(100);
		} else if (!strcmp(word, "GOTO")) {
			qstring(p, lbl, sizeof lbl);
			next = findlabel(lbl);
			if (!next) {
				msg("script: label not found");
				return;
			}
		} else if (!strcmp(word, "HANGUP")) {
			hangup();
		} else if (!strcmp(word, "CAPTURE")) {
			qstring(p, arg, sizeof arg);
			if (!strcmp(arg, "OFF") || !strcmp(arg, "off"))
				capclose();
			else if (!capon)
				capopen(arg);
		} else if (!strcmp(word, "DOWNLOAD") || !strcmp(word, "UPLOAD")) {
			u8 proto = upc((u8)*p);
			p = skipsp(p + 1);
			qstring(p, arg, sizeof arg);
			if (word[0] == 'D') {
				if (proto == 'Y')
					recvymodem();
				else
					recvxmodem(arg);
			} else {
				if (proto == 'Y')
					sendymodem(arg);
				else
					sendxmodem(arg, proto == 'K');
			}
		} else if (!strcmp(word, "EXIT")) {
			break;
		} else {
			kputs("\r\n[script: unknown command ");
			kputs(word);
			kputs("]\r\n");
			return;
		}
		p = next;
	}
	msg("script done");
}

/* ---- menu --------------------------------------------------------------------- */
static void help(void) {
	kputs("\r\nWTERM " VERSION " - after ^\\ press:\r\n"
	      " D  dial, phonebook           H  hang up\r\n"
	      " R  receive file (X, K, Y)    S  send file (X, K, Y)\r\n"
	      " C  capture to file on/off    T  send a text file\r\n"
	      " E  local echo on/off         L  line feed after CR on/off\r\n"
	      " X  run a script              F  disk: DIR, ERA, REN, A:, USER\r\n"
	      " I  status                    Z  clear the screen\r\n"
	      " Q  quit                      ^\\ sends ^\\ itself\r\n"
	      "Not on line, what you type goes to the modem: AT commands (ATDhost:port).\r\n");
}

static void status(void) {
	kputs("\r\nWTERM " VERSION ": ");
	kputs(online() ? (datamode() ? "on line" : "on line, modem in command mode") : "no connection");
	kputs("\r\nLocal echo ");
	kputs(lecho ? "on" : "off");
	kputs(", line feed after CR ");
	kputs(sendlf ? "on" : "off");
	kputs("\r\nCapture: ");
	if (capon) {
		char b[13];
		fcbname((u8 *)&capf, b);
		kputs(b);
		kputs(", ");
		kputu(capbytes);
		kputs(" bytes");
	} else {
		kputs("off");
	}
	knl();
	if (!datamode() && atcmd("I1") == 1)
		kputs(reply);
}

static u8 quitask(void) {
	if (online()) {
		int k = askkey("The line is up. Hang up? (Y/N, ESC = stay) ");
		if (k == ESC || k == 3)
			return 0;
		if (k == 'Y')
			hangup();
	}
	capclose();
	return 1;
}

/* 1 = quit the program */
static u8 menu(void) {
	char in[80];
	int k = askkey("\r\nWTERM (? help): ");
	switch (k) {
	case '?': help(); break;
	case 'D': phonebook(); break;
	case 'H':
		hangup();
		msg("hung up");
		break;
	case 'R': transfer(0); break;
	case 'S': transfer(1); break;
	case 'C':
		if (capon)
			capclose();
		else if (readline("Capture file: ", in, sizeof in) > 0)
			capopen(in);
		break;
	case 'T': textupload(); break;
	case 'E':
		lecho = !lecho;
		msg(lecho ? "local echo on" : "local echo off");
		break;
	case 'L':
		sendlf = !sendlf;
		msg(sendlf ? "line feed after CR on" : "line feed after CR off");
		break;
	case 'X':
		if (readline("Script file (.SCR): ", in, sizeof in) > 0)
			runscript(in);
		break;
	case 'F': disk(); break;
	case 'I': status(); break;
	case 'Z': kputs("\x1b[H\x1b[2J"); break;
	case 'Q': return quitask();
	case MENUKEY: mput(MENUKEY); break;
	default: break;
	}
	return 0;
}

/* ---- main ---------------------------------------------------------------------- */
int main(int argc, char **argv) {
	int c, k;
	u16 n;
	kputs("WTERM " VERSION " - terminal for the RunCPM WiFi modem. ^\\ ? = help\r\n");
	if (!(MLINES & 0x80)) {
		kputs("No WiFi modem on ports 10h-13h (firmware with WIFI_MODEM needed).\r\n");
		return 1;
	}
	/* RunCPM clears bit 7 of console output (BDOS 230, default 7Fh): the
	 * BBS's 8-bit characters (CP437 frames, accents) would lose it */
	bdos(230, 0xFF);
	tlast = MTICK;
	MLINES = 1; /* DTR on */
	if (argc > 1) {
		const char *a = argv[1];
		u8 l = (u8)strlen(a);
		if (l > 4 && !strcmp(a + l - 4, ".SCR"))
			runscript(a);
		else
			dial(a);
	} else if (!online()) {
		kputs("Type AT commands, or ^\\ D for the phonebook.\r\n");
	} else {
		kputs("[on line]\r\n");
	}
	for (;;) {
		for (n = 0; n < 512 && (c = mget()) >= 0; ++n)
			showbyte((u8)c);
		k = kget();
		if (k < 0)
			continue;
		if (k == MENUKEY) {
			if (menu())
				break;
			continue;
		}
		mput((u8)k);
		if (k == '\r' && sendlf)
			mput('\n');
		if (lecho && datamode()) {
			kput((u8)k);
			if (k == '\r')
				kput('\n');
		}
	}
	kputs("\r\n");
	bdos(230, 0x7F); /* RunCPM's default again */
	return 0;
}
