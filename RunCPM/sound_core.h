#ifndef SOUND_CORE_H
#define SOUND_CORE_H

// Sound: an emulated YM2149 / AY-3-8910 (three tone channels, noise,
// envelope, mixer: MSX ports A0h-A2h) and four note queues fed by CP/M
// programs and by the console's BEL, all mixed into samples. Plain C++
// without Arduino: tested on a PC (tests/sound/); sound_port.h plays the
// samples on the ESP32 (PWM on SPEAKER_PIN), sound_posix.cpp logs the notes
// on the host build.
//
// Note queues (ports from SOUND_PORT_BASE, default 14h):
//   14h/15h OUT  frequency in Hz, low/high byte (kept until changed)
//   16h     OUT  duration in 1/100 s (1-255): queues a note on the selected
//                voice (20-20000 Hz; 0 or under 20 = a pause). Lost if that
//                voice's queue is full.
//           IN   free places in the selected voice's queue (0-63)
//   17h     OUT  stop everything at once: all queues emptied, all silent
//           IN   1 while any voice plays or has notes waiting, else 0
//   18h     OUT  volume of the selected voice for the notes queued from now
//                on: voice 0 0-255 (255 the default); voices 1-3 0-15 (15 the
//                default), 16 = the PSG envelope (restarted at every note)
//           IN   the volume set
//   19h     OUT  select the voice: 0 = the beeper (the default; BEL and
//                BEEP.COM), 1-3 = PSG channels A-C; 80h = hold the queues
//                (the notes sounding go on sounding, no note ends or starts),
//                81h = go on (fill the queues while held, then 81h: the
//                voices start on the same sample)
//           IN   the voice selected, + 80h while held
// PSG (ports from PSG_PORT_BASE, default A0h, as on MSX):
//   A0h OUT register number 0-15, A1h OUT write it, A2h IN read it.
//   R0/R1, R2/R3, R4/R5  tone period of A, B, C (12 bit): f = clock / (16 * P)
//   R6  noise period (5 bit)        R7  mixer: bits 0-2 tone off A-C,
//   R8-R10 volume A-C (0-15; bit 4      bits 3-5 noise off A-C (1 = off)
//       = use the envelope)         R11/R12 envelope period (16 bit),
//   R13 envelope shape (0-15),          f = clock / (256 * P) per cycle
//       writing it restarts it      R14/R15 I/O ports (kept, unused)
//   Clock PSG_CLOCK, 1789773 Hz as on MSX.

#include <math.h>
#include <stdint.h>
#include <string.h>

#ifndef SOUND_PORT_BASE
#define SOUND_PORT_BASE 0x14
#endif
#ifndef PSG_PORT_BASE
#define PSG_PORT_BASE 0xA0
#endif
#ifndef PSG_CLOCK
#define PSG_CLOCK 1789773UL
#endif
#define SOUND_QUEUE 64 // notes per voice; power of 2
#define SOUND_VOICES 4 // 0 = beeper, 1-3 = PSG A-C
#define SOUND_FULL 1023 // output scale (the PWM's 10 bits)
#ifndef SOUND_DC_GUARD_MS
#define SOUND_DC_GUARD_MS 50 // a loud constant output faded after this long; 0 = off
#endif

namespace snd {

struct Note {
	uint16_t hz; // 0 = pause
	uint8_t cs;  // 1/100 s
	uint8_t vol; // voice 0: 0-255; voices 1-3: 0-15, 16 = envelope
	bool bell;   // the console's BEL
};

// ---------------------------------------------------------------------------
// YM2149: one sample at a time. The generators count ticks of PSG_CLOCK / 8
// (a tone toggles every P ticks: f = clock / (16 * P)); 16.16 fixed point.
// ---------------------------------------------------------------------------
struct Psg {
	uint8_t r[16];
	uint16_t amp[32];       // output of each level, 0-SOUND_FULL (32 steps of 1.5 dB)
	uint32_t step = 0;      // ticks per sample, 16.16
	uint32_t tacc[3], nacc, eacc;
	uint8_t tout[3], nout;
	uint32_t lfsr;
	uint8_t elev;           // envelope level 0-31
	int8_t edir;            // +1 / -1
	bool ehold;
	volatile bool erestart; // R13 written: the generator restarts at the next sample

