/* Host-side shell buffer-capacity test.
 * Build: gcc -fsanitize=address,undefined -O1 -o /tmp/shell_test tools/shell_test.c
 * Run: /tmp/shell_test  (exit 0 = all checks pass)
 *
 * Regression: several 32-entry buffers were guarded by count < 128:
 * grep/head/tail collected into lines_buf[32] (any file over 32
 * lines wrote past it), Tab completion cand[32]/suffix[32] (an
 * empty prefix matches every command), Explorer back/forward
 * stacks [32] (33+ folder navigations), and py_new_list allowed
 * 128 lists into g_py_lists[32].
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <string.h>
#include "../uefi/main.c"

static int fails;
static void check_int(const char *label, int got, int want)
{
    if (got != want) {
        printf("FAIL %s: got %d want %d\n", label, got, want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}
static void check_str(const char *label, const char *got,
                      const char *want)
{
    if (strcmp(got, want) != 0) {
        printf("FAIL %s: got %s want %s\n", label, got, want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}

int main(void)
{
    static char content[8192];
    static char out[128][LINE_LEN];
    content[0] = 0;
    for (int i = 1; i <= 100; i++) {
        char tmp[32];
        snprintf(tmp, sizeof(tmp), "line%d\n", i);
        strcat(content, tmp);
    }

    int n = shell_pick_lines(content, SHELL_PICK_HEAD, "", out, 128);
    check_int("head count", n, 10);
    check_str("head first", out[0], "line1");
    check_str("head last", out[9], "line10");

    n = shell_pick_lines(content, SHELL_PICK_TAIL, "", out, 128);
    check_int("tail count (100-line file)", n, 10);
    check_str("tail first is line91", out[0], "line91");
    check_str("tail last is line100", out[9], "line100");

    n = shell_pick_lines(content, SHELL_PICK_GREP, "line9", out, 128);
    check_int("grep line9 count", n, 11); /* line9, line90..line99 */
    check_str("grep first", out[0], "line9");
    check_str("grep last", out[10], "line99");

    n = shell_pick_lines("", SHELL_PICK_TAIL, "", out, 128);
    check_int("tail empty", n, 0);
    n = shell_pick_lines("a\nb", SHELL_PICK_TAIL, "", out, 128);
    check_int("tail no trailing newline", n, 2);
    check_str("tail last chunk", out[1], "b");
    n = shell_pick_lines("x\ny\n", SHELL_PICK_HEAD, "", out, 128);
    check_int("head short file", n, 2);

    /* Long line splits into LINE_LEN-1 chunks, as cat prints. */
    static char big[1024];
    memset(big, 'a', 600);
    big[600] = '\n';
    big[601] = 0;
    n = shell_pick_lines(big, SHELL_PICK_HEAD, "", out, 128);
    check_int("long line chunks", n, (600 + LINE_LEN - 2) / (LINE_LEN - 1));
    check_int("chunk length", slen(out[0]), LINE_LEN - 1);

    /* Grep output respects the caller's cap. */
    n = shell_pick_lines(content, SHELL_PICK_GREP, "line", out, 5);
    check_int("grep cap", n, 5);

    /* Explorer history: pushing past capacity drops the oldest. */
    int stack[EXPLORER_HIST_MAX];
    int count = 0;
    for (int i = 0; i < 100; i++)
        explorer_hist_push(stack, &count, i);
    check_int("explorer hist count capped", count, EXPLORER_HIST_MAX);
    check_int("explorer hist oldest kept", stack[0], 100 - EXPLORER_HIST_MAX);
    check_int("explorer hist newest", stack[count - 1], 99);

    /* Python lists: never hand out an id past the array. */
    g_py_list_count = 0;
    int max_id = -1;
    for (int i = 0; i < 64; i++) {
        int id = py_new_list();
        if (id > max_id)
            max_id = id;
    }
    check_int("py list count capped", g_py_list_count, PY_MAX_LISTS);
    check_int("py list max id in range", max_id, PY_MAX_LISTS - 1);

    /* Tab completion on an empty prefix matches every command:
     * that must exceed the old 32 slots and fit the new 128. */
    int cmds = 0;
    while (g_commands[cmds])
        cmds++;
    check_int("commands exceed old cand[32]", cmds > 32, 1);
    check_int("commands fit cand[128]", cmds <= 128, 1);

    /* Win+F fullscreen rect covers the whole design area. */
    int fx, fy, fw, fh;
    fullscreen_rect(1280, 720, &fx, &fy, &fw, &fh);
    check_int("fullscreen x", fx, 0);
    check_int("fullscreen y", fy, 0);
    check_int("fullscreen w", fw, 1280);
    check_int("fullscreen h", fh, 720);
    fullscreen_rect(853, 480, &fx, &fy, &fw, &fh);
    check_int("fullscreen 150% w", fw, 853);
    check_int("fullscreen 150% h", fh, 480);

    /* Per-app Win+F toggle: on, off, switch app, launcher no-op. */
    check_int("app fs on", app_fullscreen_toggle(APP_NONE, APP_EXPLORER),
              APP_EXPLORER);
    check_int("app fs off", app_fullscreen_toggle(APP_EXPLORER,
              APP_EXPLORER), APP_NONE);
    check_int("app fs switch", app_fullscreen_toggle(APP_EXPLORER,
              APP_BROWSER), APP_BROWSER);
    check_int("app fs launcher noop",
              app_fullscreen_toggle(APP_BROWSER, APP_NONE), APP_BROWSER);
    check_int("app fs bad app noop",
              app_fullscreen_toggle(APP_NONE, APP_COUNT), APP_NONE);
    g_app_fullscreen = APP_SETTINGS;
    check_int("app_is_fullscreen hit", app_is_fullscreen(APP_SETTINGS), 1);
    check_int("app_is_fullscreen miss", app_is_fullscreen(APP_BROWSER), 0);
    check_int("app_is_fullscreen none", app_is_fullscreen(APP_NONE), 0);
    g_app_fullscreen = APP_NONE;

    /* PgUp/PgDn scrollback paging with one line of overlap. */
    check_int("pgup from bottom", shell_scroll_page(0, 1, 20, 100), 19);
    check_int("pgup again", shell_scroll_page(19, 1, 20, 100), 38);
    check_int("pgup clamps at top", shell_scroll_page(79, 1, 20, 100), 80);
    check_int("pgdn back", shell_scroll_page(38, -1, 20, 100), 19);
    check_int("pgdn clamps at bottom", shell_scroll_page(5, -1, 20, 100), 0);
    check_int("no scroll when fits", shell_scroll_page(0, 1, 20, 20), 0);
    check_int("no scroll when short", shell_scroll_page(0, 1, 20, 3), 0);
    check_int("single row page", shell_scroll_page(0, 1, 1, 10), 1);

    /* Width-aware wrapping: ASCII 1 cell, Japanese 2, no UTF-8 split. */
    check_int("wrap ascii exact", shell_wrap_chunk("abcdef", 3), 3);
    check_int("wrap ascii rest", shell_wrap_chunk("def", 3), 3);
    check_int("wrap empty", shell_wrap_chunk("", 10), 0);
    /* U+3042 x3 = 9 bytes, 6 cells: cols 4 fits 2 glyphs (6 bytes). */
    check_int("wrap jp 2 glyphs", shell_wrap_chunk("\xe3\x81\x82\xe3\x81\x82\xe3\x81\x82", 4), 6);
    check_int("wrap jp odd cols", shell_wrap_chunk("\xe3\x81\x82\xe3\x81\x82", 3), 3);
    check_int("wrap jp progress cols1", shell_wrap_chunk("\xe3\x81\x82x", 1), 3);
    check_int("wrap mixed", shell_wrap_chunk("a\xe3\x81\x82" "b", 3), 4);
    /* Halfwidth kana U+FF76 = 1 cell. */
    check_int("wrap halfwidth kana", shell_wrap_chunk("\xef\xbd\xb6\xef\xbd\xb6", 1), 3);
    check_int("tail fits", shell_tail_start("abc", 10), 0);
    check_int("tail ascii", shell_tail_start("abcdefghij", 4), 6);
    check_int("tail jp boundary", shell_tail_start("\xe3\x81\x82\xe3\x81\x82\xe3\x81\x82", 4), 3);
    check_int("tail jp exact", shell_tail_start("\xe3\x81\x82\xe3\x81\x82", 4), 0);

    /* print_line splits overlong input instead of truncating. */
    g_graphics = 1;
    g_line_count = 0;
    static char huge[700];
    memset(huge, 'b', 600);
    huge[600] = 0;
    print_line(huge);
    check_int("print_line split count", g_line_count,
              (600 + LINE_LEN - 2) / (LINE_LEN - 1));
    int joined = 0;
    for (int i = 0; i < g_line_count; i++)
        joined += slen(g_lines[i]);
    check_int("print_line split keeps all", joined, 600);
    /* Japanese overlong: no split inside a UTF-8 sequence. */
    g_line_count = 0;
    static char jphuge[1024];
    jphuge[0] = 0;
    for (int i = 0; i < 200; i++)
        strcat(jphuge, "\xe3\x81\x82");
    print_line(jphuge);
    joined = 0;
    int valid = 1;
    for (int i = 0; i < g_line_count; i++) {
        joined += slen(g_lines[i]);
        if (slen(g_lines[i]) % 3 != 0)
            valid = 0;
    }
    check_int("print_line jp keeps all", joined, 600);
    check_int("print_line jp utf8 boundaries", valid, 1);

    printf(fails ? "SHELL TEST FAIL (%d)\n" : "SHELL TEST PASS\n", fails);
    return fails ? 1 : 0;
}
