// Host unit test for RunCPM/vterm_core.h, RunCPM/joystick_core.h and the
// colours of RunCPM/display_colour.h.
// Build and run:  make -C tests/display
#include "../../RunCPM/vterm_core.h"
#include "../../RunCPM/joystick_core.h"
#include "../../RunCPM/display_colour.h"

#include <cstdio>
#include <cstring>
#include <string>

static int failures = 0;
static int checks = 0;

static void check(bool ok, const char *what, int line) {
    ++checks;
    if (!ok) {
        ++failures;
        printf("FAIL line %d: %s\n", line, what);
    }
}
#define CHECK(cond) check((cond), #cond, __LINE__)

static std::string row(const vt::Term &t, int y) {
    std::string s(t.vterm[y], vt::COLS);
    size_t e = s.find_last_not_of(' ');
    return e == std::string::npos ? std::string() : s.substr(0, e + 1);
}
static bool blank(const vt::Term &t) {
    for (int y = 0; y < vt::ROWS; ++y)
        if (!row(t, y).empty())
            return false;
    return true;
}
template <bool C> static void fill(vt::TermT<C> &t) { // every row "ROW nn ...", cursor at bottom
    t.reset();
    char buf[16];
    for (int y = 0; y < vt::ROWS; ++y) {
        snprintf(buf, sizeof buf, "ROW %02d", y);
        t.puts(buf);
        if (y < vt::ROWS - 1)
            t.puts("\r\n");
    }
}
#define AT(t, x, y) ((t).cursorX == (x) && (t).cursorY == (y))

