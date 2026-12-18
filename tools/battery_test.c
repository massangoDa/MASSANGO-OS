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
    /* Diag stage classification: each failure is distinguishable. */
    check_int("diag bst missing",
              battery_diag_classify(0, -1, -1, 0xffffffffULL, 0), 2);
    check_int("diag bst not pkg",
              battery_diag_classify(1, 1, -1, 0xffffffffULL, 0), 3);
    check_int("diag bst none type",
              battery_diag_classify(1, 0, -1, 0xffffffffULL, 0), 3);
    check_int("diag bst short",
              battery_diag_classify(1, 4, 2, 0xffffffffULL, 0), 4);
    check_int("diag remaining sentinel",
              battery_diag_classify(1, 4, 4, 0xffffffffULL, 5000), 5);
    check_int("diag remaining too large",
              battery_diag_classify(1, 4, 4, 0x80000000ULL, 5000), 5);
    check_int("diag full zero",
              battery_diag_classify(1, 4, 4, 2500, 0), 6);
    check_int("diag full sentinel",
              battery_diag_classify(1, 4, 4, 2500, 0xffffffffULL), 6);
    check_int("diag ok",
              battery_diag_classify(1, 4, 4, 2500, 5000), 7);
    check_int("diag ok empty battery",
              battery_diag_classify(1, 4, 4, 0, 5000), 7);
    check_int("diag initial stage", g_batt_diag_stage, 0);
    printf(fails ? "BATTERY TEST FAIL (%d)\n" : "BATTERY TEST PASS\n",
           fails);
    return fails ? 1 : 0;
}
