// Sound on the posix build of RunCPM (make posix SOUND=1 build): the same
// Z80 ports as on the ESP32-C3 (sound_core.h), for tests on a PC. No sound:
// everything is written, when it happens, to the file named by the
// environment variable RUNCPM_SOUND_LOG, one line each:
//   "<Hz> <1/100 s>"            a note queued on voice 0 (the beeper)
//   "v<voice> <Hz> <1/100 s> <volume>"  a note queued on voice 1-3
//   "volume <n>" / "v<voice> volume <n>"  a volume set (voice 0 / 1-3)
//   "psg <register> <value>"    a PSG register written (A1h)
//   "stop"                      a stop (17h)
// and the queues are emptied at once.
// Not part of the Arduino build (the IDE compiles every .cpp of the sketch).
#ifndef ARDUINO
#include <stdio.h>
#include <stdlib.h>

#include "sound_core.h"

static snd::Sound sound;

static void logLine(const char *text) {
	const char *path = getenv("RUNCPM_SOUND_LOG");
	if (!path)
		return;
	FILE *f = fopen(path, "a");
	if (!f)
		return;
	fputs(text, f);
	fputc('\n', f);
	fclose(f);
}

static void queued(int voice, const snd::Note &n) {
	char b[48];
	if (voice)
		snprintf(b, sizeof b, "v%d %u %u %u", voice, (unsigned)n.hz, (unsigned)n.cs, (unsigned)n.vol);
	else
		snprintf(b, sizeof b, "%u %u", (unsigned)n.hz, (unsigned)n.cs);
	logLine(b);
}

static void volumeSet(int voice, uint8_t v) {
	char b[32];
	if (voice)
		snprintf(b, sizeof b, "v%d volume %u", voice, (unsigned)v);
	else
		snprintf(b, sizeof b, "volume %u", (unsigned)v);
	logLine(b);
}

static void psgWritten(unsigned reg, uint8_t v) {
	char b[32];
	snprintf(b, sizeof b, "psg %u %u", reg, (unsigned)v);
	logLine(b);
}

static void begin(void) {
	static bool done = false;
	if (done)
		return;
	done = true;
	sound.begin(22222);
	sound.queued = queued;
	sound.volumeSet = volumeSet;
	sound.psgWritten = psgWritten;
}

extern "C" int soundOut(unsigned port, unsigned value) {
	begin();
	if ((port & 0xFF) == SOUND_PORT_BASE + 3)
		logLine("stop");
	int r = sound.out(port, value) ? 1 : 0;
	sound.drain(); // nobody plays: every note done at once
	return r;
}

extern "C" int soundIn(unsigned port, unsigned *value) {
	begin();
	return sound.in(port, value) ? 1 : 0;
}
#endif