static void testVterm() {
    vt::Term t;
    CHECK(blank(t) && AT(t, 0, 0));

    t.puts("AB");
    CHECK(row(t, 0) == "AB" && AT(t, 2, 0));
    t.puts("\r\nC");
    CHECK(row(t, 1) == "C" && AT(t, 1, 1));
    t.puts("\b\b\bX"); // BS stops at column 0
    CHECK(row(t, 1) == "X" && AT(t, 1, 1));
    t.puts("\t");
    CHECK(AT(t, 8, 1));
    t.puts("\x1b[1;79H\t\t");
    CHECK(AT(t, 79, 0));
    t.puts("\a");
    CHECK(AT(t, 79, 0) && row(t, 0) == "AB");

    // wrap: 80 characters keep the cursor on the line; CR LF then gives no blank line
    t.reset();
    for (int i = 0; i < 80; ++i)
        t.put((uint8_t)('0' + i % 10));
    CHECK(AT(t, 79, 0) && row(t, 0).size() == 80);
    t.puts("\r\nN");
    CHECK(row(t, 1) == "N" && AT(t, 1, 1));
    t.reset();
    for (int i = 0; i < 81; ++i)
        t.put('x');
    CHECK(row(t, 1) == "x" && AT(t, 1, 1));

    // scroll at the bottom
    fill(t);
    CHECK(row(t, 0) == "ROW 00" && row(t, 23) == "ROW 23" && AT(t, 6, 23));
    t.puts("\r\nNEW");
    CHECK(row(t, 0) == "ROW 01" && row(t, 22) == "ROW 23" && row(t, 23) == "NEW");

    // clear screen as sent by _clrscr()
    t.puts("\x1b[H\x1b[J\r\n");
    CHECK(blank(t) && AT(t, 0, 1));

    // cursor addressing (VT100), clamping
    t.puts("\x1b[5;10H");
    CHECK(AT(t, 9, 4));
    t.puts("\x1b[H");
    CHECK(AT(t, 0, 0));
    t.puts("\x1b[;5H");
    CHECK(AT(t, 4, 0));
    t.puts("\x1b[99;99H");
    CHECK(AT(t, 79, 23));
    t.puts("\x1b[10;10f\x1b[2A\x1b[3D\x1b[B\x1b[5C");
    CHECK(AT(t, 11, 8));
    t.puts("\x1b[A\x1b[0A"); // 0 counts as 1
    CHECK(AT(t, 11, 6));
    t.puts("\x1b[30G\x1b[3d");
    CHECK(AT(t, 29, 2));

    // erase in line / display
    fill(t);
    t.puts("\x1b[1;4H\x1b[K");
    CHECK(row(t, 0) == "ROW");
    t.puts("\x1b[2;3H\x1b[1K");
    CHECK(row(t, 1) == "    01");
    t.puts("\x1b[3;1H\x1b[2K");
    CHECK(row(t, 2).empty() && row(t, 3) == "ROW 03");
    t.puts("\x1b[5;3H\x1b[1J");
    CHECK(row(t, 3).empty() && row(t, 4) == "    04" && row(t, 5) == "ROW 05");
    t.puts("\x1b[20;1H\x1b[J");
    CHECK(row(t, 18) == "ROW 18" && row(t, 19).empty() && row(t, 23).empty());
    t.puts("\x1b[2J");
    CHECK(blank(t) && AT(t, 0, 19));

    // ignored sequences leave no garbage
    t.reset();
    t.puts("\x1b[0m\x1b[7m\x1b[?25l\x1b[?25h\x1b[1;24r\x1b(B\x1b)0\x1b>A");
    CHECK(row(t, 0) == "A" && AT(t, 1, 0));

    // ADM-3A
    t.reset();
    t.puts("\x1b=%*Z"); // row 5, col 10
    CHECK(AT(t, 11, 5) && t.vterm[5][10] == 'Z');
    t.puts("\x0b\x0b\x0c");
    CHECK(AT(t, 12, 3));
    t.puts("\x1e");
    CHECK(AT(t, 0, 0));
    t.puts("Q\x1a");
    CHECK(blank(t) && AT(t, 0, 0));
    t.puts("\x0b\x1b=  ");
    CHECK(AT(t, 0, 0));

    // insert/delete line and character
    fill(t);
    t.puts("\x1b[3;1H\x1b[L");
    CHECK(row(t, 2).empty() && row(t, 3) == "ROW 02" && row(t, 23) == "ROW 22");
    t.puts("\x1b[2M");
    CHECK(row(t, 2) == "ROW 03" && row(t, 22).empty() && row(t, 23).empty());
    t.puts("\x1b[1;1H\x1b[4P");
    CHECK(row(t, 0) == "00");
    t.puts("\x1b[2@");
    CHECK(row(t, 0) == "  00");

    // save/restore, index, reverse index
    fill(t);
    t.puts("\x1b[4;5H\x1b" "7\x1b[H\x1b" "8X");
    CHECK(t.vterm[3][4] == 'X');
    t.puts("\x1b[H\x1bM");
    CHECK(row(t, 0).empty() && row(t, 1) == "ROW 00");
    t.puts("\x1b[24;1H\x1b" "D");
    CHECK(row(t, 0) == "ROW 00" && row(t, 23).empty() && AT(t, 0, 23));
    t.puts("\x1b" "c");
    CHECK(blank(t) && AT(t, 0, 0));

    // 8-bit characters are kept (code page 437: frames of the BBSes), DEL ignored
    t.put(0xDA);
    t.put(0x7F);
    t.put(0xC4);
    CHECK((uint8_t)t.vterm[0][0] == 0xDA && (uint8_t)t.vterm[0][1] == 0xC4 && AT(t, 2, 0));

    // generation counter changes on output
    uint32_t g = t.gen;
    t.put('x');
    CHECK(t.gen != g);

    // overview density and window clamping
    CHECK(vt::miniDensity(' ') == 0 && vt::miniDensity('a') == 1 && vt::miniDensity('.') == 1);
    CHECK(vt::miniDensity('A') == 2 && vt::miniDensity('#') == 2 && vt::miniDensity('5') == 2);
    CHECK(vt::clampOrigin(-1, 21, 80) == 0 && vt::clampOrigin(70, 21, 80) == 59);
    CHECK(vt::clampOrigin(5, 32, 80) == 5 && vt::clampOrigin(20, 10, 24) == 14);
    CHECK(vt::clampOrigin(3, 90, 80) == 0);

    // window following the cursor (Nokia window: 21x8)
    int ox = 0, oy = 0;
    vt::followCursor(2, 3, 21, 8, &ox, &oy); // short output: top-left
    CHECK(ox == 0 && oy == 0);
    vt::followCursor(2, 23, 21, 8, &ox, &oy); // bottom row: cursor on the last window row
    CHECK(ox == 0 && oy == 16);
    vt::followCursor(30, 10, 21, 8, &ox, &oy); // right of the window
    CHECK(ox == 10 && oy == 3);
    vt::followCursor(25, 10, 21, 8, &ox, &oy); // leftmost window showing the cursor
    CHECK(ox == 5);
    vt::followCursor(79, 0, 21, 8, &ox, &oy); // last column
    CHECK(ox == 59 && oy == 0);
    vt::followCursor(3, 0, 21, 8, &ox, &oy); // prompt: column 0
    CHECK(ox == 0);
    ox = 3; oy = 0; // window moved right by the lever, cursor on the prompt "A>_"
    vt::followCursor(2, 23, 21, 8, &ox, &oy);
    CHECK(ox == 0 && oy == 16); // the whole prompt, not columns 3..23
    vt::followCursor(20, 23, 21, 8, &ox, &oy); // last column of the first window
    CHECK(ox == 0);
}

