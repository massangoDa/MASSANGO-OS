/* Host-side PNG decoder test: decode a PNG file with the OS decoder
 * and dump size, checksum and corner pixels.
 * Build: clang -O1 -o /tmp/img_test tools/img_test.c
 * Run: /tmp/img_test file.png
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../uefi/main.c"
static unsigned char buf[9600000];
int main(int argc, char **argv)
{
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("open"); return 2; }
    size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    int ok;
    if (n>=2 && buf[0]==0xff && buf[1]==0xd8) ok = jpeg_decode(buf,(int)n,0);
    else if (n>=4 && buf[0]=='G' && buf[1]=='I' && buf[2]=='F') ok = gif_decode(buf,(int)n,0);
    else ok = png_decode(buf, (int)n, 0);
    printf("ok=%d", ok);
    if (ok) {
        unsigned long long sum = 0;
        for (int y = 0; y < g_img_h[0]; y++)
            for (int x = 0; x < g_img_w[0]; x++)
                sum += g_img_px[0][y * IMG_MAX_W + x];
        unsigned long long sr=0,sg=0,sb=0;
        for (int y = 0; y < g_img_h[0]; y++)
            for (int x = 0; x < g_img_w[0]; x++) {
                unsigned p=g_img_px[0][y*IMG_MAX_W+x];
                sr+=(p>>16)&255; sg+=(p>>8)&255; sb+=p&255;
            }
        long long np=(long long)g_img_w[0]*g_img_h[0];
        printf(" mean=%.2f,%.2f,%.2f",(double)sr/np,(double)sg/np,(double)sb/np);
        printf(" %dx%d sum=%llu tl=%08x tr=%08x bl=%08x br=%08x ctr=%08x",
               g_img_w[0], g_img_h[0], sum,
               g_img_px[0][0],
               g_img_px[0][g_img_w[0] - 1],
               g_img_px[0][(g_img_h[0] - 1) * IMG_MAX_W],
               g_img_px[0][(g_img_h[0] - 1) * IMG_MAX_W + g_img_w[0] - 1],
               g_img_px[0][(g_img_h[0] / 2) * IMG_MAX_W +
                           g_img_w[0] / 2]);
    }
    printf("\n");
    return ok ? 0 : 1;
}
