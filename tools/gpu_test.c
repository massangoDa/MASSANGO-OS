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

    printf(fails ? "%d FAILURES\n" : "all gpu checks passed\n", fails);
    return fails != 0;
}
