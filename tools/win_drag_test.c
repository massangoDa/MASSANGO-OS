/* Host-side shell window drag test (titlebar drag, Win+drag
 * anywhere, un-tile / un-maximize on Win+drag).
 * Build: clang -O1 -o /tmp/win_drag_test tools/win_drag_test.c
 * Run: /tmp/win_drag_test  (exit 0 = all checks pass)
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
static void reset_win(void)
{
    g_shell_open = 1;
    g_editor_open = 0;
    g_popup = 0;
    g_lock_open = 0;
    g_tiling = 0;
    g_win_max = 0;
    g_win_x = 160; g_win_y = 64; g_win_w = 1056; g_win_h = 560;
    g_free_x = 180; g_free_y = 90; g_free_w = 920; g_free_h = 520;
    g_free_valid = 1;
    g_drag_mode = 0;
    g_ps2_super_used = 0;
}

int main(void)
{
    /* plain titlebar press drags (free window) */
    reset_win();
    check_int("titlebar press starts drag",
              shell_drag_press(0, 400, 80, 0), 1);
    check_int("drag mode move", g_drag_mode, 1);
    check_int("drag offset x", g_drag_off_x, 240);
    check_int("drag offset y", g_drag_off_y, 16);

    /* plain press on the body does not drag (text selection etc.) */
    reset_win();
    check_int("body press no drag", shell_drag_press(0, 400, 300, 0), 0);
    check_int("drag mode still none", g_drag_mode, 0);

    /* Win+press anywhere on the window drags */
    reset_win();
    check_int("Win+body press drags", shell_drag_press(1, 400, 300, 0), 1);
    check_int("Win marked used (no launcher on release)",
              g_ps2_super_used, 1);
    check_int("Win drag offset y", g_drag_off_y, 236);

    /* outside the window / caption buttons / app open: no drag */
    reset_win();
    check_int("Win+outside no drag", shell_drag_press(1, 40, 300, 0), 0);
    reset_win();
    check_int("Win+caption button no drag",
              shell_drag_press(1, g_win_x + g_win_w - 20, g_win_y + 15, 0),
              0);
    reset_win();
    check_int("Win+drag blocked while app open",
              shell_drag_press(1, 400, 300, 1), 0);

    /* tiling: plain titlebar does not drag, Win+drag un-tiles */
    reset_win();
    g_tiling = 1;
    g_win_x = 16; g_win_y = 54; g_win_w = 774; g_win_h = 600;
    check_int("tiling titlebar no plain drag",
              shell_drag_press(0, 400, 70, 0), 0);
    check_int("tiling Win+drag un-tiles",
              shell_drag_press(1, 400, 300, 0), 2);
    check_int("tiling off after Win+drag", g_tiling, 0);
    check_int("geometry kept when un-tiling", g_win_w, 774);

    /* maximized: Win+drag restores free size under the cursor */
    reset_win();
    g_win_max = 1;
    g_win_x = 16; g_win_y = 54; g_win_w = 1248; g_win_h = 600;
    check_int("maximized Win+drag un-maximizes",
              shell_drag_press(1, 640, 354, 0), 2);
    check_int("max off", g_win_max, 0);
    check_int("free width restored", g_win_w, 920);
    check_int("free height restored", g_win_h, 520);
    check_int("cursor stays inside window x",
              g_win_x <= 640 && 640 < g_win_x + g_win_w, 1);
    check_int("cursor stays inside window y",
              g_win_y <= 354 && 354 < g_win_y + g_win_h, 1);
    check_int("drag offset matches cursor",
              g_drag_off_x, 640 - g_win_x);

    printf(fails ? "FAILURES: %d\n" : "all checks passed\n", fails);
    return fails ? 1 : 0;
}
