/* Host-side CSS layout test: text-align right/center, margin/
 * padding-left indent accumulation, shorthand, align attribute.
 * Build: clang -O1 -o /tmp/css_test tools/css_test.c
 * Run: /tmp/css_test  (exit 0 = all checks pass)
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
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
/* align/indent of first page line containing needle, -1 if absent */
static int line_align(const char *needle)
{
    for (int i = 0; i < g_page_count; i++)
        if (strstr(g_page_lines[i], needle))
            return g_page_align[i];
    return -1;
}
static int line_lh(const char *needle)
{
    for (int i = 0; i < g_page_count; i++)
        if (strstr(g_page_lines[i], needle))
            return g_page_line_height[i];
    return -1;
}
static int line_height_of(const char *needle)
{
    for (int i = 0; i < g_page_count; i++)
        if (strstr(g_page_lines[i], needle))
            return browser_line_height(i);
    return -1;
}
static int line_indent(const char *needle)
{
    for (int i = 0; i < g_page_count; i++)
        if (strstr(g_page_lines[i], needle))
            return g_page_indent[i];
    return -1;
}
/* spacer lines (kind 10) strictly between two text lines */
static int spacers_between(const char *a, const char *b)
{
    int ia = -1, ib = -1, n = 0;
    for (int i = 0; i < g_page_count; i++) {
        if (strstr(g_page_lines[i], a)) ia = i;
        if (strstr(g_page_lines[i], b)) ib = i;
    }
    if (ia < 0 || ib < 0 || ib <= ia) return -1;
    for (int i = ia + 1; i < ib; i++)
        if (g_page_kind[i] == 10) n++;
    return n;
}
static void parse(const char *html)
{
    parse_html_page(html, "https://example.jp/", 0, 0);
}