static void testJoystick() {
    int dx, dy;
    joy::mapAxes(3300, 1800, 2300, 2300, false, false, false, &dx, &dy);
    CHECK(dx == 1000 && dy == -500);
    joy::mapAxes(3300, 1800, 2300, 2300, false, true, false, &dx, &dy);
    CHECK(dx == -1000 && dy == -500);
    joy::mapAxes(3300, 1800, 2300, 2300, true, false, false, &dx, &dy);
    CHECK(dx == -500 && dy == 1000);
    joy::mapAxes(3300, 1800, 2300, 2300, true, true, true, &dx, &dy); // swap first, then invert
    CHECK(dx == 500 && dy == -1000);

    // Display rotated: the lever turns with the board. At 0 degrees "right"
    // is (+1, 0). Content turned 90 clockwise: the board is held turned 90
    // anticlockwise, so that lever direction now points up on the screen.
    dx = 1; dy = 0; joy::rotateAxes(0, &dx, &dy);   CHECK(dx == 1 && dy == 0);
    dx = 1; dy = 0; joy::rotateAxes(180, &dx, &dy); CHECK(dx == -1 && dy == 0);
    dx = 0; dy = 1; joy::rotateAxes(180, &dx, &dy); CHECK(dx == 0 && dy == -1);
    dx = 1; dy = 0; joy::rotateAxes(90, &dx, &dy);  CHECK(dx == 0 && dy == -1);
    dx = 0; dy = 1; joy::rotateAxes(90, &dx, &dy);  CHECK(dx == 1 && dy == 0);
    dx = 1; dy = 0; joy::rotateAxes(270, &dx, &dy); CHECK(dx == 0 && dy == 1);
    dx = 0; dy = 1; joy::rotateAxes(270, &dx, &dy); CHECK(dx == -1 && dy == 0);
    for (int deg = 0; deg < 360; deg += 90) { // 90 then 270 = back where it was
        dx = 3; dy = -7; joy::rotateAxes(deg, &dx, &dy); joy::rotateAxes((360 - deg) % 360, &dx, &dy);
        CHECK(dx == 3 && dy == -7);
    }

    const joy::Config c = {1000, 800, 1600, 300, 120, 40};
    joy::Axis a;
    CHECK(a.update(999, 0, c) == 0);
    CHECK(a.update(1000, 10, c) == 1);  // immediate step
    CHECK(a.update(1200, 100, c) == 0); // before the repeat delay
    CHECK(a.update(1200, 309, c) == 0);
    CHECK(a.update(1200, 310, c) == 1); // first repeat
    CHECK(a.update(1200, 429, c) == 0);
    CHECK(a.update(1200, 430, c) == 1); // normal repeat
    CHECK(a.update(1700, 550, c) == 1);
    CHECK(a.update(1700, 589, c) == 0);
    CHECK(a.update(1700, 590, c) == 1); // fast repeat
    CHECK(a.update(900, 2000, c) == 1); // hysteresis: still pressed at 900
    CHECK(a.update(799, 2010, c) == 0 && a.direction() == 0); // released
    CHECK(a.update(900, 2020, c) == 0); // 900 is below the press threshold
    CHECK(a.update(-1100, 2030, c) == -1);
    CHECK(a.update(1100, 2040, c) == 1); // reversal through the centre
    CHECK(a.update(0, 2050, c) == 0);

    joy::Button b;
    CHECK(!b.update(true, 0, 30));
    CHECK(!b.update(false, 5, 30)); // bounce
    CHECK(!b.update(true, 10, 30));
    CHECK(!b.update(true, 39, 30));
    CHECK(b.update(true, 40, 30));  // one press event
    CHECK(!b.update(true, 100, 30)); // held: no repeat
    CHECK(!b.update(false, 200, 30));
    CHECK(!b.update(false, 230, 30) && !b.isPressed());
    CHECK(!b.update(true, 300, 30));
    CHECK(!b.update(false, 310, 30)); // too short
    CHECK(!b.update(false, 400, 30));
    CHECK(!b.update(true, 500, 30));
    CHECK(b.update(true, 531, 30)); // second press

    // short and long presses (debounce 30 ms, long 800 ms)
    joy::PressButton p;
    CHECK(p.update(true, 0, 30, 800) == joy::PRESS_NONE);
    CHECK(p.update(true, 30, 30, 800) == joy::PRESS_NONE);   // pressed (debounced)
    CHECK(p.update(true, 200, 30, 800) == joy::PRESS_NONE);  // held
    CHECK(p.update(false, 250, 30, 800) == joy::PRESS_NONE); // released, bouncing
    CHECK(p.update(false, 280, 30, 800) == joy::PRESS_SHORT); // release confirmed
    CHECK(p.update(false, 400, 30, 800) == joy::PRESS_NONE);
    CHECK(p.update(true, 1000, 30, 800) == joy::PRESS_NONE);
    CHECK(p.update(true, 1030, 30, 800) == joy::PRESS_NONE);
    CHECK(p.update(true, 1829, 30, 800) == joy::PRESS_NONE);
    CHECK(p.update(true, 1830, 30, 800) == joy::PRESS_LONG); // held 800 ms
    CHECK(p.update(true, 2500, 30, 800) == joy::PRESS_NONE); // only once
    CHECK(p.update(false, 2600, 30, 800) == joy::PRESS_NONE);
    CHECK(p.update(false, 2630, 30, 800) == joy::PRESS_NONE); // no click after a long press
    CHECK(p.update(true, 3000, 30, 800) == joy::PRESS_NONE);
    CHECK(p.update(false, 3010, 30, 800) == joy::PRESS_NONE); // glitch: nothing
    CHECK(p.update(false, 3100, 30, 800) == joy::PRESS_NONE);
}

