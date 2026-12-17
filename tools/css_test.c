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
/* 1 when some page line contains both needles */
static int same_line(const char *a, const char *b)
{
    for (int i = 0; i < g_page_count; i++)
        if (strstr(g_page_lines[i], a) &&
            strstr(g_page_lines[i], b))
            return 1;
    return 0;
}
static int any_line_has(const char *needle)
{
    for (int i = 0; i < g_page_count; i++)
        if (strstr(g_page_lines[i], needle))
            return 1;
    return 0;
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

    /* centered container: max-width + margin auto -> half the
     * slack as indent (900px column, 9px per indent unit) */
    check_int("width 612px", css_width_px(" 612px"), 612);
    check_int("width 100%", css_width_px(" 100%"), 900);
    check_int("width 50%", css_width_px(" 50%"), 450);
    check_int("width 48rem", css_width_px(" 48rem"), 768);
    check_int("width none", css_width_px(" none"), 0);
    check_int("width auto", css_width_px(" auto"), 0);
    parse("<style>.wrap{max-width:612px;margin:0 auto}"
          ".mw{max-width:612px}.mx{margin-left:auto;"
          "margin-right:auto}.ml{margin-left:auto}"
          ".mr{margin-right:auto}.full{max-width:100%;"
          "margin:0 auto}.w{width:612px;margin:auto}"
          ".outer{max-width:756px;margin:0 auto}"
          ".inner{max-width:468px;margin:0 auto}"
          ".reset{max-width:612px;margin:0 auto}"
          ".reset{margin:0}</style>"
          "<div class=wrap><p>CENTEREDONE</p></div>"
          "<div class=\"mw mx\"><p>SPLITCLASSES</p></div>"
          "<div class=\"mw ml mr\"><p>MLMRCLASSES</p></div>"
          "<div class=mw><p>LEFTBOX</p></div>"
          "<div class=\"mw ml\"><p>RIGHTBOX</p></div>"
          "<div class=full><p>FULLBOX</p></div>"
          "<div class=w><p>WIDTHBOX</p></div>"
          "<div class=outer><p>OUTERBOX</p>"
          "<div class=inner><p>INNERBOX</p></div></div>"
          "<div class=reset><p>RESETBOX</p></div>"
          "<p style=\"max-width:612px;margin:0 auto\">INLINEBOX</p>"
          "<p>AFTERBOX</p>");
    check_int("centered indent", line_indent("CENTEREDONE"), 16);
    check_int("centered split classes", line_indent("SPLITCLASSES"),
              16);
    check_int("centered ml+mr classes", line_indent("MLMRCLASSES"),
              16);
    check_int("max-width no auto left", line_indent("LEFTBOX"), 0);
    check_int("left-auto pushes right cap", line_indent("RIGHTBOX"),
              28);
    check_int("max-width 100% no shift", line_indent("FULLBOX"), 0);
    check_int("width + margin auto", line_indent("WIDTHBOX"), 16);
    check_int("outer indent", line_indent("OUTERBOX"), 8);
    check_int("inner centers in outer", line_indent("INNERBOX"), 24);
    check_int("margin reset clears auto", line_indent("RESETBOX"), 0);
    check_int("inline centered", line_indent("INLINEBOX"), 16);
    check_int("after container flush", line_indent("AFTERBOX"), 0);

    /* wrapped text inside a 612px container stays in the box:
     * wrap units = 100 - 16*2 = 68, so lines stay short */
    {
        char html[1024];
        strcpy(html, "<style>.wrap{max-width:612px;"
                     "margin:0 auto}</style><div class=wrap><p>");
        for (int i = 0; i < 40; i++)
            strcat(html, "word ");
        strcat(html, "</p></div>");
        parse(html);
        int maxlen = 0, lines = 0;
        for (int i = 0; i < g_page_count; i++)
            if (strstr(g_page_lines[i], "word")) {
                int l = (int)strlen(g_page_lines[i]);
                if (l > maxlen) maxlen = l;
                lines++;
            }
        check_int("container wrap lines >1", lines > 1, 1);
        check_int("container wrap width", maxlen <= 69, 1);
    }

    /* flex row: direct block children share one line */
    parse("<style>.row{display:flex}.col{display:flex;"
          "flex-direction:column}.jc{display:flex;"
          "justify-content:center}.je{display:flex;"
          "justify-content:flex-end}.gap{display:flex;gap:72px}"
          ".off{display:flex}.off{display:block}"
          ".fd{flex-direction:column}.fr{flex-direction:row}"
          ".ln{list-style:none}</style>"
          "<div class=row><p>FLEXAAA</p><p>FLEXBBB</p></div>"
          "<div class=col><p>COLAAA</p><p>COLBBB</p></div>"
          "<div style=\"display:flex\"><p>INLAAA</p>"
          "<p>INLBBB</p></div>"
          "<ul class=row><li>NAVAAA</li><li>NAVBBB</li></ul>"
          "<div class=jc><p>JCA</p><p>JCB</p></div>"
          "<div class=je><p>JEA</p><p>JEB</p></div>"
          "<div class=gap><p>GAPAAA</p><p>GAPBBB</p></div>"
          "<div class=off><p>OFFAAA</p><p>OFFBBB</p></div>"
          "<div class=\"row fd\"><p>SPLITCOLA</p>"
          "<p>SPLITCOLB</p></div>"
          "<div class=\"row fd fr\"><p>BACKROWA</p>"
          "<p>BACKROWB</p></div>"
          "<ul class=ln><li>NONEMARK</li></ul>"
          "<ul><li>WITHMARK</li></ul>"
          "<p>AFTERFLEX</p>");
    check_int("flex row same line", same_line("FLEXAAA", "FLEXBBB"), 1);
    check_int("flex column stacks", same_line("COLAAA", "COLBBB"), 0);
    check_int("inline flex same line", same_line("INLAAA", "INLBBB"), 1);
    check_int("flex ul same line", same_line("NAVAAA", "NAVBBB"), 1);
    check_int("flex li no bullet",
              same_line("NAVAAA", "\xe2\x80\xa2"), 0);
    check_int("justify center align", line_align("JCA"), 1);
    check_int("justify center same line", same_line("JCA", "JCB"), 1);
    check_int("justify end align", line_align("JEA"), 2);
    check_int("gap separator width",
              same_line("GAPAAA        GAPBBB", "GAPBBB"), 1);
    check_int("display block override stacks",
              same_line("OFFAAA", "OFFBBB"), 0);
    check_int("split flex+column stacks",
              same_line("SPLITCOLA", "SPLITCOLB"), 0);
    check_int("later row direction restores",
              same_line("BACKROWA", "BACKROWB"), 1);
    check_int("list-style none no bullet",
              same_line("NONEMARK", "\xe2\x80\xa2"), 0);
    check_int("plain li keeps bullet",
              same_line("WITHMARK", "\xe2\x80\xa2"), 1);
    check_int("after flex separate",
              same_line("AFTERFLEX", "WITHMARK"), 0);
    check_int("flex text present", any_line_has("FLEXAAA"), 1);

    /* grid: children fill rows of grid-template-columns count */
    check_int("grid repeat3", css_grid_columns(" repeat(3, 1fr)"), 3);
    check_int("grid repeat2x2",
              css_grid_columns("repeat(2, 1fr 1fr)"), 4);
    check_int("grid fr list", css_grid_columns(" 1fr 2fr 200px"), 3);
    check_int("grid minmax list",
              css_grid_columns("minmax(0,1fr) minmax(0,1fr)"), 2);
    check_int("grid line names",
              css_grid_columns("[a] 1fr [b] 1fr [c]"), 2);
    check_int("grid auto-fit 240",
              css_grid_columns("repeat(auto-fit,minmax(240px,1fr))"), 3);
    check_int("grid auto-fill 140",
              css_grid_columns("repeat(auto-fill, minmax(140px, 1fr))"),
              5);
    check_int("grid none", css_grid_columns(" none"), 0);
    check_int("grid cap", css_grid_columns("repeat(12, 1fr)"), 8);
    parse("<style>.g3{display:grid;grid-template-columns:"
          "repeat(3,1fr)}.g2{display:grid;"
          "grid-template-columns:1fr 1fr}.bare{display:grid}"
          ".one{display:grid;grid-template-columns:1fr}"
          ".gc{grid-template-columns:repeat(2,1fr)}"
          ".gd{display:grid}.off{display:grid;"
          "grid-template-columns:1fr 1fr}.off{display:block}"
          ".gt{display:grid;grid-template:auto auto / 1fr 1fr 1fr}"
          "</style>"
          "<div class=g3><p>G3A</p><p>G3B</p><p>G3C</p>"
          "<p>G3D</p><p>G3E</p></div>"
          "<div class=g2><p>G2A</p><p>G2B</p><p>G2C</p></div>"
          "<div class=bare><p>BAREA</p><p>BAREB</p></div>"
          "<div class=one><p>ONEA</p><p>ONEB</p></div>"
          "<div class=\"gd gc\"><p>SPLITA</p><p>SPLITB</p>"
          "<p>SPLITC</p></div>"
          "<div class=off><p>OFFGA</p><p>OFFGB</p></div>"
          "<div class=gt><p>GTA</p><p>GTB</p><p>GTC</p>"
          "<p>GTD</p></div>"
          "<div style=\"display:grid;grid-template-columns:"
          "repeat(2,1fr)\"><p>INLGA</p><p>INLGB</p>"
          "<p>INLGC</p></div>"
          "<p>AFTERGRID</p>");
    check_int("grid3 row1", same_line("G3A", "G3C"), 1);
    check_int("grid3 wraps after 3", same_line("G3C", "G3D"), 0);
    check_int("grid3 row2", same_line("G3D", "G3E"), 1);
    check_int("grid2 row1", same_line("G2A", "G2B"), 1);
    check_int("grid2 wraps", same_line("G2B", "G2C"), 0);
    check_int("bare grid stacks", same_line("BAREA", "BAREB"), 0);
    check_int("grid 1col stacks", same_line("ONEA", "ONEB"), 0);
    check_int("split grid+cols row", same_line("SPLITA", "SPLITB"), 1);
    check_int("split grid wraps", same_line("SPLITB", "SPLITC"), 0);
    check_int("grid block override stacks",
              same_line("OFFGA", "OFFGB"), 0);
    check_int("grid-template shorthand row", same_line("GTA", "GTC"), 1);
    check_int("grid-template shorthand wraps",
              same_line("GTC", "GTD"), 0);
    check_int("inline grid row", same_line("INLGA", "INLGB"), 1);
    check_int("inline grid wraps", same_line("INLGB", "INLGC"), 0);
    check_int("after grid separate",
              same_line("AFTERGRID", "INLGC"), 0);

    /* tables: caption, empty cells, colspan, header rule */
    parse("<table><caption>CAPTIONONE</caption>"
          "<thead><tr><th>HA</th><th>HB</th></tr></thead>"
          "<tbody><tr><td>BA</td><td>BB</td></tr>"
          "<tr><td></td><td>EB</td></tr>"
          "<tr><td>EA</td><td></td><td>EC</td></tr>"
          "<tr><td colspan=2>CA</td><td>CB</td></tr>"
          "<tr><td>DA</td><td colspan=3>DB</td></tr>"
          "</tbody></table><p>AFTERTABLE</p>");
    check_int("caption centered", line_align("CAPTIONONE"), 1);
    check_int("caption own line", same_line("CAPTIONONE", "HA"), 0);
    check_int("header row same line", same_line("HA", "HB"), 1);
    check_int("body row same line", same_line("BA", "BB"), 1);
    check_int("header/body separate", same_line("HA", "BA"), 0);
    {
        int rules = 0, ih = -1, ib = -1;
        for (int i = 0; i < g_page_count; i++) {
            if (g_page_kind[i] == 6) rules++;
            if (strstr(g_page_lines[i], "HA")) ih = i;
            if (strstr(g_page_lines[i], "BA")) ib = i;
        }
        check_int("thead rule count", rules, 1);
        check_int("thead rule between",
                  ih >= 0 && ib > ih + 1 &&
                  g_page_kind[ih + 1] == 6, 1);
    }
    check_int("empty first cell kept",
              any_line_has("|  EB"), 1);
    check_int("empty middle cell kept",
              any_line_has("EA  |    |  EC"), 1);
    check_int("colspan extra column",
              any_line_has("CA  |    |  CB"), 1);
    check_int("colspan last cell trailing",
              any_line_has("DA  |  DB  |    |"), 1);
    check_int("after table separate",
              same_line("AFTERTABLE", "DB"), 0);

    /* first row all th without thead also gets the rule;
     * a plain td first row does not */
    parse("<table><tr><th>THA</th><th>THB</th></tr>"
          "<tr><td>TDA</td><td>TDB</td></tr></table>");
    {
        int rules = 0;
        for (int i = 0; i < g_page_count; i++)
            if (g_page_kind[i] == 6) rules++;
        check_int("th first row rule", rules, 1);
    }
    parse("<table><tr><td>PA</td><td>PB</td></tr>"
          "<tr><td>QA</td><td>QB</td></tr></table>");
    {
        int rules = 0;
        for (int i = 0; i < g_page_count; i++)
            if (g_page_kind[i] == 6) rules++;
        check_int("td first row no rule", rules, 0);
    }
    /* nested table cells do not disturb the outer row count */
    parse("<table><tr><td>OA<table><tr><td>IX</td>"
          "<td>IY</td></tr></table></td><td>OB</td></tr></table>");
    check_int("nested inner row", same_line("IX", "IY"), 1);
    check_int("nested outer second cell", any_line_has("OB"), 1);

    /* rowspan: occupied columns stay as empty cells in later
     * rows, expire after N rows, clip at row-group end */
    parse("<table><tr><td rowspan=2>RA</td><td>RB</td></tr>"
          "<tr><td>RC</td></tr>"
          "<tr><td>RD</td><td>RE</td></tr></table>");
    check_int("rowspan first row", any_line_has("RA  |  RB"), 1);
    check_int("rowspan phantom first col",
              any_line_has("|  RC"), 1);
    check_int("rowspan expires", any_line_has("RD  |  RE"), 1);
    parse("<table><tr><td>SA</td><td rowspan=3>SB</td>"
          "<td>SC</td></tr>"
          "<tr><td>SD</td><td>SE</td></tr>"
          "<tr><td>SF</td></tr>"
          "<tr><td>SG</td><td>SH</td><td>SI</td></tr></table>");
    check_int("rowspan middle phantom",
              any_line_has("SD  |    |  SE"), 1);
    check_int("rowspan trailing phantom",
              any_line_has("SF  |"), 1);
    check_int("rowspan 3 expires",
              any_line_has("SG  |  SH  |  SI"), 1);
    /* colspan+rowspan occupies both columns below */
    parse("<table><tr><td colspan=2 rowspan=2>TA</td>"
          "<td>TB</td></tr>"
          "<tr><td>TC</td></tr></table>");
    check_int("col+rowspan phantom cols",
              any_line_has("|    |  TC"), 1);
    /* rowspan=0 runs to the row-group end, then clips */
    parse("<table><tbody><tr><td rowspan=0>UA</td><td>UB</td></tr>"
          "<tr><td>UC</td></tr></tbody>"
          "<tbody><tr><td>UD</td><td>UE</td></tr></tbody></table>");
    check_int("rowspan=0 phantom", any_line_has("|  UC"), 1);
    check_int("rowspan clipped at group",
              any_line_has("UD  |  UE"), 1);
    /* thead rowspan does not leak into tbody */
    parse("<table><thead><tr><th rowspan=5>VA</th><th>VB</th>"
          "</tr></thead>"
          "<tbody><tr><td>VC</td><td>VD</td></tr></tbody></table>");
    check_int("thead rowspan clipped",
              any_line_has("VC  |  VD"), 1);
    /* implicit </tr> still counts against the span lifetime */
    parse("<table><tr><td rowspan=2>WA</td><td>WB</td>"
          "<tr><td>WC</td>"
          "<tr><td>WD</td><td>WE</td></tr></table>");
    check_int("implicit tr phantom", any_line_has("|  WC"), 1);
    check_int("implicit tr expires",
              any_line_has("WD  |  WE"), 1);

    printf(fails ? "FAILURES: %d\n" : "all pass\n", fails);
    return fails ? 1 : 0;
}
