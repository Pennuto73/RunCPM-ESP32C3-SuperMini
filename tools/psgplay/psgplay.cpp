// psgplay - plays .PSG files (YM2149 / AY-3-8910 register logs) on a Linux
// PC with the same YM2149 emulation as the RunCPM ESP32-C3 firmware
// (RunCPM/sound_core.h): what you hear is what the board computes.
//
// Build:   g++ -O2 -o psgplay tools/psgplay/psgplay.cpp
// Use:     ./psgplay SONG.PSG              plays it with aplay (ALSA)
//          ./psgplay -o SONG.WAV SONG.PSG  writes a WAV file instead
//          ./psgplay -r 22050 ...          another sample rate (default 44100)
//          ./psgplay SONG.PSG | ...        with -o - : WAV on standard output
// Ctrl-C stops. The .PSG format is the one PSGPLAY.COM reads (see there):
// header "PSG" 1Ah, version, frame rate (version 10 on, else 50 Hz); then
// register/value pairs, FFh = end of frame, FEh n = n*4 frames, FDh = end.

#define SOUND_DC_GUARD_MS 0 // a PC sound card has its own capacitor: no guard
#include "../../RunCPM/sound_core.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <vector>

static volatile sig_atomic_t stopNow = 0;
static void onSignal(int) { stopNow = 1; }

static void put16(FILE *f, unsigned v) {
	fputc((int)(v & 0xFF), f);
	fputc((int)((v >> 8) & 0xFF), f);
}
static void put32(FILE *f, unsigned long v) {
	put16(f, (unsigned)(v & 0xFFFF));
	put16(f, (unsigned)(v >> 16));
}

// WAV header for mono 16-bit; size 0xFFFFFFFF-ish when streaming
static void wavHeader(FILE *f, unsigned rate, unsigned long dataBytes) {
	fwrite("RIFF", 1, 4, f);
	put32(f, dataBytes + 36);
	fwrite("WAVEfmt ", 1, 8, f);
	put32(f, 16);
	put16(f, 1); // PCM
	put16(f, 1); // mono
	put32(f, rate);
	put32(f, rate * 2UL);
	put16(f, 2);
	put16(f, 16);
	fwrite("data", 1, 4, f);
	put32(f, dataBytes);
}

static int usage(void) {
	fprintf(stderr, "usage: psgplay [-o FILE.WAV | -o -] [-r RATE] FILE.PSG\n"
	                "  without -o the sound goes to aplay (ALSA)\n");
	return 2;
}

int main(int argc, char **argv) {
	const char *out = NULL, *in = NULL;
	unsigned rate = 44100;
	for (int i = 1; i < argc; ++i) {
		if (!strcmp(argv[i], "-o") && i + 1 < argc)
			out = argv[++i];
		else if (!strcmp(argv[i], "-r") && i + 1 < argc)
			rate = (unsigned)atoi(argv[++i]);
		else if (argv[i][0] == '-' && argv[i][1])
			return usage();
		else
			in = argv[i];
	}
	if (!in || rate < 8000 || rate > 192000)
		return usage();

	FILE *f = fopen(in, "rb");
	if (!f) {
		perror(in);
		return 1;
	}
	std::vector<unsigned char> d;
	int c;
	while ((c = fgetc(f)) != EOF)
		d.push_back((unsigned char)c);
	fclose(f);
	if (d.size() < 16 || memcmp(d.data(), "PSG\x1a", 4)) {
		fprintf(stderr, "%s: not a PSG file (no \"PSG\" header)\n", in);
		return 1;
	}
	unsigned fps = (d[4] >= 10 && d[5] >= 10 && d[5] <= 100) ? d[5] : 50;

	FILE *o;
	bool pipeOut = false;
	if (!out) {
		char cmd[96];
		snprintf(cmd, sizeof cmd, "aplay -q -f S16_LE -c 1 -r %u -", rate);
		o = popen(cmd, "w");
		pipeOut = true;
		if (!o) {
			fprintf(stderr, "cannot start aplay (package alsa-utils); use -o FILE.WAV\n");
			return 1;
		}
	} else if (!strcmp(out, "-")) {
		o = stdout;
	} else {
		o = fopen(out, "wb");
		if (!o) {
			perror(out);
			return 1;
		}
	}
	signal(SIGINT, onSignal);
	signal(SIGPIPE, SIG_IGN);
	bool wav = out != NULL;
	bool seekable = wav && strcmp(out, "-");
	if (wav)
		wavHeader(o, rate, seekable ? 0 : 0x7FFFFFF0UL);

	static snd::Sound s; // large (note queues): not on the stack
	s.begin(rate);
	fprintf(stderr, "%s: %u Hz frames, %u samples/s, Ctrl-C stops\n", in, fps, rate);

	unsigned long frames = 0, samples = 0, acc = 0;
	double hp = 0, prevX = 0; // high-pass ~10 Hz: the unipolar 0-1023 output centred
	const double a = 1.0 / (1.0 + 2 * 3.14159265 * 10.0 / rate);
	auto frame = [&](void) { // one frame of samples
		acc += rate;
		unsigned long n = acc / fps;
		acc %= fps;
		short buf[4096];
		while (n && !stopNow) {
			unsigned long k = n < 4096 ? n : 4096;
			for (unsigned long i = 0; i < k; ++i) {
				double x = s.sample();
				hp = a * (hp + x - prevX);
				prevX = x;
				double v = hp * 30.0; // 1023 peak to peak -> about +-15000
				buf[i] = (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
			}
			if (fwrite(buf, 2, k, o) != k)
				stopNow = 1; // aplay gone
			samples += k;
			n -= k;
		}
		++frames;
	};

	size_t p = 16;
	frame(); // frame 0 starts with the first data
	while (p < d.size() && !stopNow) {
		unsigned b = d[p++];
		if (b == 0xFF) {
			frame();
		} else if (b == 0xFE) {
			if (p >= d.size())
				break;
			unsigned n = d[p++] * 4u;
			while (n-- && !stopNow)
				frame();
		} else if (b == 0xFD) {
			break;
		} else if (b < 16) {
			if (p >= d.size())
				break;
			s.out(PSG_PORT_BASE, b);
			s.out(PSG_PORT_BASE + 1, d[p++]);
		} // other bytes skipped, as PSGPLAY.COM does
	}
	if (seekable) { // the real sizes into the header
		fseek(o, 0, SEEK_SET);
		wavHeader(o, rate, samples * 2UL);
	}
	if (pipeOut) {
		int st = pclose(o);
		if (WIFEXITED(st) && WEXITSTATUS(st) == 127) {
			fprintf(stderr, "aplay not found (package alsa-utils): install it, or use -o FILE.WAV\n");
			return 1;
		}
	} else if (o != stdout)
		fclose(o);
	unsigned long sec = frames / fps;
	fprintf(stderr, "%s %lu:%02lu\n", stopNow ? "stopped at" : "end,", sec / 60, sec % 60);
	return 0;
}
