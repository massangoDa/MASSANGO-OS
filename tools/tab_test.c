/* Host-side browser tab core test (tab list ops, strip geometry,
 * dock command -> own-window predicate).
 * Build: clang -O1 -o /tmp/tab_test tools/tab_test.c
 * Run: /tmp/tab_test  (exit 0 = all checks pass)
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

int main(void)
{
    /* dock/desktop commands that must not also open the shell */
    check_int("browser own window",
              command_opens_own_window("browser"), 1);
    check_int("browser example.com own window",
              command_opens_own_window("browser example.com"), 1);
    check_int("chrome own window",
              command_opens_own_window("chrome"), 1);
    check_int("explorer own window",
              command_opens_own_window("explorer"), 1);
    check_int("settings own window",
              command_opens_own_window("settings"), 1);
    check_int("snake own window",
              command_opens_own_window("snake"), 1);
    check_int("clock own window",
              command_opens_own_window("clock"), 1);
    check_int("terminal is the shell",
              command_opens_own_window("terminal"), 0);
    check_int("help prints to shell",
              command_opens_own_window("help"), 0);
    check_int("ip prints to shell",
              command_opens_own_window("ip"), 0);
    check_int("browserx is not browser",
              command_opens_own_window("browserx"), 0);
    check_int("empty command", command_opens_own_window(""), 0);

    /* tab list: add up to the cap, blank tabs start at home */
    static br_tab tabs[BR_MAX_TABS];
    int count = 1;
    copy_bounded(tabs[0].url, sizeof(tabs[0].url),
                 "https://example.com/");
    copy_bounded(tabs[0].title, sizeof(tabs[0].title), "Example");
    tabs[0].hist_count = 2;
    tabs[0].hist_pos = 1;
    tabs[0].scroll = 300;
    int idx = br_tab_add(tabs, &count);
    check_int("new tab index", idx, 1);
    check_int("count after add", count, 2);
    check_str("new tab starts home", tabs[1].url, "massango://home");
    check_int("new tab hist empty", tabs[1].hist_count, 0);
    check_int("new tab hist pos", tabs[1].hist_pos, -1);
    /* the original tab is untouched (the old bug reset it) */
    check_str("old tab url kept", tabs[0].url,
              "https://example.com/");
    check_int("old tab scroll kept", tabs[0].scroll, 300);
    while (br_tab_add(tabs, &count) >= 0)
        ;
    check_int("tab cap", count, BR_MAX_TABS);
    check_int("add past cap rejected", br_tab_add(tabs, &count), -1);

    /* remove: closing a background tab keeps the current one */
    count = 4;
    for (int i = 0; i < 4; i++) {
        char u[32];
        snprintf(u, sizeof(u), "https://t%d.example/", i);
        copy_bounded(tabs[i].url, sizeof(tabs[i].url), u);
    }
    int new_cur = -1;
    check_int("close bg tab ok",
              br_tab_remove(tabs, &count, 2, 0, &new_cur), 1);
    check_int("count after bg close", count, 3);
    check_int("cur shifts left", new_cur, 1);
    check_str("cur tab still t2", tabs[new_cur].url,
              "https://t2.example/");
    /* closing the current tab shows the next one */
    check_int("close cur tab ok",
              br_tab_remove(tabs, &count, 1, 1, &new_cur), 1);
    check_int("cur becomes next", new_cur, 1);
    check_str("now showing t3", tabs[new_cur].url,
              "https://t3.example/");
    /* closing the current last tab shows the previous one */
    check_int("close cur last ok",
              br_tab_remove(tabs, &count, 1, 1, &new_cur), 1);
    check_int("cur becomes previous", new_cur, 0);
    check_str("now showing t1", tabs[new_cur].url,
              "https://t1.example/");
    /* the only tab cannot be removed (window closes instead) */
    check_int("only tab not removed",
              br_tab_remove(tabs, &count, 0, 0, &new_cur), 0);
    check_int("count still 1", count, 1);
    check_int("bad index rejected",
              br_tab_remove(tabs, &count, 0, 5, &new_cur), 0);

    /* strip geometry: tabs + "+" fit inside the window */
    check_int("one tab width capped", br_tab_width(1000, 1), 230);
    check_int("six tabs width", br_tab_width(1000, 6), 147);
    check_int("six tabs wide window", br_tab_width(1248, 6), 188);
    for (int ww = 1000; ww <= 1248; ww += 248) {
        for (int n = 1; n <= BR_MAX_TABS; n++) {
            int tw = br_tab_width(ww, n);
            int strip = 14 + n * (tw + 6) + 34;
            if (strip > ww - 14) {
                printf("FAIL strip fits ww=%d n=%d strip=%d\n", ww,
                       n, strip);
                fails++;
            }
        }
    }
    printf("ok   strip fits both window widths, 1..6 tabs\n");

    /* sync/load round-trip through the live globals */
    g_br_tab_count = 2;
    g_br_tab_cur = 1;
    copy_bounded(g_browser_url, sizeof(g_browser_url),
                 "https://massango.jp/");
    copy_bounded(g_page_title, sizeof(g_page_title), "MOSRA");
    g_browser_hist_count = 2;
    g_browser_hist_pos = 0;
    copy_bounded(g_browser_hist[0], sizeof(g_browser_hist[0]),
                 "massango://home");
    copy_bounded(g_browser_hist[1], sizeof(g_browser_hist[1]),
                 "https://massango.jp/");
    g_browser_scroll = 540;
    browser_tab_sync();
    check_str("sync url", g_br_tabs[1].url, "https://massango.jp/");
    check_str("sync title", g_br_tabs[1].title, "MOSRA");
    check_int("sync scroll", g_br_tabs[1].scroll, 540);
    g_browser_hist_count = 0;
    g_browser_hist_pos = -1;
    browser_tab_load_hist();
    check_int("load hist count", g_browser_hist_count, 2);
    check_int("load hist pos", g_browser_hist_pos, 0);
    check_str("load hist entry", g_browser_hist[1],
              "https://massango.jp/");

    printf(fails ? "FAILURES: %d\n" : "all checks passed\n", fails);
    return fails ? 1 : 0;
}
