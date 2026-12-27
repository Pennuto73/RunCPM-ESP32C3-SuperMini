// Host preview of the LCD console: renders the firmware's drawing code
// (RunCPM/display_render.h) with the real U8g2 fonts into images.
// Not part of tests/run_tests.sh (needs the U8g2 sources):
//   make -C tests/display preview U8G2_SRC=/path/to/U8g2/src
// writes preview.png (via preview_sheet.py, needs Python 3 + Pillow).
extern "C" {
#include "u8g2.h"
}
#include "../../RunCPM/display_render.h"
#include "../../RunCPM/u8g2_canvas.h"
#include "../../RunCPM/display_colour.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <ctime>

static const char *session =
    "CP/M 2.2 Emulator v6.9 by Marcelo Dantas\r\n"
    "Arduino read/write support by Krzysztof Klis\r\n"
    "      Built Dec 10 2026 - 12:00:00\r\n"
    "--------------------------------------------\r\n"
    "CPU is Zilog Z80\r\n"
    "BIOS at 0xFE00 - BDOS at 0xF000\r\n"
    "CCP CCP-INTERNAL v3.3 at 0xE400\r\n"
    "Initializing SPI.\r\n"
    "Initializing SD card.\r\n"
    "\r\n"
    "RunCPM Version 6.9 (CCP-INTERNAL v3.3) - CP/M 2.2\r\n"
    "\r\n"
    "A0>ECHO RunCPM ESP32-C3 - type ? for the CCP commands\r\n"
    "RunCPM ESP32-C3 - type ? for the CCP commands\r\n"
    "A0>DIR\r\n"
    "A: ASM      COM : BDOS     COM : CCP      COM : DISKDEF  LIB\r\n"
    "A: DUMP     COM : ED       COM : EXIT     COM : LOAD     COM\r\n"
    "A: MBASIC   COM : PIP      COM : STAT     COM : SUBMIT   COM\r\n"
    "A: TE       COM : XSUB     COM : Z80ASM   COM : ZSID     COM\r\n"
    "A0>MBASIC\r\n"
    "BASIC-80 Rev. 5.21\r\n"
    "Copyright 1977-1981 (C) by Microsoft\r\n"
    "Ok\r\n"
    "10 PRINT \"Hello from the ESP32-C3\"";

struct Font { const char *name; const uint8_t *font; int w, h; };
static const Font fonts[] = {
    {"TINY tom_thumb_4x6", u8g2_font_tom_thumb_4x6_tf, 4, 6},
    {"SMALL 4x6", u8g2_font_4x6_tf, 4, 6},
    {"MEDIUM 5x7", u8g2_font_5x7_tf, 5, 8},
    {"LARGE 6x10", u8g2_font_6x10_tf, 6, 10},
    {"6X13 (X11 6x13)", u8g2_font_6x13_tf, 6, 13},
    {"8X13 (X11 8x13)", u8g2_font_8x13_tf, 8, 13},
    {"8X16 (Spleen 8x16)", u8g2_font_spleen8x16_mf, 8, 16},
    {"9X15 (X11 9x15)", u8g2_font_9x15_tf, 9, 15},
    {"10X20 (X11 10x20)", u8g2_font_10x20_tf, 10, 20},
};

// The firmware's drivers with no-op I/O: the full frame buffer is read back
// (U8g2 page layout: one byte = 8 vertical pixels).
static void setup(u8g2_t *g, int w) {
    if (w == 84)
        u8g2_Setup_pcd8544_84x48_f(g, &u8g2_cb_r0, u8x8_byte_empty, u8x8_dummy_cb);
    else
        u8g2_Setup_st7565_erc12864_alt_f(g, &u8g2_cb_r0, u8x8_byte_empty, u8x8_dummy_cb);
    u8g2_InitDisplay(g);
    u8g2_ClearBuffer(g);
}

static void dump(u8g2_t *g, const char *label, int w, int h) {
    const uint8_t *buf = u8g2_GetBufferPtr(g);
    int tw = u8g2_GetBufferTileWidth(g);
    printf("IMG %d %d %s\n", w, h, label);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x)
            putchar((buf[(y / 8) * tw * 8 + x] >> (y % 8)) & 1 ? '1' : '0');
        putchar('\n');
    }
}

static const void *attrsOf(const vt::TermT<false> &) { return 0; }
static const void *attrsOf(const vt::TermT<true> &t) { return t.attr.a; }

