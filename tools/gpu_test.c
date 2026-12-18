/* Host-side GPU identification test (AMD Navi 48 naming from PR #1,
 * BAR kind decoding). Pure helpers only; PCI config reads are
 * hardware-only.
 * Build: clang -O1 -o /tmp/gpu_test tools/gpu_test.c
 * Run: /tmp/gpu_test  (exit 0 = all checks pass)
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <string.h>
#include "../uefi/main.c"

static int fails;
static void check_str(const char *label, const char *got, const char *want)
{
    if (!got || strcmp(got, want)) {
        printf("FAIL %s: got %s want %s\n", label, got ? got : "(null)",
               want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}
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
    /* Navi 48 revisions share PCI ID 1002:7550 */
    check_str("rev c0 XT", amd_navi48_name(0xc0), "Radeon RX 9070 XT");
    check_str("rev c2 GRE", amd_navi48_name(0xc2), "Radeon RX 9070 GRE");
    check_str("rev c3 plain", amd_navi48_name(0xc3), "Radeon RX 9070");
    check_str("rev unknown", amd_navi48_name(0x00),
              "Navi 48 (unknown revision)");
    check_str("gpu name 7550", amd_gpu_name(0x7550, 0xc3),
              "Radeon RX 9070");
    check_int("gpu name other null", amd_gpu_name(0x1234, 0xc3) == 0, 1);
    check_int("gpu name intel id null", amd_gpu_name(0x9b41, 0) == 0, 1);

    /* BAR low-dword decoding */
    check_str("bar unused", pci_bar_kind(0), "unused");
    check_str("bar io", pci_bar_kind(0x0000e001u), "io");
    check_str("bar mem32", pci_bar_kind(0xf0000000u), "mem32");
    check_str("bar mem32 pref", pci_bar_kind(0xf0000008u),
              "mem32+prefetch");
    check_str("bar mem64", pci_bar_kind(0x00000004u), "mem64");
    check_str("bar mem64 pref", pci_bar_kind(0xe000000cu),
              "mem64+prefetch");
    check_int("mem64 yes", pci_bar_is_mem64(0xe000000cu), 1);
    check_int("mem32 not 64", pci_bar_is_mem64(0xf0000000u), 0);
    check_int("io not 64", pci_bar_is_mem64(0xe001u), 0);
    check_int("unused not 64", pci_bar_is_mem64(0), 0);
    /* BAR base decoded by type: hi dword only counts for mem64 */
    check_int("bar base mem64", pci_bar_mem_base(0xe000000cu, 0x2)
              == 0x2e0000000ull, 1);
    check_int("bar base mem32 ignores next bar",
              pci_bar_mem_base(0xf0000000u, 0xdeadbeefu)
              == 0xf0000000ull, 1);
    check_int("bar base io none", pci_bar_mem_base(0xe001u, 0x2) == 0, 1);
    check_int("bar base unused none", pci_bar_mem_base(0, 0x2) == 0, 1);
    check_int("bar base reserved none",
              pci_bar_mem_base(0xf0000002u, 0x2) == 0, 1);


    /* Intel Gen9 stage-1 probe helpers */
    check_str("uhd630 9b41", intel_gpu_name(0x9b41),
              "UHD Graphics 630 (Gen9)");
    check_str("uhd630 3e92", intel_gpu_name(0x3e92),
              "UHD Graphics 630 (Gen9)");
    check_int("intel name unknown null", intel_gpu_name(0x1234) == 0, 1);
    check_int("bar64 base lo flags masked",
              pci_bar_mem_base(0xe000000cu, 0) == 0xe0000000ull, 1);
    check_int("bar64 base hi",
              pci_bar_mem_base(0x0000000cu, 0x2) == 0x200000000ull, 1);
    check_int("bdsm base", intel_bdsm_base(0x9f000001u) == 0x9f000000u, 1);
    check_int("bdsm zero", intel_bdsm_base(0) == 0, 1);
    /* GGC: GMS=2 (64MB), GGMS=3 (8MB) */
    check_int("gms mb", intel_gms_mb((2u << 8) | (3u << 6)), 64);
    check_int("ggms mb 8", intel_ggms_mb((2u << 8) | (3u << 6)), 8);
    check_int("ggms mb 2", intel_ggms_mb(1u << 6), 2);
    check_int("ggms mb 0", intel_ggms_mb(0), 0);
    check_int("gms zero", intel_gms_mb(0), 0);
    check_int("pte present", intel_gtt_pte_present(0x12345001u), 1);
    check_int("pte empty", intel_gtt_pte_present(0), 0);
    check_int("pte no valid bit", intel_gtt_pte_present(0x12345000u), 0);

    /* PTE decode: phys bits 51:12, rw bit 1 */
    check_int("pte rw", intel_gtt_pte_rw(0x12345003u), 1);
    check_int("pte ro", intel_gtt_pte_rw(0x12345001u), 0);
    check_int("pte phys lo",
              intel_gtt_pte_phys(0x9f123003u, 0) == 0x9f123000ull, 1);
    check_int("pte phys hi",
              intel_gtt_pte_phys(0x00001003u, 0x2) == 0x200001000ull, 1);
    check_int("pte phys hi masked",
              intel_gtt_pte_phys(0x00001003u, 0xfff00002u)
                  == 0x200001000ull, 1);

    /* RING_CTL decode: enable bit 0, size field bits 20:12 */
    check_int("ring off", intel_ring_ctl_enabled(0), 0);
    check_int("ring off size 0", intel_ring_ctl_size_kb(0x123000u), 0);
    check_int("ring on 4KB", intel_ring_ctl_size_kb(1u), 4);
    check_int("ring on 64KB",
              intel_ring_ctl_size_kb((15u << 12) | 1u), 64);
    check_int("ring on 2MB",
              intel_ring_ctl_size_kb((511u << 12) | 1u), 2048);
    check_int("ring offset strips flags",
              intel_ring_offset(0x1237u) == 0x1230u, 1);
    check_int("ring offset zero", intel_ring_offset(0) == 0, 1);

    /* GGTT scan summary over a fake PTE stream */
    {
        intel_ggtt_scan sc;
        intel_ggtt_scan_init(&sc);
        check_int("scan empty first", sc.first, -1);
        for (int i = 0; i < 16; i++) {
            u32 lo = 0, hi = 0;
            if ((i >= 2 && i <= 5) || i == 9 || (i >= 12 && i <= 13)) {
                lo = (u32)(0x80000000u + (u32)i * 0x1000u) | 3u;
            }
            intel_ggtt_scan_feed(&sc, i, lo, hi);
        }
        check_int("scan present", sc.present, 7);
        check_int("scan runs", sc.runs, 3);
        check_int("scan first", sc.first, 2);
        check_int("scan last", sc.last, 13);
        check_int("scan first phys",
                  sc.first_phys == 0x80002000ull, 1);
        check_int("scan last phys",
                  sc.last_phys == 0x8000d000ull, 1);
        /* trailing empty entries do not extend last */
        intel_ggtt_scan_feed(&sc, 16, 0, 0);
        check_int("scan last stable", sc.last, 13);
        check_int("scan runs stable", sc.runs, 3);
    }
    {
        intel_ggtt_scan sc;
        intel_ggtt_scan_init(&sc);
        for (int i = 0; i < 8; i++)
            intel_ggtt_scan_feed(&sc, i, 0, 0);
        check_int("scan none present", sc.present, 0);
        check_int("scan none runs", sc.runs, 0);
        check_int("scan none last", sc.last, -1);
    }

    printf(fails ? "%d FAILURES\n" : "all gpu checks passed\n", fails);
    return fails != 0;
}