static void testWindowMode() {
    int x = 0, y = 16;
    vt::WindowMode m(true); // following from boot
    CHECK(m.click(&x, &y) == vt::WindowMode::STAYS && !m.follow && x == 0 && y == 16);
    x = 30; y = 5;                                 // moved by the lever
    CHECK(m.click(&x, &y) == vt::WindowMode::FOLLOWING && m.follow);
    x = 0; y = 16;                                 // following: back on the prompt
    CHECK(m.click(&x, &y) == vt::WindowMode::RESTORED && !m.follow && x == 30 && y == 5);
    CHECK(!m.moved());                             // not following: nothing to stop
    CHECK(m.click(&x, &y) == vt::WindowMode::FOLLOWING);
    CHECK(m.moved() && !m.follow && !m.saved);     // lever while following
    x = 0; y = 16;
    CHECK(m.click(&x, &y) == vt::WindowMode::FOLLOWING); // saved again from here
    CHECK(m.click(&x, &y) == vt::WindowMode::RESTORED && x == 0 && y == 16);
    vt::WindowMode n(false); // DISPLAY_FOLLOW_CURSOR not defined
    CHECK(!n.follow && n.click(&x, &y) == vt::WindowMode::FOLLOWING);
}

// Sequences of ANSI BBSes and the cell colours (TermT<true>)
static uint8_t A(const vt::ColorTerm &t, int x, int y) { return t.attr.get(y, x); }
static std::string crow(const vt::ColorTerm &t, int y) {
    std::string s(t.vterm[y], vt::COLS);
    size_t e = s.find_last_not_of(' ');
    return e == std::string::npos ? std::string() : s.substr(0, e + 1);
}

