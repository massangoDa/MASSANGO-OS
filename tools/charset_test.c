/* Host-side charset detection/conversion test.
 * Build: clang -O1 -o /tmp/charset_test tools/charset_test.c
 * Run: /tmp/charset_test  (exit 0 = all checks pass)
 *
 * Regression covered: charset_kind used to scan the WHOLE rest of
 * the response for "shift"/"euc"/"iso-2022", so a UTF-8 page whose
 * body merely contained those words (JS/CSS) was misdetected as
 * Shift_JIS/EUC-JP and its UTF-8 Japanese turned into mojibake.
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../uefi/main.c"

static int fails;
static void check_int(const char *label, long long got, long long want)
{
    if (got != want) {
        printf("FAIL %s: got %lld want %lld\n", label, got, want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}
static void check_str(const char *label, const char *got,
                      const char *want)
{
    if (strcmp(got, want) != 0) {
        printf("FAIL %s: got '%s' want '%s'\n", label, got, want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}
/* detect_charset takes (response start, body pointer inside it) */
static int detect_resp(const char *headers, const char *body)
{
    static char resp[8192];
    snprintf(resp, sizeof(resp), "%s\r\n\r\n%s", headers, body);
    return detect_charset(resp, resp + strlen(headers) + 4);
}

int main(void)
{
    /* --- header charset: the declared value decides, body words
     * like "shift" / "euc" later in the page must not override --- */
    check_int("header utf-8 + shift/euc words in body",
              detect_resp("HTTP/1.1 200 OK\r\nContent-Type: text/html; "
                          "charset=utf-8",
                          "<script>var a = x.shift(); /* euc */</script>"
                          "<p>こんにちは世界</p>"),
              0);
    check_int("header quoted utf-8 + shift in body",
              detect_resp("HTTP/1.1 200 OK\r\nContent-Type: text/html; "
                          "charset=\"utf-8\"",
                          "<p>shift_jis という文字列</p>"),
              0);
    check_int("header Shift_JIS",
              detect_resp("HTTP/1.1 200 OK\r\nContent-Type: text/html; "
                          "charset=Shift_JIS",
                          "<p>abc</p>"),
              1);
    check_int("header windows-31j",
              detect_resp("HTTP/1.1 200 OK\r\nContent-Type: text/html; "
                          "charset=windows-31j",
                          "<p>abc</p>"),
              1);
    check_int("header x-sjis",
              detect_resp("HTTP/1.1 200 OK\r\nContent-Type: text/html; "
                          "charset=x-sjis",
                          "<p>abc</p>"),
              1);
    check_int("header EUC-JP",
              detect_resp("HTTP/1.1 200 OK\r\nContent-Type: text/html; "
                          "charset=EUC-JP",
              "<p>abc</p>"),
              2);
    check_int("header iso-2022-jp",
              detect_resp("HTTP/1.1 200 OK\r\nContent-Type: text/html; "
                          "charset=iso-2022-jp",
                          "<p>abc</p>"),
              3);
    /* a charset= in some other header line is not Content-Type */
    check_int("charset in other header ignored, meta wins",
              detect_resp("HTTP/1.1 200 OK\r\nX-Note: charset=shift_jis\r\n"
                          "Content-Type: text/html",
                          "<meta charset=\"utf-8\"><p>日本語</p>"),
              0);

    /* --- meta charset --- */
    check_int("meta utf-8 + shift word later",
              detect_resp("HTTP/1.1 200 OK\r\nContent-Type: text/html",
                          "<html><head><meta charset=\"utf-8\"></head>"
                          "<body>shift euc iso-2022 日本語</body>"),
              0);
    check_int("meta http-equiv EUC-JP",
              detect_resp("HTTP/1.1 200 OK\r\nContent-Type: text/html",
                          "<meta http-equiv=\"Content-Type\" "
                          "content=\"text/html; charset=EUC-JP\">"
                          "<p>abc</p>"),
              2);
    check_int("meta shift_jis single quotes",
              detect_resp("HTTP/1.1 200 OK\r\nContent-Type: text/html",
                          "<meta charset='shift_jis'><p>abc</p>"),
              1);
    /* a JS string mentioning charset is not a meta declaration */
    check_int("script charset string before meta utf-8",
              detect_resp("HTTP/1.1 200 OK\r\nContent-Type: text/html",
                          "<script>var charset=\"shift_jis\";</script>"
                          "<meta charset=\"utf-8\"><p>日本語</p>"),
              0);

    /* --- undeclared: sniff the bytes --- */
    {
        static char body[4096];
        body[0] = 0;
        for (int i = 0; i < 20; i++)
            strcat(body, "\x82\xb1\x82\xf1\x82\xc9\x82\xbf\x82\xcd"
                         "\x90\xa2\x8a\x45 ");   /* SJIS こんにちは世界 */
        check_int("undeclared SJIS sniffed",
                  detect_resp("HTTP/1.1 200 OK\r\nContent-Type: text/html",
                              body),
                  1);
        body[0] = 0;
        for (int i = 0; i < 20; i++)
            strcat(body, "\xa4\xb3\xa4\xf3\xa4\xcb\xa4\xc1\xa4\xcf"
                         "\xc0\xa4\xb3\xa6 ");   /* EUC こんにちは世界 */
        check_int("undeclared EUC-JP sniffed",
                  detect_resp("HTTP/1.1 200 OK\r\nContent-Type: text/html",
                              body),
                  2);
        body[0] = 0;
        for (int i = 0; i < 10; i++)
            strcat(body, "\x1b\x24\x42\x24\x33\x24\x73\x24\x4b"
                         "\x1b\x28\x42 ");      /* ISO-2022-JP */
        check_int("undeclared ISO-2022-JP sniffed",
                  detect_resp("HTTP/1.1 200 OK\r\nContent-Type: text/html",
                              body),
                  3);
        check_int("undeclared UTF-8 stays UTF-8",
                  detect_resp("HTTP/1.1 200 OK\r\nContent-Type: text/html",
                              "<p>こんにちは世界、これは日本語の"
                              "ページです。shift という単語も"
                              "あります。</p>"),
                  0);
    }

    /* --- conversion to UTF-8 --- */
    {
        char out[256];
        convert_to_utf8("\x82\xb1\x82\xf1\x82\xc9\x82\xbf\x82\xcd"
                        "\x90\xa2\x8a\x45", 1, out, sizeof(out));
        check_str("SJIS -> UTF-8", out, "こんにちは世界");
        convert_to_utf8("\xa4\xb3\xa4\xf3\xa4\xcb\xa4\xc1\xa4\xcf"
                        "\xc0\xa4\xb3\xa6", 2, out, sizeof(out));
        check_str("EUC-JP -> UTF-8", out, "こんにちは世界");
        convert_to_utf8("\x1b\x24\x42\x24\x33\x24\x73\x24\x4b\x24\x41"
                        "\x24\x4f\x40\x24\x33\x26\x1b\x28\x42",
                        3, out, sizeof(out));
        check_str("ISO-2022-JP -> UTF-8", out, "こんにちは世界");
        convert_to_utf8("abc\xb6\xc0\xb6\xc5", 1, out, sizeof(out));
        check_str("SJIS halfwidth kana", out, "abcｶﾀｶﾅ");
    }

    printf(fails ? "FAILURES: %d\n" : "all checks passed\n", fails);
    return fails ? 1 : 0;
}
