/* Host-side battery percent test.
 * Build: clang -O1 -o /tmp/battery_test tools/battery_test.c
 * Run: /tmp/battery_test  (exit 0 = all checks pass)
 *
 * Regression: g_battery_remaining started at 0, so a battery whose
 * _BST remaining capacity was unknown (0xffffffff, never stored)
 * displayed 0% as soon as _BIF/_BFC gave a full capacity.
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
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

int main(void)
{
    /* Fresh state: nothing known yet, must not read as empty. */
    check_int("initial remaining unknown", g_battery_remaining, -1);
    check_int("initial percent unknown", g_battery_percent, -1);
    check_int("unknown remaining, known full",
              battery_percent_calc(-1, 5000), -1);
    check_int("known remaining, unknown full",
              battery_percent_calc(2500, 0), -1);
    check_int("half", battery_percent_calc(2500, 5000), 50);
    check_int("empty is really 0", battery_percent_calc(0, 5000), 0);
    check_int("full", battery_percent_calc(5000, 5000), 100);
    check_int("over full clamps", battery_percent_calc(6000, 5000), 100);
    check_int("third truncates", battery_percent_calc(1, 3), 33);
    check_int("large capacities no overflow",
              battery_percent_calc(2000000000, 2000000000), 100);
    printf(fails ? "BATTERY TEST FAIL (%d)\n" : "BATTERY TEST PASS\n",
           fails);
    return fails ? 1 : 0;
}
