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
        /* Own-icon toggle / tooltip hit tests must agree with the
         * drawn icons at every scale (hardcoded 704/752/800 only
         * matched at 100%). */
        int icons_ok = 1;
        for (int a = 0; a < 5; a++) {
            int ax = taskbar_app_x(a);
            if (ax < 0 || ax + 40 > g_design_w)
                icons_ok = 0;
            if (taskbar_region_at(ax + 20, TASKBAR_Y + 24) != 2 + a)
                icons_ok = 0;
        }
        snprintf(label, sizeof(label),
                 "%d%% taskbar app icons hit-test where drawn",
                 pcts[i]);
        check(label, icons_ok);
        /* Tray volume wheel zone (design_w-248+52..+86) must be
         * on-screen; the old fixed 1084..1118 was off-design at
         * 125%/150%. */
        snprintf(label, sizeof(label),
                 "%d%% tray volume zone on-screen", pcts[i]);
        check(label, g_design_w - 248 + 52 >= 0 &&
                     g_design_w - 248 + 86 <= g_design_w &&
                     taskbar_region_at(g_design_w - 248 + 69,
                                       TASKBAR_Y + 24) == 8);
        /* Context menus clamped inside the desktop, above taskbar. */
        snprintf(label, sizeof(label),
                 "%d%% context menus clamp on-screen", pcts[i]);
        check(label,
              menu_clamp_x(g_design_w, 270, 10) + 270 <= g_design_w &&
              menu_clamp_y(g_design_h, 256, 16) + 256 <= TASKBAR_Y &&
              menu_clamp_x(g_design_w, 220, 20) + 220 <= g_design_w &&
              menu_clamp_y(g_design_h, 240, 12) + 240 <= TASKBAR_Y &&
              menu_clamp_x(-50, 270, 10) == 0 &&
              menu_clamp_y(-50, 256, 16) == 0);
    }
    /* 100% geometry unchanged from the old hardcoded values. */
    g_ui_scale_pct = 100;
    compute_display_scale();
    check("100% explorer/browser/settings icons at 704/752/800",
          taskbar_app_x(2) == 704 && taskbar_app_x(3) == 752 &&
          taskbar_app_x(4) == 800);
    check("100% menu clamps match old 1000/400 and 1040/420",
          menu_clamp_x(9999, 270, 10) == 1000 &&
          menu_clamp_y(9999, 256, 16) == 400 &&
          menu_clamp_x(9999, 220, 20) == 1040 &&
          menu_clamp_y(9999, 240, 12) == 420);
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
    /* taskbar hit geometry follows the icons at every scale
     * (dev-muse a44d24a): own-icon x, tray volume zone, menu clamp */
    g_fb_w = 1920; g_fb_h = 1080;
    for (int i = 0; i < 5; i++) {
        g_ui_scale_pct = pcts[i];
        compute_display_scale();
        char label[96];
        snprintf(label, sizeof(label),
                 "%d%% app icons hit-test on-screen", pcts[i]);
        int ok = 1;
        for (int a = 0; a < 5; a++) {
            int ax = taskbar_app_x(a);
            if (ax < 0 || ax + 40 > g_design_w) ok = 0;
            if (taskbar_region_at(ax + 20, TASKBAR_Y + 24) != 2 + a)
                ok = 0;
        }
        check(label, ok);
        snprintf(label, sizeof(label),
                 "%d%% tray volume zone matches region 8", pcts[i]);
        check(label,
              taskbar_region_at(tray_volume_x0() + 2, TASKBAR_Y + 24) == 8 &&
              taskbar_region_at(tray_volume_x1() - 2, TASKBAR_Y + 24) == 8);
        snprintf(label, sizeof(label),
                 "%d%% menu clamp keeps 220x240 on desktop", pcts[i]);
        check(label, menu_clamp_x(99999, 220, 20) + 220 <= g_design_w &&
                     menu_clamp_y(99999, 240, 12) + 240 <= TASKBAR_Y &&
                     menu_clamp_x(-5, 220, 20) == 0 &&
                     menu_clamp_y(-5, 240, 12) == 0);
    }
    g_ui_scale_pct = 100;
    compute_display_scale();
    check("100% hit geometry unchanged (704/752/800, tray, menu)",
          taskbar_app_x(2) == 704 && taskbar_app_x(3) == 752 &&
          taskbar_app_x(4) == 800 && tray_volume_x0() == 1084 &&
          tray_volume_x1() == 1118 && menu_clamp_x(9999, 220, 20) == 1040 &&
          menu_clamp_y(9999, 240, 12) == 420);
    printf(fails ? "%d FAILURES\n" : "all ok\n", fails);
    return fails != 0;
}
