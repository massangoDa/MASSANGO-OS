/* Host-side Calc core test (evaluator + GUI key state machine).
 * Build: clang -O1 -o /tmp/calc_test tools/calc_test.c
 * Run: /tmp/calc_test  (exit 0 = all checks pass)
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../uefi/main.c"

static int fails;
static void check_eval(const char *expr, int ok, i64 want)
{
    i64 v = 0;
    int got = calc_eval(expr, &v);
    if (got != ok || (ok && v != want)) {
        printf("FAIL eval %s: ok=%d v=%lld want ok=%d %lld\n",
               expr, got, (long long)v, ok, (long long)want);
        fails++;
    } else {
        printf("ok   eval %s\n", expr);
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
static void check_int(const char *label, int got, int want)
{
    if (got != want) {
        printf("FAIL %s: got %d want %d\n", label, got, want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}
static void type_keys(calc_state *st, const char *keys)
{
    for (int i = 0; keys[i]; i++)
        calc_key(st, keys[i]);
}

int main(void)
{
    /* evaluator: precedence, parens, unary, division/modulo signs */
    check_eval("1+2*3", 1, 7);
    check_eval("(1+2)*3", 1, 9);
    check_eval("-5+3", 1, -2);
    check_eval("10/3", 1, 3);
    check_eval("-10/3", 1, -3);
    check_eval("-10%3", 1, -1);
    check_eval(" 12 + 8 ", 1, 20);
    check_eval("9223372036854775807", 1, CALC_I64_MAX);
    check_eval("0-9223372036854775807-1", 1, CALC_I64_MIN);
    /* errors: syntax, div by zero, every overflow path */
    check_eval("", 0, 0);
    check_eval("1+", 0, 0);
    check_eval("(1+2", 0, 0);
    check_eval("1/0", 0, 0);
    check_eval("1%0", 0, 0);
    check_eval("9223372036854775808", 0, 0);
    check_eval("9223372036854775807+1", 0, 0);
    check_eval("0-9223372036854775807-2", 0, 0);
    check_eval("3037000500*3037000500", 0, 0);
    check_eval("-3037000500*3037000500", 0, 0);
    check_eval("(0-9223372036854775807-1)/-1", 0, 0);
    check_eval("-(0-9223372036854775807-1)", 0, 0);
    check_eval("5-9223372036854775807", 1, -9223372036854775802LL);

    /* i64 formatting incl. INT64_MIN */
    char buf[24];
    calc_fmt_i64(buf, 0);            check_str("fmt 0", buf, "0");
    calc_fmt_i64(buf, -42);          check_str("fmt -42", buf, "-42");
    calc_fmt_i64(buf, CALC_I64_MIN);
    check_str("fmt min", buf, "-9223372036854775808");

    /* key state machine */
    static calc_state st;
    calc_state_clear(&st);
    type_keys(&st, "12+3");
    check_str("typed expr", st.expr, "12+3");
    i64 pv = 0;
    check_int("preview ok", calc_preview(&st, &pv), 1);
    check_int("preview value", (int)pv, 15);
    calc_key(&st, '=');
    check_int("evaluated", st.evaluated, 1);
    check_int("result", (int)st.result, 15);
    type_keys(&st, "*2=");           /* continue from result */
    check_str("continued expr", st.expr, "15*2");
    check_int("continued result", (int)st.result, 30);
    type_keys(&st, "7");             /* digit starts fresh */
    check_str("fresh after digit", st.expr, "7");
    check_int("not evaluated", st.evaluated, 0);
    type_keys(&st, "+*");            /* operator replacement */
    check_str("op replaced", st.expr, "7*");
    type_keys(&st, "-3=");           /* unary minus after operator */
    check_int("unary after op", (int)st.result, -21);
    calc_key(&st, 'C');
    type_keys(&st, "2(3+4)");        /* implicit multiply */
    check_str("implicit mul", st.expr, "2*(3+4)");
    calc_key(&st, '=');
    check_int("implicit result", (int)st.result, 14);
    calc_key(&st, 'C');
    type_keys(&st, ")");             /* stray close ignored */
    check_str("stray close", st.expr, "");
    type_keys(&st, "1/0=");
    check_int("error set", st.error, 1);
    type_keys(&st, "5");             /* digit recovers from error */
    check_str("error recovery", st.expr, "5");
    check_int("error cleared", st.error, 0);
    calc_key(&st, '\b');
    check_str("backspace", st.expr, "");
    type_keys(&st, "+");             /* leading + ignored */
    check_str("leading plus", st.expr, "");
    type_keys(&st, "-9");
    check_str("leading minus", st.expr, "-9");
    check_int("no preview plain", calc_preview(&st, &pv), 0);

    if (fails) {
        printf("%d FAILURES\n", fails);
        return 1;
    }
    printf("all calc checks pass\n");
    return 0;
}