	void begin(uint32_t rate) {
		memset(r, 0, sizeof r);
		r[7] = 0xFF; // everything off, as after a reset
		for (int i = 0; i < 32; ++i)
			amp[i] = i ? (uint16_t)(SOUND_FULL * powf(2.0f, (float)(i - 31) / 4.0f) + 0.5f) : 0;
		step = (uint32_t)(((uint64_t)(PSG_CLOCK / 8) << 16) / rate);
		memset(tacc, 0, sizeof tacc);
		memset(tout, 0, sizeof tout);
		nacc = eacc = 0;
		nout = 0;
		lfsr = 1;
		elev = 0;
		edir = 1;
		ehold = true;
		erestart = false;
	}

	void write(unsigned reg, uint8_t v) {
		static const uint8_t mask[16] = {0xFF, 0x0F, 0xFF, 0x0F, 0xFF, 0x0F, 0x1F, 0xFF,
		                                 0x1F, 0x1F, 0x1F, 0xFF, 0xFF, 0x0F, 0xFF, 0xFF};
		reg &= 15;
		r[reg] = v & mask[reg];
		if (reg == 13)
			erestart = true;
	}
	uint8_t read(unsigned reg) const { return r[reg & 15]; }

	void envStart() {
		erestart = false;
		ehold = false;
		eacc = 0;
		if (r[13] & 4) { // attack: up
			elev = 0;
			edir = 1;
		} else {
			elev = 31;
			edir = -1;
		}
	}
	// One envelope step (YM2149: 32 per cycle); public for the tests
	void envStep() {
		if (ehold)
			return;
		int l = elev + edir;
		if (l >= 0 && l <= 31) {
			elev = (uint8_t)l;
			return;
		}
		uint8_t s = r[13]; // end of a cycle
		if (!(s & 8)) { // CONT off: down to 0 and stay
			elev = 0;
			ehold = true;
		} else if (s & 1) { // HOLD
			bool up = edir > 0;
			elev = (s & 2) ? (up ? 0 : 31) : (up ? 31 : 0);
			ehold = true;
		} else if (s & 2) { // ALT: turn round (the end level once more: 64 steps a cycle)
			edir = (int8_t)-edir;
		} else { // repeat the same ramp
			elev = edir > 0 ? 0 : 31;
		}
	}

	static uint32_t period(uint32_t p) { return p ? p : 1; }

	// Sum of the three channels, 0 to 3 * SOUND_FULL
	uint32_t sample() {
		if (erestart)
			envStart();
		for (int c = 0; c < 3; ++c) {
			uint32_t lim = period(((uint32_t)(r[2 * c + 1] & 0x0F) << 8) | r[2 * c]) << 16;
			tacc[c] += step;
			if (tacc[c] >= 8 * lim) // a much shorter period was just set
				tacc[c] %= lim;
			while (tacc[c] >= lim) {
				tacc[c] -= lim;
				tout[c] ^= 1;
			}
		}
		uint32_t nlim = (2 * period(r[6] & 0x1F)) << 16; // noise: one shift every 2 N ticks
		nacc += step;
		if (nacc >= 8 * nlim)
			nacc %= nlim;
		while (nacc >= nlim) {
			nacc -= nlim;
			uint32_t bit = (lfsr ^ (lfsr >> 3)) & 1;
			lfsr = (lfsr >> 1) | (bit << 16);
			nout = (uint8_t)(lfsr & 1);
		}
		// one level every P ticks; 8 fraction bits here (P up to 65535)
		uint32_t elim = period(((uint32_t)r[12] << 8) | r[11]) << 8;
		eacc += step >> 8;
		if (eacc >= 8 * elim)
			eacc %= elim;
		while (eacc >= elim) {
			eacc -= elim;
			envStep();
		}
		uint32_t sum = 0;
		for (int c = 0; c < 3; ++c) {
			uint8_t t = tout[c] | ((r[7] >> c) & 1);
			uint8_t n = nout | ((r[7] >> (3 + c)) & 1);
			if (!(t & n))
				continue;
			uint8_t a = r[8 + c];
			uint8_t lvl = (a & 0x10) ? elev : ((a & 15) ? (uint8_t)((a & 15) * 2 + 1) : 0);
			sum += amp[lvl];
		}
		return sum;
	}

