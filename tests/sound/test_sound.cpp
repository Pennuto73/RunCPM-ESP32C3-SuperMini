// Host unit test for RunCPM/sound_core.h: ports, note queues of the four
// voices, the YM2149 emulation (tone, noise, mixer, envelope) and the mix.
// Build and run:  make -C tests/sound
#include "../../RunCPM/sound_core.h"

#include <cstdio>
#include <string>
#include <vector>

static int failures = 0, checks = 0;
static void check(bool ok, const char *what, int line) {
	++checks;
	if (!ok) {
		++failures;
		printf("FAIL line %d: %s\n", line, what);
	}
}
#define CHECK(c) check((c), #c, __LINE__)

static const uint32_t RATE = 22222;
static int kicks = 0, lastVoice = -1, lastVolVoice = -1, lastVol = -1;
static snd::Note lastNote;
static unsigned psgReg = 99, psgVal = 99;

static unsigned inp(snd::Sound &s, unsigned port) {
	unsigned v = 0xEE;
	s.in(port, &v);
	return v;
}
static void note(snd::Sound &s, unsigned hz, unsigned cs) {
	s.out(0x14, hz & 255);
	s.out(0x15, hz >> 8);
	s.out(0x16, cs);
}
// rising edges of the output (0 -> not 0) in n samples
static int edges(snd::Sound &s, uint32_t n, uint32_t *high = nullptr) {
	int e = 0;
	bool was = false;
	uint32_t h = 0;
	for (uint32_t i = 0; i < n; ++i) {
		bool on = s.sample() > 0;
		if (on && !was)
			++e;
		h += on;
		was = on;
	}
	if (high)
		*high = h;
	return e;
}
static std::vector<int> envSeq(uint8_t shape, int steps) {
	snd::Psg p;
	p.begin(RATE);
	p.write(13, shape);
	p.envStart();
	std::vector<int> v;
	v.push_back(p.elev);
	for (int i = 0; i < steps; ++i) {
		p.envStep();
		v.push_back(p.elev);
	}
	return v;
}
static std::vector<int> ramp(int from, int to) {
	std::vector<int> v;
	for (int i = from; from <= to ? i <= to : i >= to; i += from <= to ? 1 : -1)
		v.push_back(i);
	return v;
}
static std::vector<int> cat(std::vector<int> a, const std::vector<int> &b) {
	a.insert(a.end(), b.begin(), b.end());
	return a;
}