template <bool C>
static void normal(const vt::TermT<C> &t, int dw, int dh, const Font &f, int vx, int vy, bool fixedOrigin) {
    u8g2_t g;
    setup(&g, dw);
    int cols = dw / f.w < vt::COLS ? dw / f.w : vt::COLS;
    int rows = dh / f.h < vt::ROWS ? dh / f.h : vt::ROWS;
    if (!fixedOrigin) // window on the cursor line, as after a few joystick moves
        vy = vt::clampOrigin(t.cursorY - rows + 1, rows, vt::ROWS);
    drender::Window w = {vx, vy, cols, rows, f.w, f.h, f.font};
    drender::drawNormal(&g, t.vterm, t.cursorX, t.cursorY, w, true, C ? (const drender::AttrScreen *)attrsOf(t) : 0);
    char label[128];
    snprintf(label, sizeof label, "%s %dx%d, %s: view %dx%d at (%d,%d)%s", dw == 84 ? "Nokia 5110" : "128x64",
             dw, dh, f.name, cols, rows, vx, vy, C ? ", colours in negative" : "");
    dump(&g, label, dw, dh);
}

static const uint8_t plain[vt::ROWS][vt::COLS] = {}; // stands for "no colours" (map off)

// ST7789 240x240: U8g2 draws on a (240/S)^2 canvas (u8g2_canvas.h, as in the
// firmware); this sink stands in for the SPI one in display_st7789.h and
// writes the tiles, scaled by S and coloured as in the firmware
// (display_colour.h), into a picture of the panel (RGB565).
static int panelS = 2;
static uint16_t panel[240][240];
static dcolour::Map pmap;
static void panelSink(uint8_t tx, uint8_t ty, uint8_t cnt, const uint8_t *tiles, uint8_t repeat) {
    const int period = cnt * 8, npx = period * repeat, x0 = tx * 8;
    for (int k = 0; k < 8; ++k)
        for (int i = 0; i < npx; ++i) {
            uint16_t fg, bg;
            pmap.colours(pmap.attrAt(x0 + i, ty * 8 + k), &fg, &bg);
            for (int sy = 0; sy < panelS; ++sy)
                for (int sx = 0; sx < panelS; ++sx)
                    panel[(ty * 8 + k) * panelS + sy][(x0 + i) * panelS + sx] = (tiles[i % period] >> k) & 1 ? fg : bg;
        }
}

static int pageRows = 0; // > 0: draw in U8g2 page mode, as the firmware (DISPLAY_TFT_PAGE_ROWS)
static int side = 240;    // panel side: 240 = ST7789, 128 = ST7735
static bool quiet = false; // render into `panel` only, no image output

template <bool C>
static void st7789(const vt::TermT<C> &t, int S, const Font &f, bool overview, const u8g2_cb_t *rot = &u8g2_cb_r0) {
    static uint8_t buf[240 * 240 / 8];
    const int dw = side / S, dh = side / S;
    const char *pname = side == 128 ? "ST7735 128x128" : "ST7789 240x240";
    panelS = S;
    memset(panel, 0x5A, sizeof panel); // must be fully overwritten by clear + send
    pmap.begin(0x07E0, 0x0000);        // green on black, as in the board file
    u8g2_t g;
    ucanvas::sink = panelSink;
    ucanvas::setup(&g, rot, (uint16_t)dw, (uint16_t)dh, buf, (uint8_t)pageRows);
    u8g2_InitDisplay(&g);
    u8g2_ClearDisplay(&g); // exercises the "repeat" tile path
    int cols = dw / f.w < vt::COLS ? dw / f.w : vt::COLS;
    int rows = dh / f.h < vt::ROWS ? dh / f.h : vt::ROWS;
    int vy = vt::clampOrigin(t.cursorY - rows + 1, rows, vt::ROWS);
    char label[160];
    const int deg = rot == &u8g2_cb_r1 ? 90 : rot == &u8g2_cb_r2 ? 180 : rot == &u8g2_cb_r3 ? 270 : 0;
    if (overview) {
        snprintf(label, sizeof label, "%s, SCALE %d: overview, window %dx%d at (0,%d)", pname, S, cols, rows, vy);
    } else {
        const uint8_t(*a)[vt::COLS] = C ? (const uint8_t(*)[vt::COLS])attrsOf(t) : plain;
        pmap.prepare(a, 0, vy, cols, rows, f.w, f.h, dw, deg, C);
        snprintf(label, sizeof label, "%s, %s%s: view %dx%d at (0,%d)%s%s%s", pname,
                 S == 1 ? "" : "SCALE 2 (old), ", f.name, cols, rows, vy, deg ? ", rotation " : "",
                 deg ? (deg == 90 ? "90" : deg == 180 ? "180" : "270") : "", pageRows ? ", page mode" : "");
    }
    auto draw = [&]() {
        if (overview) {
            drender::drawOverview(&g, t.vterm, t.cursorX, t.cursorY, dw, dh, 0, vy, cols, rows, true);
        } else {
            drender::Window w = {0, vy, cols, rows, f.w, f.h, f.font};
            drender::drawNormal(&g, t.vterm, t.cursorX, t.cursorY, w, true);
        }
    };
    if (pageRows) {
        u8g2_FirstPage(&g);
        do
            draw();
        while (u8g2_NextPage(&g));
    } else {
        u8g2_ClearBuffer(&g);
        draw();
        u8g2_SendBuffer(&g);
    }
    if (quiet)
        return;
    printf("IMGC %d %d %s\n", side, side, label);
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x)
            printf("%04x", panel[y][x]);
        putchar('\n');
    }
}

