/* Host-side `disks` BlockIO enumeration test with a mock firmware.
 * Build: clang -O1 -fshort-wchar -o /tmp/disks_test tools/disks_test.c
 * Run: /tmp/disks_test  (exit 0 = all checks pass)
 * Verifies media-field offsets, size formatting, disk/partition and
 * fat/boot/removable/no-media flags in the printed listing. */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../uefi/main.c"

#define EFI_ERR(n) (0x8000000000000000ULL | (n))

typedef struct {
    u8 media[48];
    void *bio[2];               /* revision, media pointer */
    int has_sfs;
} MockDisk;

static MockDisk g_disks[4];
static int g_disk_count;
static char g_bs[512];
static efi_system_table g_mock_st;
static char g_loaded_image[64];
static int fails;

static void check(const char *label, int ok)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", label);
    if (!ok) fails++;
}

static MockDisk *make_disk(u32 id, int removable, int present,
                           int logical, int readonly, u32 block_size,
                           u64 blocks, int has_sfs)
{
    MockDisk *d = &g_disks[g_disk_count++];
    memset(d, 0, sizeof(*d));
    *(u32 *)(d->media + 0) = id;
    d->media[4] = (u8)removable;
    d->media[5] = (u8)present;
    d->media[6] = (u8)logical;
    d->media[7] = (u8)readonly;
    *(u32 *)(d->media + 12) = block_size;
    *(u64 *)(d->media + 24) = blocks ? blocks - 1 : 0;
    d->bio[0] = (void *)(u64)0x00010000;    /* revision */
    d->bio[1] = d->media;
    d->has_sfs = has_sfs;
    return d;
}

static efi_status EFIAPI mock_handle_protocol(efi_handle handle,
                                              const efi_guid *guid,
                                              void **iface)
{
    if (guid_eq(guid, &loaded_image_guid)) {
        *iface = g_loaded_image;
        return 0;
    }
    for (int i = 0; i < g_disk_count; i++) {
        if (handle != (efi_handle)&g_disks[i])
            continue;
        if (guid_eq(guid, &block_io_guid)) {
            *iface = g_disks[i].bio;
            return 0;
        }
        if (guid_eq(guid, &simple_fs_guid) && g_disks[i].has_sfs) {
            *iface = g_disks[i].bio;    /* any non-NULL marker */
            return 0;
        }
        return EFI_ERR(14);
    }
    return EFI_ERR(14);
}

static efi_status EFIAPI mock_locate_handles(int type,
                                             const efi_guid *guid,
                                             void *key, u64 *count,
                                             efi_handle **buffer)
{
    (void)key;
    if (type != 2 || !guid_eq(guid, &block_io_guid))
        return EFI_ERR(14);
    *count = (u64)g_disk_count;
    *buffer = malloc(sizeof(efi_handle) * (u64)g_disk_count);
    for (int i = 0; i < g_disk_count; i++)
        (*buffer)[i] = &g_disks[i];
    return 0;
}

static efi_status EFIAPI mock_free_pool(void *p) { free(p); return 0; }

static int line_has(int idx, const char *needle)
{
    return idx < g_line_count && strstr(g_lines[idx], needle) != NULL;
}

int main(void)
{
    /* 512 GiB internal disk, its 512 MiB ESP partition (boot, FAT),
     * a 64 GiB removable USB stick, and an empty card reader. */
    make_disk(1, 0, 1, 0, 0, 512, (512ULL << 30) / 512, 0);
    MockDisk *esp = make_disk(2, 0, 1, 1, 0, 512,
                              (512ULL << 20) / 512, 1);
    make_disk(3, 1, 1, 0, 0, 512, (64ULL << 30) / 512, 1);
    make_disk(4, 1, 0, 0, 1, 512, 0, 0);

    memset(g_loaded_image, 0, sizeof(g_loaded_image));
    *(void **)(g_loaded_image + 24) = esp;  /* DeviceHandle */
    memset(g_bs, 0, sizeof(g_bs));
    *(void **)(g_bs + 72) = (void *)mock_free_pool;
    *(void **)(g_bs + 152) = (void *)mock_handle_protocol;
    *(void **)(g_bs + 312) = (void *)mock_locate_handles;
    memset(&g_mock_st, 0, sizeof(g_mock_st));
    g_mock_st.boot_services = g_bs;
    g_st = &g_mock_st;
    g_image_handle = (efi_handle)0x1234;
    g_graphics = 1;
    g_line_count = 0;

    do_disks();
    for (int i = 0; i < g_line_count; i++)
        printf("  | %s\n", g_lines[i]);

    check("header counts devices", line_has(0, "disks: 4 BlockIO"));
    check("whole disk size", line_has(1, "disk0: 512.0 GiB"));
    check("whole disk block/lba",
          line_has(1, "block=512") && line_has(1, "lba=1073741824"));
    check("partition kind and size", line_has(2, "part1: 512.0 MiB"));
    check("partition fat+boot flags",
          line_has(2, " fat") && line_has(2, " boot"));
    check("usb removable+fat",
          line_has(3, "disk2: 64.0 GiB") && line_has(3, " removable") &&
          line_has(3, " fat") && !line_has(3, " boot"));
    check("empty reader no media",
          line_has(4, "disk3: no media") && line_has(4, " readonly"));

    /* No devices at all: error line, no crash. */
    g_disk_count = 0;
    g_line_count = 0;
    do_disks();
    check("zero devices reported", line_has(0, "no BlockIO devices"));

    printf(fails ? "%d FAILURES\n" : "all disks checks pass\n", fails);
    return fails != 0;
}