int main() {
	snd::Sound s;
	s.begin(RATE);
	s.kick = [] { ++kicks; };
	s.queued = [](int v, const snd::Note &n) {
		lastVoice = v;
		lastNote = n;
	};
	s.volumeSet = [](int v, uint8_t vol) {
		lastVolVoice = v;
		lastVol = vol;
	};
	s.psgWritten = [](unsigned r, uint8_t v) {
		psgReg = r;
		psgVal = v;
	};

	// Ports: 14h-19h and A0h-A2h are ours, the neighbours are not
	unsigned v;
	CHECK(!s.out(0x13, 1) && !s.out(0x1A, 1) && !s.out(0x9F, 1) && !s.out(0xA3, 1) && !s.in(0x1A, &v));

	// Voice 0, the beeper, as before: A 440 Hz for 0.5 s
	CHECK(inp(s, 0x19) == 0 && inp(s, 0x16) == 63 && inp(s, 0x17) == 0 && inp(s, 0x18) == 255);
	note(s, 440, 50);
	CHECK(lastVoice == 0 && lastNote.hz == 440 && lastNote.cs == 50 && lastNote.vol == 255 && kicks >= 1);
	CHECK(inp(s, 0x16) == 62 && inp(s, 0x17) == 1 && inp(s, 0x14) == 184 && inp(s, 0x15) == 1);
	s.drain();
	CHECK(inp(s, 0x16) == 63 && inp(s, 0x17) == 0);
	// over 20000 Hz: 20000; under 20: a pause; duration 0: nothing
	note(s, 30000, 1);
	CHECK(lastNote.hz == 20000);
	note(s, 19, 7);
	CHECK(lastNote.hz == 0 && lastNote.cs == 7);
	lastVoice = -1;
	s.out(0x16, 0);
	CHECK(lastVoice == -1);
	s.drain();

	// Volume of the selected voice; voices 1-3: 0-15, 16 = envelope
	s.out(0x18, 128);
	CHECK(lastVolVoice == 0 && lastVol == 128 && inp(s, 0x18) == 128);
	s.out(0x19, 2);
	CHECK(inp(s, 0x19) == 2 && inp(s, 0x18) == 15);
	s.out(0x18, 40);
	CHECK(inp(s, 0x18) == 16 && lastVolVoice == 2);
	s.out(0x19, 9); // no such voice: ignored
	CHECK(inp(s, 0x19) == 2);
	note(s, 262, 20);
	CHECK(lastVoice == 2 && lastNote.vol == 16 && inp(s, 0x16) == 62);
	s.out(0x19, 1);
	CHECK(inp(s, 0x16) == 63); // each voice its own queue
	s.drain();

	// Full queue: 63 notes, the 64th is lost
	for (int i = 0; i < 70; ++i)
		note(s, 1000, (unsigned)(i + 1));
	CHECK(inp(s, 0x16) == 0);
	s.drain();
	s.out(0x19, 0);
	s.out(0x18, 255);

	// PSG registers: A0h selects, A1h writes (masked), A2h reads
	s.out(0xA0, 1);
	s.out(0xA1, 0xFF);
	CHECK(inp(s, 0xA2) == 0x0F && psgReg == 1 && psgVal == 0xFF && inp(s, 0xA0) == 1);
	s.out(0xA0, 7);
	CHECK(inp(s, 0xA2) == 0xFF); // after a reset everything is off
	s.out(0xA0, 13);
	s.out(0xA1, 9);
	CHECK(s.psg.erestart);

	// --- the samples ---------------------------------------------------------
	snd::Sound m;
	m.begin(RATE);
	CHECK(m.idle() && m.sample() == 0);
	// beeper 1000 Hz for 0.1 s at full volume: ~100 periods, then silence
	note(m, 1000, 10);
	CHECK(!m.idle());
	uint32_t high = 0;
	int e = edges(m, RATE / 10, &high);
	CHECK(e >= 99 && e <= 101 && high > RATE / 20 - 50 && high < RATE / 20 + 50);
	CHECK(m.sample() == 0 && !m.busy() && m.idle());
	// volume 128: (128/255)^2 of full
	m.out(0x18, 128);
	note(m, 500, 2);
	uint32_t peak = 0;
	for (int i = 0; i < 400; ++i) {
		uint32_t x = m.sample();
		if (x > peak)
			peak = x;
	}
	CHECK(peak >= 255 && peak <= 260);
	m.out(0x18, 255);
	for (int i = 0; i < 1000; ++i)
		m.sample();

	// PSG tone A 440 Hz (period 254: 440.4 Hz), level 15, from the registers
	const uint8_t regs[][2] = {{0, 254}, {1, 0}, {7, 0xFE}, {8, 15}};
	for (auto &rv : regs) {
		m.out(0xA0, rv[0]);
		m.out(0xA1, rv[1]);
	}
	e = edges(m, RATE, &high);
	CHECK(e >= 438 && e <= 442);
	CHECK(m.sample() <= SOUND_FULL / 2 && !m.idle()); // one channel: half the beeper's full scale
	// level 15 is the top of the 32 YM levels; level 0 = silent
	CHECK(m.psg.amp[31] == SOUND_FULL && m.psg.amp[0] == 0 && m.psg.amp[1] > 0 && m.psg.amp[30] < SOUND_FULL);
	bool mono = true;
	for (int i = 1; i < 32; ++i)
		mono = mono && m.psg.amp[i] > m.psg.amp[i - 1];
	CHECK(mono);
	// tone and noise both off: the channel gives its level all the time
	m.out(0xA0, 7);
	m.out(0xA1, 0xFF);
	uint32_t a = m.sample(), b = m.sample();
	CHECK(a == b && a == (uint32_t)m.psg.amp[31] / 2);
	// noise only on A: many changes, not a steady tone
	m.out(0xA0, 6);
	m.out(0xA1, 1);
	m.out(0xA0, 7);
	m.out(0xA1, 0xF7);
	e = edges(m, RATE / 10, &high);
	CHECK(e > 300 && high > RATE / 40 && high < RATE / 10 - RATE / 40);
	m.out(0xA0, 8);
	m.out(0xA1, 0);
	CHECK(m.sample() == 0 && m.idle());

	// Envelope shapes (32 steps of the YM2149)
	CHECK(envSeq(0, 33) == cat(ramp(31, 0), {0, 0}));                  // down, then 0
	CHECK(envSeq(4, 33) == cat(ramp(0, 31), {0, 0}));                  // up, then 0
	CHECK(envSeq(8, 63) == cat(ramp(31, 0), ramp(31, 0)));             // saw down, repeated
	CHECK(envSeq(10, 95) == cat(cat(ramp(31, 0), ramp(0, 31)), ramp(31, 0))); // triangle, down first
	CHECK(envSeq(11, 33) == cat(ramp(31, 0), {31, 31}));               // down, then top
	CHECK(envSeq(12, 63) == cat(ramp(0, 31), ramp(0, 31)));            // saw up, repeated
	CHECK(envSeq(13, 33) == cat(ramp(0, 31), {31, 31}));               // up, then top
	CHECK(envSeq(14, 95) == cat(cat(ramp(0, 31), ramp(31, 0)), ramp(0, 31))); // triangle, up first
	CHECK(envSeq(15, 33) == cat(ramp(0, 31), {0, 0}));                 // up, then 0
	// the envelope's speed: R11/R12 = 1 -> one level every tick of clock/8
	snd::Sound en;
	en.begin(RATE);
	en.out(0xA0, 11);
	en.out(0xA1, 100);
	en.out(0xA0, 13);
	en.out(0xA1, 8); // \\\\ repeating, one cycle = 32 * 100 ticks = 1/69.9 s
	en.out(0xA0, 7);
	en.out(0xA1, 0xFF);
	en.out(0xA0, 8);
	en.out(0xA1, 0x10);
	int wraps = 0;
	uint32_t prev = en.sample();
	for (uint32_t i = 0; i < RATE; ++i) {
		uint32_t x = en.sample();
		if (x > prev + 200)
			++wraps; // back to the top
		prev = x;
	}
	CHECK(wraps >= 68 && wraps <= 71);

	// Notes on the PSG voices: the queue sets period, mixer and volume
	snd::Sound q;
	q.begin(RATE);
	q.out(0x19, 2);
	note(q, 440, 10);
	q.sample();
	CHECK(q.psg.r[2] == 254 && q.psg.r[3] == 0 && q.psg.r[9] == 15 && !(q.psg.r[7] & 2) && (q.psg.r[7] & 1));
	for (uint32_t i = 0; i < RATE / 10; ++i)
		q.sample();
	CHECK(q.psg.r[9] == 0 && !q.busy()); // the queue ran out: silent
	// envelope notes restart it
	q.out(0xA0, 13);
	q.out(0xA1, 0); // down, then 0
	q.out(0x18, 16);
	note(q, 440, 5);
	q.sample();
	CHECK(q.psg.r[9] == 0x10 && q.psg.elev == 31);
	// three voices stay together: same total length, same end
	snd::Sound t;
	t.begin(RATE);
	t.out(0x19, 1);
	note(t, 262, 50);
	note(t, 330, 50);
	t.out(0x19, 2);
	note(t, 392, 100);
	t.out(0x19, 3);
	for (int i = 0; i < 4; ++i)
		note(t, 131, 25);
	uint32_t n1 = 0, n2 = 0, n3 = 0, n = 0;
	while (t.busy() && n < RATE * 3) {
		t.sample();
		++n;
		if (t.voiceBusy(1))
			n1 = n;
		if (t.voiceBusy(2))
			n2 = n;
		if (t.voiceBusy(3))
			n3 = n;
	}
	CHECK(n1 == n2 && n2 == n3 && n1 >= RATE - 1 && n1 <= RATE + 1);

	// hold (19h = 80h): voices queued at different times start together on 81h
	snd::Sound h;
	h.begin(RATE);
	h.out(0x19, 0x80);
	CHECK(inp(h, 0x19) == 0x80);
	h.out(0x19, 1);
	CHECK(inp(h, 0x19) == 0x81);
	note(h, 262, 50);
	for (int i = 0; i < 500; ++i)
		h.sample(); // held: nothing starts
	CHECK(h.psg.r[8] == 0 && h.freeSlots(1) == 62);
	h.out(0x19, 2);
	note(h, 392, 50);
	kicks = 0;
	h.out(0x19, 0x81);
	CHECK(inp(h, 0x19) == 2);
	uint32_t e1 = 0, e2 = 0, k = 0;
	while (h.busy() && k < RATE * 2) {
		h.sample();
		++k;
		if (h.voiceBusy(1))
			e1 = k;
		if (h.voiceBusy(2))
			e2 = k;
	}
	CHECK(e1 == e2 && e1 >= RATE / 2 - 1 && e1 <= RATE / 2 + 1);
	h.out(0x19, 0x80);
	h.out(0x17, 0); // stop also ends the hold
	h.sample();
	CHECK(!(inp(h, 0x19) & 0x80));

	// the longest envelope period (65535): no overflow, about 0.107 Hz per ramp
	snd::Psg L;
	L.begin(RATE);
	L.write(11, 0xFF);
	L.write(12, 0xFF);
	L.write(13, 8); // saw down, repeated
	L.write(8, 0x10);
	L.sample();
	int start = L.elev, moved = 0;
	for (uint32_t i = 0; i < RATE; ++i) { // one second: 223722 / 65535 = 3.4 steps
		uint8_t before = L.elev;
		L.sample();
		if (L.elev != before)
			++moved;
	}
	CHECK(start == 31 && moved >= 3 && moved <= 4);

	// DC guard: a loud constant output (tone and noise off, volume 15 on A-C)
	// fades to 0 after 50 ms + 20 ms, and comes back when the output moves
	{
		snd::Sound d;
		d.begin(RATE);
		for (int r = 8; r <= 10; ++r) {
			d.out(0xA0, r);
			d.out(0xA1, 15);
		}
		uint32_t first = d.sample(), at40 = 0, at80 = 0, x;
		for (uint32_t i = 1; i < RATE / 10; ++i) {
			x = d.sample();
			if (i == RATE * 40 / 1000)
				at40 = x;
			if (i == RATE * 80 / 1000)
				at80 = x;
		}
		CHECK(first == SOUND_FULL && at40 == SOUND_FULL && at80 == 0);
		d.out(0xA0, 9);
		d.out(0xA1, 0); // B and C off, tone A on at 440 Hz
		d.out(0xA0, 10);
		d.out(0xA1, 0);
		d.out(0xA0, 0);
		d.out(0xA1, 254);
		d.out(0xA0, 7);
		d.out(0xA1, 0xBE);
		uint32_t peak = 0;
		for (uint32_t i = 0; i < RATE / 10; ++i) {
			x = d.sample();
			if (i > RATE / 100 && x > peak)
				peak = x;
		}
		CHECK(peak == d.psg.amp[31] / 2); // moving again: back, not faded
	}
	// ... but sound is never touched: the lowest tone (27 Hz, period 4095) at
	// full for 2 s, a quiet constant level, the beeper at 20 Hz
	{
		snd::Sound t2;
		t2.begin(RATE);
		t2.out(0xA0, 0);
		t2.out(0xA1, 0xFF);
		t2.out(0xA0, 1);
		t2.out(0xA1, 0x0F);
		t2.out(0xA0, 7);
		t2.out(0xA1, 0xBE);
		t2.out(0xA0, 8);
		t2.out(0xA1, 15);
		uint32_t lastPeak = 0, x;
		for (uint32_t i = 0; i < 2 * RATE; ++i) {
			x = t2.sample();
			if (i > RATE * 19 / 10 && x > lastPeak)
				lastPeak = x;
		}
		CHECK(lastPeak == t2.psg.amp[31] / 2); // one channel at full: half the scale, not faded
		snd::Sound q2;
		q2.begin(RATE);
		q2.out(0xA0, 8);
		q2.out(0xA1, 9); // constant, 1/8 of full or less: left alone
		for (uint32_t i = 0; i < RATE / 5; ++i)
			x = q2.sample();
		CHECK(x == q2.psg.amp[19] / 2 && x > 0);
		snd::Sound b2;
		b2.begin(RATE);
		note(b2, 20, 100);
		uint32_t pk = 0;
		for (uint32_t i = 0; i < RATE; ++i) {
			x = b2.sample();
			if (i > RATE / 2 && x > pk)
				pk = x;
		}
		CHECK(pk == SOUND_FULL);
	}

	// Stop: every queue and voice, at the next sample
	note(t, 440, 100);
	t.out(0x19, 0);
	note(t, 440, 100);
	t.out(0x17, 0);
	t.sample();
	CHECK(!t.busy() && t.psg.r[8] == 0 && t.psg.r[10] == 0 && t.idle());

	// BEL: one beep, not repeated while it waits or sounds
	snd::Sound bl;
	bl.begin(RATE);
	int count = 0;
	bl.queued = [](int, const snd::Note &n) { (void)n; };
	bl.bell(1000, 10);
	bl.bell(1000, 10);
	CHECK(bl.freeSlots(0) == 62);
	for (uint32_t i = 0; i < RATE / 10 + 2; ++i)
		bl.sample();
	bl.bell(1000, 10); // over: a new one is accepted
	CHECK(bl.freeSlots(0) == 62);
	bl.drain();
	bl.bell(0, 10); // bell off
	CHECK(bl.freeSlots(0) == 63);
	(void)count;

	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
