/* Host-side JIS layout + romaji->hiragana IME test.
 * Build: clang -O1 -fshort-wchar -o /tmp/ime_test tools/ime_test.c
 * Run: /tmp/ime_test  (exit 0 = all checks pass)
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../uefi/main.c"

static int fails;
static void check_str(const char *label, const char *got,
                      const char *want)
{
    if (strcmp(got, want) != 0) {
        printf("FAIL %s: got [%s] want [%s]\n", label, got, want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}
static void check_char(const char *label, char got, char want)
{
    if (got != want) {
        printf("FAIL %s: got [%c] want [%c]\n", label, got, want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}
/* Feed a romaji string through the IME and drain the queue as UTF-8.
 * '\b' in the input is a backspace key. */
static const char *feed(const char *romaji)
{
    static char out[256];
    int len = 0;
    out[0] = 0;
    ime_clear_pending();
    g_ime_q_count = 0;
    g_ime_q_head = 0;
    for (int i = 0; romaji[i]; i++) {
        ime_feed(romaji[i]);
        u16 cp;
        while (ime_queue_pop(&cp))
            len = buf_append_cp(out, sizeof(out), cp);
    }
    return out;
}

int main(void)
{
    g_fb_w = 1920; g_fb_h = 1080; g_fb_pitch = 1920;
    g_pixel_format = 1; g_scale256 = 384;
    g_back = calloc(1920 * 1080, 4);
    g_fb = calloc(1920 * 1080, 4);
    g_wallpaper = calloc(1920 * 1080, 4);
    g_graphics = 0;             /* no indicator redraw on host */

    /* basic rows */
    check_str("aiueo", feed("aiueo"), "あいうえお");
    check_str("konnichiha", feed("konnichiha"), "こんにちは");
    check_str("arigatou", feed("arigatou"), "ありがとう");
    check_str("massango", feed("massango"), "まっさんご");
    /* sokuon */
    check_str("gakkou", feed("gakkou"), "がっこう");
    check_str("zasshi", feed("zasshi"), "ざっし");
    check_str("matcha", feed("matcha"), "まっちゃ");
    check_str("kippu", feed("kippu"), "きっぷ");
    /* n handling */
    check_str("kanji (n+cons)", feed("kanji"), "かんじ");
    check_str("kannji (nn+cons)", feed("kannji"), "かんじ");
    check_str("nna", feed("nna"), "んな");
    check_str("kin'youbi", feed("kin'youbi"), "きんようび");
    check_str("nn enter", feed("nn\r"), "ん\r");
    check_str("n enter", feed("n\r"), "ん\r");
    check_str("n space", feed("n "), "ん ");
    /* yoon / small / long vowel / punctuation */
    check_str("kyou", feed("kyou"), "きょう");
    check_str("sha ja cha", feed("shajacha"), "しゃじゃちゃ");
    check_str("xya lya", feed("xyalya"), "ゃゃ");
    check_str("xtsu", feed("xtsu"), "っ");
    check_str("ra-men enter", feed("ra-men\r"), "らーめん\r");
    check_str("punct", feed("a,."), "あ、。");
    check_str("brackets", feed("[a]"), "「あ」");
    /* variants */
    check_str("si ti tu hu zi", feed("sitituhuzi"), "しちつふじ");
    check_str("fa fi", feed("fafi"), "ふぁふぃ");
    /* pending editing */
    check_str("ky BS a", feed("ky\ba"), "か");
    check_str("k BS BS", feed("k\b\b"), "\b");
    check_str("invalid kb", feed("kb"), "k");
    check_str("q literal", feed("qa"), "qあ");
    check_str("digits", feed("a12"), "あ12");
    check_str("uppercase", feed("aA"), "あA");
    /* flush on toggle off */
    ime_clear_pending();
    g_ime_q_count = 0;
    g_ime_ja = 1;
    ime_feed('n');
    ime_set_ja(0);
    {
        char out[32] = "";
        u16 cp;
        while (ime_queue_pop(&cp))
            buf_append_cp(out, sizeof(out), cp);
        check_str("toggle off flushes n", out, "ん");
    }

    /* JIS layout */
    g_kbd_jis = 1;
    check_char("JIS 2 shift", kbd_map(0x03, 1), '"');
    check_char("JIS 6 shift", kbd_map(0x07, 1), '&');
    check_char("JIS 7 shift", kbd_map(0x08, 1), '\'');
    check_char("JIS 8 shift", kbd_map(0x09, 1), '(');
    check_char("JIS 9 shift", kbd_map(0x0a, 1), ')');
    check_char("JIS ^", kbd_map(0x0d, 0), '^');
    check_char("JIS ~", kbd_map(0x0d, 1), '~');
    check_char("JIS - _", kbd_map(0x0c, 1), '_');
    check_char("JIS @", kbd_map(0x1a, 0), '@');
    check_char("JIS `", kbd_map(0x1a, 1), '`');
    check_char("JIS [ {", kbd_map(0x1b, 1), '{');
    check_char("JIS ; +", kbd_map(0x27, 1), '+');
    check_char("JIS : *", kbd_map(0x28, 1), '*');
    check_char("JIS ] }", kbd_map(0x2b, 1), '}');
    check_char("JIS ro \\ _", kbd_map(0x73, 1), '_');
    check_char("JIS yen \\ |", kbd_map(0x7d, 1), '|');
    check_char("JIS a", kbd_map(0x1e, 0), 'a');
    check_char("JIS / ?", kbd_map(0x35, 1), '?');
    /* US layout still available */
    g_kbd_jis = 0;
    check_char("US 2 shift", kbd_map(0x03, 1), '@');
    check_char("US [ {", kbd_map(0x1a, 1), '{');
    check_char("US \\ |", kbd_map(0x2b, 1), '|');
    g_kbd_jis = 1;

    /* UTF-8 buffer helpers */
    {
        char buf[32] = "";
        buf_append_cp(buf, sizeof(buf), 0x3042);
        buf_append_cp(buf, sizeof(buf), 'a');
        check_str("append cp", buf, "あa");
        buf_backspace_utf8(buf);
        buf_backspace_utf8(buf);
        check_str("backspace utf8", buf, "");
    }

    printf(fails ? "FAILURES: %d\n" : "all ok\n", fails);
    return fails != 0;
}