	bool silent() const { return !(r[8] | r[9] | r[10]); }
};

// ---------------------------------------------------------------------------
// The four voices, their queues, the ports, and the mix
// ---------------------------------------------------------------------------
struct Sound {
	// Platform: notes were queued or the PSG written (start the sample clock
	// if it is stopped); a note was queued (host log); a volume set (log).
	void (*kick)(void) = nullptr;
	void (*queued)(int voice, const Note &n) = nullptr;
	void (*volumeSet)(int voice, uint8_t volume) = nullptr;
	void (*psgWritten)(unsigned reg, uint8_t value) = nullptr;

	Psg psg;
	uint32_t rate = 0;

	void begin(uint32_t sampleRate) {
		rate = sampleRate;
		psg.begin(sampleRate);
		for (int v = 0; v < SOUND_VOICES; ++v) {
			head_[v] = 0;
			tail_[v] = 0;
			left_[v] = 0;
			driven_[v] = false;
			cs_[v] = 0;
			vol_[v] = v ? 15 : 255;
		}
		bphase_ = binc_ = 0;
		bamp_ = 0;
		stopReq_ = false;
		bellPending_ = false;
		bellLeft_ = false;
		hold_ = false;
		dcHold_ = (uint32_t)((uint64_t)sampleRate * SOUND_DC_GUARD_MS / 1000);
		dcDown_ = (uint32_t)(65536ULL * 50 / sampleRate) + 1; // to 0 in 20 ms
		dcUp_ = (uint32_t)(65536ULL * 200 / sampleRate) + 1;  // back in 5 ms
		dcGain_ = 65536;
		dcCount_ = 0;
		dcRef_ = 0;
	}

	// --- CPU side (emulator task) -------------------------------------------
	bool out(unsigned port, unsigned value) {
		port &= 0xFF;
		value &= 0xFF;
		if (port >= PSG_PORT_BASE && port <= PSG_PORT_BASE + 2) {
			if (port == PSG_PORT_BASE)
				reg_ = (uint8_t)(value & 15);
			else if (port == PSG_PORT_BASE + 1) {
				psg.write(reg_, (uint8_t)value);
				if (psgWritten)
					psgWritten(reg_, (uint8_t)value);
				if (kick)
					kick();
			}
			return true;
		}
		if (port < SOUND_PORT_BASE || port > SOUND_PORT_BASE + 5)
			return false;
		switch (port - SOUND_PORT_BASE) {
		case 0:
			hz_ = (uint16_t)((hz_ & 0xFF00) | value);
			break;
		case 1:
			hz_ = (uint16_t)((hz_ & 0x00FF) | (value << 8));
			break;
		case 2:
			if (value) // under 20 Hz: a pause; over 20000 Hz: 20000
				push(sel_, {hz_ < 20 ? (uint16_t)0 : hz_ > 20000 ? (uint16_t)20000 : hz_, (uint8_t)value, vol_[sel_], false});
			break;
		case 3:
			stop();
			break;
		case 4:
			vol_[sel_] = sel_ ? (uint8_t)(value > 16 ? 16 : value) : (uint8_t)value;
			if (volumeSet)
				volumeSet(sel_, vol_[sel_]);
			break;
		default:
			if (value < SOUND_VOICES)
				sel_ = (uint8_t)value;
			else if (value == 0x80)
				hold_ = true;
			else if (value == 0x81) {
				hold_ = false;
				if (kick)
					kick();
			}
			break;
		}
		return true;
	}

