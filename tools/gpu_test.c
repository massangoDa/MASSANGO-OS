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

    /* Free-run tracking: small pattern + real-hardware shape
     * (2026-12-18 photo: GGTT[0..1023] present ro, rest free) */
    {
        intel_ggtt_scan sc;
        intel_ggtt_scan_init(&sc);
        check_int("scan cand none yet", sc.cand_start, -1);
        check_int("scan cand addr none",
                  intel_ggtt_candidate_addr(&sc) == ~0ull, 1);
        for (int i = 0; i < 40; i++) {
            u32 lo = (i < 4 || (i >= 20 && i < 24))
                         ? (0xba800000u + (u32)i * 0x1000u) | 1u : 0;
            intel_ggtt_scan_feed(&sc, i, lo, 0);
        }
        check_int("scan total", sc.total, 40);
        check_int("scan free count", sc.free_count, 32);
        check_int("scan best free start", sc.best_free_start, 4);
        check_int("scan best free len", sc.best_free_len, 16);
        check_int("scan cand16 at 4", sc.cand_start, 4);
        check_int("scan cand addr", intel_ggtt_candidate_addr(&sc)
                  == 0x4000ull, 1);
    }
    {
        intel_ggtt_scan sc;
        intel_ggtt_scan_init(&sc);
        for (int i = 0; i < 65536; i++) {
            u32 lo = i < 1024
                         ? (0xba800000u + (u32)i * 0x1000u) | 1u : 0;
            intel_ggtt_scan_feed(&sc, i, lo, 0);
        }
        check_int("hw scan present", sc.present, 1024);
        check_int("hw scan last", sc.last, 1023);
        check_int("hw scan cand past firmware", sc.cand_start, 1024);
        check_int("hw scan cand addr 4MB",
                  intel_ggtt_candidate_addr(&sc) == 0x400000ull, 1);
        check_int("hw scan best free len", sc.best_free_len,
                  65536 - 1024);
    }
    {
        /* free run shorter than 16 never becomes candidate */
        intel_ggtt_scan sc;
        intel_ggtt_scan_init(&sc);
        for (int i = 0; i < 15; i++)
            intel_ggtt_scan_feed(&sc, i, 0, 0);
        check_int("scan short free no cand", sc.cand_start, -1);
        intel_ggtt_scan_feed(&sc, 15, 0, 0);
        check_int("scan 16th free cand", sc.cand_start, 0);
    }

    /* Stage 2 dry-run encoders: PTE encode/decode round-trip */
    check_int("pte encode rw",
              intel_gtt_pte_encode(0x9f123000ull, 1) == 0x9f123003ull, 1);
    check_int("pte encode ro",
              intel_gtt_pte_encode(0x9f123000ull, 0) == 0x9f123001ull, 1);
    check_int("pte encode unaligned masked down",
              intel_gtt_pte_encode(0x9f123456ull, 1) == 0x9f123003ull, 1);
    check_int("pte encode hi phys",
              intel_gtt_pte_encode(0x200001000ull, 1)
                  == 0x200001003ull, 1);
    {
        u64 pte = intel_gtt_pte_encode(0x123456789000ull, 1);
        check_int("pte roundtrip phys",
                  intel_gtt_pte_phys((u32)pte, (u32)(pte >> 32))
                      == 0x123456789000ull, 1);
        check_int("pte roundtrip rw", intel_gtt_pte_rw((u32)pte), 1);
        check_int("pte roundtrip present",
                  intel_gtt_pte_present((u32)pte), 1);
    }

    /* MI encodings */
    check_int("mi noop", intel_mi_noop() == 0, 1);
    check_int("mi batch end", intel_mi_batch_end() == 0x05000000u, 1);
    {
        u32 cmd[4];
        int n = intel_mi_store_data_imm_ggtt(cmd, 0x100000ull,
                                             0x4d415353u);
        check_int("store imm dwords", n, 4);
        check_int("store imm hdr", cmd[0] == 0x10400002u, 1);
        check_int("store imm addr lo", cmd[1] == 0x100000u, 1);
        check_int("store imm addr hi", cmd[2] == 0, 1);
        check_int("store imm data", cmd[3] == 0x4d415353u, 1);
        intel_mi_store_data_imm_ggtt(cmd, 0x100000000ull, 7);
        check_int("store imm addr hi 1", cmd[2] == 1, 1);
    }
    {
        u32 batch[8];
        for (int i = 0; i < 8; i++)
            batch[i] = 0xdeadbeefu;
        int n = intel_batch_build_store_magic(batch, 8, 0x200000ull,
                                              0x4d415353u);
        check_int("batch dwords even", n, 6);
        check_int("batch store hdr", batch[0] == 0x10400002u, 1);
        check_int("batch end at 4", batch[4] == 0x05000000u, 1);
        check_int("batch noop pad", batch[5] == 0, 1);
        check_int("batch beyond untouched", batch[6] == 0xdeadbeefu, 1);
        check_int("batch cap too small",
                  intel_batch_build_store_magic(batch, 5, 0, 0), 0);
        check_int("batch cap fail untouched",
                  batch[0] == 0x10400002u, 1);
    }

    /* Ring advance/free arithmetic */
    check_int("ring advance", intel_ring_advance(0, 24, 65536) == 24, 1);
    check_int("ring advance wrap",
              intel_ring_advance(65528, 24, 65536) == 16, 1);
    check_int("ring advance off",
              intel_ring_advance(123, 24, 0) == 123, 1);
    check_int("ring free empty",
              intel_ring_free_bytes(0, 0, 65536) == 65528, 1);
    check_int("ring free used",
              intel_ring_free_bytes(0, 24, 65536) == 65504, 1);
    check_int("ring free wrapped",
              intel_ring_free_bytes(65528, 16, 65536) == 65504, 1);
    check_int("ring free off", intel_ring_free_bytes(0, 0, 0) == 0, 1);

    /* Stage 2 first submission: ctl encode, gate, ring payload */
    check_int("ctl encode 4KB", intel_ring_ctl_encode(4096) == 1, 1);
    check_int("ctl encode 16KB",
              intel_ring_ctl_encode(16384) == 0x3001u, 1);
    check_int("ctl encode 64KB",
              intel_ring_ctl_encode(65536) == 0xf001u, 1);
    check_int("ctl encode roundtrip size",
              intel_ring_ctl_size_kb(intel_ring_ctl_encode(16384)), 16);
    check_int("ctl encode bad size", intel_ring_ctl_encode(8192 + 1), 0);
    check_int("ctl encode too big",
              intel_ring_ctl_encode(4 * 1024 * 1024), 0);
    check_int("ctl encode zero", intel_ring_ctl_encode(0), 0);
    /* gate: hw photo shape (cmd io|mem|busmaster, ring off,
     * gfx_mode 0, cand16 @16384) must go */
    check_int("gate hw go", intel_stage2_gate(7, 0, 0, 0, 0, 0, 16384), 0);
    check_int("gate no cand", intel_stage2_gate(7, 0, 0, 0, 0, 0, -1), 1);
    check_int("gate no busmaster",
              intel_stage2_gate(3, 0, 0, 0, 0, 0, 16384), 2);
    check_int("gate no mem", intel_stage2_gate(5, 0, 0, 0, 0, 0, 16384), 2);
    check_int("gate ring busy ctl",
              intel_stage2_gate(7, 0, 0, 0, 0x3001, 0, 16384), 3);
    check_int("gate ring busy base",
              intel_stage2_gate(7, 0, 0, 0x4000000, 0, 0, 16384), 3);
    check_int("gate execlist",
              intel_stage2_gate(7, 0, 0, 0, 0, 1u << 15, 16384), 4);
    {
        u32 ring[8];
        for (int i = 0; i < 8; i++)
            ring[i] = 0xdeadbeefu;
        int used = intel_ring_build_store_magic(
            ring, 8, 0x4000000ull + 0x8000, INTEL_S2_MAGIC);
        check_int("ring payload bytes", used, 16);
        check_int("ring payload hdr", ring[0] == 0x10400002u, 1);
        check_int("ring payload scratch addr",
                  ring[1] == 0x4008000u, 1);
        check_int("ring payload magic", ring[3] == 0x4d415353u, 1);
        check_int("ring payload beyond untouched",
                  ring[4] == 0xdeadbeefu, 1);
        check_int("ring payload cap fail",
                  intel_ring_build_store_magic(ring, 3, 0, 0), 0);
        check_int("s2 layout scratch in cand",
                  INTEL_S2_SCRATCH_PAGE < INTEL_S2_PAGES, 1);
        check_int("s2 ring fits cand",
                  INTEL_S2_RING_BYTES <= INTEL_S2_SCRATCH_PAGE * 4096, 1);
    }

    printf(fails ? "%d FAILURES\n" : "all gpu checks passed\n", fails);
    return fails != 0;
}
