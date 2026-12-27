// Host unit test for RunCPM/http_path.h (no Arduino needed).
// Build and run:  make -C tests/http
#include "../../RunCPM/http_path.h"

#include <cstdio>
#include <cstring>

static int failures = 0;
static int checks = 0;

static void expect(const char *uri, HttpPathKind kind, const char *path, int line) {
    char out[17];
    memset(out, 'x', sizeof out);
    HttpPathKind k = httpParsePath(uri, out, sizeof out);
    ++checks;
    bool ok = (k == kind) && (kind == HPATH_INVALID || kind == HPATH_ROOT || strcmp(out, path) == 0);
    if (!ok) {
        ++failures;
        printf("FAIL line %d: uri \"%s\" -> kind %d path \"%s\", expected kind %d path \"%s\"\n", line, uri,
               (int)k, (k == HPATH_INVALID || k == HPATH_ROOT) ? "" : out, (int)kind, path ? path : "");
    }
}
#define EXPECT(uri, kind, path) expect(uri, kind, path, __LINE__)

// Upload file names: expected NULL = refused.
static void expectName(const char *browserName, const char *name, int line) {
    char out[13];
    memset(out, 'x', sizeof out);
    bool ok = httpUploadName(browserName, out, sizeof out);
    ++checks;
    bool good = name ? (ok && strcmp(out, name) == 0) : !ok;
    if (!good) {
        ++failures;
        printf("FAIL line %d: upload name \"%s\" -> %s \"%s\", expected %s\n", line, browserName ? browserName : "(null)",
               ok ? "accepted" : "refused", ok ? out : "", name ? name : "refused");
    }
}
#define EXPECT_NAME(in, name) expectName(in, name, __LINE__)

int main() {
    // root, drives, user areas
    EXPECT("/", HPATH_ROOT, "");
    EXPECT("/?x=1", HPATH_ROOT, "");
    EXPECT("/A", HPATH_DRIVE, "A");
    EXPECT("/a/", HPATH_DRIVE, "A");
    EXPECT("/P/", HPATH_DRIVE, "P");
    EXPECT("/Q/", HPATH_INVALID, 0);
    EXPECT("/A/0", HPATH_USER, "A/0");
    EXPECT("/A/0/", HPATH_USER, "A/0");
    EXPECT("/b/f/", HPATH_USER, "B/F");
    EXPECT("/A/G/", HPATH_INVALID, 0);
    EXPECT("/A/10/", HPATH_INVALID, 0);
    EXPECT("/AB/", HPATH_INVALID, 0);

    // files
    EXPECT("/A/0/PIP.COM", HPATH_FILE, "A/0/PIP.COM");
    EXPECT("/a/0/pip.com", HPATH_FILE, "A/0/PIP.COM");
    EXPECT("/A/0/PIP.COM?dl=1", HPATH_FILE, "A/0/PIP.COM");
    EXPECT("/A/0/README", HPATH_FILE, "A/0/README");
    EXPECT("/A/0/12345678.123", HPATH_FILE, "A/0/12345678.123");
    EXPECT("/A/0/$$$.SUB", HPATH_FILE, "A/0/$$$.SUB");
    EXPECT("/A/0/%50IP.COM", HPATH_FILE, "A/0/PIP.COM");    // %50 = 'P'
    EXPECT("/A/0/123456789.COM", HPATH_INVALID, 0);           // base too long
    EXPECT("/A/0/PIP.COMX", HPATH_INVALID, 0);                // ext too long
    EXPECT("/A/0/.COM", HPATH_INVALID, 0);
    EXPECT("/A/0/PIP.", HPATH_INVALID, 0);
    EXPECT("/A/0/A.B.C", HPATH_INVALID, 0);

    // traversal and odd characters
    EXPECT("/A/0/..", HPATH_INVALID, 0);
    EXPECT("/A/0/%2E%2E", HPATH_INVALID, 0);
    EXPECT("/A/0/../../X", HPATH_INVALID, 0);
    EXPECT("/A/0/X/Y", HPATH_INVALID, 0);
    EXPECT("/A/0/X%2FY", HPATH_INVALID, 0);                   // encoded '/'
    EXPECT("/A/0/X%5CY", HPATH_INVALID, 0);                   // encoded '\'
    EXPECT("/A/0/MY%20FILE", HPATH_INVALID, 0);               // space
    EXPECT("/A/0/A%00B", HPATH_INVALID, 0);                   // NUL
    EXPECT("/A/0/A%ZZ", HPATH_INVALID, 0);                    // bad escape
    EXPECT("/A/0/A%4", HPATH_INVALID, 0);                     // truncated escape
    EXPECT("/A/0/*.COM", HPATH_INVALID, 0);
    EXPECT("/A/0/A?B", HPATH_FILE, "A/0/A");                  // '?' starts the query
    EXPECT("/A/0/%E2%82%AC", HPATH_INVALID, 0);               // UTF-8
    EXPECT("A/0/PIP.COM", HPATH_INVALID, 0);                  // no leading '/'
    EXPECT("", HPATH_INVALID, 0);
    EXPECT("/A/0/AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA", HPATH_INVALID, 0);

    // small output buffer is refused
    char small[8];
    ++checks;
    if (httpParsePath("/A/0/PIP.COM", small, sizeof small) != HPATH_INVALID) {
        ++failures;
        printf("FAIL: small output buffer accepted\n");
    }

    // upload file names
    EXPECT_NAME("PIP.COM", "PIP.COM");
    EXPECT_NAME("hello.bas", "HELLO.BAS");
    EXPECT_NAME("README", "README");
    EXPECT_NAME("ABCDEFGH.XYZ", "ABCDEFGH.XYZ");
    EXPECT_NAME("C:\\work\\conta.bas", "CONTA.BAS");          // old browsers send the path
    EXPECT_NAME("/home/user/conta.bas", "CONTA.BAS");
    EXPECT_NAME("A-B_C$#!.@{}", "A-B_C$#!.@{}");
    EXPECT_NAME("ABCDEFGHI.TXT", 0);                          // 9 characters
    EXPECT_NAME("A.TEXT", 0);                                 // 4-character extension
    EXPECT_NAME("my file.txt", 0);                            // space
    EXPECT_NAME("A.B.C", 0);
    EXPECT_NAME(".profile", 0);
    EXPECT_NAME("NAME.", 0);
    EXPECT_NAME("", 0);                                       // no file chosen
    EXPECT_NAME("dir/", 0);
    EXPECT_NAME("*.COM", 0);
    EXPECT_NAME("A:B.COM", 0);
    EXPECT_NAME("caff\xc3\xa8.txt", 0);                        // UTF-8
    EXPECT_NAME(0, 0);
    {
        char tiny[12];
        ++checks;
        if (httpUploadName("ABCDEFGH.XYZ", tiny, sizeof tiny)) {
            ++failures;
            printf("FAIL: small name buffer accepted\n");
        }
    }

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
