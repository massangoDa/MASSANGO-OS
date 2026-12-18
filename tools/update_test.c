/* Host-side update-source test: GitHub Releases default URL,
 * old-default migration, redirect Location parsing with long
 * signed URLs, manifest parsing, long-path request building.
 * Build: clang -O1 -o /tmp/update_test tools/update_test.c
 * Run: /tmp/update_test  (exit 0 = all checks pass)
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
    /* default source is GitHub Releases latest manifest */
    check("default is github releases latest manifest",
          strcmp(UPDATE_URL_DEFAULT,
                 "https://github.com/massangoDa/MASSANGO-OS/"
                 "releases/latest/download/manifest.txt") == 0);
    check("default fits g_update_url / FS.DAT field",
          (int)strlen(UPDATE_URL_DEFAULT) < 256);
    check("compiled-in g_update_url is the default",
          strcmp(g_update_url, UPDATE_URL_DEFAULT) == 0);

    /* migration: old defaults replaced, custom/default kept */
    check("old LAN default migrates",
          update_url_is_old_default(UPDATE_URL_OLD_LAN));
    check("old update.massango.jp default migrates",
          update_url_is_old_default(UPDATE_URL_OLD_SERVER));
    check("github default does not migrate",
          !update_url_is_old_default(UPDATE_URL_DEFAULT));
    check("custom URL does not migrate",
          !update_url_is_old_default(
              "https://example.com/manifest.txt"));

    /* status parsing */
    check("302 parsed",
          http_status_code("HTTP/1.1 302 Found\r\n") == 302);
    check("200 parsed",
          http_status_code("HTTP/1.1 200 OK\r\n") == 200);
    check("garbage status is 0",
          http_status_code("hello") == 0);

    /* Location extraction: long signed release-assets URL (>700
     * chars, like GitHub's) must survive intact */
    static char resp[4096], want[1536], got[1536];
    strcpy(want,
           "https://release-assets.githubusercontent.com/"
           "github-production-release-asset/123456789/"
           "01234567-89ab-cdef-0123-456789abcdef?sp=r&sv=2018-11-09"
           "&sr=b&spr=https&se=2026-12-18T09%3A00%3A00Z&rscd="
           "attachment%3B+filename%3Dmanifest.txt&rsct="
           "application%2Foctet-stream&skoid=11111111-2222-3333-"
           "4444-555555555555&sktid=66666666-7777-8888-9999-"
           "aaaaaaaaaaaa&skt=2026-12-18T08%3A00%3A00Z&ske="
           "2026-12-18T09%3A00%3A00Z&sks=b&skv=2018-11-09&sig="
           "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
           "0123456789%2B%2F%3D&jwt=eyJhbGciOiJIUzI1NiIsInR5cCI6"
           "IkpXVCJ9.eyJpc3MiOiJnaXRodWIuY29tIiwiYXVkIjoicmVsZWFz"
           "ZS1hc3NldHMuZ2l0aHVidXNlcmNvbnRlbnQuY29tIiwia2V5Ijoia2V"
           "5MSIsImV4cCI6MTc5MDAwMDAwMCwibmJmIjoxNzg5OTk5NzAwLCJwYX"
           "RoIjoicmVsZWFzZWFzc2V0cHJvZHVjdGlvbi5ibG9iLmNvcmUud2luZ"
           "G93cy5uZXQifQ.signaturepart0123456789abcdef&response-"
           "content-disposition=attachment%3B%20filename%3D"
           "manifest.txt&response-content-type=application%2F"
           "octet-stream");
    check("signed URL fixture is long", strlen(want) > 700);
    snprintf(resp, sizeof(resp),
             "HTTP/1.1 302 Found\r\nLocation: %s\r\n"
             "Content-Length: 0\r\n\r\n", want);
    const char *body = strstr(resp, "\r\n\r\n") + 4;
    check("long Location extracted intact",
          http_header_location(resp, (int)(body - resp), got,
                               sizeof(got)) &&
          strcmp(got, want) == 0);
    /* absolute Location resolves to itself, untruncated */
    static char resolved[1536];
    resolve_href(UPDATE_URL_DEFAULT, got, resolved,
                 sizeof(resolved));
    check("absolute signed URL resolves intact",
          strcmp(resolved, want) == 0);
    check("no Location -> 0",
          !http_header_location("HTTP/1.1 200 OK\r\n\r\nx", 19,
                                got, sizeof(got)));

    /* request building with the long signed path: full path and
     * terminating blank line must fit the 6144 request buffer */
    const char *path = want + strlen("https://"
                       "release-assets.githubusercontent.com");
    static char request[6144];
    build_http_request(request, sizeof(request), 1,
                       "release-assets.githubusercontent.com",
                       path, NULL, NULL);
    check("long path intact in request",
          strstr(request, path) != NULL);
    int rl = (int)strlen(request);
    check("request ends with blank line",
          rl > 4 && strcmp(request + rl - 4, "\r\n\r\n") == 0);

    /* manifest parsing: pinned per-version download URL */
    char version[32], url[768], sha[80];
    int size = 0;
    const char *manifest =
        "version=1.15.42\n"
        "url=https://github.com/massangoDa/MASSANGO-OS/releases/"
        "download/v1.15.42/BOOTX64.EFI\n"
        "size=1234567\n"
        "sha256=0123456789abcdef0123456789abcdef0123456789abcdef"
        "0123456789abcdef\n";
    check("manifest parses",
          parse_update_manifest(manifest, version, sizeof(version),
                                url, sizeof(url), &size, sha,
                                sizeof(sha)));
    check("manifest version", strcmp(version, "1.15.42") == 0);
    check("manifest url is pinned to the version",
          strstr(url, "/releases/download/v1.15.42/BOOTX64.EFI") &&
          !strstr(url, "latest"));
    check("manifest size", size == 1234567);
    check("manifest sha", strlen(sha) == 64);
    check("empty manifest rejected",
          !parse_update_manifest("", version, sizeof(version), url,
                                 sizeof(url), &size, sha,
                                 sizeof(sha)));

    /* bare-host normalize still works for the server fallback */
    char bare[256] = "https://update.massango.jp";
    update_url_normalize(bare, sizeof(bare));
    check("bare host gets /manifest.txt",
          strcmp(bare, UPDATE_URL_OLD_SERVER) == 0);
    char full[256];
    strcpy(full, UPDATE_URL_DEFAULT);
    update_url_normalize(full, sizeof(full));
    check("github default unchanged by normalize",
          strcmp(full, UPDATE_URL_DEFAULT) == 0);

    check("version_newer", version_newer("1.15.42", "1.15.41") &&
          !version_newer("1.15.42", "1.15.42"));

    printf(fails ? "%d FAILURES\n" : "all checks pass\n", fails);
    return fails != 0;
}