// A BBS menu with code page 437 frames, shades, blocks and accents, as WTERM
// passes it on (display_render.h draws bytes 80h-FFh).
static const char *bbs =
    "\xdb\xdb\xb2\xb2\xb1\xb1\xb0\xb0 Vertrauen \xb0\xb0\xb1\xb1\xb2\xb2\xdb\xdb  \xdc\xdc\xdc\xdf\xdf\xdf \xdd\xde\r\n"
    "\xda\xc4\xc4\xc4\xc4\xc4\xc4\xc4\xc4\xc4\xc4\xc4\xc4\xc4\xc4\xc4\xc4\xc4\xbf  \xc9\xcd\xcd\xcd\xcd\xcd\xcd\xcd\xbb\r\n"
    "\xb3 N  New messages \xb3  \xba Caf\x82 \xba\r\n"
    "\xb3 F  File section \xc3\xc4\xc4\xb6 \x81" "ber \xba\r\n"
    "\xb3 G  Logoff \xfe    \xb3  \xc8\xcd\xcd\xcd\xcd\xcd\xcd\xcd\xbc\r\n"
    "\xc0\xc4\xc4\xc4\xc4\xc4\xc4\xc4\xc4\xc2\xc4\xc4\xc4\xc4\xc4\xc4\xc4\xc4\xd9\r\n"
    "  Main \xaf 0:54 [1] \xf8 \xe1\xe6 \xf1\xfd";

// An ANSI BBS screen with colours: title bar in reverse, coloured
// backgrounds, a 256-colour and an RGB colour, a line drawn with ESC [ b,
// a status line placed with ESC [ s / u.
static const char *ansi =
    "\x1b[0;1;37;44m \xfe Vertrauen BBS \x1b[33m\xb3\x1b[37m Synchronet \x1b[K\x1b[0m\r\n"
    "\x1b[1;34m\xda\xc4\x1b[30b\xbf\x1b[0m\r\n"
    "\x1b[1;34m\xb3\x1b[0;30;47m N \x1b[0m New messages   \x1b[41m   \x1b[42m   \x1b[43m  \x1b[1;34;40m\xb3\x1b[0m\r\n"
    "\x1b[1;34m\xb3\x1b[0;30;47m F \x1b[0m File section   \x1b[44m   \x1b[45m   \x1b[46m  \x1b[1;34;40m\xb3\x1b[0m\r\n"
    "\x1b[1;34m\xb3\x1b[7m G \x1b[27m\x1b[0m Goodbye   \x1b[38;5;208m\xdb\xdb\x1b[38;2;255;0;255m\xdb\xdb\x1b[0m"
    "\x1b[32m\xb0\xb1\xb2\xdb\x1b[1m\xb0\xb1\xb2\xdb \x1b[1;34m\xb3\x1b[0m\r\n"
    "\x1b[1;34m\xc0\xc4\x1b[30b\xd9\x1b[0m\r\n"
    "\x1b[s\x1b[8;1H\x1b[0;30;46m Main \xaf 0:54 \x1b[K\x1b[0m\x1b[u"
    "\x1b[1;32mCommand\x1b[0m: ";

