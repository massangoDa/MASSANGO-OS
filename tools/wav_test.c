/* Host-side WAV parser/converter test.
 * Build: clang -O1 -o /tmp/wav_test tools/wav_test.c
 * Run: /tmp/wav_test  (exit 0 = all checks pass)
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
static void check_near(const char *label, int got, int want, int tol)
{
    if (got < want - tol || got > want + tol) {
        printf("FAIL %s: got %d want %d+-%d\n", label, got, want, tol);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}

/* Build a WAV in buf; returns length. extra_odd inserts an odd-sized
 * LIST chunk before data; data_first puts data before fmt. */
static int build_wav(u8 *buf, int format, int channels, int rate,
                     int bits, const u8 *data, int data_len,
                     int extra_odd, int data_first, int extensible)
{
    u8 *p = buf;
    memcpy(p, "RIFF", 4); p += 4;
    p += 4;                             /* size patched later */
    memcpy(p, "WAVE", 4); p += 4;
    u8 fmt[40];
    memset(fmt, 0, sizeof(fmt));
    int fmt_len = extensible ? 40 : 16;
    fmt[0] = extensible ? 0xfe : (u8)format;
    fmt[1] = extensible ? 0xff : (u8)(format >> 8);
    fmt[2] = (u8)channels; fmt[3] = (u8)(channels >> 8);
    fmt[4] = (u8)rate; fmt[5] = (u8)(rate >> 8);
    fmt[6] = (u8)(rate >> 16); fmt[7] = (u8)(rate >> 24);
    int byte_rate = rate * channels * bits / 8;
    fmt[8] = (u8)byte_rate; fmt[9] = (u8)(byte_rate >> 8);
    fmt[10] = (u8)(byte_rate >> 16); fmt[11] = (u8)(byte_rate >> 24);
    fmt[12] = (u8)(channels * bits / 8);
    fmt[14] = (u8)bits; fmt[15] = (u8)(bits >> 8);
    if (extensible) {
        fmt[16] = 22;                   /* cbSize */
        fmt[18] = (u8)bits;             /* valid bits */
        fmt[24] = (u8)format;           /* SubFormat GUID head */
        fmt[25] = (u8)(format >> 8);
    }
    for (int pass = 0; pass < 2; pass++) {
        int do_data = data_first ? pass == 0 : pass == 1;
        if (do_data) {
            if (extra_odd) {
                memcpy(p, "LIST", 4); p += 4;
                *p++ = 5; *p++ = 0; *p++ = 0; *p++ = 0;
                memcpy(p, "hello", 5); p += 5;
                *p++ = 0;               /* pad byte */
            }
            memcpy(p, "data", 4); p += 4;
            *p++ = (u8)data_len; *p++ = (u8)(data_len >> 8);
            *p++ = (u8)(data_len >> 16); *p++ = (u8)(data_len >> 24);
            memcpy(p, data, data_len); p += data_len;
            if (data_len & 1)
                *p++ = 0;
        } else {
            memcpy(p, "fmt ", 4); p += 4;
            *p++ = (u8)fmt_len; *p++ = 0; *p++ = 0; *p++ = 0;
            memcpy(p, fmt, fmt_len); p += fmt_len;
        }
    }
    int total = (int)(p - buf);
    buf[4] = (u8)(total - 8); buf[5] = (u8)((total - 8) >> 8);
    buf[6] = (u8)((total - 8) >> 16); buf[7] = (u8)((total - 8) >> 24);
    return total;
}

static u8 buf[300000];
static i16 out[48000 * 2];

