#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../uefi/main.c"
static u8 table_buf[8192];
int main(int argc, char **argv)
{
    g_fb_w = 1920; g_fb_h = 1080; g_fb_pitch = 1920;
    g_pixel_format = 1; g_scale256 = 384;
    g_back = calloc(1920 * 1080, 4);
    g_fb = calloc(1920 * 1080, 4);
    g_wallpaper = calloc(1920 * 1080, 4);
    g_tsc_per_ms = 3000000;
    FILE *f = fopen(argv[1], "rb");
    size_t n = fread(table_buf, 1, sizeof(table_buf), f);
    fclose(f);
    g_aml_tables[0] = table_buf;
    g_aml_table_lens[0] = (int)n;
    g_aml_table_count = 1;
    g_battery_present = 1;
    /* fake EC: BSTA=2 charging @0x10, BREM=2500 @0x11, BFUL=5000 @0x20 */
    g_ec_fake[0x10] = 2;
    g_ec_fake[0x11] = 2500 & 0xff;
    g_ec_fake[0x12] = 2500 >> 8;
    g_ec_fake[0x20] = 5000 & 0xff;
    g_ec_fake[0x21] = 5000 >> 8;
    aml_init();
    for (int i = 0; i < g_aml_obj_count; i++)
        printf("obj %d type=%d path=%s aux=%s bitoff=%d bitlen=%d\n", i,
               g_aml_objs[i].type, g_aml_objs[i].path, g_aml_objs[i].aux,
               g_aml_objs[i].bit_off, g_aml_objs[i].bit_len);
    battery_poll(1);
    printf("objects=%d path=%s percent=%d state=%d remaining=%d full=%d "
           "voltage=%d ac=%d error=%x %s\n",
           g_aml_obj_count, g_battery_path, g_battery_percent,
           g_battery_state, g_battery_remaining, g_battery_full,
           g_battery_voltage, g_ac_online, g_aml_error,
           g_aml_error_path);
    char buf[128];
    printf("status: %s\n", battery_status_text(buf, sizeof(buf)));
    printf("backlight avail=%d path=%s\n", backlight_available(),
           g_backlight_path);
    backlight_apply(73);
    aml_value v;
    aml_eval_path("_SB.LCD0.BLVL", NULL, 0, &v);
    printf("BLVL after 73%%: %llu (expect 70)\n",
           (unsigned long long)v.i);
    int ok = g_battery_percent == 50 && g_battery_state == 2 &&
             g_ac_online == 1 && v.i == 70;
    printf(ok ? "AML TEST PASS\n" : "AML TEST FAIL\n");
    return ok ? 0 : 1;
}
