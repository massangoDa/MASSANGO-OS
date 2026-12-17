/* Host-side cookie jar test.
 * Build: clang -O1 -o /tmp/cookie_test tools/cookie_test.c
 * Run: /tmp/cookie_test  (exit 0 = all checks pass)
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../uefi/main.c"

static int fails;
static void check(const char *label, const char *host, const char *path,
                  int https, const char *want)
{
    char out[2048];
    cookie_header(host, path, https, out, sizeof(out));
    if (strcmp(out, want) != 0) {
        printf("FAIL %s: got [%s] want [%s]\n", label, out, want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}
static void feed(const char *headers, const char *host, const char *path,
                 int https)
{
    cookie_store_headers(headers, (int)strlen(headers), host, path, https);
}

int main(void)
{
    /* host-only cookie, default path = directory of /login */
    feed("HTTP/1.1 302 Found\r\nSet-Cookie: sid=abc123; HttpOnly\r\n"
         "Location: /home\r\n\r\nbody",
         "example.jp", "/login", 1);
    check("host-only sent", "example.jp", "/home", 1,
          "Cookie: sid=abc123\r\n");
    check("host-only not to subdomain", "www.example.jp", "/", 1, "");
    check("host-only not to other", "evil.jp", "/", 1, "");

    /* Domain cookie reaches subdomains; parent cannot be set by
     * an unrelated host */
    feed("HTTP/1.1 200 OK\r\n"
         "Set-Cookie: pref=dark; Domain=.example.jp; Path=/\r\n\r\n",
         "www.example.jp", "/", 1);
    check("domain cookie to subdomain", "api.example.jp", "/x", 1,
          "Cookie: pref=dark\r\n");
    feed("HTTP/1.1 200 OK\r\n"
         "Set-Cookie: bad=1; Domain=example.jp; Path=/\r\n\r\n",
         "evil.jp", "/", 1);
    check("foreign domain rejected", "example.jp", "/home", 1,
          "Cookie: sid=abc123; pref=dark\r\n");

    /* Path scoping + Secure */
    feed("HTTP/1.1 200 OK\r\n"
         "Set-Cookie: adm=1; Path=/admin; Secure\r\n\r\n",
         "example.jp", "/admin/login", 1);
    check("secure+path match", "example.jp", "/admin/panel", 1,
          "Cookie: sid=abc123; pref=dark; adm=1\r\n");
    check("secure withheld on http", "example.jp", "/admin/panel", 0,
          "Cookie: sid=abc123; pref=dark\r\n");
    check("path mismatch", "example.jp", "/administrator", 1,
          "Cookie: sid=abc123; pref=dark\r\n");
    check("query ignored for path", "example.jp", "/admin?x=1", 1,
          "Cookie: sid=abc123; pref=dark; adm=1\r\n");

    /* Secure set over plain HTTP is rejected */
    feed("HTTP/1.1 200 OK\r\nSet-Cookie: nope=1; Path=/; Secure\r\n\r\n",
         "plain.jp", "/", 0);
    check("secure-over-http rejected", "plain.jp", "/", 1, "");

    /* replacement + Max-Age=0 deletion + value containing '=' */
    feed("HTTP/1.1 200 OK\r\nSet-Cookie: sid=xyz==; Path=/\r\n\r\n",
         "example.jp", "/", 1);
    check("replaced, = in value", "example.jp", "/home", 1,
          "Cookie: sid=xyz==; pref=dark\r\n");
    feed("HTTP/1.1 200 OK\r\n"
         "Set-Cookie: sid=; Path=/; Max-Age=0\r\n\r\n",
         "example.jp", "/", 1);
    check("max-age=0 deletes", "example.jp", "/home", 1,
          "Cookie: pref=dark\r\n");

    /* default-path: cookie set from /a/b/c applies under /a/b/ only */
    feed("HTTP/1.1 200 OK\r\nSet-Cookie: deep=1\r\n\r\n",
         "deep.jp", "/a/b/c", 1);
    check("default-path inside", "deep.jp", "/a/b/d", 1,
          "Cookie: deep=1\r\n");
    check("default-path outside", "deep.jp", "/a/x", 1, "");

    printf(fails ? "%d FAILURES\n" : "all cookie checks passed\n", fails);
    return fails ? 1 : 0;
}