	bool in(unsigned port, unsigned *value) {
		port &= 0xFF;
		if (port >= PSG_PORT_BASE && port <= PSG_PORT_BASE + 2) {
			*value = port == PSG_PORT_BASE + 2 ? psg.read(reg_) : (port == PSG_PORT_BASE ? reg_ : 0xFF);
			return true;
		}
		if (port < SOUND_PORT_BASE || port > SOUND_PORT_BASE + 5)
			return false;
		switch (port - SOUND_PORT_BASE) {
		case 0:
			*value = hz_ & 0xFF;
			break;
		case 1:
			*value = hz_ >> 8;
			break;
		case 2:
			*value = (unsigned)freeSlots(sel_);
			break;
		case 3:
			*value = busy() ? 1 : 0;
			break;
		case 4:
			*value = vol_[sel_];
			break;
		default:
			*value = sel_ | (hold_ ? 0x80u : 0u);
			break;
		}
		return true;
	}

	// The console's BEL on the beeper: one short note, not queued again while
	// one waits or sounds (a burst of BELs is one beep).
	void bell(uint16_t hz, uint8_t cs) {
		if (bellPending_ || !hz || !cs)
			return;
		bellPending_ = true;
		if (!push(0, {hz, cs, vol_[0], true}))
			bellPending_ = false;
	}

	// Stop at once: done by the consumer (sample()) at the next sample, or
	// right away by drain() when nobody consumes (host build).
	void stop() {
		stopReq_ = true;
		if (kick)
			kick();
	}

	int freeSlots(int v) const { return SOUND_QUEUE - 1 - (int)((head_[v] - tail_[v]) & (SOUND_QUEUE - 1)); }
	bool voiceBusy(int v) const { return left_[v] || head_[v] != tail_[v]; }
	bool busy() const {
		for (int v = 0; v < SOUND_VOICES; ++v)
			if (voiceBusy(v))
				return true;
		return false;
	}
	uint8_t volume(int v) const { return vol_[v]; }
	uint8_t selected() const { return sel_; }
	// Nothing to play: no notes, beeper off, PSG volumes 0 (the sample clock
	// can stop)
	bool idle() const { return !busy() && !bamp_ && psg.silent() && !stopReq_; }

	// --- consumer: one sample (the ESP32's timer interrupt) -------------------
	uint32_t sample() {
		if (stopReq_)
			doStop();
		for (int v = 0; v < SOUND_VOICES && !hold_; ++v) {
			uint32_t l = left_[v];
			if (l) {
				left_[v] = --l;
				if (l)
					continue;
			}
			if (head_[v] != tail_[v]) {
				start(v);
			} else if (driven_[v]) { // the queue ran out: that voice falls silent
				driven_[v] = false;
				cs_[v] = 0;
				if (v == 0)
					bamp_ = 0;
				else
					psg.r[8 + v - 1] = 0;
				if (v == 0 && bellLeft_) {
					bellLeft_ = false;
					bellPending_ = false;
				}
			}
		}
		uint32_t mix = psg.sample() / 2; // three channels at full: 1.5 x the beeper
		if (bamp_) {
			bphase_ += binc_;
			if (bphase_ & 0x80000000UL)
				mix += bamp_;
		}
		if (mix > SOUND_FULL)
			mix = SOUND_FULL;
		return dcGuard(mix);
	}

	// Host build: no samples; take every queued note at once.
	void drain() {
		if (stopReq_)
			doStop();
		for (int v = 0; v < SOUND_VOICES; ++v) {
			while (head_[v] != tail_[v]) {
				Note n = q_[v][tail_[v]];
				tail_[v] = (tail_[v] + 1) & (SOUND_QUEUE - 1);
				if (n.bell)
					bellPending_ = false;
			}
			left_[v] = 0;
		}
	}

private:
	bool push(int v, const Note &n) {
		if (freeSlots(v) <= 0)
			return false;
		q_[v][head_[v]] = n;
		__sync_synchronize(); // the note before the index, for the interrupt
		head_[v] = (head_[v] + 1) & (SOUND_QUEUE - 1);
		if (queued)
			queued(v, n);
		if (kick)
			kick();
		return true;
	}

