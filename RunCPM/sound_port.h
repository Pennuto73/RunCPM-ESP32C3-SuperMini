#ifndef SOUND_PORT_H
#define SOUND_PORT_H

// Sound on the ESP32-C3 (sound_core.h: YM2149 + four note queues). A timer
// interrupt (gptimer) makes one sample every SOUND_TICK_US microseconds and
// writes it as the duty of a 10-bit PWM at 78 kHz (LEDC) on SPEAKER_PIN:
// the speaker (through the transistor) or a piezo averages the carrier
// away. After a quarter of a second of silence the timer stops (no CPU
// used); a note or a PSG write starts it again. Included by
// abstraction_arduino.h after console_telnet.h (SYSLOG).

#include "sound_core.h"
#include <driver/gptimer.h>
#include <driver/ledc.h>
#include <hal/ledc_ll.h>
#include <soc/ledc_struct.h>
#include <freertos/FreeRTOS.h>

#ifndef SOUND_BELL_HZ
#define SOUND_BELL_HZ 1000 // console BEL (07h); 0 = no beep for BEL
#endif
#ifndef SOUND_BELL_CS
#define SOUND_BELL_CS 10 // 1/100 s
#endif
#ifndef SOUND_TICK_US
#define SOUND_TICK_US 45 // one sample every 45 us: 22222 samples/s
#endif
#define SOUND_LEDC_CH LEDC_CHANNEL_5 // not used by anything else in this firmware
#define SOUND_LEDC_TIMER LEDC_TIMER_3

namespace sndp {

static snd::Sound sound;
static gptimer_handle_t timer = nullptr;
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool running = false;
static uint32_t quiet = 0; // samples of silence in a row
static bool ok = false;

static inline void setDuty(uint32_t d) {
	ledc_ll_set_duty_int_part(&LEDC, LEDC_LOW_SPEED_MODE, SOUND_LEDC_CH, d);
	ledc_ll_set_duty_start(&LEDC, LEDC_LOW_SPEED_MODE, SOUND_LEDC_CH);
	ledc_ll_ls_channel_update(&LEDC, LEDC_LOW_SPEED_MODE, SOUND_LEDC_CH);
}

// Timer interrupt: one sample
static bool tick(gptimer_handle_t t, const gptimer_alarm_event_data_t *, void *) {
	uint32_t d = sound.sample();
	setDuty(d);
	if (d || !sound.idle()) {
		quiet = 0;
		return false;
	}
	if (++quiet >= 1000000 / SOUND_TICK_US / 4) { // a quarter of a second: stop
		quiet = 0;
		portENTER_CRITICAL_ISR(&mux);
		if (sound.idle()) {
			gptimer_stop(t);
			running = false;
		}
		portEXIT_CRITICAL_ISR(&mux);
	}
	return false;
}

// Emulator task: something to play
static void kick(void) {
	if (!ok)
		return;
	bool start = false;
	portENTER_CRITICAL(&mux);
	if (!running) {
		running = true;
		start = true;
	}
	portEXIT_CRITICAL(&mux);
	if (start)
		gptimer_start(timer);
}

static void begin(void) {
	static bool done = false;
	if (done)
		return;
	done = true;
	sound.begin(1000000 / SOUND_TICK_US);
	ledc_timer_config_t lt = {};
	lt.speed_mode = LEDC_LOW_SPEED_MODE;
	lt.duty_resolution = LEDC_TIMER_10_BIT;
	lt.timer_num = SOUND_LEDC_TIMER;
	lt.freq_hz = 78125; // 80 MHz / 1024
	lt.clk_cfg = LEDC_AUTO_CLK;
	ledc_channel_config_t lc = {};
	lc.gpio_num = SPEAKER_PIN;
	lc.speed_mode = LEDC_LOW_SPEED_MODE;
	lc.channel = SOUND_LEDC_CH;
	lc.timer_sel = SOUND_LEDC_TIMER;
	lc.duty = 0;
	gptimer_config_t gc = {};
	gc.clk_src = GPTIMER_CLK_SRC_DEFAULT;
	gc.direction = GPTIMER_COUNT_UP;
	gc.resolution_hz = 1000000;
	gptimer_event_callbacks_t cb = {};
	cb.on_alarm = tick;
	gptimer_alarm_config_t al = {};
	al.alarm_count = SOUND_TICK_US;
	al.reload_count = 0;
	al.flags.auto_reload_on_alarm = true;
	if (ledc_timer_config(&lt) != ESP_OK || ledc_channel_config(&lc) != ESP_OK ||
	    gptimer_new_timer(&gc, &timer) != ESP_OK || gptimer_register_event_callbacks(timer, &cb, nullptr) != ESP_OK ||
	    gptimer_set_alarm_action(timer, &al) != ESP_OK || gptimer_enable(timer) != ESP_OK) {
		SYSLOG("sound: could not start the PWM or the timer: no sound");
		return;
	}
	ok = true;
	sound.kick = kick;
	SYSLOG("sound: GPIO%d, YM2149 on ports %02Xh-%02Xh, notes on %02Xh-%02Xh, %u samples/s, BEL %d Hz", SPEAKER_PIN,
	       PSG_PORT_BASE, PSG_PORT_BASE + 2, SOUND_PORT_BASE, SOUND_PORT_BASE + 5, (unsigned)(1000000 / SOUND_TICK_US),
	       SOUND_BELL_HZ);
}

} // namespace sndp

void soundBegin(void) { // console_telnet.h, end of consoleBegin()
	sndp::begin();
}

int soundOut(unsigned port, unsigned value) {
	sndp::begin();
	return sndp::sound.out(port, value) ? 1 : 0;
}

int soundIn(unsigned port, unsigned *value) {
	sndp::begin();
	return sndp::sound.in(port, value) ? 1 : 0;
}

// The console's BEL (console_telnet.h, _putch): emulator task.
static void soundBell(void) {
	sndp::begin();
	sndp::sound.bell(SOUND_BELL_HZ, SOUND_BELL_CS);
}

#endif // SOUND_PORT_H
