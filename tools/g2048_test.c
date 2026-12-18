/* Host-side 2048 core test (slide/merge rules, spawn, undo,
 * game over, key map, tile colors).
 * Build: clang -O1 -o /tmp/g2048_test tools/g2048_test.c
 * Run: /tmp/g2048_test  (exit 0 = all checks pass)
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
/* Set a board from 16 values, no undo, fixed rng. */
static void set_board(g2048_game *g, const int v[16])
{
    g2048_init(g, 12345);
    for (int i = 0; i < 16; i++)
        g->cell[i] = v[i];
    g->score = 0;
    g->moves = 0;
    g->can_undo = 0;
    g->over = 0;
    g->won = g2048_max_tile(g) >= 2048;
    g->last_spawn = -1;
    g->last_gain = 0;
}
static int count_tiles(const g2048_game *g)
{
    int n = 0;
    for (int i = 0; i < 16; i++)
        if (g->cell[i])
            n++;
    return n;
}

int main(void)
{
    g2048_game g;

    /* init: exactly two tiles, each 2 or 4 */
    g2048_init(&g, 42);
    check_int("init spawns 2 tiles", count_tiles(&g), 2);
    int vals_ok = 1;
    for (int i = 0; i < 16; i++)
        if (g.cell[i] && g.cell[i] != 2 && g.cell[i] != 4)
            vals_ok = 0;
    check_int("init tiles are 2/4", vals_ok, 1);
    check_int("init score 0", g.score, 0);
    check_int("init can move", g2048_can_move(&g), 1);

    /* merge once per move: 2 2 2 2 -> 4 4 (+spawn elsewhere) */
    static const int b1[16] = {2,2,2,2, 0,0,0,0, 0,0,0,0, 0,0,0,0};
    set_board(&g, b1);
    check_int("left moves", g2048_move(&g, G2048_LEFT), 1);
    check_int("2 2 2 2 -> 4", g.cell[0], 4);
    check_int("2 2 2 2 -> 4 4", g.cell[1], 4);
    check_int("no double merge to 8", g2048_max_tile(&g), 4);
    check_int("gain 8", g.last_gain, 8);
    check_int("score 8", g.score, 8);
    check_int("spawn after move", count_tiles(&g), 3);

    /* 2 2 4 -> 4 4, the new 4 must not merge with the old 4 */
    static const int b2[16] = {2,2,4,0, 0,0,0,0, 0,0,0,0, 0,0,0,0};
    set_board(&g, b2);
    g2048_move(&g, G2048_LEFT);
    check_int("2 2 4 -> 4", g.cell[0], 4);
    check_int("2 2 4 -> 4 4", g.cell[1], 4);
    check_int("gain 4 only", g.last_gain, 4);

    /* gaps close before merging: 2 0 2 0 -> 4 */
    static const int b3[16] = {2,0,2,0, 0,0,0,0, 0,0,0,0, 0,0,0,0};
    set_board(&g, b3);
    g2048_move(&g, G2048_LEFT);
    check_int("gap merge", g.cell[0], 4);
    check_int("tiles after gap merge+spawn", count_tiles(&g), 2);

    /* right / up / down directions */
    static const int b4[16] = {2,2,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0};
    set_board(&g, b4);
    g2048_move(&g, G2048_RIGHT);
    check_int("right merges at edge", g.cell[3], 4);
    static const int b5[16] = {2,0,0,0, 2,0,0,0, 0,0,0,0, 0,0,0,0};
    set_board(&g, b5);
    g2048_move(&g, G2048_UP);
    check_int("up merges at top", g.cell[0], 4);
    set_board(&g, b5);
    g2048_move(&g, G2048_DOWN);
    check_int("down merges at bottom", g.cell[12], 4);

    /* slide into a wall: no change, no spawn, no undo armed */
    static const int b6[16] = {2,4,8,16, 0,0,0,0, 0,0,0,0, 0,0,0,0};
    set_board(&g, b6);
    check_int("wall slide rejected", g2048_move(&g, G2048_LEFT), 0);
    check_int("wall slide spawns nothing", count_tiles(&g), 4);
    check_int("wall slide arms no undo", g.can_undo, 0);
    check_int("moves not counted", g.moves, 0);

    /* undo restores board/score/moves, only once */
    set_board(&g, b1);
    g2048_move(&g, G2048_LEFT);
    check_int("undo works", g2048_undo(&g), 1);
    check_int("undo restores tiles", count_tiles(&g), 4);
    check_int("undo restores cell", g.cell[3], 2);
    check_int("undo restores score", g.score, 0);
    check_int("undo restores moves", g.moves, 0);
    check_int("second undo rejected", g2048_undo(&g), 0);

    /* reaching 2048 sets won, play continues */
    static const int b7[16] = {1024,1024,0,0, 0,0,0,0,
                               0,0,0,0, 0,0,0,0};
    set_board(&g, b7);
    g2048_move(&g, G2048_LEFT);
    check_int("2048 tile made", g.cell[0], 2048);
    check_int("won set", g.won, 1);
    check_int("not over after win", g.over, 0);

    /* full board with no merges is game over after the move
     * that fills it; undo escapes game over */
    /* spawn cell's neighbours are 8 and 16, so the spawned 2/4
     * can never merge either way */
    static const int b8[16] = {2,4,2,4, 4,2,4,2,
                               16,64,16,64, 8,32,128,0};
    set_board(&g, b8);
    check_int("checkerboard can move (empty)", g2048_can_move(&g), 1);
    g2048_move(&g, G2048_RIGHT);   /* fills last cell via spawn */
    check_int("full checkerboard over", g.over, 1);
    check_int("move rejected when over",
              g2048_move(&g, G2048_LEFT), 0);
    check_int("undo escapes game over", g2048_undo(&g), 1);
    check_int("over cleared by undo", g.over, 0);

    /* can_move: adjacent equal pair on a full board */
    static const int b9[16] = {2,2,4,8, 4,8,16,32,
                               8,16,32,64, 16,32,64,128};
    set_board(&g, b9);
    check_int("full board with pair can move",
              g2048_can_move(&g), 1);

    /* spawn on a full board fails cleanly */
    set_board(&g, b9);
    check_int("spawn full board fails", g2048_spawn(&g), 0);

    /* long random play: invariants hold every move */
    g2048_init(&g, 777);
    int inv = 1, played = 0;
    for (int step = 0; step < 2000 && !g.over; step++) {
        int dir = (int)(g2048_rand(&g) % 4);
        if (!g2048_move(&g, dir))
            continue;
        played++;
        for (int i = 0; i < 16; i++) {
            int v = g.cell[i];
            if (v && (v & (v - 1)))
                inv = 0;        /* every tile a power of two */
        }
        if (g.last_spawn < 0 || !g.cell[g.last_spawn])
            inv = 0;            /* spawn landed somewhere real */
    }
    check_int("random play invariants", inv, 1);
    check_int("random play made moves", played > 20, 1);
    check_int("best score tracked", g_g2048_best >= g.score, 1);

    /* key map */
    check_int("w up", g2048_dir_for_key('w'), G2048_UP);
    check_int("K up", g2048_dir_for_key('K'), G2048_UP);
    check_int("s down", g2048_dir_for_key('s'), G2048_DOWN);
    check_int("j down", g2048_dir_for_key('j'), G2048_DOWN);
    check_int("a left", g2048_dir_for_key('a'), G2048_LEFT);
    check_int("h left", g2048_dir_for_key('h'), G2048_LEFT);
    check_int("d right", g2048_dir_for_key('d'), G2048_RIGHT);
    check_int("l right", g2048_dir_for_key('l'), G2048_RIGHT);
    check_int("q unmapped", g2048_dir_for_key('q'), -1);
    check_int("r unmapped", g2048_dir_for_key('r'), -1);

    /* tile colors: every value distinct, empty distinct too */
    int seen[12], distinct = 1;
    static const int tiles[12] = {0,2,4,8,16,32,64,128,256,512,
                                  1024,2048};
    for (int i = 0; i < 12; i++) {
        seen[i] = (int)g2048_tile_color(tiles[i]);
        for (int j = 0; j < i; j++)
            if (seen[j] == seen[i])
                distinct = 0;
    }
    check_int("tile colors distinct", distinct, 1);
    check_int("4096 has a color",
              g2048_tile_color(4096) != g2048_tile_color(0), 1);

    printf(fails ? "FAILURES: %d\n" : "all ok\n", fails);
    return fails ? 1 : 0;
}
