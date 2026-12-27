// Host unit test for RunCPM/telnet_proto.h (no Arduino needed).
// Build and run:  make -C tests/telnet
#include "../../RunCPM/telnet_proto.h"
#include "../../RunCPM/cp437.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace telnet;
typedef std::vector<uint8_t> Bytes;

static int failures = 0;
static int checks = 0;

struct Result {
    Bytes data;    // bytes delivered to CP/M
    Bytes replies; // bytes sent back to the client
};

static Result run(TelnetParser &p, const Bytes &in) {
    Result r;
    for (uint8_t b : in) {
        uint8_t d;
        uint8_t rep[3];
        size_t n;
        if (p.feed(b, &d, rep, &n))
            r.data.push_back(d);
        r.replies.insert(r.replies.end(), rep, rep + n);
    }
    return r;
}

static std::string hex(const Bytes &b) {
    std::string s;
    char buf[4];
    for (uint8_t c : b) {
        snprintf(buf, sizeof buf, "%02X ", c);
        s += buf;
    }
    return s.empty() ? "(empty)" : s;
}

#define EXPECT_BYTES(what, got, exp)                                                     \
    do {                                                                                 \
        ++checks;                                                                        \
        if ((got) != (exp)) {                                                            \
            ++failures;                                                                  \
            printf("FAIL %s:%d %s\n  got:      %s\n  expected: %s\n", __FILE__, __LINE__, \
                   what, hex(got).c_str(), hex(exp).c_str());                            \
        }                                                                                \
    } while (0)

#define EXPECT_TRUE(what, cond)                                       \
    do {                                                              \
        ++checks;                                                     \
        if (!(cond)) {                                                \
            ++failures;                                               \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, what);      \
        }                                                             \
    } while (0)

static void test_plain_data() {
    TelnetParser p;
    Result r = run(p, {'D', 'I', 'R', 0x08, 0x7F, 0x03});
    EXPECT_BYTES("plain data passes through", r.data, Bytes({'D', 'I', 'R', 0x08, 0x7F, 0x03}));
    EXPECT_BYTES("no replies for plain data", r.replies, Bytes());
}

static void test_iac_iac() {
    TelnetParser p;
    Result r = run(p, {'A', IAC, IAC, 'B'});
    EXPECT_BYTES("IAC IAC -> 0xFF", r.data, Bytes({'A', 0xFF, 'B'}));
    EXPECT_BYTES("IAC IAC no reply", r.replies, Bytes());
    EXPECT_TRUE("parser idle after IAC IAC", p.idle());

    uint8_t out[2];
    size_t n = telnetEscape(0xFF, out);
    EXPECT_TRUE("escape 0xFF -> 2 bytes", n == 2 && out[0] == 0xFF && out[1] == 0xFF);
    n = telnetEscape('x', out);
    EXPECT_TRUE("escape 'x' -> 1 byte", n == 1 && out[0] == 'x');
}

static void test_iac_ip() {
    TelnetParser p;
    Result r = run(p, {'1', IAC, IP, '2'});
    EXPECT_BYTES("IAC IP -> Ctrl-C", r.data, Bytes({'1', 0x03, '2'}));
    EXPECT_BYTES("IAC IP no reply", r.replies, Bytes());
}

static void test_ignored_commands() {
    TelnetParser p;
    Result r = run(p, {IAC, NOP, 'a', IAC, AYT, IAC, GA, IAC, DM, 'b', IAC, BRK});
    EXPECT_BYTES("NOP/AYT/GA/DM/BRK ignored", r.data, Bytes({'a', 'b'}));
    EXPECT_BYTES("no replies", r.replies, Bytes());
}

static void test_will_do_refused() {
    TelnetParser p;
    // What Linux netkit telnet typically sends after our initial negotiation.
    Result r = run(p, {
        IAC, DO, OPT_ECHO,   // accepted (already WILL)
        IAC, DO, OPT_SGA,    // accepted
        IAC, WILL, OPT_SGA,  // accepted (already DO)
        IAC, WILL, 24,       // TERMINAL-TYPE -> DONT
        IAC, WILL, 31,       // NAWS -> DONT
        IAC, WILL, 32,       // TSPEED -> DONT
        IAC, WILL, 33,       // LFLOW -> DONT
        IAC, WILL, 39,       // NEW-ENVIRON -> DONT
        IAC, DO, 5,          // STATUS -> WONT
        IAC, DO, 0,          // BINARY -> WONT
        IAC, WILL, 34,       // LINEMODE -> DONT
        'x',
    });
    EXPECT_BYTES("data after negotiation", r.data, Bytes({'x'}));
    EXPECT_BYTES("refusals", r.replies, Bytes({
        IAC, DONT, 24,
        IAC, DONT, 31,
        IAC, DONT, 32,
        IAC, DONT, 33,
        IAC, DONT, 39,
        IAC, WONT, 5,
        IAC, WONT, 0,
        IAC, DONT, 34,
    }));
    EXPECT_TRUE("server echo on", p.usEcho());
    EXPECT_TRUE("SGA on both sides", p.usSga() && p.himSga());
}

static void test_dont_wont_ack_once() {
    TelnetParser p;
    Result r = run(p, {IAC, DONT, OPT_ECHO, IAC, DONT, OPT_ECHO, IAC, WONT, OPT_SGA, IAC, WONT, OPT_SGA,
                       IAC, WONT, 24, IAC, DONT, 77});
    EXPECT_BYTES("DONT/WONT acknowledged exactly once, unknown ignored", r.replies,
                 Bytes({IAC, WONT, OPT_ECHO, IAC, DONT, OPT_SGA}));
    EXPECT_TRUE("echo now off", !p.usEcho());
    // Client asks again: we re-enable and confirm once.
    r = run(p, {IAC, DO, OPT_ECHO, IAC, DO, OPT_ECHO});
    EXPECT_BYTES("DO ECHO re-enabled once", r.replies, Bytes({IAC, WILL, OPT_ECHO}));
}

