/* Host-side display-scale test: the logical desktop resizes with
 * the scale setting so top bar + taskbar anchor to the screen
 * edges and scale with the app area (mass 2026-12-18 item 5).
 * Build: clang -O1 -o /tmp/scale_test tools/scale_test.c
 * Run: /tmp/scale_test  (exit 0 = all checks pass)
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../uefi/main.c"

static int fails;
static void check(const char *label, int cond)
{
    if (!cond) {
        printf("FAIL %s\n", label);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}

int main(void)
{
    static const int pcts[5] = {50, 75, 100, 125, 150};
    int bar_px[5];
    g_fb_w = 1920;
    g_fb_h = 1080;
    for (int i = 0; i < 5; i++) {
        g_ui_scale_pct = pcts[i];
        compute_display_scale();
        char label[96];
        snprintf(label, sizeof(label),
                 "%d%% design %dx%d fits fb", pcts[i],
                 g_design_w, g_design_h);
        check(label, sx(0) >= 0 && sy(0) >= 0 &&
                     sx(g_design_w) <= 1920 &&
                     sy(g_design_h) <= 1080);
        snprintf(label, sizeof(label),
                 "%d%% topbar at top edge, taskbar at bottom edge",
                 pcts[i]);
        check(label, sy(0) == 0 &&
                     sy(TASKBAR_Y + TASKBAR_H) == 1080);
        snprintf(label, sizeof(label),
                 "%d%% taskbar group inside design", pcts[i]);
        int gx = taskbar_center_x();
        int group = 48 + (taskbar_search_shown() ? 128 : 0) + 5 * 48;
        check(label, gx >= 0 && gx + group <= g_design_w);
        bar_px[i] = sy(TASKBAR_Y + TASKBAR_H) - sy(TASKBAR_Y);
        /* window geometry must stay inside the logical desktop */
        int x, y, w, h;
        g_settings_max = 0;
        settings_geom(&x, &y, &w, &h);
        snprintf(label, sizeof(label),
                 "%d%% settings window fits", pcts[i]);
        check(label, x >= 0 && y >= 42 && x + w <= g_design_w &&
                     y + h <= TASKBAR_Y);
        g_browser_max = 0;
        browser_geom(&x, &y, &w, &h);
        snprintf(label, sizeof(label),
                 "%d%% browser window fits", pcts[i]);
        check(label, x >= 0 && y >= 42 && x + w <= g_design_w &&
                     y + h <= TASKBAR_Y);
    }
    check("100% design is 1280x720",
          (g_ui_scale_pct = 100, compute_display_scale(),
           g_design_w == 1280 && g_design_h == 720));
    check("taskbar px height grows with scale",
          bar_px[0] < bar_px[2] && bar_px[2] < bar_px[4]);
    check("150% taskbar about 1.5x of 100%",
          bar_px[4] >= bar_px[2] * 3 / 2 - 2);
    g_ui_scale_pct = 150;
    compute_display_scale();
    check("150% search pill hidden (narrow design)",
          !taskbar_search_shown());
    check("150% launcher on-screen",
          LAUNCHER_X >= 0 && LAUNCHER_Y >= 0 &&
          LAUNCHER_X + LAUNCHER_W <= g_design_w &&
          LAUNCHER_Y + LAUNCHER_H <= g_design_h);
    /* a non-16:9 framebuffer still keeps chrome on-screen */
    g_fb_w = 1366;
    g_fb_h = 768;
    g_ui_scale_pct = 125;
    compute_display_scale();
    check("1366x768 125% chrome on-screen",
          sy(0) >= 0 && sy(TASKBAR_Y + TASKBAR_H) <= 768 &&
          sx(0) >= 0 && sx(g_design_w) <= 1366);
    printf(fails ? "%d FAILURES\n" : "all ok\n", fails);
    return fails != 0;
}