	// consumer: the next note of voice v
	void start(int v) {
		Note n = q_[v][tail_[v]];
		__sync_synchronize();
		tail_[v] = (tail_[v] + 1) & (SOUND_QUEUE - 1);
		// the end from the voice's running total of 1/100 s: no rounding drift,
		// voices with the same total end on the same sample
		uint32_t from = (uint32_t)((uint64_t)cs_[v] * rate / 100);
		cs_[v] += n.cs;
		left_[v] = (uint32_t)((uint64_t)cs_[v] * rate / 100) - from;
		if (!left_[v])
			left_[v] = 1;
		driven_[v] = true;
		if (v == 0) {
			if (bellLeft_)
				bellPending_ = false;
			bellLeft_ = n.bell;
			binc_ = (uint32_t)(((uint64_t)n.hz << 32) / rate);
			float a = (float)n.vol / 255.0f;
			bamp_ = n.hz ? (uint16_t)(SOUND_FULL * a * a + 0.5f) : 0;
			return;
		}
		int c = v - 1;
		if (!n.hz) {
			psg.r[8 + c] = 0;
			return;
		}
		uint32_t tp = (PSG_CLOCK / 16 + n.hz / 2) / n.hz;
		if (tp < 1)
			tp = 1;
		if (tp > 4095)
			tp = 4095;
		psg.r[2 * c] = (uint8_t)tp;
		psg.r[2 * c + 1] = (uint8_t)(tp >> 8);
		psg.r[7] &= (uint8_t)~(1u << c); // tone on (the noise bits as the program set them)
		if (n.vol >= 16) {
			psg.r[8 + c] = 0x10;
			psg.envStart();
		} else {
			psg.r[8 + c] = n.vol;
		}
	}

	// DC guard: the speaker stage passes direct current (no capacitor), so a
	// loud output that stays (nearly) the same for SOUND_DC_GUARD_MS - a PSG
	// channel left at a volume with its tone and noise off, as the real chip
	// allows - is faded to 0 in 20 ms, and back in 5 ms when it moves again.
	// Sound always moves: the lowest PSG tone (27 Hz) changes every 18 ms.
	// Quiet levels (up to 1/8 of full) are never touched.
	uint32_t dcGuard(uint32_t x) {
		if (!dcHold_)
			return x;
		uint32_t d = x > dcRef_ ? x - dcRef_ : dcRef_ - x;
		if (x > SOUND_FULL / 8 && d <= SOUND_FULL / 64) {
			if (dcCount_ < dcHold_)
				++dcCount_;
		} else {
			dcCount_ = 0;
			dcRef_ = x;
		}
		if (dcCount_ >= dcHold_)
			dcGain_ = dcGain_ > dcDown_ ? dcGain_ - dcDown_ : 0;
		else
			dcGain_ = dcGain_ + dcUp_ < 65536 ? dcGain_ + dcUp_ : 65536;
		return (uint32_t)(((uint64_t)x * dcGain_) >> 16);
	}

	void doStop() {
		stopReq_ = false;
		for (int v = 0; v < SOUND_VOICES; ++v) {
			tail_[v] = head_[v];
			left_[v] = 0;
			driven_[v] = false;
			cs_[v] = 0;
		}
		bamp_ = 0;
		psg.r[8] = psg.r[9] = psg.r[10] = 0;
		bellPending_ = false;
		bellLeft_ = false;
		hold_ = false;
	}

	Note q_[SOUND_VOICES][SOUND_QUEUE];
	volatile unsigned head_[SOUND_VOICES] = {0}, tail_[SOUND_VOICES] = {0};
	volatile uint32_t left_[SOUND_VOICES] = {0}; // samples left of the current note
	bool driven_[SOUND_VOICES] = {false};        // the voice plays a queued note
	uint32_t cs_[SOUND_VOICES] = {0};            // 1/100 s queued since the voice started
	uint8_t vol_[SOUND_VOICES] = {255, 15, 15, 15};
	uint16_t hz_ = 0;
	uint8_t sel_ = 0, reg_ = 0;
	uint32_t bphase_ = 0, binc_ = 0;
	uint16_t bamp_ = 0;
	volatile bool stopReq_ = false;
	volatile bool hold_ = false;
	uint32_t dcHold_ = 0, dcDown_ = 0, dcUp_ = 0, dcGain_ = 65536, dcCount_ = 0, dcRef_ = 0;
	volatile bool bellPending_ = false;
	bool bellLeft_ = false; // the beeper is playing a BEL note
};

} // namespace snd

#endif // SOUND_CORE_H