static void test_subnegotiation() {
    TelnetParser p;
    // IAC SB NAWS 0 80 0 24 IAC SE, with an escaped 0xFF in the payload.
    Result r = run(p, {'a', IAC, SB, 31, 0, 80, IAC, IAC, 0, 24, IAC, SE, 'b',
                       IAC, SB, 24, 0, 'V', 'T', '1', '0', '0', IAC, SE, 'c'});
    EXPECT_BYTES("SB...SE discarded", r.data, Bytes({'a', 'b', 'c'}));
    EXPECT_BYTES("SB no replies", r.replies, Bytes());
    EXPECT_TRUE("idle after SE", p.idle());

    // A bare SE byte (240) inside SB without IAC must not end it.
    r = run(p, {IAC, SB, 1, SE, 'z', IAC, SE, 'k'});
    EXPECT_BYTES("bare SE inside SB", r.data, Bytes({'k'}));

    // Subnegotiation split across feeds (as with TCP segments).
    r = run(p, {IAC, SB, 31, 0});
    EXPECT_BYTES("partial SB first half", r.data, Bytes());
    r = run(p, {80, IAC});
    EXPECT_BYTES("partial SB second", r.data, Bytes());
    r = run(p, {SE, 'q'});
    EXPECT_BYTES("partial SB done", r.data, Bytes({'q'}));
}

static void test_cr_handling() {
    TelnetParser p;
    Result r = run(p, {'A', CR, LF, 'B', CR, NUL, 'C', CR, 'D'});
    EXPECT_BYTES("CR LF / CR NUL -> CR, bare CR kept", r.data, Bytes({'A', CR, 'B', CR, 'C', CR, 'D'}));

    r = run(p, {CR, CR, LF, LF});
    EXPECT_BYTES("CR CR LF LF", r.data, Bytes({CR, CR, LF}));

    // CR followed by an IAC sequence: the IAC must still be interpreted.
    r = run(p, {CR, IAC, IAC, CR, IAC, IP});
    EXPECT_BYTES("CR then IAC IAC / IAC IP", r.data, Bytes({CR, 0xFF, CR, 0x03}));

    // CR at the end of one segment, LF at the start of the next.
    r = run(p, {'x', CR});
    EXPECT_BYTES("split CR", r.data, Bytes({'x', CR}));
    r = run(p, {LF, 'y'});
    EXPECT_BYTES("split LF swallowed", r.data, Bytes({'y'}));

    // A lone LF (not after CR) is passed through.
    r = run(p, {LF});
    EXPECT_BYTES("lone LF", r.data, Bytes({LF}));
}

static void test_reset() {
    TelnetParser p;
    run(p, {IAC, SB, 24});               // left in the middle of a subnegotiation
    run(p, {IAC, DONT, OPT_ECHO});
    p.reset();                            // new client
    Result r = run(p, {'o', 'k'});
    EXPECT_BYTES("reset clears state", r.data, Bytes({'o', 'k'}));
    EXPECT_TRUE("reset restores echo", p.usEcho());
}

static void test_initial_negotiation() {
    Bytes exp = {IAC, WILL, OPT_ECHO, IAC, WILL, OPT_SGA, IAC, DO, OPT_SGA};
    Bytes got(kInitialNegotiation, kInitialNegotiation + sizeof kInitialNegotiation);
    EXPECT_BYTES("initial negotiation", got, exp);
}

// cp437.h: console bytes 80h-FFh <-> UTF-8
static std::string utf8(uint8_t b) {
    uint8_t o[3];
    size_t n = cp437::toUtf8(b, o);
    return std::string((const char *)o, n);
}

static Bytes keys(const std::string &in) {
    cp437::FromUtf8 d;
    Bytes r;
    for (unsigned char c : in) {
        uint8_t o;
        if (d.feed(c, &o))
            r.push_back(o);
    }
    return r;
}

#define CHECK(cond) EXPECT_TRUE(#cond, cond)

static void test_cp437() {
    CHECK(utf8('A') == "A" && utf8(0x1B) == "\x1b");
    CHECK(utf8(0xDA) == "\u250c" && utf8(0xC4) == "\u2500" && utf8(0xBF) == "\u2510"); // frame
    CHECK(utf8(0x82) == "\u00e9" && utf8(0xFF) == "\u00a0" && utf8(0xB0) == "\u2591");
    bool noIac = true, round = true;
    for (int b = 0; b < 256; ++b) {
        std::string u = utf8((uint8_t)b);
        if (u.find('\xff') != std::string::npos)
            noIac = false; // nothing to escape for telnet
        Bytes k = keys(u);
        if (k.size() != 1 || k[0] != b)
            round = false; // what is shown comes back as the same byte
    }
    CHECK(noIac);
    CHECK(round);
    CHECK(keys("\u00e8 \u20ac") == Bytes({0x8A, ' ', '?'})); // e grave; euro: not in CP437
    CHECK(keys("\xe2\x94") .empty());                         // half a character: wait
    CHECK(keys("\xe2" "A\x80" "Z") == Bytes({'A', '?', 'Z'}));      // broken sequences
    CHECK(keys("\U0001F600!") == Bytes({'?', '!'}));           // 4-byte UTF-8
}

int main() {
    test_plain_data();
    test_iac_iac();
    test_iac_ip();
    test_ignored_commands();
    test_will_do_refused();
    test_dont_wont_ack_once();
    test_subnegotiation();
    test_cr_handling();
    test_reset();
    test_initial_negotiation();
    test_cp437();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
