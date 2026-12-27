#ifndef TELNET_PROTO_H
#define TELNET_PROTO_H

// Telnet (RFC 854/855/858/857) protocol filter for the RunCPM telnet console.
//
// Pure C++ with no Arduino dependencies, so it can be unit tested on a host
// with g++ (see tests/telnet/). The console layer (console_telnet.h) feeds
// every byte received from the socket into TelnetParser::feed() and gets back:
//   - zero or one byte for the CP/M console input, and
//   - zero or three bytes to send back to the client (option negotiation).
//
// Behaviour:
//   IAC IAC                -> literal 0xFF
//   IAC IP                 -> Ctrl-C (0x03)
//   IAC SB ... IAC SE      -> discarded (IAC IAC inside SB is an escaped 0xFF)
//   IAC NOP/DM/BRK/AO/...  -> ignored
//   IAC DO   ECHO|SGA      -> accepted (WILL sent once if we were not already on)
//   IAC DO   other         -> IAC WONT other
//   IAC WILL SGA           -> accepted (DO sent once if not already on)
//   IAC WILL other         -> IAC DONT other
//   IAC DONT x / WONT x    -> acknowledged once if the option was on, else ignored
//   CR LF, CR NUL          -> CR
//
// Output: telnetEscape() doubles 0xFF.

#include <stddef.h>
#include <stdint.h>

namespace telnet {

enum : uint8_t {
    SE = 240,   // end of subnegotiation
    NOP = 241,
    DM = 242,   // data mark
    BRK = 243,
    IP = 244,   // interrupt process
    AO = 245,
    AYT = 246,
    EC = 247,
    EL = 248,
    GA = 249,
    SB = 250,   // start of subnegotiation
    WILL = 251,
    WONT = 252,
    DO = 253,
    DONT = 254,
    IAC = 255,
};

enum : uint8_t {
    OPT_ECHO = 1,
    OPT_SGA = 3,   // suppress go ahead
};

static const uint8_t CTRL_C = 0x03;
static const uint8_t CR = 0x0D;
static const uint8_t LF = 0x0A;
static const uint8_t NUL = 0x00;

// Negotiation sent by the server as soon as a client connects:
// server echoes, character-at-a-time mode (SGA both ways).
static const uint8_t kInitialNegotiation[] = {
    IAC, WILL, OPT_ECHO,
    IAC, WILL, OPT_SGA,
    IAC, DO, OPT_SGA,
};

class TelnetParser {
public:
    TelnetParser() { reset(); }

    // Call on every new connection. Assumes kInitialNegotiation has been
    // (or is being) sent, so ECHO/SGA are considered already requested.
    void reset() {
        state_ = S_DATA;
        usEcho_ = true;
        usSga_ = true;
        himSga_ = true;
    }

    // Feeds one received byte.
    // Returns true when *data holds a byte for the CP/M console.
    // Writes up to 3 bytes to reply[] and sets *replyLen (0 if nothing to send).
    bool feed(uint8_t b, uint8_t *data, uint8_t reply[3], size_t *replyLen) {
        *replyLen = 0;
        switch (state_) {
        case S_CR:
            state_ = S_DATA;
            if (b == LF || b == NUL)
                return false; // CR LF / CR NUL -> single CR (already delivered)
            // any other byte: process as normal data below
            /* fall through */
        case S_DATA:
            if (b == IAC) {
                state_ = S_IAC;
                return false;
            }
            if (b == CR)
                state_ = S_CR;
            *data = b;
            return true;

        case S_IAC:
            state_ = S_DATA;
            switch (b) {
            case IAC:
                *data = IAC; // escaped literal 0xFF
                return true;
            case IP:
                *data = CTRL_C;
                return true;
            case WILL: state_ = S_WILL; return false;
            case WONT: state_ = S_WONT; return false;
            case DO:   state_ = S_DO;   return false;
            case DONT: state_ = S_DONT; return false;
            case SB:   state_ = S_SB;   return false;
            default:
                return false; // NOP, DM, BRK, AO, AYT, EC, EL, GA, SE: ignored
            }

        case S_WILL:
            state_ = S_DATA;
            if (b == OPT_SGA) {
                if (!himSga_) {
                    himSga_ = true;
                    setReply(reply, replyLen, DO, b);
                }
            } else {
                setReply(reply, replyLen, DONT, b);
            }
            return false;

        case S_WONT:
            state_ = S_DATA;
            if (b == OPT_SGA && himSga_) {
                himSga_ = false;
                setReply(reply, replyLen, DONT, b);
            }
            return false;

        case S_DO:
            state_ = S_DATA;
            if (b == OPT_ECHO) {
                if (!usEcho_) {
                    usEcho_ = true;
                    setReply(reply, replyLen, WILL, b);
                }
            } else if (b == OPT_SGA) {
                if (!usSga_) {
                    usSga_ = true;
                    setReply(reply, replyLen, WILL, b);
                }
            } else {
                setReply(reply, replyLen, WONT, b);
            }
            return false;

        case S_DONT:
            state_ = S_DATA;
            if (b == OPT_ECHO && usEcho_) {
                usEcho_ = false;
                setReply(reply, replyLen, WONT, b);
            } else if (b == OPT_SGA && usSga_) {
                usSga_ = false;
                setReply(reply, replyLen, WONT, b);
            }
            return false;

        case S_SB:
            if (b == IAC)
                state_ = S_SB_IAC;
            return false;

        case S_SB_IAC:
            // IAC SE ends the subnegotiation; IAC IAC is an escaped 0xFF inside it.
            // Anything else is a protocol error: stay in SB until a proper IAC SE.
            state_ = (b == SE) ? S_DATA : S_SB;
            return false;
        }
        state_ = S_DATA;
        return false;
    }

    // State of the options, mainly for tests and diagnostics.
    bool localEcho() const { return !usEcho_; }
    bool usEcho() const { return usEcho_; }
    bool usSga() const { return usSga_; }
    bool himSga() const { return himSga_; }
    bool idle() const { return state_ == S_DATA; }

private:
    enum State : uint8_t {
        S_DATA,
        S_CR,
        S_IAC,
        S_WILL,
        S_WONT,
        S_DO,
        S_DONT,
        S_SB,
        S_SB_IAC,
    };

    static void setReply(uint8_t reply[3], size_t *len, uint8_t cmd, uint8_t opt) {
        reply[0] = IAC;
        reply[1] = cmd;
        reply[2] = opt;
        *len = 3;
    }

    State state_;
    bool usEcho_;
    bool usSga_;
    bool himSga_;
};

// Escapes one output byte. Writes 1 or 2 bytes to out[] and returns the count.
static inline size_t telnetEscape(uint8_t b, uint8_t out[2]) {
    out[0] = b;
    if (b == IAC) {
        out[1] = IAC;
        return 2;
    }
    return 1;
}

} // namespace telnet

#endif // TELNET_PROTO_H
