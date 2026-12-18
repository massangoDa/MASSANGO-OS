/* Host-side Piano core test (key map, frequencies, note names,
 * record/playback state machine, demo melody).
 * Build: clang -O1 -o /tmp/piano_test tools/piano_test.c
 * Run: /tmp/piano_test  (exit 0 = all checks pass)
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
    if (strcmp(got, want) != 0) {
        printf("FAIL %s: got '%s' want '%s'\n", label, got, want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}

int main(void)
{
    /* key map: A row is C..F, white/black pattern is piano-like */
    check_int("a = C", piano_key_semitone('a'), 0);
    check_int("w = C#", piano_key_semitone('w'), 1);
    check_int("k = C+8va", piano_key_semitone('k'), 12);
    check_int("; = E+8va", piano_key_semitone(';'), 16);
    check_int("' = F+8va", piano_key_semitone('\''), 17);
    check_int("A uppercase", piano_key_semitone('A'), 0);
    check_int("q unmapped", piano_key_semitone('q'), -1);
    check_int("z unmapped", piano_key_semitone('z'), -1);
    int whites = 0, blacks = 0;
    for (int i = 0; i < PIANO_KEY_COUNT; i++)
        if (piano_is_black(i)) blacks++; else whites++;
    check_int("11 white keys", whites, 11);
    check_int("7 black keys", blacks, 7);
    check_int("no black between E-F", piano_is_black(5), 0);
    check_int("no black between B-C", piano_is_black(12), 0);

    /* frequencies: A4 exact, octaves double/halve */
    check_int("A4 440", piano_freq(69), 440);
    check_int("C4 262", piano_freq(60), 262);
    check_int("C5 524", piano_freq(72), 524);
    check_int("A3 220", piano_freq(57), 220);
    check_int("A5 880", piano_freq(81), 880);
    check_int("C2 in beep range", piano_freq(36) >= 50, 1);
    check_int("F7 in beep range", piano_freq(101) <= 8000, 1);
    check_int("bad midi", piano_freq(5), 0);
    int mono = 1;
    for (int m = 37; m <= 101; m++)
        if (piano_freq(m) <= piano_freq(m - 1))
            mono = 0;
    check_int("freq strictly increasing C2..F7", mono, 1);

    /* note names */
    char buf[8];
    piano_note_name(60, buf); check_str("name C4", buf, "C4");
    piano_note_name(61, buf); check_str("name C#4", buf, "C#4");
    piano_note_name(69, buf); check_str("name A4", buf, "A4");
    piano_note_name(77, buf); check_str("name F5", buf, "F5");
    piano_note_name(36, buf); check_str("name C2", buf, "C2");

    /* state machine */
    piano_state st;
    piano_init(&st);
    check_int("default octave 4", st.octave, 4);
    check_int("play empty = none", piano_key(&st, ' '), PIANO_NONE);
    check_int("note a", piano_key(&st, 'a'), PIANO_NOTE);
    check_int("a is C4", st.last_midi, 60);
    check_int("not recorded yet", st.rec_len, 0);
    check_int("octave up", piano_key(&st, 'x'), PIANO_OCTAVE);
    piano_key(&st, 'a');
    check_int("a is C5 after x", st.last_midi, 72);
    check_int("octave down z", piano_key(&st, 'z'), PIANO_OCTAVE);
    check_int("octave down ,", piano_key(&st, ','), PIANO_OCTAVE);
    check_int("octave down -", piano_key(&st, '-'), PIANO_OCTAVE);
    check_int("octave floor", piano_key(&st, 'z'), PIANO_NONE);
    check_int("at octave 2", st.octave, 2);
    for (int i = 0; i < 6; i++)
        piano_key(&st, '.');
    check_int("octave ceiling 6", st.octave, 6);
    check_int("past ceiling none", piano_key(&st, 'x'), PIANO_NONE);
    piano_init(&st);

    /* duration: Tab cycles, 1/2/3 set directly */
    check_int("default dur idx 1", st.dur_idx, 1);
    check_int("tab", piano_key(&st, '\t'), PIANO_DUR);
    check_int("tab -> 900ms idx", st.dur_idx, 2);
    piano_key(&st, '\t');
    check_int("tab wraps", st.dur_idx, 0);
    piano_key(&st, '2');
    check_int("key 2 -> idx 1", st.dur_idx, 1);

    /* recording: arm, play C E G, stop, play back, clear */
    check_int("record arm", piano_key(&st, 'r'), PIANO_REC);
    check_int("recording on", st.recording, 1);
    piano_key(&st, 'a');
    piano_key(&st, 'd');
    piano_key(&st, 'g');
    check_int("3 notes recorded", st.rec_len, 3);
    check_int("rec C4", st.rec[0], 60);
    check_int("rec E4", st.rec[1], 64);
    check_int("rec G4", st.rec[2], 67);
    check_int("record stop", piano_key(&st, 'r'), PIANO_REC);
    piano_key(&st, 'a');
    check_int("no append while stopped", st.rec_len, 3);
    check_int("space plays", piano_key(&st, ' '), PIANO_PLAY);
    check_int("enter plays", piano_key(&st, '\r'), PIANO_PLAY);
    check_int("clear", piano_key(&st, 'c'), PIANO_CLEAR);
    check_int("cleared", st.rec_len, 0);
    check_int("play after clear none", piano_key(&st, ' '),
              PIANO_NONE);
    check_int("demo", piano_key(&st, 'm'), PIANO_DEMO);
    check_int("unknown key none", piano_key(&st, 'v'), PIANO_NONE);

    /* recording cap: 64 notes max, auto-stop, re-arm clears */
    piano_key(&st, 'r');
    for (int i = 0; i < 80; i++)
        piano_key(&st, 'a');
    check_int("rec capped at 64", st.rec_len, PIANO_REC_MAX);
    check_int("rec auto-stopped", st.recording, 0);
    piano_key(&st, 'r');
    check_int("re-arm clears full rec", st.rec_len, 0);
    check_int("re-armed", st.recording, 1);
    piano_key(&st, 'm');
    check_int("demo disarms rec", st.recording, 0);

    /* demo melody sanity */
    check_int("demo 42 notes", piano_demo_count(), 42);
    int off, beats, total_beats = 0, range_ok = 1;
    for (int i = 0; i < piano_demo_count(); i++) {
        if (!piano_demo_note(i, &off, &beats))
            range_ok = 0;
        if (off < 0 || off > 17 || beats < 1 || beats > 2)
            range_ok = 0;
        total_beats += beats;
    }
    check_int("demo offsets/beats in range", range_ok, 1);
    check_int("demo 48 beats", total_beats, 48);
    check_int("demo first C", g_piano_demo_off[0], 0);
    check_int("demo out of range", piano_demo_note(42, &off, &beats),
              0);

    printf(fails ? "FAILED %d\n" : "ALL PASS\n", fails);
    return fails ? 1 : 0;
}
