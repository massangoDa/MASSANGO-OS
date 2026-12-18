/* Host-side Paint core test (stamp/brush, pen stroke, flood fill,
 * clear, undo, encode/decode roundtrip).
 * Build: clang -O1 -o /tmp/paint_test tools/paint_test.c
 * Run: /tmp/paint_test  (exit 0 = all checks pass)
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
static int count_color(const paint_state *st, int color)
{
    int n = 0;
    for (int i = 0; i < PAINT_W * PAINT_H; i++)
        if (st->cell[i] == color)
            n++;
    return n;
}

int main(void)
{
    paint_state st;

    /* init: blank paper, ink, brush 1, pen up, clean */
    paint_init(&st);
    check_int("init blank", count_color(&st, 0), PAINT_W * PAINT_H);
    check_int("init color ink", st.color, 1);
    check_int("init brush 1", st.brush, 1);
    check_int("init pen up", st.pen_down, 0);
    check_int("init not dirty", st.dirty, 0);
    check_int("init cursor center x", st.cx, PAINT_W / 2);

    /* move without pen draws nothing; clamped at edges */
    paint_move(&st, 3, -2);
    check_int("move no pen blank", count_color(&st, 1), 0);
    check_int("move x", st.cx, PAINT_W / 2 + 3);
    paint_move(&st, -1000, -1000);
    check_int("clamp x", st.cx, 0);
    check_int("clamp y", st.cy, 0);
    check_int("move into wall no-op", paint_move(&st, -1, 0), 0);

    /* pen stroke: down stamps, moving draws, up stops */
    paint_init(&st);
    paint_set_pen(&st, 1);
    check_int("pen down stamps 1", count_color(&st, 1), 1);
    paint_move(&st, 1, 0);
    paint_move(&st, 1, 0);
    paint_move(&st, 0, 1);
    check_int("stroke draws 4", count_color(&st, 1), 4);
    check_int("stroke dirty", st.dirty, 1);
    paint_set_pen(&st, 0);
    paint_move(&st, 1, 0);
    check_int("pen up no draw", count_color(&st, 1), 4);

    /* undo removes the whole stroke, once */
    check_int("undo stroke", paint_undo(&st), 1);
    check_int("undo blank", count_color(&st, 1), 0);
    check_int("undo twice no-op", paint_undo(&st), 0);

    /* brush 3 stamps 3x3, clipped at corner */
    paint_init(&st);
    st.brush = 3;
    st.color = 2;
    paint_snapshot(&st);
    check_int("brush3 stamps 9", paint_stamp(&st), 9);
    check_int("brush3 count", count_color(&st, 2), 9);
    check_int("restamp same color 0", paint_stamp(&st), 0);
    st.cx = 0; st.cy = 0;
    st.color = 3;
    check_int("brush3 corner clipped", paint_stamp(&st), 4);

    /* brush 2 stamps 2x2 anchored at cursor */
    paint_init(&st);
    st.brush = 2;
    check_int("brush2 stamps 4", paint_stamp(&st), 4);

    /* flood fill: whole canvas, then a walled region */
    paint_init(&st);
    st.color = 5;
    check_int("fill whole canvas", paint_fill(&st),
              PAINT_W * PAINT_H);
    check_int("fill same color no-op", paint_fill(&st), 0);
    paint_undo(&st);
    check_int("fill undo blank", count_color(&st, 0),
               PAINT_W * PAINT_H);
    /* vertical ink wall at x=10 splits the canvas */
    for (int y = 0; y < PAINT_H; y++)
        st.cell[y * PAINT_W + 10] = 1;
    st.cx = 0; st.cy = 0; st.color = 7;
    check_int("fill left region", paint_fill(&st), 10 * PAINT_H);
    check_int("fill does not cross wall",
              st.cell[0 * PAINT_W + 11], 0);
    st.cx = PAINT_W - 1; st.color = 8;
    check_int("fill right region", paint_fill(&st),
              (PAINT_W - 11) * PAINT_H);

    /* clear + undo */
    paint_clear(&st);
    check_int("clear blank", count_color(&st, 0), PAINT_W * PAINT_H);
    check_int("clear pen up", st.pen_down, 0);
    paint_undo(&st);
    check_int("clear undo restores", count_color(&st, 7), 10 * PAINT_H);

    /* encode/decode roundtrip preserves every cell */
    paint_init(&st);
    for (int i = 0; i < PAINT_W * PAINT_H; i++)
        st.cell[i] = (u8)((i * 7 + i / PAINT_W) & 15);
    static char buf[2600];
    int len = paint_encode(&st, buf, (int)sizeof(buf));
    check_int("encode length", len,
              (int)strlen("MASSANGO PAINT 64 36\n") +
              PAINT_H * (PAINT_W + 1));
    check_int("encode fits FS node", len < 8192, 1);
    paint_state st2;
    paint_init(&st2);
    st2.dirty = 1;
    check_int("decode ok", paint_decode(&st2, buf), 1);
    check_int("decode roundtrip",
              memcmp(st.cell, st2.cell, PAINT_W * PAINT_H), 0);
    check_int("decode clean", st2.dirty, 0);
    check_int("encode small cap", paint_encode(&st, buf, 100), 0);

    /* decode tolerates no header, uppercase, truncation */
    paint_init(&st2);
    check_int("decode bare rows", paint_decode(&st2, "0123\nABCD\n"), 1);
    check_int("decode bare cell", st2.cell[3], 3);
    check_int("decode uppercase", st2.cell[4], 10);
    check_int("decode empty", paint_decode(&st2, ""), 0);
    check_int("decode null", paint_decode(&st2, NULL), 0);

    printf(fails ? "FAILURES: %d\n" : "all checks pass\n", fails);
    return fails ? 1 : 0;
}
