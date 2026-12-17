/* Host-side preview/test harness: renders the desktop and browser
 * into PPM files without QEMU, and exercises the HTML parser.
 * Build: clang -DMASSANGO_HOST_TEST -O1 -o /tmp/host_preview \
 *          tools/host_preview.c
 * Run:   /tmp/host_preview [out-prefix]
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../uefi/main.c"

static efi_status EFIAPI fake_get_time(efi_time *t, void *v)
{
    (void)v;
    t->year = 2026; t->month = 12; t->day = 17;
    t->hour = 17; t->minute = 30; t->second = 0;
    return 0;
}
static char fake_runtime[256];
static efi_system_table fake_st;

static void dump_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6\n%u %u\n255\n", g_fb_w, g_fb_h);
    for (u32 y = 0; y < g_fb_h; y++)
        for (u32 x = 0; x < g_fb_w; x++) {
            u32 px = g_back[(u64)y * g_fb_pitch + x];
            unsigned char rgb[3];
            if (g_pixel_format == 0) {
                rgb[0] = px & 0xff; rgb[1] = (px >> 8) & 0xff;
                rgb[2] = (px >> 16) & 0xff;
            } else {
                rgb[2] = px & 0xff; rgb[1] = (px >> 8) & 0xff;
                rgb[0] = (px >> 16) & 0xff;
            }
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
    printf("wrote %s\n", path);
}

static const char sample_html[] =
    "<html><head><title>日本語テストページ - MASSANGO</title>"
    "<style>body{background-color:#ffffff;color:#202124}"
    "h1{color:#1a73e8}.note{color:#b06000;background-color:#fef7e0}"
    ".small{font-size:12px;color:#5f6368}</style></head><body>"
    "<header><nav><a href='/'>ホーム</a> <a href='/about'>概要</a> "
    "<a href='/docs'>ドキュメント</a></nav></header>"
    "<main><h1>ブラウザがページらしくなった</h1>"
    "<p>これは<b>日本語の段落</b>です。途中に"
    "<a href='https://example.com/'>リンク</a>が入っても、"
    "文章は途切れずに一つの段落として折り返されます。"
    "Chromeほどではないけれど、生データの貼り付けではなく"
    "ドキュメントとして読めるはずです。</p>"
    "<p class='note'>注意: CSSの色と背景も反映されます。</p>"
    "<h2>できること</h2>"
    "<ul><li>日本語表示（漢字・かな・カナ）</li>"
    "<li>リンクのクリック<ul><li>入れ子リスト</li></ul></li>"
    "<li>フォームと検索</li></ul>"
    "<blockquote>引用ブロックは左にバーが付きます。</blockquote>"
    "<pre>code block\n  indented line</pre>"
    "<table><tr><th>項目</th><th>状態</th></tr>"
    "<tr><td>日本語</td><td>対応</td></tr>"
    "<tr><td>画像</td><td>プレースホルダ</td></tr></table>"
    "<p><img alt='サンプル画像の説明'></p>"
    "<form action='/search'><input name='q' placeholder='検索ワード'>"
    "<button>検索</button></form>"
    "<p class='small'>小さい文字のフッター注記 &copy; 2026 &#x65e5;&#x672c;</p>"
    "</main><footer>フッター &amp; コピーライト</footer>"
    "</body></html>";

int main(int argc, char **argv)
{
    const char *prefix = argc > 1 ? argv[1] : "/tmp/massango";
    char path[256];

    memset(fake_runtime, 0, sizeof(fake_runtime));
    *(void **)(fake_runtime + 24) = (void *)fake_get_time;
    memset(&fake_st, 0, sizeof(fake_st));
    fake_st.runtime_services = fake_runtime;
    g_st = &fake_st;

    g_fb_w = 1920; g_fb_h = 1080; g_fb_pitch = 1920;
    g_pixel_format = 1;                 /* BGRX like real GOP */
    g_fb = malloc((size_t)g_fb_pitch * g_fb_h * 4);
    g_back = malloc((size_t)g_fb_pitch * g_fb_h * 4);
    g_wallpaper = calloc((size_t)g_fb_pitch * g_fb_h, 4);
    g_scale256 = 384;                   /* 1280x720 -> 1920x1080 */
    g_graphics = 1;
    g_battery_present = 1;
    g_have_ip = 1;
    g_ip[0] = 192; g_ip[1] = 168; g_ip[2] = 1; g_ip[3] = 42;
    g_mouse_x = g_mouse_target_x = 960;
    g_mouse_y = g_mouse_target_y = 540;
    g_cursor_scale = 2;

    /* fake battery + workspace occupancy for the preview */
    g_battery_percent = 73;
    g_battery_state = 2;
    copy_bounded(g_battery_path, sizeof(g_battery_path), "_SB.BAT0");
    g_app_ws[APP_BROWSER] = 0;
    g_shell_ws = 1;

    /* desktop */
    g_shell_open = 0;
    g_dock_active = -1;
    draw_shell_static();
    snprintf(path, sizeof(path), "%s-desktop.ppm", prefix);
    dump_ppm(path);

    /* taskbar tooltip: hover shows it, leaving must erase it */
    g_tsc_per_ms = 0;
    taskbar_tooltip_update(772, 696);
    taskbar_tooltip_update(772, 696);
    printf("tooltip shown: %d\n", g_tooltip_shown);
    snprintf(path, sizeof(path), "%s-tooltip.ppm", prefix);
    dump_ppm(path);
    taskbar_tooltip_update(640, 400);
    printf("tooltip after leaving: %d\n", g_tooltip_shown);
    snprintf(path, sizeof(path), "%s-tooltip-gone.ppm", prefix);
    dump_ppm(path);

    /* launcher: pinned + search results */
    g_launcher_query[0] = 0;
    launcher_filter();
    region_save(LAUNCHER_X - 20, LAUNCHER_Y - 20, LAUNCHER_W + 40,
                LAUNCHER_H + 40);
    draw_launcher_at(2, 0, 0);
    snprintf(path, sizeof(path), "%s-launcher.ppm", prefix);
    dump_ppm(path);
    copy_bounded(g_launcher_query, sizeof(g_launcher_query), "ba");
    launcher_filter();
    printf("launcher search 'ba': %d results\n", g_launcher_result_count);
    draw_launcher(0);
    snprintf(path, sizeof(path), "%s-launcher-search.ppm", prefix);
    dump_ppm(path);
    g_launcher_query[0] = 0;
    launcher_filter();

    /* settings: display + sound categories */
    g_res_modes[0] = (res_mode){1920, 1080, 0};
    g_res_modes[1] = (res_mode){1280, 720, 1};
    g_res_modes[2] = (res_mode){1024, 768, 2};
    g_res_mode_count = 3;
    g_fps_measured = 60;
    g_settings_open = 1;
    g_settings_cat = 1;
    g_settings_row = 0;
    draw_settings();
    snprintf(path, sizeof(path), "%s-settings-display.ppm", prefix);
    dump_ppm(path);
    g_settings_cat = 2;
    draw_settings();
    snprintf(path, sizeof(path), "%s-settings-sound.ppm", prefix);
    dump_ppm(path);
    g_settings_cat = 0;
    draw_settings();
    snprintf(path, sizeof(path), "%s-settings-system.ppm", prefix);
    dump_ppm(path);
    g_settings_open = 0;

    /* quick settings popup */
    draw_shell_static();
    open_popup(2, 0, 0);
    snprintf(path, sizeof(path), "%s-quick.ppm", prefix);
    dump_ppm(path);
    g_popup = 0;

    /* shell window */
    g_shell_open = 1;
    g_dock_active = 2;
    print_line("MASSANGO OS - Powered by MASSANGO");
    print_line("mass@massango:~$ browser");
    print_line("日本語もターミナルに表示できる");
    redraw_shell_full();
    snprintf(path, sizeof(path), "%s-shell.ppm", prefix);
    dump_ppm(path);
    g_shell_open = 0;

    /* browser: sample page */
    parse_html_page(sample_html, "https://example.jp/test", 0, 0);
    printf("title: %s\nlines: %d\n", g_page_title, g_page_count);
    for (int i = 0; i < g_page_count; i++)
        printf("  [%d kind=%d] %s\n", i, g_page_kind[i], g_page_lines[i]);
    copy_bounded(g_browser_url, sizeof(g_browser_url),
                 "https://example.jp/test");
    copy_bounded(g_browser_status, sizeof(g_browser_status), "Loaded");
    g_browser_open = 1;
    g_dock_active = 4;
    g_browser_scroll = 0;
    draw_browser();
    snprintf(path, sizeof(path), "%s-browser.ppm", prefix);
    dump_ppm(path);

    /* browser home */
    browser_home_page();
    draw_browser();
    snprintf(path, sizeof(path), "%s-home.ppm", prefix);
    dump_ppm(path);
    return 0;
}
