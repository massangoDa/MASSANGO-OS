/* Host-side parser test: parse a saved HTML file and dump the
 * resulting page lines. Build: clang -O1 -o /tmp/page_test \
 *   tools/page_test.c
 * Run: /tmp/page_test page.html https://example.jp/ [lines]
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../uefi/main.c"
static char html_buf[2200000];
int main(int argc, char **argv)
{
    g_fb_w = 1920; g_fb_h = 1080; g_fb_pitch = 1920;
    g_pixel_format = 1; g_scale256 = 384;
    g_back = calloc(1920 * 1080, 4);
    g_fb = calloc(1920 * 1080, 4);
    g_wallpaper = calloc(1920 * 1080, 4);
    FILE *f = fopen(argv[1], "rb");
    size_t n = fread(html_buf, 1, sizeof(html_buf) - 1, f);
    fclose(f);
    html_buf[n] = 0;
    printf("bytes: %zu\n", n);
    parse_html_page(html_buf, argv[2], 0, 0);
    printf("title: %s\nlines: %d bg: %06x form: %s name=%s extra=%s\n",
           g_page_title, g_page_count, g_page_bg_color, g_form_action,
           g_form_name, g_form_extra);
    int show = argc > 3 ? atoi(argv[3]) : 60;
    for (int i = 0; i < g_page_count && i < show; i++) {
        printf("[%d k%d s%d] %s", i, g_page_kind[i], g_page_size[i],
               g_page_lines[i]);
        for (int j = 0; j < g_page_seg_count[i]; j++)
            if (g_page_segs[i][j].link)
                printf("  -> %s", g_page_segs[i][j].href);
        printf("\n");
    }
    return 0;
}