int main(int argc, char **argv) {
    if (argc > 2 && !strcmp(argv[1], "file")) { // ./preview file capture.bin: any console output
        vt::ColorTerm c;
        FILE *f = fopen(argv[2], "rb");
        if (!f)
            return 1;
        for (int ch; (ch = fgetc(f)) != EOF;)
            c.put((uint8_t)ch);
        fclose(f);
        normal(c, 84, 48, fonts[1], 0, 0, true);
        normal(c, 128, 64, fonts[1], 0, 0, true);
        st7789(c, 1, fonts[5], false); // 8X13
        st7789(c, 1, fonts[7], false); // 9X15
        side = 128;                    // ST7735
        st7789(c, 1, fonts[2], false); // MEDIUM
        st7789(c, 1, fonts[3], false); // LARGE
        st7789(c, 1, fonts[5], false); // 8X13
        side = 240;
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "pagetime")) { // drawing cost: full buffer vs page mode
        vt::ColorTerm c;
        c.puts(ansi);
        quiet = true;
        for (int pr : {0, 4}) {
            pageRows = pr;
            clock_t t0 = clock();
            for (int k = 0; k < 500; ++k)
                st7789(c, 1, fonts[5], false);
            printf("page rows %d: %.3f ms per frame (host)\n", pr, (clock() - t0) * 1000.0 / CLOCKS_PER_SEC / 500);
        }
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "pagecheck")) { // page mode = full buffer, pixel for pixel
        vt::ColorTerm c;
        c.puts(ansi);
        static uint16_t full[240][240];
        const u8g2_cb_t *rots[] = {&u8g2_cb_r0, &u8g2_cb_r1, &u8g2_cb_r2, &u8g2_cb_r3};
        int bad = 0, n = 0;
        quiet = true;
        for (int sd : {240, 128})
        for (int fi = 0; fi < 9; ++fi)
            for (int ri = 0; ri < 4; ++ri)
                for (int ov = 0; ov < 2; ++ov)
                    for (int pr : {1, 3, 4, 7}) {
                        side = sd;
                        pageRows = 0;
                        st7789(c, 1, fonts[fi], ov, rots[ri]);
                        memcpy(full, panel, sizeof full);
                        pageRows = pr;
                        st7789(c, 1, fonts[fi], ov, rots[ri]);
                        ++n;
                        if (memcmp(full, panel, sizeof full)) {
                            ++bad;
                            printf("DIFF side %d font %s rot %d overview %d page rows %d\n", sd, fonts[fi].name, ri * 90,
                                   ov, pr);
                        }
                    }
        printf("page mode: %d cases, %d differences\n", n, bad);
        return bad ? 1 : 0;
    }
    if (argc > 1 && !strcmp(argv[1], "fonts")) { // ST7789: small font enlarged vs larger fonts at SCALE 1
        vt::ColorTerm c;
        c.puts(session);
        c.puts("\r\n\x1b[1;33mAccents: \x85 \x8a \x82 \x8d \x95 \x97  \x1b[0;30;47m menu bar \x1b[0m \xda\xc4\xc4\xbf\xb0\xb1\xb2\xdb\r\nA0>");
        st7789(c, 2, fonts[1], false);
        pageRows = 4; // as the firmware
        for (int i = 4; i < 9; ++i)
            st7789(c, 1, fonts[i], false);
        pageRows = 0;
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "colours")) { // make -C tests/display preview
        vt::ColorTerm c;
        c.puts(ansi);
        normal(c, 84, 48, fonts[1], 0, 0, true);
        normal(c, 128, 64, fonts[1], 0, 0, true);
        normal(c, 128, 64, fonts[3], 0, 0, true);
        st7789(c, 2, fonts[1], false);
        st7789(c, 2, fonts[1], false, &u8g2_cb_r1);
        st7789(c, 1, fonts[2], false, &u8g2_cb_r2);
        st7789(c, 3, fonts[1], false, &u8g2_cb_r3);
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "cp437")) { // make -C tests/display preview-cp437
        vt::Term b;
        b.puts(bbs);
        normal(b, 84, 48, fonts[1], 0, 0, true);
        normal(b, 128, 64, fonts[1], 0, 0, true);
        normal(b, 128, 64, fonts[2], 0, 0, true);
        normal(b, 128, 64, fonts[3], 0, 0, true);
        st7789(b, 2, fonts[1], false);
        return 0;
    }
    vt::Term t;
    t.puts(session);
    normal(t, 84, 48, fonts[1], 0, 0, true);
    normal(t, 84, 48, fonts[1], 0, 0, false);
    normal(t, 84, 48, fonts[3], 0, 0, false);
    for (int i = 0; i < 4; ++i)
        normal(t, 128, 64, fonts[i], 0, 0, false);

    u8g2_t g;
    setup(&g, 128);
    drender::drawOverview(&g, t.vterm, t.cursorX, t.cursorY, 128, 64, 0, 14, 32, 10, true);
    dump(&g, "128x64 overview: 80x24 as 80x48 px, window 32x10 at (0,14)", 128, 64);

    st7789(t, 2, fonts[1], false);
    st7789(t, 2, fonts[3], false);
    st7789(t, 1, fonts[2], false);
    st7789(t, 3, fonts[3], false);
    st7789(t, 2, fonts[1], true);
    st7789(t, 1, fonts[2], true);
    st7789(t, 2, fonts[2], false, &u8g2_cb_r1);
    return 0;
}
