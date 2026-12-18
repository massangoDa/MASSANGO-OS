/* Host-side Calendar core test (leap years, weekday, day/month
 * moves, memo parse/serialize/set/delete).
 * Build: clang -O1 -o /tmp/calendar_test tools/calendar_test.c
 * Run: /tmp/calendar_test  (exit 0 = all checks pass)
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
static void check_str(const char *label, const char *got,
                      const char *want)
{
    if (!got || strcmp(got, want) != 0) {
        printf("FAIL %s: got %s want %s\n", label,
               got ? got : "(null)", want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}

int main(void)
{
    /* Leap years / month lengths. */
    check_int("2024 leap", cal_is_leap(2024), 1);
    check_int("2026 not leap", cal_is_leap(2026), 0);
    check_int("2000 leap (400)", cal_is_leap(2000), 1);
    check_int("2100 not leap (100)", cal_is_leap(2100), 0);
    check_int("Feb 2024 = 29", cal_days_in_month(2024, 2), 29);
    check_int("Feb 2026 = 28", cal_days_in_month(2026, 2), 28);
    check_int("Dec = 31", cal_days_in_month(2026, 12), 31);
    check_int("Apr = 30", cal_days_in_month(2026, 4), 30);
    check_int("valid 2024-02-29", cal_valid_date(2024, 2, 29), 1);
    check_int("invalid 2026-02-29", cal_valid_date(2026, 2, 29), 0);
    check_int("invalid month 13", cal_valid_date(2026, 13, 1), 0);
    check_int("invalid year 1969", cal_valid_date(1969, 1, 1), 0);

    /* Weekdays (0=Sun). */
    check_int("2000-01-01 Sat", cal_weekday(2000, 1, 1), 6);
    check_int("1970-01-01 Thu", cal_weekday(1970, 1, 1), 4);
    check_int("2024-02-29 Thu", cal_weekday(2024, 2, 29), 4);
    check_int("2026-12-01 Tue", cal_weekday(2026, 12, 1), 2);
    check_int("2026-12-18 Fri", cal_weekday(2026, 12, 18), 5);
    check_int("2100-01-01 Fri", cal_weekday(2100, 1, 1), 5);

    /* Day moves across month/year/leap boundaries. */
    int y = 2026, m = 12, d = 31;
    cal_move_day(&y, &m, &d, 1);
    check_int("2026-12-31 +1y", y, 2027);
    check_int("2026-12-31 +1m", m, 1);
    check_int("2026-12-31 +1d", d, 1);
    y = 2024; m = 2; d = 28;
    cal_move_day(&y, &m, &d, 1);
    check_int("2024-02-28 +1 = 29", d, 29);
    cal_move_day(&y, &m, &d, 1);
    check_int("2024-02-29 +1m = Mar", m, 3);
    check_int("2024-02-29 +1d = 1", d, 1);
    cal_move_day(&y, &m, &d, -7);
    check_int("2024-03-01 -7m = Feb", m, 2);
    check_int("2024-03-01 -7d = 23", d, 23);
    y = 1970; m = 1; d = 1;
    cal_move_day(&y, &m, &d, -5);
    check_int("clamp at 1970-01-01", y * 10000 + m * 100 + d, 19700101);
    y = 2100; m = 12; d = 31;
    cal_move_day(&y, &m, &d, 5);
    check_int("clamp at 2100-12-31", y * 10000 + m * 100 + d, 21001231);

    /* Month moves with day clamping. */
    y = 2026; m = 1; d = 31;
    cal_add_months(&y, &m, &d, 1);
    check_int("Jan31 +1mo = Feb", m, 2);
    check_int("Jan31 +1mo clamps 28", d, 28);
    cal_add_months(&y, &m, &d, -2);
    check_int("Feb -2mo = Dec prev", y * 100 + m, 202512);
    y = 2026; m = 12; d = 15;
    cal_add_months(&y, &m, &d, 13);
    check_int("Dec +13mo = Jan+2y", y * 100 + m, 202801);

    /* Memo store: set/get/replace/delete/sort. */
    static cal_store st;
    st.count = 0;
    check_int("set christmas", cal_set(&st, 2026, 12, 25, "cake"), 1);
    check_int("set earlier", cal_set(&st, 2026, 12, 18, "release"), 1);
    check_int("count 2", st.count, 2);
    check_int("sorted first is 18th", st.items[0].d, 18);
    check_str("get 25th", cal_get(&st, 2026, 12, 25), "cake");
    check_int("get missing null", cal_get(&st, 2026, 12, 26) == 0, 1);
    check_int("replace", cal_set(&st, 2026, 12, 25, "party"), 1);
    check_int("count still 2", st.count, 2);
    check_str("replaced text", cal_get(&st, 2026, 12, 25), "party");
    check_int("delete via empty", cal_set(&st, 2026, 12, 25, ""), 1);
    check_int("count 1 after delete", st.count, 1);
    check_int("delete missing = 0", cal_set(&st, 2026, 12, 25, ""), 0);
    check_int("invalid date rejected",
              cal_set(&st, 2026, 2, 30, "x"), 0);

    /* Serialize + parse round trip, malformed lines skipped. */
    cal_set(&st, 2027, 1, 1, "new year");
    char buf[4096];
    cal_serialize(&st, buf, sizeof(buf));
    check_str("serialized", buf,
              "2026-12-18 release\n2027-01-01 new year\n");
    static cal_store st2;
    cal_parse(&st2, "garbage line\n2026-13-01 bad month\n"
                    "2026-12-18 release\r\n2027-01-01 new year\n"
                    "2026-02-30 bad day\n");
    check_int("parsed count", st2.count, 2);
    check_str("parsed crlf stripped", cal_get(&st2, 2026, 12, 18),
              "release");
    check_str("parsed new year", cal_get(&st2, 2027, 1, 1),
              "new year");
    cal_parse(&st2, 0);
    check_int("parse null = empty", st2.count, 0);
    cal_parse(&st2, "");
    check_int("parse empty = empty", st2.count, 0);

    /* Long memo truncates to fit. */
    char long_text[80];
    memset(long_text, 'a', sizeof(long_text) - 1);
    long_text[sizeof(long_text) - 1] = 0;
    cal_set(&st2, 2026, 6, 1, long_text);
    check_int("memo truncated", (int)strlen(cal_get(&st2, 2026, 6, 1)),
              CAL_MEMO_LEN - 1);

    /* Date formatting zero-pads. */
    char date[16];
    cal_fmt_date(date, sizeof(date), 2026, 1, 5);
    check_str("fmt 2026-01-05", date, "2026-01-05");

    if (fails) {
        printf("%d FAILURES\n", fails);
        return 1;
    }
    printf("all calendar checks passed\n");
    return 0;
}
