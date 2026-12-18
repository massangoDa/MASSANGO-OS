/* Host-side network receive-validation test.
 * Build: gcc -O1 -g -fsanitize=address,undefined -o /tmp/net_test tools/net_test.c
 * Run: ASAN_OPTIONS=detect_leaks=0 /tmp/net_test
 *
 * Frames are fed through a fake i219 RX ring. Regression target:
 * udp_recv/tcp_recv_segment trusted the IP total length / UDP length
 * / IHL / TCP header length from the wire, so one short crafted
 * frame (e.g. ip_total=65535 in a 54-byte frame) made tcp_read copy
 * up to 8192 bytes out of the 1600-byte receive buffer, and a
 * 42-byte UDP frame "delivered" 1500 payload bytes. Sender address
 * and port were not checked either, so any LAN host could race a
 * forged DNS reply or inject TCP data/RST. */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../uefi/main.c"

static int fails;
static void check(const char *label, int ok)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", label);
    if (!ok) fails++;
}
static void check_int(const char *label, int got, int want)
{
    if (got != want)
        printf("     got %d want %d\n", got, want);
    check(label, got == want);
}

/* --- fake i219 RX ring + stall stub -------------------------------- */
static char g_bs[512];
static efi_system_table g_mock_st;
static efi_status EFIAPI mock_stall(u64 us) { (void)us; return 0; }
static int g_queue_idx;

static void net_setup(void)
{
    static u32 mmio[0x2000];
    memset(g_bs, 0, sizeof(g_bs));
    *(void **)(g_bs + 248) = (void *)mock_stall;
    memset(&g_mock_st, 0, sizeof(g_mock_st));
    g_mock_st.boot_services = g_bs;
    g_st = &g_mock_st;
    g_i219_mmio = mmio;
    g_i219_rx_ring = calloc(I219_RING, 16);
    g_i219_rx_buf = calloc(I219_RING, I219_BUF);
    g_i219_rx_tail = I219_RING - 1;
    g_queue_idx = 0;
    g_net_backend = 2;
    g_net_tried = 1;
}
static void queue_frame(const u8 *fr, int len)
{
    int idx = g_queue_idx++ % I219_RING;
    memcpy(g_i219_rx_buf + idx * I219_BUF, fr, len);
    u8 *desc = g_i219_rx_ring + idx * 16;
    desc[8] = len & 0xff;
    desc[9] = (len >> 8) & 0xff;
    desc[12] = 0x01;                    /* DD */
}

/* Build Ethernet/IPv4 frame; returns frame length. ip_total < 0
 * means "compute from payload". */
static int build_ip(u8 *fr, u8 proto, const u8 src[4], int ihl_words,
                    int ip_total, const u8 *payload, int plen)
{
    memset(fr, 0, 1600);
    fr[12] = 0x08; fr[13] = 0x00;
    u8 *ip = fr + 14;
    int ihl = ihl_words * 4;
    ip[0] = (u8)(0x40 | ihl_words);
    int total = ip_total >= 0 ? ip_total : ihl + plen;
    ip[2] = (u8)(total >> 8); ip[3] = (u8)total;
    ip[8] = 64;
    ip[9] = proto;
    memcpy(ip + 12, src, 4);
    ip[16] = 192; ip[17] = 168; ip[18] = 1; ip[19] = 50;
    memcpy(ip + ihl, payload, plen);
    return 14 + ihl + plen;
}
static int build_tcp(u8 *fr, const u8 src[4], int src_port, int dst_port,
                     u32 seq, u8 flags, const char *data)
{
    u8 seg[64];
    memset(seg, 0, sizeof(seg));
    seg[0] = (u8)(src_port >> 8); seg[1] = (u8)src_port;
    seg[2] = (u8)(dst_port >> 8); seg[3] = (u8)dst_port;
    seg[4] = (u8)(seq >> 24); seg[5] = (u8)(seq >> 16);
    seg[6] = (u8)(seq >> 8); seg[7] = (u8)seq;
    seg[12] = 0x50;
    seg[13] = flags;
    int dlen = (int)strlen(data);
    memcpy(seg + 20, data, dlen);
    return build_ip(fr, 6, src, 5, -1, seg, 20 + dlen);
}
static int build_udp(u8 *fr, const u8 src[4], int src_port, int dst_port,
                     int udp_len, const char *data)
{
    u8 seg[64];
    memset(seg, 0, sizeof(seg));
    seg[0] = (u8)(src_port >> 8); seg[1] = (u8)src_port;
    seg[2] = (u8)(dst_port >> 8); seg[3] = (u8)dst_port;
    int dlen = (int)strlen(data);
    int ulen = udp_len >= 0 ? udp_len : 8 + dlen;
    seg[4] = (u8)(ulen >> 8); seg[5] = (u8)ulen;
    memcpy(seg + 8, data, dlen);
    return build_ip(fr, 17, src, 5, -1, seg, 8 + dlen);
}

