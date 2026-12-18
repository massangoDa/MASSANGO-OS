/* Host-side Mines game-core test.
 * Build: clang -O1 -o /tmp/mines_test tools/mines_test.c
 * Run: /tmp/mines_test  (exit 0 = all checks pass)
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
static int count_mines(const mines_game *g)
{
    int n = 0;
    for (int i = 0; i < MINES_CELLS; i++)
        n += g->mine[i] ? 1 : 0;
    return n;
}

int main(void)
{
    static mines_game g;

    /* init: empty board, cursor centred, nothing placed yet */
    mines_init(&g, 12345);
    check_int("init not started", g.started, 0);
    check_int("init no mines", count_mines(&g), 0);
    check_int("init cursor x", g.cx, MINES_W / 2);
    check_int("init cursor y", g.cy, MINES_H / 2);

    /* first reveal: exactly MINES_COUNT mines, 3x3 around the
     * first cell guaranteed safe, and that cell opens (flood). */
    check_int("first reveal opens", mines_reveal(&g, 8, 6), 1);
    check_int("mine count", count_mines(&g), MINES_COUNT);
    int safe3 = 1;
    for (int y = 5; y <= 7; y++)
        for (int x = 7; x <= 9; x++)
            if (g.mine[y * MINES_W + x])
                safe3 = 0;
    check_int("first 3x3 safe", safe3, 1);
    check_int("first cell open", g.open[6 * MINES_W + 8], 1);
    check_int("first cell adj 0", mines_adj(&g, 8, 6), 0);
    check_int("flood opened >1", g.opened > 1, 1);
    check_int("not over", g.over, 0);

    /* corner first reveal keeps its (clipped) 3x3 safe too */
    mines_init(&g, 777);
    mines_reveal(&g, 0, 0);
    check_int("corner mine count", count_mines(&g), MINES_COUNT);
    check_int("corner safe", g.mine[0] || g.mine[1] ||
              g.mine[MINES_W] || g.mine[MINES_W + 1], 0);

    /* adjacency counts neighbours only */
    mines_init(&g, 1);
    g.started = 1;
    g.mine[0] = 1;
    g.mine[2] = 1;
    g.mine[MINES_W + 1] = 1;
    check_int("adj of (1,0)", mines_adj(&g, 1, 0), 3);
    check_int("adj of (5,5)", mines_adj(&g, 5, 5), 0);

    /* flagging: toggles, counts, blocks reveal, not on open cells */
    mines_init(&g, 42);
    check_int("flag on", mines_toggle_flag(&g, 3, 3), 1);
    check_int("flags 1", g.flags, 1);
    check_int("flagged reveal blocked", mines_reveal(&g, 3, 3), 0);
    check_int("flag does not start game", g.started, 0);
    check_int("flag off", mines_toggle_flag(&g, 3, 3), 1);
    check_int("flags 0", g.flags, 0);
    mines_reveal(&g, 8, 6);
    check_int("no flag on open cell",
              mines_toggle_flag(&g, 8, 6), 0);

    /* hitting a mine ends the game and marks the cell */
    mines_init(&g, 9);
    g.started = 1;
    g.mine[4 * MINES_W + 4] = 1;
    check_int("mine hit", mines_reveal(&g, 4, 4), 2);
    check_int("over after mine", g.over, 1);
    check_int("not won", g.won, 0);
    check_int("exploded cell", g.exploded, 4 * MINES_W + 4);
    check_int("reveal after over", mines_reveal(&g, 0, 0), 0);
    check_int("flag after over", mines_toggle_flag(&g, 0, 0), 0);

    /* flood fill opens the whole zero region plus its border,
     * but never a mine */
    mines_init(&g, 5);
    g.started = 1;
    for (int y = 0; y < MINES_H; y++)
        g.mine[y * MINES_W + 15] = 1;   /* mine wall on the right */
    /* every safe cell is in the zero region or its border, so
     * this one reveal also clears the board */
    check_int("flood reveal clears", mines_reveal(&g, 0, 0), 3);
    check_int("flood opened all safe cells",
              g.opened, MINES_CELLS - MINES_H);
    check_int("border number open", g.open[14], 1);
    check_int("mine column still closed", g.open[15], 0);

    /* chording: matching flags open the rest; a wrong flag booms */
    mines_init(&g, 3);
    g.started = 1;
    g.mine[0] = 1;                      /* mine at (0,0) */
    for (int y = 0; y < MINES_H; y++)
        g.mine[y * MINES_W + 8] = 1;    /* wall: chord cannot clear */
    check_int("open (1,1)", mines_reveal(&g, 1, 1), 1);
    check_int("chord without flags does nothing",
              mines_reveal(&g, 1, 1), 0);
    mines_toggle_flag(&g, 0, 0);
    check_int("chord opens neighbours", mines_reveal(&g, 1, 1), 1);
    check_int("chord opened (2,2)", g.open[2 * MINES_W + 2], 1);
    check_int("flagged mine stays closed", g.open[0], 0);

    mines_init(&g, 3);
    g.started = 1;
    g.mine[0] = 1;
    mines_reveal(&g, 1, 1);
    mines_toggle_flag(&g, 2, 0);        /* wrong flag */
    check_int("wrong-flag chord booms", mines_reveal(&g, 1, 1), 2);
    check_int("boom cell is the mine", g.exploded, 0);

    /* clearing every safe cell wins */
    mines_init(&g, 11);
    mines_reveal(&g, 8, 6);
    int ev = 0;
    for (int y = 0; y < MINES_H && !g.over; y++)
        for (int x = 0; x < MINES_W && !g.over; x++)
            if (!g.mine[y * MINES_W + x] && !g.open[y * MINES_W + x])
                ev = mines_reveal(&g, x, y);
    check_int("clear event", ev, 3);
    check_int("won", g.won, 1);
    check_int("all safe opened", g.opened,
              MINES_CELLS - MINES_COUNT);

    /* cursor clamps to the board */
    mines_init(&g, 1);
    mines_move(&g, -100, -100);
    check_int("cursor clamp tl", g.cx + g.cy, 0);
    mines_move(&g, 100, 100);
    check_int("cursor clamp br x", g.cx, MINES_W - 1);
    check_int("cursor clamp br y", g.cy, MINES_H - 1);

    /* out-of-board input is ignored */
    check_int("reveal outside", mines_reveal(&g, -1, 0), 0);
    check_int("flag outside", mines_toggle_flag(&g, 0, 99), 0);

    printf(fails ? "FAILURES: %d\n" : "all ok\n", fails);
    return fails ? 1 : 0;
}
