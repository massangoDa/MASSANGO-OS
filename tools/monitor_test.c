/* Host-side Monitor core test (UEFI memory-map summary, percent/bar
 * math, size/uptime formatting, history ring).
 * Build: clang -O1 -o /tmp/monitor_test tools/monitor_test.c
 * Run: /tmp/monitor_test  (exit 0 = all checks pass)
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../uefi/main.c"

static int fails;
static void check_int(const char *label, long long got, long long want)
{
    if (got != want) {
        printf("FAIL %s: got %lld want %lld\n", label, got, want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}
static void check_str(const char *label, const char *got,
                      const char *want)
{
    if (strcmp(got, want) != 0) {
        printf("FAIL %s: got '%s' want '%s'\n", label, got, want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}
/* Write one EFI_MEMORY_DESCRIPTOR (40-byte v1 layout) at buf+off. */
static void put_desc(u8 *buf, int off, u32 type, u64 pages)
{
    memset(buf + off, 0, 40);
    buf[off] = (u8)type;
    buf[off + 1] = (u8)(type >> 8);
    for (int i = 0; i < 8; i++)
        buf[off + 24 + i] = (u8)(pages >> (8 * i));
}

int main(void)
{
    /* Map: conventional 1000 + 500, loader data 100, boot code 50,
     * runtime data 25, reserved 9999 (excluded), MMIO 777 (excluded) */
    static u8 map[40 * 7];
    put_desc(map, 0, 7, 1000);
    put_desc(map, 40, 7, 500);
    put_desc(map, 80, 2, 100);
    put_desc(map, 120, 3, 50);
    put_desc(map, 160, 6, 25);
    put_desc(map, 200, 0, 9999);
    put_desc(map, 240, 11, 777);
    mem_summary m;
    check_int("regions parsed",
              memmap_summarize(map, sizeof(map), 40, &m), 7);
    check_int("total excludes reserved/mmio", (long long)m.total_pages,
              1675);
    check_int("free is conventional", (long long)m.free_pages, 1500);
    check_int("largest free", (long long)m.largest_free_pages, 1000);
    check_int("free regions", m.free_regions, 2);

    /* Wider descriptor stride (newer firmware) still parses. */
    static u8 wide[48 * 2];
    put_desc(wide, 0, 7, 256);
    put_desc(wide, 48, 4, 256);
    check_int("wide stride regions",
              memmap_summarize(wide, sizeof(wide), 48, &m), 2);
    check_int("wide stride total", (long long)m.total_pages, 512);
    check_int("wide stride free", (long long)m.free_pages, 256);

    /* Malformed inputs are rejected, not guessed. */
    check_int("null map", memmap_summarize(NULL, 400, 40, &m), 0);
    check_int("desc too small", memmap_summarize(map, 400, 32, &m), 0);
    check_int("map too small", memmap_summarize(map, 39, 40, &m), 0);
    /* Trailing partial descriptor is ignored. */
    check_int("partial tail ignored",
              memmap_summarize(map, 40 * 2 + 20, 40, &m), 2);

    /* Percent / bar math, clamped. */
    check_int("pct half", monitor_used_percent(1000, 500), 50);
    check_int("pct none free", monitor_used_percent(1000, 0), 100);
    check_int("pct all free", monitor_used_percent(1000, 1000), 0);
    check_int("pct zero total", monitor_used_percent(0, 0), 0);
    check_int("pct free>total", monitor_used_percent(100, 200), 0);
    check_int("bar half", monitor_bar_w(50, 200), 100);
    check_int("bar clamp hi", monitor_bar_w(150, 200), 200);
    check_int("bar clamp lo", monitor_bar_w(-5, 200), 0);
    check_int("bar zero width", monitor_bar_w(50, 0), 0);

    /* Size formatting: 256 pages = 1 MiB. */
    char buf[64];
    monitor_fmt_size(buf, sizeof(buf), 256);
    check_str("size 1 MiB", buf, "1 MiB");
    monitor_fmt_size(buf, sizeof(buf), 256 * 512);
    check_str("size 512 MiB", buf, "512 MiB");
    monitor_fmt_size(buf, sizeof(buf), 256 * 1024 * 16);
    check_str("size 16.0 GiB", buf, "16.0 GiB");
    monitor_fmt_size(buf, sizeof(buf), 256 * 1024 * 15 + 256 * 512);
    check_str("size 15.5 GiB", buf, "15.5 GiB");
    monitor_fmt_size(buf, sizeof(buf), 0);
    check_str("size 0", buf, "0 MiB");

    /* Uptime formatting with zero padding. */
    monitor_fmt_uptime(buf, sizeof(buf), 0);
    check_str("uptime 0", buf, "0h 00m 00s");
    monitor_fmt_uptime(buf, sizeof(buf), 3661);
    check_str("uptime 1h", buf, "1h 01m 01s");
    monitor_fmt_uptime(buf, sizeof(buf), 25 * 3600 + 59 * 60 + 59);
    check_str("uptime 25h", buf, "25h 59m 59s");

    /* History ring: fills, then shifts oldest out, clamps values. */
    monitor_hist h;
    h.count = 0;
    monitor_hist_push(&h, 10);
    monitor_hist_push(&h, 150);
    monitor_hist_push(&h, -3);
    check_int("hist count", h.count, 3);
    check_int("hist clamp hi", h.pct[1], 100);
    check_int("hist clamp lo", h.pct[2], 0);
    for (int i = 0; i < MONITOR_HIST + 5; i++)
        monitor_hist_push(&h, i);
    check_int("hist capped", h.count, MONITOR_HIST);
    check_int("hist newest last", h.pct[MONITOR_HIST - 1],
              MONITOR_HIST + 4 > 100 ? 100 : MONITOR_HIST + 4);
    check_int("hist shifted", h.pct[0], 5);

    if (fails) {
        printf("%d FAILURES\n", fails);
        return 1;
    }
    printf("all monitor checks pass\n");
    return 0;
}