int main(void)
{
    static const u8 peer[4] = {93, 184, 216, 34};
    static const u8 other[4] = {10, 0, 0, 99};
    static const u8 dns_srv[4] = {1, 1, 1, 1};
    static u8 fr[1600];
    static u8 out[8192];
    u32 seq;
    u8 flags;
    int n;

    net_setup();

    /* valid TCP data from the peer */
    queue_frame(fr, build_tcp(fr, peer, 443, 41000, 1000, 0x18, "hello"));
    n = tcp_recv_segment(peer, 443, 41000, out, sizeof(out),
                         &seq, &flags, 100);
    check_int("tcp valid length", n, 5);
    check("tcp valid payload", n == 5 && memcmp(out, "hello", 5) == 0);
    check_int("tcp valid seq", (int)seq, 1000);

    /* crafted: ip_total=65535 in a 54-byte frame (was OOB copy) */
    n = build_tcp(fr, peer, 443, 41000, 1005, 0x18, "");
    fr[14 + 2] = 0xff; fr[14 + 3] = 0xff;
    queue_frame(fr, n);
    check_int("tcp ip_total beyond frame rejected",
              tcp_recv_segment(peer, 443, 41000, out, sizeof(out),
                               &seq, &flags, 30), -1);

    /* forged RST from another host / another port */
    queue_frame(fr, build_tcp(fr, other, 443, 41000, 1005, 0x04, ""));
    check_int("tcp wrong peer ip rejected",
              tcp_recv_segment(peer, 443, 41000, out, sizeof(out),
                               &seq, &flags, 30), -1);
    queue_frame(fr, build_tcp(fr, peer, 444, 41000, 1005, 0x04, ""));
    check_int("tcp wrong peer port rejected",
              tcp_recv_segment(peer, 443, 41000, out, sizeof(out),
                               &seq, &flags, 30), -1);

    /* bogus header lengths */
    n = build_tcp(fr, peer, 443, 41000, 1005, 0x18, "x");
    fr[14 + 20 + 12] = 0x00;            /* tcp_hlen = 0 */
    queue_frame(fr, n);
    check_int("tcp hlen 0 rejected",
              tcp_recv_segment(peer, 443, 41000, out, sizeof(out),
                               &seq, &flags, 30), -1);
    n = build_tcp(fr, peer, 443, 41000, 1005, 0x18, "x");
    fr[14 + 20 + 12] = 0xf0;            /* tcp_hlen = 60 > payload */
    queue_frame(fr, n);
    check_int("tcp hlen beyond payload rejected",
              tcp_recv_segment(peer, 443, 41000, out, sizeof(out),
                               &seq, &flags, 30), -1);
    n = build_tcp(fr, peer, 443, 41000, 1005, 0x18, "x");
    fr[14] = 0x40;                      /* ihl = 0 */
    queue_frame(fr, n);
    check_int("ip ihl 0 rejected",
              tcp_recv_segment(peer, 443, 41000, out, sizeof(out),
                               &seq, &flags, 30), -1);
    n = build_tcp(fr, peer, 443, 41000, 1005, 0x18, "x");
    fr[14 + 6] = 0x20;                  /* MF fragment */
    queue_frame(fr, n);
    check_int("ip fragment rejected",
              tcp_recv_segment(peer, 443, 41000, out, sizeof(out),
                               &seq, &flags, 30), -1);

    /* Ethernet padding must not become payload */
    n = build_tcp(fr, peer, 443, 41000, 2000, 0x18, "hi");
    memset(fr + n, 0xee, 18);
    queue_frame(fr, n + 18);
    n = tcp_recv_segment(peer, 443, 41000, out, sizeof(out),
                         &seq, &flags, 100);
    check_int("tcp ethernet padding excluded", n, 2);

    /* IP options (ihl=24) still parse */
    {
        u8 seg[32];
        memset(seg, 0, sizeof(seg));
        seg[0] = 0x01; seg[1] = 0xbb;  /* 443 */
        seg[2] = 0xa0; seg[3] = 0x28;  /* 41000 */
        seg[12] = 0x50; seg[13] = 0x18;
        memcpy(seg + 20, "opt", 3);
        queue_frame(fr, build_ip(fr, 6, peer, 6, -1, seg, 23));
        n = tcp_recv_segment(peer, 443, 41000, out, sizeof(out),
                             &seq, &flags, 100);
        check_int("tcp ip options length", n, 3);
        check("tcp ip options payload",
              n == 3 && memcmp(out, "opt", 3) == 0);
    }

    /* UDP: valid DNS-style reply from the queried server */
    queue_frame(fr, build_udp(fr, dns_srv, 53, 53053, -1, "answer"));
    n = udp_recv(53053, 53, dns_srv, out, 1024, NULL, 100);
    check_int("udp valid length", n, 6);
    check("udp valid payload", n == 6 && memcmp(out, "answer", 6) == 0);

    /* forged DNS reply from another host / port */
    queue_frame(fr, build_udp(fr, other, 53, 53053, -1, "forged"));
    check_int("udp wrong server ip rejected",
              udp_recv(53053, 53, dns_srv, out, 1024, NULL, 30), -1);
    queue_frame(fr, build_udp(fr, dns_srv, 5353, 53053, -1, "forged"));
    check_int("udp wrong server port rejected",
              udp_recv(53053, 53, dns_srv, out, 1024, NULL, 30), -1);

    /* crafted udp_len far beyond the frame (was 1500 stale bytes) */
    queue_frame(fr, build_udp(fr, dns_srv, 53, 53053, 65535, ""));
    check_int("udp_len beyond frame rejected",
              udp_recv(53053, 53, dns_srv, out, 1500, NULL, 30), -1);
    queue_frame(fr, build_udp(fr, dns_srv, 53, 53053, 4, "abcd"));
    check_int("udp_len below header rejected",
              udp_recv(53053, 53, dns_srv, out, 1500, NULL, 30), -1);

    /* udp_len shorter than IP payload: only udp_len bytes count */
    queue_frame(fr, build_udp(fr, dns_srv, 53, 53053, 10, "abcdef"));
    n = udp_recv(53053, 53, dns_srv, out, 1024, NULL, 100);
    check_int("udp trailing bytes excluded", n, 2);

    /* oversize sends are refused instead of overflowing packet[] */
    static u8 big[4096];
    check_int("udp_send oversize refused",
              udp_send(dns_srv, 53053, 53, big, sizeof(big)), 0);
    check_int("ip_send oversize refused",
              ip_send(dns_srv, 17, big, sizeof(big)), 0);
    check_int("udp_send negative refused",
              udp_send(dns_srv, 53053, 53, big, -1), 0);

    /* DNS query builder bounds */
    u8 ip_out[4];
    check_int("dns empty name refused",
              dns_query(dns_srv, "", ip_out, 10), 0);
    {
        static char longname[700];
        int o = 0;
        for (int i = 0; i < 10; i++) {
            memset(longname + o, 'a', 63);
            o += 63;
            longname[o++] = '.';
        }
        strcpy(longname + o, "example.com");
        check_int("dns overlong name refused",
                  dns_query(dns_srv, longname, ip_out, 10), 0);
    }

    printf(fails ? "%d FAILURES\n" : "all checks pass\n", fails);
    return fails != 0;
}
