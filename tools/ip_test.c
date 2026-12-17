/* Host-side static IPv4 test.
 * Build: clang -O1 -o /tmp/ip_test tools/ip_test.c
 * Run: /tmp/ip_test  (exit 0 = all checks pass)
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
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
static int ip_eq(const u8 ip[4], int a, int b, int c, int d)
{
    return ip[0] == a && ip[1] == b && ip[2] == c && ip[3] == d;
}

int main(void)
{
    u8 ip[4], mask[4], gw[4], dns[4];
    int has_prefix = -1;
    const char *why = NULL;

    /* strict dotted-quad parsing */
    check_int("parse ok", parse_ipv4("192.168.1.50", ip), 1);
    check_int("parse values", ip_eq(ip, 192, 168, 1, 50), 1);
    check_int("parse 255", parse_ipv4("255.255.255.0", ip), 1);
    check_int("parse 256 rejected", parse_ipv4("192.168.1.256", ip), 0);
    check_int("parse short rejected", parse_ipv4("192.168.1", ip), 0);
    check_int("parse long rejected", parse_ipv4("192.168.1.1.1", ip), 0);
    check_int("parse leading zero rejected",
              parse_ipv4("192.168.01.1", ip), 0);
    check_int("parse junk rejected", parse_ipv4("192.168.1.x", ip), 0);
    check_int("parse empty rejected", parse_ipv4("", ip), 0);
    check_int("parse trailing space rejected",
              parse_ipv4("192.168.1.1 ", ip), 0);

    /* CIDR form */
    check_int("cidr /24", parse_ip_cidr("192.168.1.50/24", ip, mask,
                                        &has_prefix), 1);
    check_int("cidr /24 flag", has_prefix, 1);
    check_int("cidr /24 mask", ip_eq(mask, 255, 255, 255, 0), 1);
    check_int("cidr /16", parse_ip_cidr("10.0.0.5/16", ip, mask,
                                        &has_prefix), 1);
    check_int("cidr /16 mask", ip_eq(mask, 255, 255, 0, 0), 1);
    check_int("no prefix", parse_ip_cidr("192.168.1.50", ip, mask,
                                         &has_prefix), 1);
    check_int("no prefix flag", has_prefix, 0);
    check_int("cidr /31 rejected",
              parse_ip_cidr("192.168.1.50/31", ip, mask, &has_prefix), 0);
    check_int("cidr /7 rejected",
              parse_ip_cidr("10.0.0.5/7", ip, mask, &has_prefix), 0);
    check_int("cidr junk rejected",
              parse_ip_cidr("192.168.1.50/24x", ip, mask, &has_prefix), 0);
    check_int("cidr empty prefix rejected",
              parse_ip_cidr("192.168.1.50/", ip, mask, &has_prefix), 0);

    /* mask contiguity */
    prefix_mask(24, mask);
    check_int("mask_prefix /24", mask_prefix(mask), 24);
    prefix_mask(8, mask);
    check_int("mask_prefix /8", mask_prefix(mask), 8);
    {
        u8 hole[4] = {255, 255, 0, 255};
        check_int("mask_prefix hole", mask_prefix(hole), -1);
        u8 zero[4] = {0, 0, 0, 0};
        check_int("mask_prefix zero", mask_prefix(zero), 0);
    }

    /* config validation */
    parse_ipv4("192.168.1.50", ip);
    parse_ipv4("255.255.255.0", mask);
    parse_ipv4("192.168.1.1", gw);
    parse_ipv4("1.1.1.1", dns);
    check_int("valid home config", static_ip_valid(ip, mask, gw, dns,
                                                    &why), 1);
    parse_ipv4("0.0.0.0", gw);
    parse_ipv4("0.0.0.0", dns);
    check_int("valid no gw/dns", static_ip_valid(ip, mask, gw, dns,
                                                  &why), 1);
    parse_ipv4("192.168.1.0", ip);
    parse_ipv4("192.168.1.1", gw);
    check_int("network addr rejected",
              static_ip_valid(ip, mask, gw, dns, &why), 0);
    parse_ipv4("192.168.1.255", ip);
    check_int("broadcast rejected",
              static_ip_valid(ip, mask, gw, dns, &why), 0);
    parse_ipv4("127.0.0.1", ip);
    check_int("loopback rejected",
              static_ip_valid(ip, mask, gw, dns, &why), 0);
    parse_ipv4("192.168.1.50", ip);
    parse_ipv4("192.168.2.1", gw);
    check_int("gw outside subnet rejected",
              static_ip_valid(ip, mask, gw, dns, &why), 0);
    check_int("gw outside reason set", why != NULL, 1);
    parse_ipv4("192.168.1.50", gw);
    check_int("gw == ip rejected",
              static_ip_valid(ip, mask, gw, dns, &why), 0);
    {
        u8 hole[4] = {255, 0, 255, 0};
        parse_ipv4("192.168.1.1", gw);
        check_int("holey mask rejected",
                  static_ip_valid(ip, hole, gw, dns, &why), 0);
    }
    parse_ipv4("224.0.0.1", dns);
    parse_ipv4("192.168.1.1", gw);
    check_int("multicast dns rejected",
              static_ip_valid(ip, mask, gw, dns, &why), 0);

    /* FS.DAT v5 round-trip: static config survives serialize/load */
    fs_init();
    g_ip_static = 1;
    parse_ipv4("192.168.1.50", g_static_ip);
    parse_ipv4("255.255.255.0", g_static_mask);
    parse_ipv4("192.168.1.1", g_static_gw);
    parse_ipv4("1.1.1.1", g_static_dns);
    int len = fs_serialize();
    static u8 image[FS_SERIAL_CAP];
    memcpy(image, g_fs_serial, len);
    check_int("serialized version 5", image[8], 5);
    g_ip_static = 0;
    memset(g_static_ip, 0, 4);
    memset(g_static_gw, 0, 4);
    memset(g_static_dns, 0, 4);
    check_int("v5 deserialize", fs_deserialize(image, len), 1);
    check_int("v5 static mode restored", g_ip_static, 1);
    check_int("v5 ip restored", ip_eq(g_static_ip, 192, 168, 1, 50), 1);
    check_int("v5 mask restored",
              ip_eq(g_static_mask, 255, 255, 255, 0), 1);
    check_int("v5 gw restored", ip_eq(g_static_gw, 192, 168, 1, 1), 1);
    check_int("v5 dns restored", ip_eq(g_static_dns, 1, 1, 1, 1), 1);

    /* v3 image (no static block) still loads, mode = DHCP.
     * Header layout: static block is 17 bytes at offset 49, then the
     * v5 update-URL block (length byte + URL) at offset 66. */
    static u8 v3[FS_SERIAL_CAP];
    int url_block = 1 + image[66];
    memcpy(v3, image, 49);
    memcpy(v3 + 49, image + 66 + url_block, len - 66 - url_block);
    v3[8] = 3;
    g_ip_static = 1;
    check_int("v3 deserialize",
              fs_deserialize(v3, len - 17 - url_block), 1);
    check_int("v3 mode is dhcp", g_ip_static, 0);

    /* Corrupt static block (mode=1, ip=0.0.0.0) falls back to DHCP
     * instead of stranding the machine with no address. */
    static u8 bad[FS_SERIAL_CAP];
    memcpy(bad, image, len);
    bad[49] = 1;                    /* ip_static */
    bad[50] = bad[51] = bad[52] = bad[53] = 0;
    check_int("corrupt-static deserialize", fs_deserialize(bad, len), 1);
    check_int("corrupt-static falls back to dhcp", g_ip_static, 0);

    /* Future version is rejected outright. */
    memcpy(bad, image, len);
    bad[8] = 6;
    check_int("v6 rejected", fs_deserialize(bad, len), 0);

    printf(fails ? "%d FAILURES\n" : "all checks pass\n", fails);
    return fails != 0;
}