static void testAnsi() {
    vt::ColorTerm t;
    CHECK(A(t, 0, 0) == vt::ATTR_DEFAULT && A(t, 79, 23) == vt::ATTR_DEFAULT);
    // save/restore (ANSI.SYS), next/previous line, relative moves, HPA
    t.puts("\x1b[5;10H\x1b[s\x1b[1;1HX\x1b[u");
    CHECK(AT(t, 9, 4));
    t.puts("\x1b[2E");
    CHECK(AT(t, 0, 6));
    t.puts("\x1b[3;7H\x1b[F");
    CHECK(AT(t, 0, 1));
    t.puts("\x1b[F\x1b[F");
    CHECK(AT(t, 0, 0));
    t.puts("\x1b[5a\x1b[2e");
    CHECK(AT(t, 5, 2));
    t.puts("\x1b[30`");
    CHECK(AT(t, 29, 2));
    t.puts("\x1b[I");
    CHECK(AT(t, 32, 2));
    t.puts("\x1b[2Z");
    CHECK(AT(t, 16, 2));
    t.puts("\x1b[Z\x1b[Z\x1b[Z");
    CHECK(AT(t, 0, 2));
    // repeat, erase chars
    t.reset();
    t.puts("-\x1b[9b|");
    CHECK(crow(t, 0) == "----------|" && AT(t, 11, 0));
    t.puts("\x1b[1;3H\x1b[4X");
    CHECK(crow(t, 0) == "--    ----|" && AT(t, 2, 0));
    t.puts("\x1b[1;79H\x1b[9X"); // stops at the edge
    CHECK(crow(t, 0) == "--    ----|");
    t.puts("\x1b[1;1H\x1b[200b"); // repeat across the line end: wraps like printing
    CHECK(t.vterm[0][0] == '|' && t.vterm[2][39] == '|' && t.vterm[2][40] == ' ' && AT(t, 40, 2));
    // scroll up/down, the cursor stays
    fill(t);
    t.puts("\x1b[5;5H\x1b[2S");
    CHECK(crow(t, 0) == "ROW 02" && crow(t, 21) == "ROW 23" && crow(t, 22).empty() && AT(t, 4, 4));
    t.puts("\x1b[T");
    CHECK(crow(t, 0).empty() && crow(t, 1) == "ROW 02" && AT(t, 4, 4));
    // private sequences change nothing
    t.reset();
    t.puts("AB\x1b[?25l\x1b[?7h\x1b[>c\x1b[2 q\x1b[?1049h\x1b[=3h");
    CHECK(crow(t, 0) == "AB" && AT(t, 2, 0));
    t.puts("\x1b[?5m");
    CHECK(t.curAttr() == vt::ATTR_DEFAULT);

    // colours
    t.reset();
    t.puts("\x1b[31mR\x1b[1mB\x1b[0mN\x1b[44mW\x1b[0;30;47mM\x1b[m");
    CHECK(crow(t, 0) == "RBNWM");
    CHECK(A(t, 0, 0) == 0x01);                  // red on black
    CHECK(A(t, 1, 0) == 0x09);                  // bold: bright red
    CHECK(A(t, 2, 0) == vt::ATTR_DEFAULT);      // reset
    CHECK(A(t, 3, 0) == (0x87 | 0x40));         // default ink on blue
    CHECK(A(t, 4, 0) == 0x70);                  // black on white (a menu bar)
    CHECK(t.curAttr() == vt::ATTR_DEFAULT);
    t.puts("\x1b[7mI\x1b[27mJ\x1b[1;7mK\x1b[0;33;41;7mL\x1b[0m");
    CHECK(A(t, 5, 0) == 0x70);                  // reverse: default ink becomes white background
    CHECK(A(t, 6, 0) == vt::ATTR_DEFAULT);
    CHECK(A(t, 7, 0) == 0x70);                  // bold + reverse: bright lost in the background
    CHECK(A(t, 8, 0) == 0x31);                  // yellow on red reversed: red on yellow
    t.puts("\x1b[92;103mG\x1b[39mD\x1b[49mE\x1b[0m");
    CHECK(A(t, 9, 0) == (0x0A | 0x30));         // bright green, background 103 -> yellow
    CHECK(A(t, 10, 0) == (0x87 | 0x30)); // default ink again (not bold): 7
    CHECK(A(t, 11, 0) == vt::ATTR_DEFAULT);
    t.puts("\x1b[38;5;196mx\x1b[38;5;21mx\x1b[48;5;46mx\x1b[38;5;244mx\x1b[38;5;9mx\x1b[0m");
    CHECK(vt::attrFg(A(t, 12, 0)) == 9 && vt::attrFg(A(t, 13, 0)) == 12);  // bright red, bright blue
    CHECK(vt::attrBg(A(t, 14, 0)) == 2);        // background: nearest dark colour, green
    CHECK(vt::attrFg(A(t, 15, 0)) == 8 || vt::attrFg(A(t, 15, 0)) == 7); // grey
    CHECK(vt::attrFg(A(t, 16, 0)) == 9);
    t.puts("\x1b[38;2;255;255;0;48;2;0;0;170my\x1b[38:2:0:170:0mz\x1b[0m");
    CHECK(A(t, 17, 0) == (0x0B | 0x40));        // RGB: bright yellow on blue
    CHECK(A(t, 18, 0) == 0x42);                 // ':' form, the background stays
    t.puts("\x1b[38;7mq\x1b[0m");               // malformed: ignored from there
    CHECK(A(t, 19, 0) == vt::ATTR_DEFAULT);
    t.puts("\x1b[4;5;2;8;9mu\x1b[0m");          // underline, blink...: ignored
    CHECK(A(t, 20, 0) == vt::ATTR_DEFAULT);
    // erasing uses the current background, with the default ink
    t.reset();
    t.puts("ABCDEF\x1b[44m\x1b[1;3H\x1b[K");
    CHECK(crow(t, 0) == "AB" && A(t, 1, 0) == vt::ATTR_DEFAULT && A(t, 2, 0) == 0xC7 && A(t, 79, 0) == 0xC7);
    t.puts("\x1b[41m\x1b[2J");
    CHECK(A(t, 0, 0) == 0x97 && A(t, 79, 23) == 0x97);
    t.puts("\x1b[0m\x1b[1;1HXYZ\x1b[1;1H\x1b[P");
    CHECK(crow(t, 0) == "YZ" && A(t, 0, 0) == vt::ATTR_DEFAULT && A(t, 79, 0) == vt::ATTR_DEFAULT);
    t.puts("\x1b[42m\x1b[@");
    CHECK(crow(t, 0) == " YZ" && A(t, 0, 0) == 0xA7 && A(t, 1, 0) == vt::ATTR_DEFAULT);
    t.puts("\x1b[24;1H\n");                     // scrolling: the new line has the background
    CHECK(A(t, 0, 23) == 0xA7 && A(t, 0, 22) == 0x97);
    t.puts("\x1a");                             // ^Z: plain clear
    CHECK(A(t, 0, 0) == vt::ATTR_DEFAULT && A(t, 0, 23) == vt::ATTR_DEFAULT);
    t.puts("\x1b[0;33m\x1b" "7\x1b[0m\x1b" "8C");  // ESC 7/8 keep the colours, ESC [ s/u do not
    CHECK(A(t, 0, 0) == 0x03);
    t.puts("\x1b[s\x1b[35m\x1b[uD");
    CHECK(A(t, 1, 0) == 0x05);
    t.puts("\x1b" "c");
    CHECK(t.curAttr() == vt::ATTR_DEFAULT && A(t, 0, 0) == vt::ATTR_DEFAULT);
    // line insert/delete carry the colours
    t.puts("\x1b[31mA\r\n\x1b[32mB\x1b[1;1H\x1b[0m\x1b[L");
    CHECK(crow(t, 1) == "A" && A(t, 0, 1) == 0x01 && A(t, 0, 2) == 0x02 && A(t, 0, 0) == vt::ATTR_DEFAULT);
    t.puts("\x1b[M\x1b[M");
    CHECK(crow(t, 0) == "B" && A(t, 0, 0) == 0x02);
    // the telnet copy keeps no colours and parses the same
    vt::Term p;
    p.puts("\x1b[1;31;44mAB\x1b[38;5;196;48;2;1;2;3mC\x1b[0m\x1b[3bD");
    CHECK(row(p, 0) == "ABCCCCD" && p.attr.get(0, 0) == vt::ATTR_DEFAULT);
    CHECK(sizeof(vt::Term) + 1900 <= sizeof(vt::ColorTerm));
    // VT100 line drawing (ZMC's frames): stored as code page 437
    t.reset();
    t.puts("\x1b(0lqqk\x1b(B lqk\r\n\x1b(0x\x1b(Bab\x1b(0x a`f~_\r\n\x1b(0mq\x1b[3bj\x1b(B");
    CHECK(memcmp(t.vterm[0], "\xda\xc4\xc4\xbf lqk", 8) == 0);
    CHECK(memcmp(t.vterm[1], "\xb3" "ab\xb3 \xb1\xfe\xf8\xfa ", 10) == 0);
    CHECK(memcmp(t.vterm[2], "\xc0\xc4\xc4\xc4\xc4\xd9", 6) == 0);
    t.puts("\x1b)0x\x0ex\x0fx\x1b" "c");           // G1 with SO/SI
    t.puts("\x1b)0x\x0ex\x0fx");
    CHECK(memcmp(t.vterm[0], "x\xb3x", 3) == 0);
    t.puts("\x1b(0\x1b" "7\x1b(B\x1b" "8q\x1b[sx");  // ESC 7/8 keep the set
    CHECK((uint8_t)t.vterm[0][3] == 0xC4 && (uint8_t)t.vterm[0][4] == 0xB3);
    t.puts("\x1b(B");
    vt::Term z; // the telnet copy too: its redraw then shows frames
    z.puts("\x1b(0lqk\x1b(Bx");
    CHECK(memcmp(z.vterm[0], "\xda\xc4\xbfx", 4) == 0);

    // strings and other sequences of BBSes: nothing on the screen
    t.reset();
    t.puts("A\x1b]0;title\x07" "B\x1b_SyncTERM:Q;JXL\x1b\\C\x1bPq#0;2;0;0;0\x1b\\D\x1b^pm\x1b\\E\x1bXsos\x07" "F");
    CHECK(crow(t, 0) == "ABCDEF");
    t.puts("\x1b#8G\x1b F\x1b*0H\x1b%GI\x1b>J\x1b=\x1b[0mK");
    CHECK(crow(t, 0) == "ABCDEFGHIJK" && t.curAttr() == vt::ATTR_DEFAULT);
    t.puts("\x1b]2;x\x1b[31mL\x1b[0m"); // OSC cut by a new sequence: that one runs
    CHECK(crow(t, 0) == "ABCDEFGHIJKL" && A(t, 11, 0) == 0x01);
    t.puts("\x1b=%%M");                 // ADM-3A ESC = still works
    CHECK(t.vterm[5][5] == 'M');
    // scrolling region (animations, status lines)
    fill(t);
    t.puts("\x1b[5;10r");
    CHECK(AT(t, 0, 0));
    t.puts("\x1b[10;1H\nX");          // LF at the bottom margin: rows 5-10 scroll
    CHECK(crow(t, 3) == "ROW 03" && crow(t, 4) == "ROW 05" && crow(t, 8) == "ROW 09" && crow(t, 9) == "X");
    CHECK(crow(t, 10) == "ROW 10" && crow(t, 23) == "ROW 23");
    t.puts("\x1b[5;1H\x1bM");         // reverse index at the top margin
    CHECK(crow(t, 4).empty() && crow(t, 5) == "ROW 05" && crow(t, 9) == "ROW 09" && crow(t, 10) == "ROW 10");
    t.puts("\x1b[2S");
    CHECK(crow(t, 4) == "ROW 06" && crow(t, 8).empty() && crow(t, 9).empty() && crow(t, 3) == "ROW 03");
    t.puts("\x1b[T");
    CHECK(crow(t, 4).empty() && crow(t, 5) == "ROW 06");
    t.puts("\x1b[7;1H\x1b[L");        // insert line: the region's last row goes
    CHECK(crow(t, 6).empty() && crow(t, 10) == "ROW 10");
    t.puts("\x1b[20;1H\x1b[L");       // outside the region: nothing
    CHECK(crow(t, 19) == "ROW 19");
    t.puts("\x1b[24;1H\n\n");          // below the region at the last row: no scroll
    CHECK(crow(t, 23) == "ROW 23" && crow(t, 0) == "ROW 00");
    t.puts("\x1b[r\x1b[24;1H\n");     // whole screen again
    CHECK(crow(t, 0) == "ROW 01" && crow(t, 23).empty());
    t.puts("\x1b[5;3r\x1b[24;1H\n");  // invalid region: unchanged
    CHECK(crow(t, 0) == "ROW 02");

    // nearest colours
    CHECK(vt::nearest16(255, 0, 0, false) == 9 && vt::nearest16(160, 0, 0, false) == 1);
    CHECK(vt::nearest16(0, 0, 170, false) == 4 && vt::nearest16(85, 255, 255, false) == 14);
    CHECK(vt::nearest16(85, 85, 85, false) == 8 && vt::nearest16(170, 170, 170, false) == 7);
    CHECK(vt::nearest16(20, 20, 20, false) == 0 && vt::nearest16(250, 250, 250, false) == 15);
    CHECK(vt::nearest16(255, 255, 255, true) == 7 && vt::colour256(15, true) == 7);
    CHECK(vt::nearest16(255, 0, 0, true) == 1 && vt::nearest16(85, 85, 85, true) == 0);
    CHECK(vt::colour256(16, false) == 0 && vt::colour256(231, false) == 15 && vt::colour256(232, false) == 0);
}

