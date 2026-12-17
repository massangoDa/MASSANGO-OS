/* Host-side Snake game-core test.
 * Build: clang -O1 -o /tmp/snake_test tools/snake_test.c
 * Run: /tmp/snake_test  (exit 0 = all checks pass)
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

int main(void)
{
    static snake_game g;

    /* init: length 4 heading right, food off the body */
    snake_init(&g, 12345);
    check_int("init len", g.len, 4);
    check_int("init dir", g.dir, SNAKE_RIGHT);
    check_int("init alive", g.alive, 1);
    check_int("food off body",
              snake_on_body(&g, g.food_x, g.food_y, 0), 0);
    check_int("food in board",
              g.food_x >= 0 && g.food_x < SNAKE_W &&
              g.food_y >= 0 && g.food_y < SNAKE_H, 1);

    /* plain step moves head right, tail follows */
    g.food_x = 0; g.food_y = 0;
    int hx = g.x[0], hy = g.y[0];
    check_int("step moved", snake_step(&g), 0);
    check_int("head x+1", g.x[0], hx + 1);
    check_int("head y same", g.y[0], hy);
    check_int("len unchanged", g.len, 4);

    /* reversal is dropped; double-turn queue applies one per step */
    snake_turn(&g, SNAKE_LEFT);
    check_int("reversal dropped", g.queue_len, 0);
    snake_turn(&g, SNAKE_UP);
    snake_turn(&g, SNAKE_LEFT);   /* legal after up */
    snake_turn(&g, SNAKE_DOWN);   /* queue full */
    check_int("queue capped at 2", g.queue_len, 2);
    snake_step(&g);
    check_int("first turn applied", g.dir, SNAKE_UP);
    snake_step(&g);
    check_int("second turn applied", g.dir, SNAKE_LEFT);
    check_int("still alive after double turn", g.alive, 1);

    /* eating grows, scores, respawns food off body, speeds up */
    snake_init(&g, 999);
    g.food_x = g.x[0] + 1;
    g.food_y = g.y[0];
    check_int("eat event", snake_step(&g), 1);
    check_int("grew", g.len, 5);
    check_int("score", g.score, 10);
    check_int("new food off body",
              snake_on_body(&g, g.food_x, g.food_y, 0), 0);
    int slow = snake_interval_ms(&g);
    g.score = 500;
    check_int("speeds up with score", snake_interval_ms(&g) < slow, 1);
    g.score = 100000;
    check_int("interval floor", snake_interval_ms(&g), 70);

    /* wall death */
    snake_init(&g, 7);
    g.x[0] = SNAKE_W - 1;
    g.food_x = 0; g.food_y = 0;
    check_int("wall death", snake_step(&g), 2);
    check_int("dead flag", g.alive, 0);
    check_int("step after death", snake_step(&g), 2);

    /* self collision, but chasing the vacating tail is legal */
    snake_init(&g, 7);
    g.len = 5;
    /* head (10,10) heading right into body segment at (11,10) */
    short bx[5] = {10, 10, 11, 11, 12};
    short by[5] = {10, 11, 11, 10, 10};
    for (int i = 0; i < 5; i++) { g.x[i] = bx[i]; g.y[i] = by[i]; }
    g.dir = SNAKE_RIGHT;
    g.food_x = 0; g.food_y = 0;
    check_int("self collision", snake_step(&g), 2);

    snake_init(&g, 7);
    g.len = 4;
    /* 2x2 loop: head moves into the tail cell, which vacates */
    short cx[4] = {10, 10, 11, 11};
    short cy[4] = {10, 11, 11, 10};
    for (int i = 0; i < 4; i++) { g.x[i] = cx[i]; g.y[i] = cy[i]; }
    g.dir = SNAKE_RIGHT;
    g.food_x = 0; g.food_y = 0;
    check_int("tail chase legal", snake_step(&g), 0);
    check_int("tail chase alive", g.alive, 1);
    /* ...but not when food sits on the tail (growth keeps tail) */
    g.food_x = 11; g.food_y = 11;   /* next head cell is (11,11)? no:
                                       head now (11,10) heading right;
                                       set up explicitly below */
    snake_init(&g, 7);
    g.len = 4;
    for (int i = 0; i < 4; i++) { g.x[i] = cx[i]; g.y[i] = cy[i]; }
    g.dir = SNAKE_RIGHT;
    g.food_x = 11; g.food_y = 10;   /* on the tail cell */
    check_int("eat into tail dies", snake_step(&g), 2);

    /* food placement on a nearly full board finds the only cell */
    snake_init(&g, 42);
    g.len = SNAKE_MAX - 1;
    int idx = 0;
    for (int y = 0; y < SNAKE_H; y++)
        for (int x = 0; x < SNAKE_W; x++) {
            if (x == 3 && y == 2)
                continue;
            g.x[idx] = (short)x;
            g.y[idx] = (short)y;
            idx++;
        }
    check_int("place last food", snake_place_food(&g), 1);
    check_int("food x is the gap", g.food_x, 3);
    check_int("food y is the gap", g.food_y, 2);
    g.len = SNAKE_MAX;
    check_int("full board no food", snake_place_food(&g), 0);

    /* deterministic RNG: same seed, same food */
    static snake_game a, b;
    snake_init(&a, 2026);
    snake_init(&b, 2026);
    check_int("seeded food x", a.food_x, b.food_x);
    check_int("seeded food y", a.food_y, b.food_y);

    /* long random play never puts food on the body / out of board */
    snake_init(&g, 31337);
    int bad = 0;
    for (int i = 0; i < 20000 && g.alive; i++) {
        if (snake_on_body(&g, g.food_x, g.food_y, 0))
            bad = 1;
        snake_turn(&g, (int)(snake_rand(&g) & 3));
        snake_step(&g);
    }
    check_int("random play food invariant", bad, 0);

    printf(fails ? "FAILURES: %d\n" : "all snake checks pass\n", fails);
    return fails ? 1 : 0;
}
