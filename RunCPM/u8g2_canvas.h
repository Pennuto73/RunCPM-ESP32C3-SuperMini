#ifndef U8G2_CANVAS_H
#define U8G2_CANVAS_H

// U8g2 on a monochrome frame buffer of any size (multiple of 8), whose tiles are
// handed to a "sink" function instead of a U8g2 display driver. Used to draw
// on colour TFTs that U8g2 does not support (display_st7789.h) and by the host
// preview. No Arduino dependencies; the caller includes U8g2 first.

#include <string.h>

namespace ucanvas {

// One U8g2 tile row piece: tiles (8 bytes each, one byte = 8 vertical pixels,
// LSB on top) starting at tile column tx of tile row ty; `cnt` tiles, the
// whole group repeated `repeat` times.
typedef void (*TileSink)(uint8_t tx, uint8_t ty, uint8_t cnt, const uint8_t *tiles, uint8_t repeat);

static u8x8_display_info_t info;
static TileSink sink = NULL;
static void (*initHook)(void) = NULL;
static void (*powerHook)(bool on) = NULL;

static uint8_t displayCb(u8x8_t *u8x8, uint8_t msg, uint8_t arg_int, void *arg_ptr) {
	switch (msg) {
	case U8X8_MSG_DISPLAY_SETUP_MEMORY:
		u8x8_d_helper_display_setup_memory(u8x8, &info);
		return 1;
	case U8X8_MSG_DISPLAY_INIT:
		if (initHook)
			initHook();
		return 1;
	case U8X8_MSG_DISPLAY_SET_POWER_SAVE:
		if (powerHook)
			powerHook(arg_int == 0);
		return 1;
	case U8X8_MSG_DISPLAY_DRAW_TILE: {
		const u8x8_tile_t *t = (const u8x8_tile_t *)arg_ptr;
		if (sink)
			sink(t->x_pos, t->y_pos, t->cnt, t->tile_ptr, arg_int);
		return 1;
	}
	default: // contrast, flip mode, refresh: nothing to do
		return 1;
	}
}

// buf: w * 8 * pageRows / 8 bytes; pageRows = h / 8 (default) is a full
// frame buffer, fewer rows is U8g2's page mode (firstPage/nextPage).
static inline void setup(u8g2_t *g, const u8g2_cb_t *rotation, uint16_t w, uint16_t h, uint8_t *buf,
                         uint8_t pageRows = 0) {
	memset(&info, 0, sizeof(info));
	info.chip_enable_level = 0;
	info.chip_disable_level = 1;
	info.tile_width = (uint8_t)(w / 8);
	info.tile_height = (uint8_t)(h / 8);
	info.pixel_width = w;
	info.pixel_height = h;
	u8x8_Setup(u8g2_GetU8x8(g), displayCb, u8x8_cad_empty, u8x8_byte_empty, u8x8_dummy_cb);
	u8g2_SetupBuffer(g, buf, pageRows ? pageRows : (uint8_t)(h / 8), u8g2_ll_hvline_vertical_top_lsb, rotation);
}

} // namespace ucanvas

#endif // U8G2_CANVAS_H
