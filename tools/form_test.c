/* Host-side form POST test.
 * Build: clang -O1 -o /tmp/form_test tools/form_test.c
 * Run: /tmp/form_test  (exit 0 = all checks pass)
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../uefi/main.c"

static int fails;
static void check_str(const char *label, const char *got, const char *want)
{
    if (strcmp(got, want) != 0) {
        printf("FAIL %s:\n  got  [%s]\n  want [%s]\n", label, got, want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}
static void check_int(const char *label, int got, int want)
{
    if (got != want) {
        printf("FAIL %s: got %d want %d\n", label, got, want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}
static int contains(const char *hay, const char *needle)
{
    return strstr(hay, needle) != NULL;
}

int main(void)
{
    char body[1024], req[4096];

    /* body building: value encoding, hidden fields, empty/default name */
    form_build_body("q", "a b&c=d", "setlang=ja&cc=JP", body, sizeof(body));
    check_str("body encodes + hidden", body,
              "q=a+b%26c%3Dd&setlang=ja&cc=JP");
    form_build_body("", "", "", body, sizeof(body));
    check_str("body default name, empty value", body, "q=");
    form_build_body("user name", "\xe3\x81\x82", "tok=a%2Bb",
                    body, sizeof(body));
    check_str("body utf8 + name encoding", body,
              "user+name=%E3%81%82&tok=a%2Bb");

    /* method parsing */
    check_int("method post", form_method_is_post("post"), 1);
    check_int("method POST", form_method_is_post("POST"), 1);
    check_int("method get", form_method_is_post("get"), 0);
    check_int("method empty", form_method_is_post(""), 0);
    check_int("method postal is not post",
              form_method_is_post("postal"), 0);
    check_int("method dialog", form_method_is_post("dialog"), 0);

    /* redirect semantics */
    check_int("301 drops post", redirect_keeps_post(301), 0);
    check_int("302 drops post", redirect_keeps_post(302), 0);
    check_int("303 drops post", redirect_keeps_post(303), 0);
    check_int("307 keeps post", redirect_keeps_post(307), 1);
    check_int("308 keeps post", redirect_keeps_post(308), 1);

    /* POST request: headers, length, cookie, body after blank line */
    cookie_store_headers(
        "HTTP/1.1 200 OK\r\nSet-Cookie: sid=abc; Path=/\r\n\r\n",
        55, "example.jp", "/", 1);
    build_http_request(req, sizeof(req), 1, "example.jp",
                       "/login?next=%2Fhome", "user=mass&pass=x",
                       "https://example.jp/login");
    check_int("post line", contains(req, "POST /login?next=%2Fhome "
                                         "HTTP/1.1\r\n"), 1);
    check_int("post content-type",
              contains(req, "Content-Type: "
                            "application/x-www-form-urlencoded\r\n"), 1);
    check_int("post content-length",
              contains(req, "Content-Length: 16\r\n"), 1);
    check_int("post origin",
              contains(req, "Origin: https://example.jp\r\n"), 1);
    check_int("post referer",
              contains(req, "Referer: https://example.jp/login\r\n"), 1);
    check_int("post cookie", contains(req, "Cookie: sid=abc\r\n"), 1);
    check_int("post body last",
              strcmp(req + strlen(req) - 16, "user=mass&pass=x") == 0 &&
              contains(req, "\r\n\r\nuser=mass&pass=x"), 1);

    /* GET request: no body headers, internal referer withheld */
    build_http_request(req, sizeof(req), 0, "example.jp", "/search?q=x",
                       NULL, "massango://home");
    check_int("get line",
              contains(req, "GET /search?q=x HTTP/1.0\r\n"), 1);
    check_int("get no content-length",
              contains(req, "Content-Length"), 0);
    check_int("get no origin", contains(req, "Origin:"), 0);
    check_int("get internal referer withheld",
              contains(req, "Referer:"), 0);

    /* parser: method=post form is picked up with action + hidden field */
    {
        static const char html[] =
            "<html><head><title>t</title></head><body>"
            "<form method=\"POST\" action=\"/do-login\">"
            "<input type=\"hidden\" name=\"tok\" value=\"a+b\">"
            "<input name=\"user\" placeholder=\"user\">"
            "</form></body></html>";
        parse_html_page(html, "https://example.jp/login", 0, 0);
        check_int("parsed method post", g_form_method_post, 1);
        check_str("parsed action", g_form_action,
                  "https://example.jp/do-login");
        check_str("parsed field name", g_form_name, "user");
        check_str("parsed hidden extra", g_form_extra, "tok=a%2Bb");
    }
    {
        static const char html[] =
            "<html><body><form action=\"/search\">"
            "<input name=\"q\"></form></body></html>";
        parse_html_page(html, "https://example.jp/", 0, 0);
        check_int("parsed default get", g_form_method_post, 0);
    }

    /* multi-field login form: user + password + hidden + checkbox */
    {
        static const char html[] =
            "<html><body><form method=\"post\" action=\"/login\">"
            "<input type=\"hidden\" name=\"tok\" value=\"x y\">"
            "<input name=\"user\" placeholder=\"ID\">"
            "<input type=\"password\" name=\"pass\" "
            "placeholder=\"PW\">"
            "<input type=\"checkbox\" name=\"remember\" "
            "value=\"1\" checked>"
            "<input type=\"checkbox\" name=\"news\" value=\"1\">"
            "<input type=\"submit\" name=\"go\" value=\"Login\">"
            "</form></body></html>";
        parse_html_page(html, "https://example.jp/login", 0, 0);
        check_int("login field count", g_form_field_count, 2);
        check_str("login field0", g_form_fields[0].name, "user");
        check_str("login field1", g_form_fields[1].name, "pass");
        check_int("login password flag", g_form_fields[1].password, 1);
        check_str("login extra hidden+checked", g_form_extra,
                  "tok=x+y&remember=1");
        strcpy(g_form_fields[0].value, "mass");
        strcpy(g_form_fields[1].value, "p@ss word");
        form_build_all_body(body, sizeof(body));
        check_str("login body order", body,
                  "user=mass&pass=p%40ss+word&tok=x+y&remember=1");
        char shown[64];
        form_field_display(1, g_form_fields[1].value, shown,
                           sizeof(shown));
        check_str("password masked", shown, "*********");
        form_field_display(0, "mass", shown, sizeof(shown));
        check_str("user not masked", shown, "mass");
        check_int("enter user->pass", form_next_focus(0, 2), 1);
        check_int("enter pass submits", form_next_focus(1, 2), -1);
        check_int("enter single submits", form_next_focus(0, 1), -1);
    }
    /* nameless field editable but not submitted; initial values kept */
    {
        static const char html[] =
            "<html><body><form action=\"/s\">"
            "<input placeholder=\"anon\">"
            "<input name=\"q\" value=\"preset\">"
            "</form></body></html>";
        parse_html_page(html, "https://example.jp/", 0, 0);
        check_int("anon field count", g_form_field_count, 2);
        check_str("preset value", g_form_fields[1].value, "preset");
        form_build_all_body(body, sizeof(body));
        check_str("nameless skipped", body, "q=preset");
    }


    /* select: selected option, label-as-value, disabled skipped */
    {
        static const char html[] =
            "<html><body><form method=\"post\" action=\"/pick\">"
            "<input name=\"user\" value=\"mass\">"
            "<select name=\"lang\">"
            "<option value=\"en\">English</option>"
            "<option value=\"ja\" selected>Japanese</option>"
            "<option>Deutsch</option>"
            "<option value=\"fr\" disabled>Francais</option>"
            "</select>"
            "<select name=\"size\">"
            "<option value=\"\">(none)</option>"
            "<option value=\"L\">Large</option>"
            "</select>"
            "<textarea name=\"memo\">  hello memo  </textarea>"
            "<input name=\"ghost\" value=\"x\" disabled>"
            "</form></body></html>";
        parse_html_page(html, "https://example.jp/pick", 0, 0);
        check_int("select field count", g_form_field_count, 4);
        check_int("lang is select", g_form_fields[1].is_select, 1);
        check_int("lang options (disabled skipped)",
                  g_form_fields[1].opt_count, 3);
        check_str("lang selected value", g_form_fields[1].value, "ja");
        check_str("size first option default",
                  g_form_fields[2].value, "");
        check_str("textarea initial value",
                  g_form_fields[3].value, "hello memo");
        char shown[64];
        form_field_display(1, g_form_fields[1].value, shown,
                           sizeof(shown));
        check_str("select shows label", shown, "Japanese");
        form_build_all_body(body, sizeof(body));
        check_str("select body", body,
                  "user=mass&lang=ja&size=&memo=hello+memo");
        /* cycle: ja -> Deutsch (label is value) -> en -> ja */
        form_select_cycle(1, 1);
        check_str("cycle to label value", g_form_fields[1].value,
                  "Deutsch");
        form_select_cycle(1, 1);
        check_str("cycle wraps", g_form_fields[1].value, "en");
        form_select_cycle(1, -1);
        check_str("cycle back wraps", g_form_fields[1].value,
                  "Deutsch");
        form_select_cycle(0, 1);
        check_str("cycle non-select no-op", g_form_fields[0].value,
                  "mass");
    }
    /* select past the 8-field cap submits its initial choice */
    {
        static const char html[] =
            "<html><body><form action=\"/s\">"
            "<input name=\"a1\"><input name=\"a2\">"
            "<input name=\"a3\"><input name=\"a4\">"
            "<input name=\"a5\"><input name=\"a6\">"
            "<input name=\"a7\"><input name=\"a8\">"
            "<select name=\"extra\">"
            "<option value=\"1\">One</option>"
            "<option value=\"2\" selected>Two</option>"
            "</select></form></body></html>";
        parse_html_page(html, "https://example.jp/", 0, 0);
        check_int("cap field count", g_form_field_count, 8);
        check_str("overflow select extra", g_form_extra, "extra=2");
    }

    /* submit buttons: only the chosen one sends name=value */
    {
        static const char html[] =
            "<html><body><form method=\"post\" action=\"/edit\">"
            "<input name=\"title\" value=\"hi there\">"
            "<input type=\"submit\" name=\"op\" value=\"save\">"
            "<button name=\"op\" value=\"delete\" "
            "formaction=\"/del\" formmethod=\"get\">Delete</button>"
            "<button type=\"button\" name=\"noop\" value=\"x\">JS</button>"
            "<button type=\"reset\">Reset</button>"
            "<button disabled name=\"off\" value=\"1\">Off</button>"
            "<input type=\"submit\" value=\"Nameless\">"
            "</form></body></html>";
        parse_html_page(html, "https://example.jp/edit", 0, 0);
        check_int("button count (submit+button+nameless)",
                  g_form_button_count, 3);
        check_str("button0 name", g_form_buttons[0].name, "op");
        check_str("button0 value", g_form_buttons[0].value, "save");
        check_str("button1 formaction",
                  g_form_buttons[1].formaction,
                  "https://example.jp/del");
        check_int("button1 formmethod get",
                  g_form_buttons[1].formmethod, 0);
        check_int("button0 formmethod inherit",
                  g_form_buttons[0].formmethod, -1);
        check_str("button2 nameless", g_form_buttons[2].name, "");
        /* page lines carry their submitter index / -2 */
        int seen[4] = {0, 0, 0, 0};
        for (int i = 0; i < g_page_count; i++) {
            if (g_page_kind[i] != 7)
                continue;
            if (g_page_button[i] == 0) seen[0]++;
            else if (g_page_button[i] == 1) seen[1]++;
            else if (g_page_button[i] == 2) seen[2]++;
            else if (g_page_button[i] == -2) seen[3]++;
        }
        check_int("line for save", seen[0], 1);
        check_int("line for delete", seen[1], 1);
        check_int("line for nameless", seen[2], 1);
        check_int("lines non-submit (button/reset/disabled)",
                  seen[3], 3);
        g_form_submit_idx = 0;
        form_build_all_body(body, sizeof(body));
        check_str("body with save", body, "title=hi+there&op=save");
        g_form_submit_idx = 1;
        form_build_all_body(body, sizeof(body));
        check_str("body with delete", body,
                  "title=hi+there&op=delete");
        g_form_submit_idx = 2;
        form_build_all_body(body, sizeof(body));
        check_str("body nameless submitter", body, "title=hi+there");
        g_form_submit_idx = -1;
        form_build_all_body(body, sizeof(body));
        check_str("body no submitter chosen", body, "title=hi+there");
        check_int("button type empty is submit",
                  form_button_is_submit(""), 1);
        check_int("button type button", form_button_is_submit("button"), 0);
        check_int("button type RESET", form_button_is_submit("RESET"), 0);
        check_int("button type bogus is submit",
                  form_button_is_submit("bogus"), 1);
        check_int("input submit", form_input_is_submit("submit"), 1);
        check_int("input submitx not", form_input_is_submit("submitx"), 0);
        check_int("input empty not submit", form_input_is_submit(""), 0);
    }
    /* empty <button> still gets a clickable Submit line */
    {
        static const char html[] =
            "<html><body><form action=\"/s\"><input name=\"q\">"
            "<button name=\"go\" value=\"1\"></button>"
            "</form></body></html>";
        parse_html_page(html, "https://example.jp/", 0, 0);
        check_int("empty button registered", g_form_button_count, 1);
        int lines = 0;
        for (int i = 0; i < g_page_count; i++)
            if (g_page_kind[i] == 7 && g_page_button[i] == 0)
                lines++;
        check_int("empty button line", lines, 1);
    }

    /* multiple select + optgroup: selected set, toggle, groups */
    {
        static const char html[] =
            "<html><body><form method=\"post\" action=\"/pick\">"
            "<select name=\"tags\" multiple>"
            "<optgroup label=\"Lang\">"
            "<option value=\"ja\" selected>Japanese</option>"
            "<option value=\"en\">English</option>"
            "</optgroup>"
            "<optgroup label=\"Off\" disabled>"
            "<option value=\"fr\" selected>Francais</option>"
            "</optgroup>"
            "<option value=\"de\" selected label=\"German\">x</option>"
            "<option value=\"it\">Italian</option>"
            "</select>"
            "<select name=\"none\" multiple>"
            "<option value=\"a\">A</option>"
            "</select>"
            "<input name=\"q\" value=\"x\">"
            "</form></body></html>";
        parse_html_page(html, "https://example.jp/pick", 0, 0);
        check_int("multi flag", g_form_fields[0].is_multiple, 1);
        check_int("multi options (disabled group skipped)",
                  g_form_fields[0].opt_count, 4);
        check_str("multi group label", g_form_fields[0].opt_group[0],
                  "Lang");
        check_str("option label attr wins",
                  g_form_fields[0].opt_label[2], "German");
        check_str("multi value = first selected",
                  g_form_fields[0].value, "ja");
        char shown[128];
        form_field_display(0, "", shown, sizeof(shown));
        check_str("multi display", shown,
                  "[Lang / Japanese] Japanese, German");
        form_build_all_body(body, sizeof(body));
        check_str("multi body (none-selected omitted)", body,
                  "tags=ja&tags=de&q=x");
        /* cursor moves without changing the set; Space toggles */
        form_select_cycle(0, 1);
        check_str("multi cursor move keeps value",
                  g_form_fields[0].value, "ja");
        form_select_toggle(0);            /* add English */
        form_build_all_body(body, sizeof(body));
        check_str("multi toggle on", body,
                  "tags=ja&tags=en&tags=de&q=x");
        form_select_cycle(0, -1);
        form_select_toggle(0);            /* remove Japanese */
        check_str("multi value after toggle off",
                  g_form_fields[0].value, "en");
        form_build_all_body(body, sizeof(body));
        check_str("multi toggle off", body, "tags=en&tags=de&q=x");
        check_int("toggle single is no-op",
                  form_select_toggle(2), -1);
    }
    /* single select inside optgroup shows group / label */
    {
        static const char html[] =
            "<html><body><form action=\"/s\">"
            "<select name=\"city\">"
            "<optgroup label=\"Kanto\">"
            "<option value=\"tyo\">Tokyo</option></optgroup>"
            "<optgroup label=\"Kansai\">"
            "<option value=\"osa\" selected>Osaka</option></optgroup>"
            "<option value=\"fuk\">Fukuoka</option>"
            "</select></form></body></html>";
        parse_html_page(html, "https://example.jp/", 0, 0);
        char shown[128];
        form_field_display(0, "", shown, sizeof(shown));
        check_str("single group display", shown, "Kansai / Osaka");
        form_build_all_body(body, sizeof(body));
        check_str("single group body", body, "city=osa");
        form_select_cycle(0, 1);
        form_field_display(0, "", shown, sizeof(shown));
        check_str("ungrouped after group", shown, "Fukuoka");
    }
    /* overflow multiple select submits all selected */
    {
        static const char html[] =
            "<html><body><form action=\"/s\">"
            "<input name=\"a1\"><input name=\"a2\">"
            "<input name=\"a3\"><input name=\"a4\">"
            "<input name=\"a5\"><input name=\"a6\">"
            "<input name=\"a7\"><input name=\"a8\">"
            "<select name=\"extra\" multiple>"
            "<option value=\"1\" selected>One</option>"
            "<option value=\"2\">Two</option>"
            "<option value=\"3\" selected>Three</option>"
            "</select></form></body></html>";
        parse_html_page(html, "https://example.jp/", 0, 0);
        check_str("overflow multi extra", g_form_extra,
                  "extra=1&extra=3");
    }
    /* input type=image: submitter sending name.x / name.y */
    {
        static const char html[] =
            "<html><body><form method=\"post\" action=\"/map\">"
            "<input name=\"q\" value=\"x\">"
            "<input type=\"image\" name=\"pin\" alt=\"Pin it\" "
            "src=\"/p.png\">"
            "<input type=\"image\" alt=\"Go\">"
            "<input type=\"submit\" name=\"op\" value=\"save\">"
            "</form></body></html>";
        parse_html_page(html, "https://example.jp/map", 0, 0);
        check_int("image button count", g_form_button_count, 3);
        check_int("image flag", g_form_buttons[0].is_image, 1);
        check_int("submit not image", g_form_buttons[2].is_image, 0);
        check_int("image not a field", g_form_field_count, 1);
        g_form_buttons[0].click_x = 12;
        g_form_buttons[0].click_y = 7;
        g_form_submit_idx = 0;
        form_build_all_body(body, sizeof(body));
        check_str("image body named", body, "q=x&pin.x=12&pin.y=7");
        g_form_submit_idx = 1;            /* nameless, keyboard 0,0 */
        form_build_all_body(body, sizeof(body));
        check_str("image body nameless", body, "q=x&x=0&y=0");
        g_form_submit_idx = 2;
        form_build_all_body(body, sizeof(body));
        check_str("plain submit still value", body, "q=x&op=save");
        check_int("input image", form_input_is_image("image"), 1);
        check_int("input imagex not", form_input_is_image("imagex"), 0);
        /* alt text is the button line */
        int alt_line = 0;
        for (int i = 0; i < g_page_count; i++)
            if (g_page_kind[i] == 7 &&
                strcmp(g_page_lines[i], "Pin it") == 0)
                alt_line = 1;
        check_int("image alt line", alt_line, 1);
    }

    printf(fails ? "%d FAILURES\n" : "all form checks passed\n", fails);
    return fails ? 1 : 0;
}
