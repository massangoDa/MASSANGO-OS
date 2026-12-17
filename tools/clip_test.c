/* Host-side clipping test: drawing primitives must never write
 * outside the backbuffer/framebuffer, the dirty rect must stay
 * inside the framebuffer, popups must anchor inside the logical
 * desktop at any display scale, and adjacent design-space rects
 * must tile without a 1px seam.
 * Build: gcc -O1 -fsanitize=address -o /tmp/clip_test tools/clip_test.c
 *        (plain clang -O1 also works; ASan makes overruns fatal)
 * Run: /tmp/clip_test  (exit 0 = all checks pass)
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
    /* Small exact-size buffers so ASan catches any overrun. */
    g_fb_w = 320;
    g_fb_h = 240;
    g_fb_pitch = 320;
    g_pixel_format = 1;
    g_back = malloc((size_t)g_fb_w * g_fb_h * 4);
    g_fb = malloc((size_t)g_fb_w * g_fb_h * 4);
    memset(g_back, 0, (size_t)g_fb_w * g_fb_h * 4);
    memset((void *)g_fb, 0, (size_t)g_fb_w * g_fb_h * 4);
    g_scale256 = 256;
    g_xoff = g_yoff = 0;
    g_design_w = 320;
    g_design_h = 240;

    /* blend primitives with off-screen coordinates: no OOB write. */
    blend_px(-1, 0, 0xffffff, 128);
    blend_px(320, 0, 0xffffff, 128);
    blend_px(0, -1, 0xffffff, 128);
    blend_px(0, 240, 0xffffff, 128);
    blend_px(-1000, 1000, 0xffffff, 255);
    blend_span(-5, 10, 20, 0xffffff, 128);   /* partially off left */
    blend_span(310, 239, 50, 0xffffff, 255); /* partially off right */
    blend_span(0, -1, 10, 0xffffff, 128);
    blend_span(0, 240, 10, 0xffffff, 128);
    blend_span(-50, 20, 40, 0xffffff, 128);  /* fully off left */
    blend_span(400, 20, 40, 0xffffff, 128);  /* fully off right */
    check("blend off-screen writes stay in bounds", 1);
    check("blend_span clipped left part still drawn",
          g_back[10 * 320 + 0] != 0 && g_back[10 * 320 + 14] != 0);
    check("blend_span clipped right part still drawn",
          g_back[239 * 320 + 319] != 0);

    /* Rounded panels partially / fully off-screen (popup at 150%
     * used to land here and write past the backbuffer). */
    rounded_gradient(300, 220, 100, 100, 16, 0x1f2a3c, 0x16202f);
    rounded_gradient(-50, -50, 100, 100, 16, 0x1f2a3c, 0x16202f);
    rounded_gradient(400, 120, 100, 100, 16, 0x1f2a3c, 0x16202f);
    rounded_gradient(-200, 120, 100, 100, 16, 0x1f2a3c, 0x16202f);
    rounded_gradient(0, 400, 100, 100, 16, 0x1f2a3c, 0x16202f);
    rounded_rect(-200, 120, 100, 100, 16, 0x1f2a3c);
    rounded_rect(400, 120, 100, 100, 16, 0x1f2a3c);
    rounded_frame_alpha(-200, 120, 100, 100, 16, 0xffffff, 44);
    rounded_frame_alpha(400, 120, 100, 100, 16, 0xffffff, 44);
    check("rounded shapes off-screen stay in bounds", 1);
    /* Fully off-screen shapes must not leave stray AA pixels at the
     * screen edge either (corner inset would land at x=15 / x=304). */
    check("no stray AA pixel from off-screen rounded rect",
          g_back[135 * 320 + 15] == 0 && g_back[135 * 320 + 304] == 0);

    /* Dirty rect must be clamped to the framebuffer. */
    g_dirty_x0 = g_dirty_y0 = g_dirty_x1 = g_dirty_y1 = 0;
    mark_dirty_rect(-100, -100, 1000, 1000);
    check("dirty rect clamped to fb",
          g_dirty_x0 == 0 && g_dirty_y0 == 0 &&
          g_dirty_x1 == 320 && g_dirty_y1 == 240);
    present(); /* CPU copy path (g_gop is NULL): must stay in bounds */
    check("present after clamped dirty", g_dirty_x1 <= g_dirty_x0);

    g_dirty_x0 = g_dirty_y0 = g_dirty_x1 = g_dirty_y1 = 0;
    mark_dirty_rect(400, 400, 500, 500); /* fully off-screen */
    present();
    check("present fully off-screen dirty is a no-op", 1);

    /* Even a dirty rect set directly (legacy callers) must not make
     * present() copy outside the buffers. */
    g_dirty_x0 = -50; g_dirty_y0 = -50;
    g_dirty_x1 = 400; g_dirty_y1 = 300;
    present();
    check("present clamps raw dirty rect", 1);

    /* Popups anchor inside the logical desktop at every scale and
     * keep their exact 100% position. */
    static const struct { int dw, dh; } sizes[] = {
        {1280, 720}, {1024, 576}, {853, 480}, {2560, 1440}, {1706, 960},
    };
    for (unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        g_design_w = sizes[i].dw;
        g_design_h = sizes[i].dh;
        for (int p = 1; p <= 2; p++) {
            int x, y, w, h;
            char label[96];
            g_popup = p;
            popup_rect(&x, &y, &w, &h);
            snprintf(label, sizeof(label),
                     "popup %d inside %dx%d desktop (%d,%d %dx%d)",
                     p, g_design_w, g_design_h, x, y, w, h);
            check(label, x >= 0 && y >= 0 &&
                         x + w <= g_design_w && y + h <= g_design_h);
        }
    }
    g_design_w = 1280;
    g_design_h = 720;
    {
        int x, y, w, h;
        g_popup = 1;
        popup_rect(&x, &y, &w, &h);
        check("calendar popup unchanged at 100%",
              x == 904 && y == 342 && w == 360 && h == 316);
        g_popup = 2;
        popup_rect(&x, &y, &w, &h);
        check("quick-settings popup unchanged at 100%",
              x == 884 && y == 186 && w == 380 && h == 472);
    }
    g_popup = 0;

    /* Adjacent design-space rects tile exactly: at 1366x768/100%
     * (scale256=273) a rect must end exactly at sy(y+h), with no
     * 1px seam before the next rect (sw(h) alone was short for
     * e.g. y=100,h=42). */
    free(g_back);
    free((void *)g_fb);
    g_fb_w = 1366;
    g_fb_h = 768;
    g_fb_pitch = 1366;
    g_back = calloc((size_t)g_fb_w * g_fb_h, 4);
    g_fb = calloc((size_t)g_fb_w * g_fb_h, 4);
    g_design_w = 1280;
    g_design_h = 720;
    g_ui_scale_pct = 100;
    compute_display_scale();
    {
        int tile_ok = 1;
        for (int y = 0; y + 42 <= 720; y += 37) {
            memset(g_back, 0, (size_t)g_fb_w * g_fb_h * 4);
            rect(0, y, 200, 42, 0x112233);
            if (g_back[(size_t)(sy(y + 42) - 1) * g_fb_pitch + 50] == 0)
                tile_ok = 0;
            if (sy(y + 42) < (int)g_fb_h &&
                g_back[(size_t)sy(y + 42) * g_fb_pitch + 50] != 0)
                tile_ok = 0;
        }
        check("design rects tile without seam at scale256=273", tile_ok);
    }
    /* A 1-unit line must stay visible even when it scales below 1px. */
    memset(g_back, 0, (size_t)g_fb_w * g_fb_h * 4);
    g_scale256 = 128; /* 50% */
    g_xoff = g_yoff = 0;
    rect(10, 10, 1, 40, 0x112233);
    check("1-unit vertical line still drawn at 50%",
          g_back[(size_t)sy(10) * g_fb_pitch + sx(10)] != 0);

    /* Shell window geometry must follow the display scale: the
     * 1280x720-era default (160,64,1056,560) used to sit partly
     * off the 853x480 desktop at 150% with caption buttons
     * unreachable, and dragging pushed its titlebar off the top. */
    g_fb_w = 1920;
    g_fb_h = 1080;
    g_tiling = 0;
    g_win_max = 0;
    g_free_valid = 0;
    g_win_x = 160; g_win_y = 64; g_win_w = 1056; g_win_h = 560;
    g_ui_scale_pct = 100;
    compute_display_scale();
    check("shell geometry unchanged at 100%",
          g_win_x == 160 && g_win_y == 64 &&
          g_win_w == 1056 && g_win_h == 560);
    g_ui_scale_pct = 150;
    compute_display_scale();
    check("shell window inside 150% desktop",
          g_win_x >= 0 && g_win_y >= 40 &&
          g_win_x + g_win_w <= g_design_w &&
          g_win_y + g_win_h <= g_design_h - 48);
    check("shell caption buttons reachable at 150%",
          g_win_x + g_win_w - 108 >= 0 &&
          g_win_x + g_win_w <= g_design_w);
    /* Remembered free geometry from a larger desktop is clamped too. */
    g_free_x = 160; g_free_y = 64; g_free_w = 1056; g_free_h = 560;
    g_free_valid = 1;
    clamp_shell_geometry();
    check("remembered free geometry clamped at 150%",
          g_free_x >= 0 && g_free_y >= 40 &&
          g_free_x + g_free_w <= g_design_w &&
          g_free_y + g_free_h <= g_design_h - 48);
    /* Maximized window refits the desktop on scale change. */
    g_win_max = 1;
    g_ui_scale_pct = 125;
    compute_display_scale();
    check("maximized shell refits 125% desktop",
          g_win_x == 16 && g_win_y == 54 &&
          g_win_w == g_design_w - 32 && g_win_h == g_design_h - 120);
    g_win_max = 0;
    g_free_valid = 0;

    printf(fails ? "%d FAILURES\n" : "all checks pass\n", fails);
    return fails != 0;
}
