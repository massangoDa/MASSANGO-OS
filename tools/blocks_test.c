/* Host-side Blocks core test (7-bag, collide, move/rotate/kick,
 * lock, line clear + scoring, hold, hard/soft drop, game over,
 * key map, best-score parse).
 * Build: clang -O1 -o /tmp/blocks_test tools/blocks_test.c
 * Run: /tmp/blocks_test  (exit 0 = all checks pass)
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
static int count_filled(const blocks_game *g)
{
    int n = 0;
    for (int i = 0; i < BLOCKS_W * BLOCKS_H; i++)
        if (g->cell[i])
            n++;
    return n;
}
/* Empty board with a chosen falling piece at spawn. */
static void set_piece(blocks_game *g, int piece)
{
    blocks_init(g, 12345);
    for (int i = 0; i < BLOCKS_W * BLOCKS_H; i++)
        g->cell[i] = 0;
    g->score = 0;
    g->lines = 0;
    g->pieces = 0;
    g->over = 0;
    blocks_spawn(g, piece);
}

int main(void)
{
    blocks_game g;

    /* 7-bag: first 7 pieces (cur, next, 5 draws) are a permutation,
     * and so are the next 7. */
    blocks_init(&g, 42);
    int seen[7] = {0, 0, 0, 0, 0, 0, 0};
    seen[g.piece]++;
    seen[g.next]++;
    for (int i = 0; i < 5; i++)
        seen[blocks_draw_piece(&g)]++;
    int perm = 1;
    for (int i = 0; i < 7; i++)
        if (seen[i] != 1)
            perm = 0;
    check_int("first bag is a permutation", perm, 1);
    memset(seen, 0, sizeof(seen));
    for (int i = 0; i < 7; i++)
        seen[blocks_draw_piece(&g)]++;
    perm = 1;
    for (int i = 0; i < 7; i++)
        if (seen[i] != 1)
            perm = 0;
    check_int("second bag is a permutation", perm, 1);
    check_int("init board empty", count_filled(&g), 0);
    check_int("init not over", g.over, 0);

    /* Move + walls: O piece spans px..px+1. */
    set_piece(&g, BLOCKS_O);
    check_int("move left", blocks_move(&g, -1), 1);
    while (blocks_move(&g, -1))
        ;
    check_int("O stops at left wall", g.px, 0);
    while (blocks_move(&g, 1))
        ;
    check_int("O stops at right wall", g.px, BLOCKS_W - 2);

    /* Rotate: T CW then CCW returns; O never rotates. */
    set_piece(&g, BLOCKS_T);
    check_int("T rotate CW", blocks_rotate(&g, 1), 1);
    check_int("T rot state 1", g.rot, 1);
    check_int("T rotate CCW back", blocks_rotate(&g, -1), 1);
    check_int("T rot state 0", g.rot, 0);
    set_piece(&g, BLOCKS_O);
    check_int("O rotate is no-op", blocks_rotate(&g, 1), 0);

    /* Wall kick: vertical I hugging the left wall rotates to
     * horizontal by kicking right instead of failing. */
    set_piece(&g, BLOCKS_I);
    blocks_rotate(&g, 1);               /* vertical, cells x=px */
    while (blocks_move(&g, -1))
        ;
    check_int("vertical I at wall", g.px, 0);
    check_int("I rotate kicks off wall", blocks_rotate(&g, 1), 1);
    check_int("kicked I inside well",
              blocks_collide(&g, g.piece, g.rot, g.px, g.py), 0);

    /* Gravity step + ghost + soft drop scoring. */
    set_piece(&g, BLOCKS_O);
    check_int("ghost y for O on empty well", blocks_ghost_y(&g),
              BLOCKS_H - 2);
    check_int("step falls", blocks_step(&g), 1);
    check_int("soft drop falls", blocks_soft_drop(&g), 1);
    check_int("soft drop +1 point", g.score, 1);
    g.py = BLOCKS_H - 2;
    check_int("grounded at floor", blocks_grounded(&g), 1);
    check_int("soft drop grounded no-op", blocks_soft_drop(&g), 0);
    check_int("step locks when grounded", blocks_step(&g), 2);
    check_int("locked O writes 4 cells", count_filled(&g), 4);
    check_int("pieces counted", g.pieces, 1);

    /* Hard drop: distance, +2/cell, locks, spawns next. */
    set_piece(&g, BLOCKS_O);
    int want_next = g.next;
    int dist = blocks_hard_drop(&g);
    check_int("hard drop distance", dist, BLOCKS_H - 3);
    check_int("hard drop score", g.score, 2 * (BLOCKS_H - 3));
    check_int("hard drop locked cells", count_filled(&g), 4);
    check_int("next piece spawned", g.piece, want_next);
    check_int("no lines on empty well", g.last_lines, 0);

    /* Single line: bottom row full except the O footprint. */
    set_piece(&g, BLOCKS_O);
    for (int x = 0; x < BLOCKS_W; x++)
        if (x != 4 && x != 5)
            g.cell[(BLOCKS_H - 1) * BLOCKS_W + x] = 1;
    blocks_hard_drop(&g);               /* O lands px=4, rows 18-19 */
    check_int("single line cleared", g.last_lines, 1);
    check_int("single line gain 100x level", g.last_gain, 100);
    check_int("lines total", g.lines, 1);
    check_int("row above fell down", count_filled(&g), 2);

    /* Four lines: bottom 4 rows full except column 9, vertical I. */
    set_piece(&g, BLOCKS_I);
    for (int y = BLOCKS_H - 4; y < BLOCKS_H; y++)
        for (int x = 0; x < BLOCKS_W - 1; x++)
            g.cell[y * BLOCKS_W + x] = 1;
    blocks_rotate(&g, 1);               /* vertical */
    while (blocks_move(&g, 1))
        ;
    check_int("vertical I in column 9", g.px, 9);
    blocks_hard_drop(&g);
    check_int("four lines cleared", g.last_lines, 4);
    check_int("four line gain 800", g.last_gain, 800);
    check_int("well empty after 4-line clear", count_filled(&g), 0);

    /* Level + gravity curve. */
    set_piece(&g, BLOCKS_T);
    check_int("level 1 at 0 lines", blocks_level(&g), 1);
    g.lines = 10;
    check_int("level 2 at 10 lines", blocks_level(&g), 2);
    g.lines = 25;
    check_int("level 3 at 25 lines", blocks_level(&g), 3);
    check_int("interval level 1", blocks_interval_ms(1), 800);
    check_int("interval speeds up",
              blocks_interval_ms(2) < blocks_interval_ms(1), 1);
    check_int("interval floor", blocks_interval_ms(99), 60);

    /* Hold: first hold takes next, second blocked until a lock,
     * then swaps back. */
    blocks_init(&g, 777);
    int first = g.piece, second = g.next;
    check_int("hold succeeds", blocks_hold(&g), 1);
    check_int("held piece stored", g.hold, first);
    check_int("next spawned after hold", g.piece, second);
    check_int("second hold blocked", blocks_hold(&g), 0);
    blocks_hard_drop(&g);               /* lock re-arms hold */
    int cur = g.piece;
    check_int("hold re-armed after lock", blocks_hold(&g), 1);
    check_int("swap brings held back", g.piece, first);
    check_int("swap stores current", g.hold, cur);

    /* Game over: spawn area blocked, locking ends the game. */
    set_piece(&g, BLOCKS_T);
    /* Block exactly the O spawn footprint; park T at the floor. */
    g.cell[1 * BLOCKS_W + 4] = 1;
    g.cell[1 * BLOCKS_W + 5] = 1;
    g.cell[2 * BLOCKS_W + 4] = 1;
    g.cell[2 * BLOCKS_W + 5] = 1;
    g.py = BLOCKS_H - 2;
    g.next = BLOCKS_O;
    blocks_lock(&g);
    check_int("blocked spawn is game over", g.over, 1);
    check_int("move after over no-op", blocks_move(&g, 1), 0);
    check_int("step after over no-op", blocks_step(&g), 0);

    /* Key map. */
    check_int("key a left", blocks_key_action('a'), BLOCKS_LEFT);
    check_int("key H left", blocks_key_action('H'), BLOCKS_LEFT);
    check_int("key l right", blocks_key_action('l'), BLOCKS_RIGHT);
    check_int("key j soft", blocks_key_action('j'), BLOCKS_SOFT);
    check_int("key x CW", blocks_key_action('x'), BLOCKS_CW);
    check_int("key z CCW", blocks_key_action('z'), BLOCKS_CCW);
    check_int("key space drop", blocks_key_action(' '), BLOCKS_DROP);
    check_int("key c hold", blocks_key_action('c'), BLOCKS_HOLD);
    check_int("key p pause", blocks_key_action('p'), BLOCKS_PAUSE);
    check_int("key ? none", blocks_key_action('?'), BLOCKS_NONE);

    /* Best-score parse. */
    check_int("parse 'best 1234'", blocks_parse_best("best 1234\n"),
              1234);
    check_int("parse plain number", blocks_parse_best("567"), 567);
    check_int("parse empty", blocks_parse_best(""), 0);
    check_int("parse NULL", blocks_parse_best(NULL), 0);

    printf(fails ? "FAILED %d checks\n" : "ALL OK\n", fails);
    return fails ? 1 : 0;
}
