#ifndef HTTP_PATH_H
#define HTTP_PATH_H

// URL -> SD path mapping for the HTTP file server (http_files.h).
// Pure C++ with no Arduino dependencies: unit tested on the host (tests/http/).
//
//   /                 -> HPATH_ROOT   (list of drives)
//   /A  or /A/        -> HPATH_DRIVE  "A"       (list of user areas)
//   /A/0 or /A/0/     -> HPATH_USER   "A/0"     (list of files)
//   /A/0/PIP.COM      -> HPATH_FILE   "A/0/PIP.COM"
//
// Drive A..P and user area 0..9/A..F are upper-cased. The file name is
// percent-decoded, upper-cased and must be a CP/M 8.3 name: anything else
// (other characters, "..", extra path levels) is rejected. A query string
// ("?...") is ignored.

#include <stddef.h>

enum HttpPathKind {
    HPATH_INVALID = 0,
    HPATH_ROOT,
    HPATH_DRIVE,
    HPATH_USER,
    HPATH_FILE,
};

static inline int httpHexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static inline char httpUpper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

// Characters accepted in a CP/M file name component (besides the single '.').
static inline bool httpNameChar(char c) {
    if (c <= ' ' || c > '~')   // no controls, no space at all, no 8-bit
        return false;
    switch (c) {
    case '<': case '>': case '.': case ',': case ';': case ':': case '=':
    case '?': case '*': case '[': case ']': case '/': case '\\': case '"':
    case '|': case '%':
        return false;
    default:
        return true;
    }
}

// Copies name to out upper-cased if it is a CP/M 8.3 file name (1-8 chars,
// optional '.' and 1-3 chars, no wildcards or separators). Returns false
// otherwise. out must hold at least 13 bytes.
static inline bool httpCpmName(const char *name, char *out, size_t outSize) {
    if (!name || !out || outSize < 13)
        return false;
    size_t base = 0, ext = 0, o = 0;
    bool dot = false;
    for (const char *p = name; *p; ++p) {
        char c = httpUpper(*p);
        if (c == '.') {
            if (dot || base == 0)
                return false;
            dot = true;
        } else if (!httpNameChar(c)) {
            return false;
        } else if (dot) {
            if (++ext > 3)
                return false;
        } else if (++base > 8) {
            return false;
        }
        out[o++] = c;
    }
    if (base == 0 || (dot && ext == 0))
        return false;
    out[o] = 0;
    return true;
}

// File name sent by a browser with an upload: anything up to the last '/' or
// '\\' (a path, from old browsers) is dropped, the rest must be a CP/M 8.3
// name and is upper-cased into out (at least 13 bytes).
static inline bool httpUploadName(const char *browserName, char *out, size_t outSize) {
    if (!browserName)
        return false;
    const char *base = browserName;
    for (const char *p = browserName; *p; ++p)
        if (*p == '/' || *p == '\\')
            base = p + 1;
    return httpCpmName(base, out, outSize);
}

// Parses uri. On success writes the SD path (no leading '/') to out and
// returns its kind. out must hold at least 17 bytes ("A/0/NNNNNNNN.EEE").
static inline HttpPathKind httpParsePath(const char *uri, char *out, size_t outSize) {
    if (!uri || !out || outSize < 17 || uri[0] != '/')
        return HPATH_INVALID;
    out[0] = 0;

    // Copy the path part (before '?'), percent-decoding it.
    char path[64];
    size_t n = 0;
    for (const char *p = uri; *p && *p != '?'; ++p) {
        char c = *p;
        if (c == '%') {
            int h = httpHexVal(p[1]);
            int l = h < 0 ? -1 : httpHexVal(p[2]);
            if (l < 0)
                return HPATH_INVALID;
            c = (char)(h * 16 + l);
            p += 2;
        }
        if (c == 0 || n + 1 >= sizeof(path))
            return HPATH_INVALID;
        path[n++] = c;
    }
    path[n] = 0;

    if (n == 1)
        return HPATH_ROOT;

    // Drive letter
    char drive = httpUpper(path[1]);
    if (drive < 'A' || drive > 'P')
        return HPATH_INVALID;
    if (n == 2 || (n == 3 && path[2] == '/')) {
        out[0] = drive;
        out[1] = 0;
        return HPATH_DRIVE;
    }
    if (path[2] != '/' || n < 4)
        return HPATH_INVALID;

    // User area
    char user = httpUpper(path[3]);
    if (!((user >= '0' && user <= '9') || (user >= 'A' && user <= 'F')))
        return HPATH_INVALID;
    out[0] = drive;
    out[1] = '/';
    out[2] = user;
    out[3] = 0;
    if (n == 4 || (n == 5 && path[4] == '/'))
        return HPATH_USER;
    if (path[4] != '/')
        return HPATH_INVALID;

    // File name: 1-8 chars, optional '.' and 1-3 chars
    out[3] = '/';
    if (!httpCpmName(path + 5, out + 4, outSize - 4))
        return HPATH_INVALID;
    return HPATH_FILE;
}

#endif // HTTP_PATH_H
