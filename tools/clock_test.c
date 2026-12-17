/* Host-side Clock core test (hand geometry, stopwatch, timer, fmt).
 * Build: clang -O1 -o /tmp/clock_test tools/clock_test.c
 * Run: /tmp/clock_test  (exit 0 = all checks pass)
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
static void check_near(const char *label, int got, int want, int tol)
{
    if (got < want - tol || got > want + tol) {
        printf("FAIL %s: got %d want %d+-%d\n", label, got, want, tol);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}

int main(void)
{
    int dx, dy;
    /* hand geometry: 0 = up, 15 steps = right, 30 = down, 45 = left */
    clock_hand(0, 100, &dx, &dy);
    check_int("hand up dx", dx, 0);
    check_int("hand up dy", dy, -100);
    clock_hand(15000, 100, &dx, &dy);
    check_int("hand right dx", dx, 100);
    check_int("hand right dy", dy, 0);
    clock_hand(30000, 100, &dx, &dy);
    check_int("hand down dx", dx, 0);
    check_int("hand down dy", dy, 100);
    clock_hand(45000, 100, &dx, &dy);
    check_int("hand left dx", dx, -100);
    check_int("hand left dy", dy, 0);
    /* 7.5 steps = 45 degrees: dx == -dy, ~70.7 for len 100 */
    clock_hand(7500, 100, &dx, &dy);
    check_near("hand 45deg dx", dx, 71, 2);
    check_near("hand 45deg dy", dy, -71, 2);
    /* wrap + negative */
    clock_hand(60000, 100, &dx, &dy);
    check_int("hand wrap dy", dy, -100);
    clock_hand(-15000, 100, &dx, &dy);
    check_int("hand negative dx", dx, -100);
    /* interpolation is monotonic between table entries */
    int prev = -1000, mono = 1;
    for (int v = 0; v <= 15000; v += 250) {
        clock_hand(v, 1000, &dx, &dy);
        if (dx < prev)
            mono = 0;
        prev = dx;
    }
    check_int("hand interp monotonic", mono, 1);
    /* length preserved within rounding at several angles */
    int len_ok = 1;
    for (int v = 0; v < 60000; v += 1731) {
        clock_hand(v, 185, &dx, &dy);
        int d2 = dx * dx + dy * dy;
        if (d2 < 180 * 180 || d2 > 190 * 190)
            len_ok = 0;
    }
    check_int("hand length preserved", len_ok, 1);

    /* duration formatting */
    char buf[24];
    clock_fmt_dur(buf, sizeof(buf), 0);
    check_str("fmt 0", buf, "00:00.00");
    clock_fmt_dur(buf, sizeof(buf), 61234);
    check_str("fmt 61.234s", buf, "01:01.23");
    clock_fmt_dur(buf, sizeof(buf), 599999);
    check_str("fmt 9:59.999", buf, "09:59.99");
    clock_fmt_dur(buf, sizeof(buf), 3600000);
    check_str("fmt 1h", buf, "1:00:00.00");
    clock_fmt_dur(buf, sizeof(buf), 3661234);
    check_str("fmt 1h1m", buf, "1:01:01.23");
    clock_fmt_dur(buf, sizeof(buf), 3599999);
    check_str("fmt just under 1h", buf, "59:59.99");

    /* stopwatch: start/stop banks time, laps, reset */
    stopwatch sw;
    memset(&sw, 0, sizeof(sw));
    check_int("sw idle elapsed", (long long)sw_elapsed(&sw, 5000), 0);
    sw_toggle(&sw, 1000);               /* start at t=1000 */
    check_int("sw running", sw.running, 1);
    check_int("sw elapsed 2.5s", (long long)sw_elapsed(&sw, 3500),
              2500);
    check_int("sw lap1", sw_lap(&sw, 3500), 1);
    check_int("sw lap1 total", (long long)sw.laps[0], 2500);
    sw_toggle(&sw, 4000);               /* stop: banked 3000 */
    check_int("sw stopped elapsed", (long long)sw_elapsed(&sw, 99999),
              3000);
    check_int("sw lap while stopped rejected", sw_lap(&sw, 5000), 0);
    sw_toggle(&sw, 10000);              /* resume */
    check_int("sw resumed elapsed", (long long)sw_elapsed(&sw, 11500),
              4500);
    check_int("sw lap2", sw_lap(&sw, 11500), 1);
    check_int("sw lap2 total", (long long)sw.laps[1], 4500);
    sw_reset(&sw);
    check_int("sw reset elapsed", (long long)sw_elapsed(&sw, 20000),
              0);
    check_int("sw reset laps", sw.lap_count, 0);
    /* lap cap */
    sw_toggle(&sw, 0);
    int laps = 0;
    for (int i = 0; i < 20; i++)
        laps += sw_lap(&sw, (u64)(i + 1) * 1000);
    check_int("sw lap cap", laps, CLOCK_LAPS);

    /* countdown: adjust, run, pause, fire exactly once */
    countdown tm;
    memset(&tm, 0, sizeof(tm));
    tm.set_ms = 5 * 60 * 1000;
    tm.remain_ms = tm.set_ms;
    timer_adjust(&tm, 60 * 1000);
    check_int("timer adjust +1m", (long long)tm.set_ms, 360000);
    check_int("timer adjust remain", (long long)tm.remain_ms, 360000);
    timer_adjust(&tm, -10 * 60 * 1000);
    check_int("timer adjust clamp 0", (long long)tm.set_ms, 0);
    timer_toggle(&tm, 1000);            /* zero: cannot start */
    check_int("timer zero cannot start", tm.running, 0);
    timer_adjust(&tm, 90 * 1000);
    timer_toggle(&tm, 1000);            /* start 90s at t=1000 */
    check_int("timer running", tm.running, 1);
    check_int("timer remaining mid",
              (long long)timer_remaining(&tm, 31000), 60000);
    timer_adjust(&tm, 60 * 1000);       /* ignored while running */
    check_int("timer adjust while running ignored",
              (long long)tm.set_ms, 90000);
    timer_toggle(&tm, 31000);           /* pause at 60s left */
    check_int("timer paused remaining",
              (long long)timer_remaining(&tm, 999999), 60000);
    check_int("timer poll paused", timer_poll(&tm, 999999), 0);
    timer_toggle(&tm, 100000);          /* resume */
    check_int("timer poll before zero", timer_poll(&tm, 159999), 0);
    check_int("timer fires at zero", timer_poll(&tm, 160000), 1);
    check_int("timer fired flag", tm.fired, 1);
    check_int("timer stopped after fire", tm.running, 0);
    check_int("timer fires once only", timer_poll(&tm, 200000), 0);
    check_int("timer remaining zero",
              (long long)timer_remaining(&tm, 200000), 0);
    timer_reset(&tm);
    check_int("timer reset remain", (long long)tm.remain_ms, 90000);
    check_int("timer reset fired", tm.fired, 0);
    /* adjust clamp at max */
    timer_adjust(&tm, (i64)TIMER_MAX_MS);
    check_int("timer adjust clamp max", (long long)tm.set_ms,
              (long long)TIMER_MAX_MS);

    printf(fails ? "FAILED: %d\n" : "ALL PASS\n", fails);
    return fails ? 1 : 0;
}