int main(void)
{
    g_fb_w = 1920; g_fb_h = 1080; g_fb_pitch = 1920;
    g_pixel_format = 1; g_scale256 = 384;
    g_back = calloc(1920 * 1080, 4);
    g_fb = calloc(1920 * 1080, 4);
    g_wallpaper = calloc(1920 * 1080, 4);

    /* length conversion: 1 unit = 9px */
    check_int("len 0", css_length_units(" 0"), 0);
    check_int("len 18px", css_length_units(" 18px"), 2);
    check_int("len 1rem", css_length_units(" 1rem"), 2);
    check_int("len 2.5rem", css_length_units(" 2.5rem"), 4);
    check_int("len 0.5em", css_length_units(" 0.5em"), 1);
    check_int("len auto", css_length_units(" auto"), 0);
    check_int("len negative", css_length_units(" -20px"), 0);
    check_int("len var", css_length_units(" var(--x)"), 0);
    check_int("len 10%", css_length_units(" 10%"), 9);
    check_int("len huge cap", css_length_units(" 999px"), 24);
    check_int("shorthand 1", css_shorthand_left_units(" 18px"), 2);
    check_int("shorthand 2", css_shorthand_left_units(" 0 36px"), 4);
    check_int("shorthand 3", css_shorthand_left_units(" 1px 36px 2px"),
              4);
    check_int("shorthand 4",
              css_shorthand_left_units(" 1px 2px 3px 36px"), 4);
    check_int("shorthand auto", css_shorthand_left_units(" 0 auto"), 0);

    /* text-align from stylesheet + inline + align attribute */
    parse("<style>.r{text-align:right}.c{text-align:center}"
          ".l{text-align:left}</style>"
          "<p class=r>RIGHTONE</p><p class=c>CENTERONE</p>"
          "<p class=l>LEFTONE</p>"
          "<p style=\"text-align: right\">INLINERIGHT</p>"
          "<p align=right>ATTRRIGHT</p>"
          "<p align=center>ATTRCENTER</p><p>PLAINONE</p>");
    check_int("align right class", line_align("RIGHTONE"), 2);
    check_int("align center class", line_align("CENTERONE"), 1);
    check_int("align left class", line_align("LEFTONE"), 0);
    check_int("align right inline", line_align("INLINERIGHT"), 2);
    check_int("align right attr", line_align("ATTRRIGHT"), 2);
    check_int("align center attr", line_align("ATTRCENTER"), 1);
    check_int("align plain", line_align("PLAINONE"), 0);

    /* indent: class margin, nested accumulation, shorthand,
     * inline, list marker keeps list indent on top */
    parse("<style>.a{margin-left:36px}.b{padding:0 18px}"
          ".c{margin:0 auto}</style>"
          "<div class=a><p>NESTEDONE</p>"
          "<div class=b><p>NESTEDTWO</p></div></div>"
          "<p class=c>AUTOCENTER</p>"
          "<p style=\"padding-left:2rem\">INLINEPAD</p>"
          "<ul class=a><li>LISTITEM</li></ul>"
          "<p>FLUSHONE</p>");
    check_int("indent nested outer", line_indent("NESTEDONE"), 4);
    check_int("indent nested inner accumulates",
              line_indent("NESTEDTWO"), 6);
    check_int("indent margin auto zero", line_indent("AUTOCENTER"), 0);
    check_int("indent inline padding", line_indent("INLINEPAD"), 4);
    check_int("indent list item css+list", line_indent("LISTITEM"), 6);
    check_int("indent flush", line_indent("FLUSHONE"), 0);

    /* preflight-style universal reset must not erase parent indent */
    parse("<style>*{margin:0;padding:0}.a{margin-left:36px}</style>"
          "<div class=a><p>RESETCHILD</p></div>");
    check_int("indent survives universal reset",
              line_indent("RESETCHILD"), 4);

    /* later rule wins over earlier for same element */
    parse("<style>.a{margin-left:18px}.a{margin-left:36px}</style>"
          "<p class=a>LASTWINS</p>");
    check_int("indent last rule wins", line_indent("LASTWINS"), 4);

    /* form field / submit button lines carry align + indent */
    parse("<style>.r{text-align:right}.a{margin-left:36px}</style>"
          "<form><div class=a><input name=q placeholder=FIELDONE>"
          "</div><div class=r><input type=submit value=SENDONE>"
          "</div></form>");
    check_int("field indent", line_indent("FIELDONE"), 4);
    check_int("submit align right", line_align("SENDONE"), 2);

    /* minified CSS (no space after colon) must work for every
     * property, not just indent: display/visibility/weight/size */
    parse("<style>.h{display:none}.v{visibility:hidden}"
          ".b{font-weight:700}.s{font-size:small}</style>"
          "<p class=h>HIDDENONE</p><p class=v>HIDDENTWO</p>"
          "<p class=b>BOLDONE</p><p class=s>SMALLONE</p>");
    check_int("minified display none", line_align("HIDDENONE"), -1);
    check_int("minified visibility hidden", line_align("HIDDENTWO"),
              -1);
    check_int("minified bold present", line_align("BOLDONE") >= 0, 1);

    /* vertical space: 1 spacer = 12px */
    check_int("space 0", css_space_lines(" 0"), 0);
    check_int("space 12px", css_space_lines(" 12px"), 1);
    check_int("space 1rem", css_space_lines(" 1rem"), 1);
    check_int("space 2rem", css_space_lines(" 2rem"), 3);
    check_int("space 48px", css_space_lines(" 48px"), 4);
    check_int("space cap", css_space_lines(" 999px"), 8);
    check_int("space auto", css_space_lines(" auto"), 0);
    check_int("shorthand top 2", css_shorthand_space_lines(" 24px 0", 0), 2);
    check_int("shorthand bottom 3",
              css_shorthand_space_lines(" 1px 2px 36px", 2), 3);
    check_int("shorthand top 4",
              css_shorthand_space_lines(" 24px 1px 2px 3px", 0), 2);
    check_int("shorthand bottom 4",
              css_shorthand_space_lines(" 1px 2px 36px 3px", 2), 3);

    /* margin-top adds spacers before a block; default p spacer = 1 */
    parse("<style>.mt{margin-top:36px}.mb{margin-bottom:36px}"
          ".zero{margin-bottom:0}.both{margin-top:12px;"
          "padding-top:12px}.py{padding:24px 0}</style>"
          "<p>FIRSTP</p><p>SECONDP</p>"
          "<p class=mt>THIRDP</p>"
          "<div class=mb><p>FOURTHP</p></div><p>FIFTHP</p>"
          "<p class=zero>SIXTHP</p><p>SEVENTHP</p>"
          "<p class=both>EIGHTHP</p>"
          "<div class=py><p>NINTHP</p></div><p>TENTHP</p>"
          "<p style=\"margin-top: 24px\">ELEVENTHP</p>");
    check_int("gap default p", spacers_between("FIRSTP", "SECONDP"), 1);
    check_int("gap margin-top 36 + default",
              spacers_between("SECONDP", "THIRDP"), 4);
    check_int("gap margin-bottom div",
              spacers_between("FOURTHP", "FIFTHP"), 4);
    check_int("gap margin-bottom 0 kills spacer",
              spacers_between("SIXTHP", "SEVENTHP"), 0);
    check_int("gap margin+padding top sum",
              spacers_between("SEVENTHP", "EIGHTHP"), 3);
    check_int("gap padding shorthand top",
              spacers_between("EIGHTHP", "NINTHP"), 3);
    check_int("gap padding shorthand bottom",
              spacers_between("NINTHP", "TENTHP"), 3);
    check_int("gap inline margin-top",
              spacers_between("TENTHP", "ELEVENTHP"), 3);

    /* no leading spacers at page top; hidden block adds none */
    parse("<style>.mt{margin-top:48px}.h{display:none}</style>"
          "<p class=mt>TOPP</p><div class=mt><p class=h>GONEP</p></div>"
          "<p>AFTERP</p>");
    check_int("no top spacer first line",
              g_page_count > 0 && g_page_kind[0] != 10, 1);
    check_int("hidden child no text", line_align("GONEP"), -1);

    /* line-height: unitless/% on 18px base, lengths as px */
    check_int("lh normal", css_line_height_px(" normal"), 0);
    check_int("lh 1.5", css_line_height_px("1.5"), 27);
    check_int("lh 2", css_line_height_px(" 2"), 36);
    check_int("lh 1", css_line_height_px("1"), 18);
    check_int("lh 150%", css_line_height_px("150%"), 27);
    check_int("lh 40px", css_line_height_px("40px"), 40);
    check_int("lh 1.75rem", css_line_height_px("1.75rem"), 28);
    check_int("lh cap", css_line_height_px("999px"), 72);
    check_int("lh floor", css_line_height_px("0.5"), 14);
    check_int("lh var", css_line_height_px("var(--x)"), 0);
    check_int("lh inherit", css_line_height_px("inherit"), -1);
    parse("<style>.loose{line-height:2}.tight{line-height:1}"
          ".wrap{line-height:40px}.reset{line-height:normal}"
          ".f{font:italic 16px/2 serif}</style>"
          "<p>PLAINP</p><p class=loose>LOOSEP</p>"
          "<p class=tight>TIGHTP</p>"
          "<div class=wrap><p>INHERITP</p>"
          "<p class=reset>RESETP</p></div>"
          "<p class=f>FONTP</p>"
          "<p style=\"line-height: 48px\">INLINEP</p>");
    check_int("lh plain default", line_lh("PLAINP"), 0);
    check_int("lh loose stored", line_lh("LOOSEP"), 36);
    check_int("lh loose height", line_height_of("LOOSEP"), 36);
    check_int("lh tight height floor", line_height_of("TIGHTP"), 20);
    check_int("lh inherited", line_lh("INHERITP"), 40);
    check_int("lh normal resets", line_lh("RESETP"), 0);
    check_int("lh font shorthand", line_lh("FONTP"), 36);
    check_int("lh inline", line_lh("INLINEP"), 48);

    printf(fails ? "FAILURES: %d\n" : "all pass\n", fails);
    return fails ? 1 : 0;
}