int main(void)
{
    wav_info w;

    /* 16-bit stereo 44.1k, 1 second of constant L=10000 R=-10000 */
    static u8 data16[44100 * 4];
    for (int i = 0; i < 44100; i++) {
        data16[i * 4 + 0] = 10000 & 0xff;
        data16[i * 4 + 1] = (10000 >> 8) & 0xff;
        data16[i * 4 + 2] = (-10000) & 0xff;
        data16[i * 4 + 3] = ((-10000) >> 8) & 0xff;
    }
    int len = build_wav(buf, 1, 2, 44100, 16, data16, sizeof(data16),
                        0, 0, 0);
    check_int("parse 16-bit stereo", wav_parse(buf, len, &w), 0);
    check_int("rate", w.rate, 44100);
    check_int("channels", w.channels, 2);
    check_int("frames", wav_frames(&w), 44100);
    int frames = wav_render_48k(buf, &w, out, 48000, 100);
    check_int("resampled 44.1k->48k frames", frames, 48000);
    check_int("L value kept", out[1000 * 2], 10000);
    check_int("R value kept", out[1000 * 2 + 1], -10000);
    frames = wav_render_48k(buf, &w, out, 48000, 50);
    check_int("volume 50% scales", out[1000 * 2], 5000);
    frames = wav_render_48k(buf, &w, out, 1000, 100);
    check_int("max_frames cap", frames, 1000);

    /* interpolation: 24k mono ramp 0, 24000 -> midpoint ~12000 */
    u8 ramp[4] = {0, 0, 0xc0, 0x5d};   /* 0, 24000 */
    len = build_wav(buf, 1, 1, 24000, 16, ramp, 4, 0, 0, 0);
    check_int("parse mono", wav_parse(buf, len, &w), 0);
    frames = wav_render_48k(buf, &w, out, 48000, 100);
    check_int("24k 2 frames -> 4 out", frames, 4);
    check_int("interp midpoint", out[1 * 2], 12000);
    check_int("mono doubled to R", out[1 * 2 + 1], 12000);
    check_int("last frame holds", out[3 * 2], 24000);

    /* 8-bit unsigned mono: 255 -> ~32512, 0 -> -32768, 128 -> 0 */
    u8 d8[3] = {255, 0, 128};
    len = build_wav(buf, 1, 1, 48000, 8, d8, 3, 0, 0, 0);
    check_int("parse 8-bit", wav_parse(buf, len, &w), 0);
    check_int("8-bit max", wav_sample(buf, &w, 0, 0), 127 << 8);
    check_int("8-bit min", wav_sample(buf, &w, 1, 0), -32768);
    check_int("8-bit center", wav_sample(buf, &w, 2, 0), 0);

    /* 24-bit: 0x400000 -> 16384, 0x800000 -> -32768 */
    u8 d24[6] = {0, 0, 0x40, 0, 0, 0x80};
    len = build_wav(buf, 1, 1, 48000, 24, d24, 6, 0, 0, 0);
    check_int("parse 24-bit", wav_parse(buf, len, &w), 0);
    check_int("24-bit half", wav_sample(buf, &w, 0, 0), 16384);
    check_int("24-bit min", wav_sample(buf, &w, 1, 0), -32768);

    /* 32-bit int: 0x40000000 -> 16384 */
    u8 d32[4] = {0, 0, 0, 0x40};
    len = build_wav(buf, 1, 1, 48000, 32, d32, 4, 0, 0, 0);
    check_int("parse 32-bit", wav_parse(buf, len, &w), 0);
    check_int("32-bit half", wav_sample(buf, &w, 0, 0), 16384);

    /* float32: 0.5, -1.0, 2.0 (clamp), NaN (0) */
    float fv[4] = {0.5f, -1.0f, 2.0f, 0.0f};
    u32 nan_bits = 0x7fc00000u;
    memcpy(&fv[3], &nan_bits, 4);
    len = build_wav(buf, 3, 1, 48000, 32, (u8 *)fv, 16, 0, 0, 0);
    check_int("parse float32", wav_parse(buf, len, &w), 0);
    check_near("float 0.5", wav_sample(buf, &w, 0, 0), 16384, 1);
    check_near("float -1.0", wav_sample(buf, &w, 1, 0), -32768, 1);
    check_int("float 2.0 clamps", wav_sample(buf, &w, 2, 0), 32767);
    check_int("float NaN is 0", wav_sample(buf, &w, 3, 0), 0);

    /* odd-sized LIST chunk before data; data before fmt;
     * WAVE_FORMAT_EXTENSIBLE wrapping PCM */
    len = build_wav(buf, 1, 2, 44100, 16, data16, 400, 1, 0, 0);
    check_int("odd LIST chunk skipped", wav_parse(buf, len, &w), 0);
    check_int("frames after LIST", wav_frames(&w), 100);
    len = build_wav(buf, 1, 2, 44100, 16, data16, 400, 0, 1, 0);
    check_int("data before fmt", wav_parse(buf, len, &w), 0);
    check_int("rate from late fmt", w.rate, 44100);
    len = build_wav(buf, 1, 2, 48000, 16, data16, 400, 0, 0, 1);
    check_int("extensible PCM", wav_parse(buf, len, &w), 0);
    check_int("extensible format resolved", w.format, 1);

    /* multichannel: 6ch takes first two */
    u8 d6[12] = {0};
    d6[0] = 0x10; d6[1] = 0x27;         /* ch0 = 10000 */
    d6[2] = 0xf0; d6[3] = 0xd8;         /* ch1 = -10000 */
    len = build_wav(buf, 1, 6, 48000, 16, d6, 12, 0, 0, 0);
    check_int("parse 6ch", wav_parse(buf, len, &w), 0);
    frames = wav_render_48k(buf, &w, out, 48000, 100);
    check_int("6ch L = ch0", out[0], 10000);
    check_int("6ch R = ch1", out[1], -10000);

    /* errors */
    len = build_wav(buf, 1, 2, 44100, 16, data16, 400, 0, 0, 0);
    buf[0] = 'X';
    check_int("bad magic", wav_parse(buf, len, &w), 1);
    len = build_wav(buf, 6, 1, 8000, 8, d8, 3, 0, 0, 0);  /* a-law */
    check_int("a-law unsupported", wav_parse(buf, len, &w), 4);
    len = build_wav(buf, 1, 0, 44100, 16, data16, 400, 0, 0, 0);
    check_int("zero channels bad", wav_parse(buf, len, &w), 5);
    len = build_wav(buf, 1, 2, 44100, 16, data16, 400, 0, 0, 0);
    check_int("truncated data clamps",
              wav_parse(buf, len - 100, &w), 0);
    check_int("truncated frames", wav_frames(&w), 75);
    check_int("tiny file", wav_parse(buf, 20, &w), 1);

    /* downsample 96k -> 48k halves frames */
    static u8 data96[9600 * 2];
    len = build_wav(buf, 1, 1, 96000, 16, data96, sizeof(data96),
                    0, 0, 0);
    check_int("parse 96k", wav_parse(buf, len, &w), 0);
    frames = wav_render_48k(buf, &w, out, 48000, 100);
    check_int("96k->48k frames", frames, 4800);

    /* PCI BAR decode (shared by HDA/xHCI/i219 init): BAR1 is the
     * high half only on a 64-bit memory BAR. */
    check_int("64-bit BAR", (int)(pci_bar_mem_base(0xf7c00004, 0x1) >> 32), 1);
    check_int("64-bit BAR low",
              (int)pci_bar_mem_base(0xf7c00004, 0x1), (int)0xf7c00000);
    check_int("32-bit BAR ignores next BAR",
              (int)(pci_bar_mem_base(0xf7c00000, 0xdeadbeef) >> 32), 0);
    check_int("32-bit BAR value",
              (int)pci_bar_mem_base(0xf7c00000, 0xdeadbeef), (int)0xf7c00000);
    check_int("prefetchable 32-bit BAR",
              (int)pci_bar_mem_base(0xf7c00008, 0xdeadbeef), (int)0xf7c00000);
    check_int("I/O BAR unusable", (int)pci_bar_mem_base(0x0000c001, 0), 0);
    check_int("unconfigured BAR", (int)pci_bar_mem_base(0, 0), 0);

    printf(fails ? "FAILURES: %d\n" : "all ok\n", fails);
    return fails ? 1 : 0;
}