// renderAnsi(): replayed into a fresh terminal it gives back the same screen
static bool sameScreen(const vt::Term &a, const vt::Term &b) {
    return memcmp(a.vterm, b.vterm, sizeof a.vterm) == 0 && a.cursorX == b.cursorX && a.cursorY == b.cursorY;
}
static bool replayOk(const vt::Term &t, size_t *len) {
    static char buf[vt::REPLAY_MAX];
    size_t n = vt::renderAnsi(t, buf, sizeof buf);
    *len = n;
    if (n == 0 || n > sizeof buf || buf[n - 1] == '\n')
        return false;
    vt::Term r;
    r.puts("garbage that must be cleared\r\n\x1b[5;5Hxx");
    for (size_t i = 0; i < n; ++i)
        r.put((uint8_t)buf[i]);
    return sameScreen(t, r);
}

static void testReplay() {
    size_t n;
    vt::Term t;
    CHECK(replayOk(t, &n) && n == 7 + 6); // empty: clear + ESC[1;1H
    t.puts("RunCPM Version 6.9\r\n\r\nA0>");
    CHECK(replayOk(t, &n));
    t.puts("DIR\r\nA: ASM      COM : BDOS     COM\r\nA0>");
    CHECK(replayOk(t, &n));
    vt::Term f; // full screen, cursor at the bottom right (deferred wrap)
    for (int i = 0; i < vt::ROWS * vt::COLS; ++i)
        f.put((uint8_t)('A' + i % 26));
    CHECK(replayOk(f, &n) && n <= vt::REPLAY_MAX);
    vt::Term m; // text only in the middle, cursor far away
    m.puts("\x1b[12;40HMIDDLE\x1b[3;7H");
    CHECK(replayOk(m, &n));
    vt::Term e; // trailing spaces and a cursor after them
    e.puts("A0>   ");
    CHECK(replayOk(e, &n) && e.cursorX == 6);
    char small[16];
    CHECK(vt::renderAnsi(t, small, sizeof small) == 0);
}

