/* Host-side Music core test (track data validity, durations,
 * progress, wrap-around selection, visualizer bars, key actions,
 * time formatting).
 * Build: clang -O1 -o /tmp/music_test tools/music_test.c
 * Run: /tmp/music_test  (exit 0 = all checks pass)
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
static void check_true(const char *label, int cond)
{
    check_int(label, cond ? 1 : 0, 1);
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

int main(void)
{
    check_int("track count", MUSIC_TRACK_COUNT, 5);
    check_true("track -1 null", music_track_at(-1) == NULL);
    check_true("track past end null",
               music_track_at(MUSIC_TRACK_COUNT) == NULL);

    /* Every track: named, sane tempo, notes in playable range. */
    for (int i = 0; i < MUSIC_TRACK_COUNT; i++) {
        const music_track *t = music_track_at(i);
        char label[64];
        snprintf(label, sizeof(label), "track %d named", i);
        check_true(label, t->name[0] && t->artist[0]);
        snprintf(label, sizeof(label), "track %d tempo", i);
        check_true(label, t->beat_ms >= 200 && t->beat_ms <= 500);
        snprintf(label, sizeof(label), "track %d notes sane", i);
        int sane = t->count >= 24;
        for (int j = 0; j < t->count; j++) {
            if (t->notes[j].half < 1 || t->notes[j].half > 8)
                sane = 0;
            if (t->notes[j].off >= 0) {
                int midi = t->base_midi + t->notes[j].off;
                if (midi < 36 || midi > 96 || piano_freq(midi) <= 0)
                    sane = 0;
            } else if (t->notes[j].off != -1) {
                sane = 0;
            }
        }
        check_true(label, sane);
        /* A track must not start or end on a rest. */
        snprintf(label, sizeof(label), "track %d ends on a note", i);
        check_true(label, t->notes[0].off >= 0 &&
                          t->notes[t->count - 1].off >= 0);
    }

    /* Exact durations (half-beat sums x beat/2). */
    check_int("theme total ms",
              music_total_ms(music_track_at(0)), 12000);
    check_int("ode total ms", music_total_ms(music_track_at(1)),
              10880);
    check_int("mary total ms", music_total_ms(music_track_at(2)),
              9600);
    check_int("night total ms", music_total_ms(music_track_at(3)),
              10010);
    check_int("morning total ms",
              music_total_ms(music_track_at(4)), 4800);
    check_int("null total", music_total_ms(NULL), 0);

    /* Elapsed clamps and matches the first notes. */
    const music_track *theme = music_track_at(0);
    check_int("elapsed 0", music_elapsed_ms(theme, 0), 0);
    check_int("elapsed 1 note", music_elapsed_ms(theme, 1), 300);
    check_int("elapsed negative clamps",
              music_elapsed_ms(theme, -5), 0);
    check_int("elapsed past end clamps",
              music_elapsed_ms(theme, 9999), 12000);

    /* Progress permille at start / middle / end. */
    check_int("progress start", music_progress_permille(theme, 0),
              0);
    check_int("progress end",
              music_progress_permille(theme, theme->count), 1000);
    int mid = music_progress_permille(theme, theme->count / 2);
    check_true("progress mid in range", mid > 300 && mid < 700);
    check_int("progress null", music_progress_permille(NULL, 3), 0);

    /* Wrap-around selection both ways. */
    check_int("wrap next", music_wrap_index(0, 1, 5), 1);
    check_int("wrap past end", music_wrap_index(4, 1, 5), 0);
    check_int("wrap prev", music_wrap_index(0, -1, 5), 4);
    check_int("wrap big delta", music_wrap_index(1, 12, 5), 3);
    check_int("wrap empty", music_wrap_index(0, 1, 0), 0);

    /* Visualizer bars stay in 0..100; rests stay low. */
    int bars_ok = 1, rest_low = 1;
    for (int bar = 0; bar < 28; bar++) {
        for (int midi = 48; midi <= 84; midi += 3) {
            int h = music_bar_height(midi, bar, bar * 2);
            if (h < 0 || h > 100)
                bars_ok = 0;
        }
        if (music_bar_height(-1, bar, 0) > 12)
            rest_low = 0;
    }
    check_true("bars in range", bars_ok);
    check_true("rest bars low", rest_low);
    check_true("note bars taller than rest",
               music_bar_height(72, 3, 0) >
                   music_bar_height(-1, 3, 0));

    /* Key actions, case-insensitive where letters. */
    check_int("key space", music_key_action(' '), MUSIC_PLAY);
    check_int("key enter", music_key_action('\r'), MUSIC_PLAY);
    check_int("key n", music_key_action('n'), MUSIC_NEXT);
    check_int("key N", music_key_action('N'), MUSIC_NEXT);
    check_int("key p", music_key_action('p'), MUSIC_PREV);
    check_int("key l", music_key_action('l'), MUSIC_LOOP);
    check_int("key a", music_key_action('a'), MUSIC_AUTO);
    check_int("key +", music_key_action('+'), MUSIC_VOL_UP);
    check_int("key -", music_key_action('-'), MUSIC_VOL_DOWN);
    check_int("key x none", music_key_action('x'), MUSIC_NONE);

    /* Time formatting with zero-padded seconds. */
    char buf[16];
    music_fmt_time(buf, sizeof(buf), 0);
    check_str("time 0", buf, "0:00");
    music_fmt_time(buf, sizeof(buf), 12000);
    check_str("time 12s", buf, "0:12");
    music_fmt_time(buf, sizeof(buf), 65000);
    check_str("time 65s", buf, "1:05");
    music_fmt_time(buf, sizeof(buf), -500);
    check_str("time negative", buf, "0:00");

    if (fails) {
        printf("%d FAILURES\n", fails);
        return 1;
    }
    printf("all music checks pass\n");
    return 0;
}