// ST7789 colours of a cell: bold in the default ink gets its own colour
// (TE and Turbo Pascal highlight with ESC [ 1 m, no colour).
static void testColourMap() {
    CHECK(dcolour::boldInk(0x07E0) == 0xFFFF); // green ink: bold in white
    CHECK(dcolour::boldInk(0xFFFF) == 0xFFE0); // white ink: bold in yellow
    static dcolour::Map m;
    m.begin(0x07E0, 0x0000);
    vt::TermT<true> t;
    t.puts("N\x1b[1mB\x1b[0mN\x1b[1;31mR\x1b[0m\x1b[1;44mb\x1b[0m\x1b[1;7mV\x1b[0m");
    uint16_t fg, bg;
    m.colours(t.attr.get(0, 0), &fg, &bg);
    CHECK(fg == 0x07E0 && bg == 0x0000);                // normal: FG
    m.colours(t.attr.get(0, 1), &fg, &bg);
    CHECK(fg == 0xFFFF && bg == 0x0000);                // bold: white
    m.colours(t.attr.get(0, 2), &fg, &bg);
    CHECK(fg == 0x07E0);                                // back to normal
    m.colours(t.attr.get(0, 3), &fg, &bg);
    CHECK(fg == dcolour::ansi565[9]);                   // bold red: bright red, as before
    m.colours(t.attr.get(0, 4), &fg, &bg);
    CHECK(fg == 0xFFFF && bg == dcolour::ansi565[4]);   // bold on blue
    m.colours(t.attr.get(0, 5), &fg, &bg);
    CHECK(fg == 0x0000 && bg == dcolour::ansi565[7]);   // bold + reverse: unchanged
    m.begin(0x07E0, 0x0000, 0x87F0);                    // DISPLAY_ST7789_FG_BOLD
    m.colours(t.attr.get(0, 1), &fg, &bg);
    CHECK(fg == 0x87F0);
    m.colours(vt::ATTR_DEFAULT, &fg, &bg);
    CHECK(fg == 0x07E0 && bg == 0x0000);
}

int main() {
    testVterm();
    testColourMap();
    testAnsi();
    testReplay();
    testJoystick();
    testWindowMode();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
