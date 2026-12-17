/*
 * MASSANGO OS - UEFI entry point (BOOTX64.EFI)
 *
 * From-scratch personal OS, UEFI edition: GOP framebuffer boot splash in
 * 16:9, then a keyboard-first, Linux-flavoured shell. No Linux kernel,
 * no libc - only UEFI Boot/Runtime Services.
 */
#include "font.h"
#include "font_jp.h"
#include "sjis.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef short i16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef long long i64;
typedef unsigned long long efi_status;
typedef void *efi_handle;
typedef u16 efi_char16;

#define EFIAPI __attribute__((ms_abi))

/* No libc: the compiler still emits calls to these for struct copies. */
#ifndef MASSANGO_HOST_TEST
void *memcpy(void *dst, const void *src, unsigned long long n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    while (n--) *d++ = *s++;
    return dst;
}
void *memset(void *dst, int c, unsigned long long n)
{
    unsigned char *d = dst;
    while (n--) *d++ = (unsigned char)c;
    return dst;
}
/* Stack probe + float marker the MS ABI target expects. The UEFI stack
 * is already committed, so probing is a no-op. */
__attribute__((naked)) void __chkstk(void)
{
    __asm__ volatile("ret");
}
int _fltused = 0;
#endif
#define NULL ((void *)0)

typedef struct {
    u32 data1;
    u16 data2;
    u16 data3;
    u8 data4[8];
} efi_guid;

/* --- UEFI tables (only the fields we use, by offset) ------------------- */
typedef struct {
    u16 scan_code;
    efi_char16 unicode_char;
} efi_input_key;

typedef efi_status (EFIAPI *efi_read_key)(void *con_in, efi_input_key *key);
typedef efi_status (EFIAPI *efi_output_string)(void *con_out, const efi_char16 *s);
typedef efi_status (EFIAPI *efi_clear_screen)(void *con_out);
typedef efi_status (EFIAPI *efi_stall)(u64 microseconds);
typedef efi_status (EFIAPI *efi_set_watchdog)(u64 timeout, u64 code, u64 data_size, efi_char16 *data);
typedef efi_status (EFIAPI *efi_locate_protocol)(const efi_guid *protocol, void *registration, void **interface);
typedef efi_status (EFIAPI *efi_locate_handle_buffer)(int search_type, const efi_guid *protocol,
                                                      void *search_key, u64 *no_handles,
                                                      efi_handle **buffer);
typedef efi_status (EFIAPI *efi_open_protocol)(efi_handle handle, const efi_guid *protocol,
                                               void **interface, efi_handle agent,
                                               efi_handle controller, u32 attributes);
typedef efi_status (EFIAPI *efi_connect_controller)(efi_handle controller,
                                                    efi_handle *driver_image,
                                                    void *remaining_device_path,
                                                    u8 recursive);
typedef efi_status (EFIAPI *efi_free_pool)(void *buffer);
typedef void (EFIAPI *efi_reset_system)(int reset_type, efi_status status, u64 data_size, void *data);
typedef efi_status (EFIAPI *efi_handle_protocol)(efi_handle handle, const efi_guid *protocol, void **interface);
typedef efi_status (EFIAPI *efi_locate_handle)(int search_type,
                                               const efi_guid *protocol,
                                               void *search_key,
                                               u64 *buffer_size,
                                               efi_handle *buffer);
typedef efi_status (EFIAPI *efi_close_protocol)(efi_handle handle,
                                                const efi_guid *protocol,
                                                efi_handle agent,
                                                efi_handle controller);

typedef struct {
    char _hdr[24];
    void *firmware_vendor;      /* 24 */
    u32 firmware_revision;      /* 32 */
    char _pad0[4];
    efi_handle console_in_handle;   /* 40 */
    void *con_in;               /* 48 */
    efi_handle console_out_handle;  /* 56 */
    void *con_out;              /* 64 */
    efi_handle stderr_handle;   /* 72 */
    void *std_err;              /* 80 */
    void *runtime_services;     /* 88 */
    void *boot_services;        /* 96 */
    u64 number_of_table_entries; /* 104 */
    void *configuration_table;  /* 112 */
} efi_system_table;

#define BS_FN(table, offset, type) (*(type *)((char *)(table)->boot_services + (offset)))
#define RT_FN(table, offset, type) (*(type *)((char *)(table)->runtime_services + (offset)))

/* --- Graphics Output Protocol ------------------------------------------ */
typedef struct {
    u32 version;
    u32 horizontal_resolution;
    u32 vertical_resolution;
    u32 pixel_format;           /* 0 = RGBX, 1 = BGRX */
    u32 pixel_information[4];
    u32 pixels_per_scan_line;
} gop_mode_info;

typedef struct {
    u32 max_mode;
    u32 mode;
    gop_mode_info *info;
    u64 size_of_info;
    u64 frame_buffer_base;
    u64 frame_buffer_size;
} gop_mode;

typedef efi_status (EFIAPI *gop_query_mode)(void *gop, u32 mode, u64 *size, gop_mode_info **info);
typedef efi_status (EFIAPI *gop_set_mode)(void *gop, u32 mode);

static const efi_guid gop_guid = {
    0x9042a9de, 0x23dc, 0x4a38,
    {0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a}
};

/* --- Pointer protocols -------------------------------------------------- */
typedef struct {
    int relative_movement_x;
    int relative_movement_y;
    int relative_movement_z;
    u8 left_button;
    u8 right_button;
} simple_pointer_state;

typedef struct {
    u64 resolution_x;
    u64 resolution_y;
    u64 resolution_z;
    u8 left_button;
    u8 right_button;
} simple_pointer_mode;

typedef efi_status (EFIAPI *simple_pointer_reset)(void *pointer, u8 extended_verification);
typedef efi_status (EFIAPI *simple_pointer_get_state)(void *pointer, simple_pointer_state *state);

typedef struct {
    u64 absolute_min_x;
    u64 absolute_max_x;
    u64 absolute_min_y;
    u64 absolute_max_y;
    u64 absolute_min_z;
    u64 absolute_max_z;
    u32 attributes;
} absolute_pointer_mode;

typedef struct {
    u64 current_x;
    u64 current_y;
    u64 current_z;
    u32 active_buttons;
} absolute_pointer_state;

typedef efi_status (EFIAPI *absolute_pointer_reset)(void *pointer, u8 extended_verification);
typedef efi_status (EFIAPI *absolute_pointer_get_state)(void *pointer, absolute_pointer_state *state);

static const efi_guid simple_pointer_guid = {
    0x31878c87, 0x0b75, 0x11d2,
    {0x8e, 0x4f, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};

static const efi_guid absolute_pointer_guid = {
    0x8d59d32b, 0xc655, 0x4ae9,
    {0x9b, 0x15, 0xf2, 0x59, 0x07, 0x51, 0xa6, 0x6d}
};

/* --- globals ------------------------------------------------------------ */
static efi_system_table *g_st;
typedef struct {
    u16 year;
    u8 month, day, hour, minute, second, pad1;
    u32 nanosecond;
    i16 timezone;
    u8 daylight, pad2;
} efi_time;
typedef efi_status (EFIAPI *efi_get_time_fn)(efi_time *, void *);
static efi_status get_time(efi_time *t)
{
    return RT_FN(g_st, 24, efi_get_time_fn)(t, NULL);
}
/* --- battery presence detection -----------------------------------------
 * Charge percentage needs evaluating ACPI AML (_BST), which is a later
 * stage. Presence, however, is detectable today: ACPI tables contain
 * the PNP0C0A control-method battery ID, and SMBIOS has a Type 22
 * portable-battery structure. Never claim "AC / no battery" without
 * checking - the machine may well be a laptop on battery. */
static int g_battery_present = -1;      /* -1 unknown, 0 none, 1 present */
static int g_battery_acpi;
static int g_battery_smbios;
static int guid_eq(const efi_guid *a, const efi_guid *b)
{
    if (a->data1 != b->data1 || a->data2 != b->data2 || a->data3 != b->data3)
        return 0;
    for (int i = 0; i < 8; i++)
        if (a->data4[i] != b->data4[i])
            return 0;
    return 1;
}
static int bytes_contain(const u8 *buf, u64 len, const char *needle)
{
    int nlen = 0;
    while (needle[nlen])
        nlen++;
    if (len < (u64)nlen)
        return 0;
    for (u64 i = 0; i + (u64)nlen <= len; i++) {
        int j = 0;
        while (j < nlen && buf[i + j] == (u8)needle[j])
            j++;
        if (j == nlen)
            return 1;
    }
    return 0;
}
static u32 rd32(const u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) |
           ((u32)p[3] << 24);
}
static u64 rd64(const u8 *p)
{
    return (u64)rd32(p) | ((u64)rd32(p + 4) << 32);
}
static const u8 *g_aml_tables_fwd[32];
static int g_aml_table_lens_fwd[32];
static int g_aml_table_count_fwd;
static void aml_record_table(const u8 *table, u32 len)
{
    if (g_aml_table_count_fwd >= 32)
        return;
    for (int i = 0; i < g_aml_table_count_fwd; i++)
        if (g_aml_tables_fwd[i] == table)
            return;
    g_aml_tables_fwd[g_aml_table_count_fwd] = table;
    g_aml_table_lens_fwd[g_aml_table_count_fwd] = (int)len;
    g_aml_table_count_fwd++;
}
static void scan_acpi_table(const u8 *table)
{
    if (!table)
        return;
    u32 len = rd32(table + 4);
    if (len < 36)
        return;
    if (len > 8 * 1024 * 1024)
        len = 8 * 1024 * 1024;
    if ((table[0] == 'D' && table[1] == 'S' && table[2] == 'D' &&
         table[3] == 'T') ||
        (table[0] == 'S' && table[1] == 'S' && table[2] == 'D' &&
         table[3] == 'T'))
        aml_record_table(table, len);
    if (bytes_contain(table, len, "PNP0C0A"))
        g_battery_acpi = 1;
    /* FADT points at the DSDT, which is not in the XSDT list. */
    if (table[0] == 'F' && table[1] == 'A' && table[2] == 'C' &&
        table[3] == 'P') {
        u64 dsdt = 0;
        if (len >= 148)
            dsdt = rd64(table + 140);   /* X_DSDT */
        if (!dsdt && len >= 44)
            dsdt = rd32(table + 40);    /* DSDT */
        if (dsdt) {
            const u8 *d = (const u8 *)(u64)dsdt;
            u32 dlen = rd32(d + 4);
            if (dlen >= 36) {
                if (dlen > 8 * 1024 * 1024)
                    dlen = 8 * 1024 * 1024;
                aml_record_table(d, dlen);
                if (bytes_contain(d, dlen, "PNP0C0A"))
                    g_battery_acpi = 1;
            }
        }
    }
}
static void battery_detect(void)
{
    if (g_battery_present >= 0 || !g_st)
        return;
    static const efi_guid acpi20_guid = {
        0x8868e871, 0xe4f1, 0x11d3,
        {0xbc, 0x22, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81}};
    static const efi_guid acpi10_guid = {
        0xeb9d2d30, 0x2d88, 0x11d3,
        {0x9a, 0x16, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d}};
    static const efi_guid smbios3_guid = {
        0xf2fd1544, 0x9794, 0x4a2c,
        {0x99, 0x2e, 0xe5, 0xbb, 0xcf, 0x20, 0xe3, 0x94}};
    static const efi_guid smbios_guid = {
        0xeb9d2d31, 0x2d88, 0x11d3,
        {0x9a, 0x16, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d}};
    const u8 *cfg = (const u8 *)g_st->configuration_table;
    if (!cfg)
        return;
    g_battery_present = 0;
    for (u64 i = 0; i < g_st->number_of_table_entries; i++) {
        const efi_guid *guid = (const efi_guid *)(cfg + i * 24);
        const u8 *table = (const u8 *)(u64)rd64(cfg + i * 24 + 16);
        if (!table)
            continue;
        if (guid_eq(guid, &acpi20_guid) || guid_eq(guid, &acpi10_guid)) {
            /* RSDP: "RSD PTR ", revision at 15, RSDT at 16, XSDT at 24 */
            if (!bytes_contain(table, 8, "RSD PTR "))
                continue;
            int revision = table[15];
            u64 sdt = 0;
            int entry_size = 4;
            if (revision >= 2) {
                sdt = rd64(table + 24);
                entry_size = 8;
            }
            if (!sdt) {
                sdt = rd32(table + 16);
                entry_size = 4;
            }
            if (!sdt)
                continue;
            const u8 *root = (const u8 *)(u64)sdt;
            u32 root_len = rd32(root + 4);
            if (root_len < 36 || root_len > 1024 * 1024)
                continue;
            for (u32 off = 36; off + (u32)entry_size <= root_len;
                 off += (u32)entry_size) {
                u64 entry = entry_size == 8 ? rd64(root + off)
                                            : rd32(root + off);
                if (entry)
                    scan_acpi_table((const u8 *)(u64)entry);
            }
        } else if (guid_eq(guid, &smbios3_guid) ||
                   guid_eq(guid, &smbios_guid)) {
            u64 addr = 0;
            u32 total = 0;
            if (table[0] == '_' && table[1] == 'S' && table[2] == 'M' &&
                table[3] == '3') {
                total = rd32(table + 12);
                addr = rd64(table + 16);
            } else if (table[0] == '_' && table[1] == 'S' &&
                       table[2] == 'M') {
                total = (u32)table[22] | ((u32)table[23] << 8);
                addr = rd32(table + 24);
            }
            if (!addr || total < 4 || total > 4 * 1024 * 1024)
                continue;
            const u8 *p2 = (const u8 *)(u64)addr;
            const u8 *end = p2 + total;
            while (p2 + 4 <= end) {
                int type = p2[0];
                int len = p2[1];
                if (len < 4 || p2 + len > end)
                    break;
                if (type == 22)         /* portable battery */
                    g_battery_smbios = 1;
                if (type == 127)
                    break;
                const u8 *str = p2 + len;
                while (str + 1 < end && !(str[0] == 0 && str[1] == 0))
                    str++;
                p2 = str + 2;
            }
        }
    }
    if (g_battery_acpi || g_battery_smbios)
        g_battery_present = 1;
}
static efi_handle g_image_handle;
static volatile u32 *g_fb;
static void *g_gop;
typedef efi_status (EFIAPI *gop_blt_fn)(void *, void *, int, u64, u64, u64, u64, u64, u64, u64);
static int g_blt_active;
static u32 g_fb_w, g_fb_h, g_fb_pitch, g_pixel_format;
static u32 *g_back;                     /* backbuffer, same pitch as fb */
static u32 *g_wallpaper;                /* cached wallpaper */
static u64 g_tsc_per_ms;
static u64 read_tsc(void)
{
    u32 lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((u64)hi << 32) | lo;
}
static int g_dirty_x0, g_dirty_y0, g_dirty_x1, g_dirty_y1;
static int g_no_present;
static int g_fps_measured;
static int g_fps_target;
static u64 g_last_present_tsc;
static void present(void)
{
    if (!g_back || !g_fb || g_dirty_x1 <= g_dirty_x0 || g_no_present)
        return;
    /* Frame pacing: hold presents to the target rate (30/60/120) so
     * animation and cursor motion are even instead of bursty. The
     * wait is bounded by one frame interval. */
    if (g_tsc_per_ms) {
        u64 now = read_tsc();
        int small = (g_dirty_x1 - g_dirty_x0) < 220 &&
                    (g_dirty_y1 - g_dirty_y0) < 220;
        if (!small && g_fps_target > 0 && g_last_present_tsc) {
            u64 interval = g_tsc_per_ms * 1000 / (u64)g_fps_target;
            u64 deadline = g_last_present_tsc + interval;
            if (now < deadline && deadline - now < g_tsc_per_ms * 40) {
                while (read_tsc() < deadline) {
                }
                now = read_tsc();
            }
        }
        static u64 fps_window_start;
        static int fps_window_frames;
        if (!fps_window_start)
            fps_window_start = now;
        fps_window_frames++;
        if (now - fps_window_start >= g_tsc_per_ms * 500) {
            g_fps_measured = (int)((u64)fps_window_frames * 1000 /
                                   ((now - fps_window_start) /
                                    g_tsc_per_ms));
            fps_window_start = now;
            fps_window_frames = 0;
        }
        g_last_present_tsc = now;
    }
    /* Hardware present via GOP Blt (firmware/UHD driver blitter) when the
     * pixel format matches the Blt buffer format (BGRX). */
    if (g_gop && g_pixel_format == 1) {
        gop_blt_fn blt = *(gop_blt_fn *)((char *)g_gop + 16);
        u32 *src = g_back + (u64)g_dirty_y0 * g_fb_pitch + g_dirty_x0;
        if (blt(g_gop, src, 2 /* BufferToVideo */, 0, 0,
                (u64)g_dirty_x0, (u64)g_dirty_y0,
                (u64)(g_dirty_x1 - g_dirty_x0),
                (u64)(g_dirty_y1 - g_dirty_y0),
                (u64)g_fb_pitch * 4) == 0) {
            g_blt_active = 1;
            g_dirty_x0 = g_dirty_y0 = g_dirty_x1 = g_dirty_y1 = 0;
            return;
        }
        g_gop = NULL;   /* fall back to CPU copy permanently */
    }
    for (int row = g_dirty_y0; row < g_dirty_y1; row++) {
        volatile u32 *dst = g_fb + (u64)row * g_fb_pitch + g_dirty_x0;
        u32 *src = g_back + (u64)row * g_fb_pitch + g_dirty_x0;
        int n = g_dirty_x1 - g_dirty_x0;
        int i = 0;
        for (; i + 1 < n; i += 2) {
            u64 pair = ((u64)src[i + 1] << 32) | src[i];
            *(volatile u64 *)(dst + i) = pair;
        }
        if (i < n)
            dst[i] = src[i];
    }
    g_dirty_x0 = g_dirty_y0 = g_dirty_x1 = g_dirty_y1 = 0;
}
static int g_scale256 = 256;    /* design 1280x720 -> framebuffer scale */
static int g_xoff, g_yoff;
static int g_workspace = 0;
/* Per-workspace app assignment: an app opened on workspace 1 stays
 * there when you switch to workspace 2 (which is clean), and comes
 * back with its state when you switch back. -1 = closed. */
enum { APP_NONE = 0, APP_EXPLORER, APP_BROWSER, APP_SETTINGS, APP_COUNT };
static int g_app_ws[APP_COUNT] = {-1, -1, -1, -1};
static int g_focus_app[5];      /* last focused app per workspace */
static int g_shell_ws = -1;     /* workspace owning the terminal */
static int g_pending_ws_switch = -1;
static int g_pending_launch;
static char g_pending_launch_arg[160];
static int g_launching;
static int g_app_close_request;
static int g_app_fresh;         /* app was closed, init its state */
/* User settings, persisted in FS.DAT (v2 header). */
static int g_hda_volume = 70;   /* 0..100 */
static int g_muted;
static int g_fps_target = 60;   /* 0 = unlimited */
static int g_fps_counter;
static int g_clock12;
static int g_animations = 1;
static int g_scroll_lines = 3;  /* wheel lines per notch, 1..5 */
static int g_cursor_pref;       /* 0 auto, 1 small, 2 medium, 3 large */
static int g_saved_res_w, g_saved_res_h;
static int g_ui_scale_pct = 100;        /* display scale 50..150 */
/* Static IPv4 config (FS.DAT v4). g_ip_static=0 means DHCP. The
 * configured values are kept even in DHCP mode so switching back is
 * one command; they only become the live address via apply_static_ip. */
static int g_ip_static;
static u8 g_static_ip[4];
static u8 g_static_mask[4] = {255, 255, 255, 0};
static u8 g_static_gw[4];
static u8 g_static_dns[4];
/* Update server manifest URL (FS.DAT v5). Default is the public
 * update.massango.jp server (the LAN server fetch kept failing);
 * `update url <url>` changes it persistently, `update url
 * default` restores this. A saved copy of the old LAN default is
 * migrated to the new default on load; a custom URL is kept. */
#define UPDATE_URL_DEFAULT "https://update.massango.jp/manifest.txt"
#define UPDATE_URL_OLD_LAN "http://10.100.0.3:8080/manifest.txt"
static char g_update_url[256] = UPDATE_URL_DEFAULT;

static int ip4_is_zero(const u8 ip[4])
{
    return !(ip[0] || ip[1] || ip[2] || ip[3]);
}
static int ip4_equal(const u8 a[4], const u8 b[4])
{
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
}
/* Prefix length of a contiguous netmask, or -1 when it has holes. */
static int mask_prefix(const u8 mask[4])
{
    u32 m = ((u32)mask[0] << 24) | ((u32)mask[1] << 16) |
            ((u32)mask[2] << 8) | mask[3];
    int bits = 0;
    while (bits < 32 && (m & (0x80000000u >> bits)))
        bits++;
    u32 want = bits == 0 ? 0 : (0xffffffffu << (32 - bits));
    return m == want ? bits : -1;
}
static void prefix_mask(int prefix, u8 mask[4])
{
    u32 m = prefix <= 0 ? 0 : (0xffffffffu << (32 - prefix));
    mask[0] = (u8)(m >> 24); mask[1] = (u8)(m >> 16);
    mask[2] = (u8)(m >> 8);  mask[3] = (u8)m;
}
/* Strict dotted-quad: 1-3 digits per octet, no leading zeros (so
 * 010.0.0.1 cannot be misread as octal by other tools). */
static int parse_ipv4(const char *s, u8 ip[4])
{
    for (int part = 0; part < 4; part++) {
        if (*s < '0' || *s > '9')
            return 0;
        if (s[0] == '0' && s[1] >= '0' && s[1] <= '9')
            return 0;
        int v = 0, digits = 0;
        while (*s >= '0' && *s <= '9') {
            v = v * 10 + (*s++ - '0');
            if (++digits > 3 || v > 255)
                return 0;
        }
        ip[part] = (u8)v;
        if (part < 3 && *s++ != '.')
            return 0;
    }
    return *s == 0;
}
/* "192.168.1.50" or "192.168.1.50/24". has_prefix says which. */
static int parse_ip_cidr(const char *s, u8 ip[4], u8 mask[4],
                         int *has_prefix)
{
    char buf[24];
    int i = 0;
    *has_prefix = 0;
    while (s[i] && s[i] != '/') {
        if (i >= (int)sizeof(buf) - 1)
            return 0;
        buf[i] = s[i];
        i++;
    }
    buf[i] = 0;
    if (!parse_ipv4(buf, ip))
        return 0;
    if (!s[i])
        return 1;
    s += i + 1;
    if (!*s)
        return 0;
    int prefix = 0;
    while (*s >= '0' && *s <= '9') {
        prefix = prefix * 10 + (*s++ - '0');
        if (prefix > 32)
            return 0;
    }
    if (*s || prefix < 8 || prefix > 30)
        return 0;
    prefix_mask(prefix, mask);
    *has_prefix = 1;
    return 1;
}
/* Validate a static config. gw/dns may be 0.0.0.0 (= none). On
 * failure *why (when given) points at a short reason. */
static int static_ip_valid(const u8 ip[4], const u8 mask[4],
                           const u8 gw[4], const u8 dns[4],
                           const char **why)
{
    const char *reason = NULL;
    int prefix = mask_prefix(mask);
    u8 network[4], broadcast[4];
    for (int i = 0; i < 4; i++) {
        network[i] = ip[i] & mask[i];
        broadcast[i] = (u8)(network[i] | ~mask[i]);
    }
    if (ip4_is_zero(ip) || ip[0] == 127 || ip[0] >= 224)
        reason = "IP must be a unicast address (not 0.x/127.x/224+)";
    else if (prefix < 8 || prefix > 30)
        reason = "netmask must be contiguous, /8../30";
    else if (ip4_equal(ip, network))
        reason = "IP is the network address of its subnet";
    else if (ip4_equal(ip, broadcast))
        reason = "IP is the broadcast address of its subnet";
    else if (!ip4_is_zero(gw) &&
             (gw[0] == 127 || gw[0] >= 224 || ip4_equal(gw, ip) ||
              ip4_equal(gw, network) || ip4_equal(gw, broadcast)))
        reason = "gateway must differ from the IP/network/broadcast";
    else if (!ip4_is_zero(gw)) {
        for (int i = 0; i < 4; i++)
            if ((gw[i] & mask[i]) != network[i])
                reason = "gateway is outside the IP's subnet";
    }
    if (!reason && !ip4_is_zero(dns) &&
        (dns[0] == 127 || dns[0] >= 224))
        reason = "DNS must be a unicast address";
    if (why)
        *why = reason;
    return reason == NULL;
}
static int g_brightness = 80;   /* 0..100, applied via ACPI _BCM */
static int g_tiling;
static int g_shell_open;
static int g_split_permille = 620;
static int g_win_x = 160, g_win_y = 64, g_win_w = 1056, g_win_h = 560;
static int g_free_x, g_free_y, g_free_w, g_free_h, g_free_valid;
static int g_win_max;
static int g_popup;             /* 1 calendar, 2 quick settings, 3 context menu */
static int g_popup_x, g_popup_y;
static int g_lock_open;
static void apply_layout(void)
{
    if (g_tiling) {
        if (g_split_permille < 340) g_split_permille = 340;
        if (g_split_permille > 780) g_split_permille = 780;
        g_win_x = 16;
        g_win_y = 54;
        g_win_w = 1248 * g_split_permille / 1000;
        g_win_h = 600;
    }
}
static int g_dock_active = -1;
static int g_have_ip;
static int g_theme = 0;          /* 0 bloom, 1 sunset, 2 graphite */
static u64 g_boot_tsc;
static int g_cursor_on = 1;

/* Mouse state. Cursor coordinates are framebuffer pixels. */
#define MAX_SIMPLE_POINTERS 8
#define MAX_ABSOLUTE_POINTERS 4
#define CURSOR_W 12
#define CURSOR_H 18
#define CURSOR_MAX_SCALE 3
static void *g_simple_pointers[MAX_SIMPLE_POINTERS];
static int g_simple_pointer_count;
static void *g_absolute_pointers[MAX_ABSOLUTE_POINTERS];
static int g_absolute_pointer_count;
static int g_mouse_x, g_mouse_y;
static int g_mouse_target_x, g_mouse_target_y;
static int g_mouse_frac_x, g_mouse_frac_y;
static int g_mouse_pending_x, g_mouse_pending_y;
static int g_last_abs_x = -1, g_last_abs_y = -1;
static int g_mouse_left;
static int g_editor_open;
static int g_editor_nano;
static int g_ps2_mouse;
static int g_ps2_wheel;
static int g_ps2_left;
static int g_ps2_frac_x, g_ps2_frac_y;
static int g_mouse_sens = 1;
static int g_ps2_dropped;
static u8 g_ps2_packet[4];
static int g_ps2_packet_len;
static int g_mouse_visible;
static int g_cursor_scale = 1;
static int g_cursor_saved_x, g_cursor_saved_y;
static int g_cursor_saved_w, g_cursor_saved_h;
static u32 g_cursor_saved[CURSOR_W * CURSOR_MAX_SCALE * CURSOR_H * CURSOR_MAX_SCALE];
static void mouse_hide(void);
static void mouse_show(void);
static void mark_dirty(int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0)
        return;
    if (g_dirty_x1 <= g_dirty_x0) {
        g_dirty_x0 = x; g_dirty_y0 = y;
        g_dirty_x1 = x + w; g_dirty_y1 = y + h;
    } else {
        if (x < g_dirty_x0) g_dirty_x0 = x;
        if (y < g_dirty_y0) g_dirty_y0 = y;
        if (x + w > g_dirty_x1) g_dirty_x1 = x + w;
        if (y + h > g_dirty_y1) g_dirty_y1 = y + h;
    }
}
static int cursor_overlaps(int x, int y, int w, int h)
{
    return g_mouse_visible && g_back &&
           x < g_cursor_saved_x + g_cursor_saved_w &&
           x + w > g_cursor_saved_x &&
           y < g_cursor_saved_y + g_cursor_saved_h &&
           y + h > g_cursor_saved_y;
}

/* palette: 0xRRGGBB */
#define COL_BG_TOP    0x0b0f14
#define COL_BG_BOT    0x141c26
#define COL_PANEL     0x171f2a
#define COL_WINDOW    0x1a2432
#define COL_BORDER    0x3a4a5e
static int g_accent = 0x7fd4c1;
#define COL_ACCENT    ((u32)g_accent)
#define COL_GOLD      0xe8c476
#define COL_TEXT      0xe8edf2
#define COL_DIM       0x8b98a5
#define COL_FAINT     0x55636f

static u32 color32(u32 rgb)
{
    u32 r = (rgb >> 16) & 0xff, g = (rgb >> 8) & 0xff, b = rgb & 0xff;
    if (g_pixel_format == 0)            /* RGBX in memory */
        return r | (g << 8) | (b << 16);
    return b | (g << 8) | (r << 16);   /* BGRX in memory */
}

static int sx(int x) { return g_xoff + (x * g_scale256) / 256; }
static int sy(int y) { return g_yoff + (y * g_scale256) / 256; }
static int sw(int w) { int v = (w * g_scale256) / 256; return v < 1 ? 1 : v; }

static void fill_rect_px(int x, int y, int w, int h, u32 rgb)
{
    u32 c = color32(rgb);
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)g_fb_w) w = (int)g_fb_w - x;
    if (y + h > (int)g_fb_h) h = (int)g_fb_h - y;
    if (w <= 0 || h <= 0)
        return;
    /* The cursor is composited into the backbuffer. Any paint that
     * touches it must first restore the pixels underneath, otherwise
     * the saved-under-cursor copy goes stale and leaves a hole of the
     * old screen behind (the launcher cursor bug). Callers redraw the
     * cursor with mouse_show() when they finish painting. */
    if (cursor_overlaps(x, y, w, h))
        mouse_hide();
    if (g_back) {
        if (g_dirty_x1 <= g_dirty_x0) {
            g_dirty_x0 = x; g_dirty_y0 = y;
            g_dirty_x1 = x + w; g_dirty_y1 = y + h;
        } else {
            if (x < g_dirty_x0) g_dirty_x0 = x;
            if (y < g_dirty_y0) g_dirty_y0 = y;
            if (x + w > g_dirty_x1) g_dirty_x1 = x + w;
            if (y + h > g_dirty_y1) g_dirty_y1 = y + h;
        }
        for (int row = 0; row < h; row++) {
            u32 *p = g_back + (u64)(y + row) * g_fb_pitch + x;
            int col = 0;
            u64 pair = ((u64)c << 32) | c;
            for (; col + 1 < w; col += 2)
                *(u64 *)(p + col) = pair;
            if (col < w)
                p[col] = c;
        }
    } else {
        for (int row = 0; row < h; row++) {
            volatile u32 *p = g_fb + (u64)(y + row) * g_fb_pitch + x;
            for (int col = 0; col < w; col++)
                p[col] = c;
        }
    }
}

/* design-space rect (1280x720) */
static void rect(int x, int y, int w, int h, u32 rgb)
{
    fill_rect_px(sx(x), sy(y), sw(w), sw(h), rgb);
}

static void frame(int x, int y, int w, int h, int t, u32 rgb)
{
    rect(x, y, w, t, rgb);
    rect(x, y + h - t, w, t, rgb);
    rect(x, y, t, h, rgb);
    rect(x + w - t, y, t, h, rgb);
}

/* --- modern shapes: antialiased rounded rects, soft shadows -------- */
static int isqrt_int(int v)
{
    if (v <= 0)
        return 0;
    int r = v;
    int y = (r + 1) / 2;
    while (y < r) {
        r = y;
        y = (r + v / r) / 2;
    }
    return r;
}
static void blend_px(int px, int py, u32 rgb, int alpha)
{
    if (alpha <= 0 || !g_back)
        return;
    if (alpha > 255) alpha = 255;
    u32 *dstp = g_back + (u64)py * g_fb_pitch + px;
    u32 dst = *dstp;
    int dr, dg, db;
    if (g_pixel_format == 0) {
        dr = dst & 0xff; dg = (dst >> 8) & 0xff; db = (dst >> 16) & 0xff;
    } else {
        db = dst & 0xff; dg = (dst >> 8) & 0xff; dr = (dst >> 16) & 0xff;
    }
    int sr = (rgb >> 16) & 0xff, sg = (rgb >> 8) & 0xff, sb = rgb & 0xff;
    int r = dr + ((sr - dr) * alpha >> 8);
    int g = dg + ((sg - dg) * alpha >> 8);
    int b = db + ((sb - db) * alpha >> 8);
    *dstp = color32(((u32)r << 16) | ((u32)g << 8) | (u32)b);
}
static void mark_dirty_rect(int x0, int y0, int x1, int y1)
{
    if (g_dirty_x1 <= g_dirty_x0) {
        g_dirty_x0 = x0; g_dirty_y0 = y0; g_dirty_x1 = x1; g_dirty_y1 = y1;
    } else {
        if (x0 < g_dirty_x0) g_dirty_x0 = x0;
        if (y0 < g_dirty_y0) g_dirty_y0 = y0;
        if (x1 > g_dirty_x1) g_dirty_x1 = x1;
        if (y1 > g_dirty_y1) g_dirty_y1 = y1;
    }
}
static void blend_span(int px, int py, int count, u32 rgb, int alpha)
{
    if (count <= 0 || alpha <= 0 || !g_back)
        return;
    if (alpha > 255) alpha = 255;
    u32 *dst = g_back + (u64)py * g_fb_pitch + px;
    if (alpha >= 255) {
        u32 v = color32(rgb);
        for (int i = 0; i < count; i++)
            dst[i] = v;
        return;
    }
    int sr = (rgb >> 16) & 0xff, sg = (rgb >> 8) & 0xff, sb = rgb & 0xff;
    int ia = 255 - alpha;
    for (int i = 0; i < count; i++) {
        u32 d = dst[i];
        int dr, dg, db;
        if (g_pixel_format == 0) {
            dr = d & 0xff; dg = (d >> 8) & 0xff; db = (d >> 16) & 0xff;
        } else {
            db = d & 0xff; dg = (d >> 8) & 0xff; dr = (d >> 16) & 0xff;
        }
        int r = (sr * alpha + dr * ia) >> 8;
        int g = (sg * alpha + dg * ia) >> 8;
        int bb = (sb * alpha + db * ia) >> 8;
        dst[i] = color32(((u32)r << 16) | ((u32)g << 8) | (u32)bb);
    }
}
static int corner_inset(int py, int y0, int y1, int r)
{
    if (r <= 0)
        return 0;
    int dy;
    if (py < y0 + r)
        dy = (y0 + r) - py;
    else if (py >= y1 - r)
        dy = py - (y1 - r - 1);
    else
        return 0;
    int v = r * r - dy * dy;
    int inset = r - isqrt_int(v > 0 ? v : 0);
    return inset < 0 ? 0 : inset;
}
static void rounded_rect_alpha(int x, int y, int w, int h, int radius,
                               u32 rgb, int alpha)
{
    if (!g_back || alpha <= 0)
        return;
    int x0 = sx(x), y0 = sy(y), x1 = sx(x + w), y1 = sy(y + h);
    int r = sw(radius);
    if (r > (x1 - x0) / 2) r = (x1 - x0) / 2;
    if (r > (y1 - y0) / 2) r = (y1 - y0) / 2;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)g_fb_w) x1 = (int)g_fb_w;
    if (y1 > (int)g_fb_h) y1 = (int)g_fb_h;
    if (cursor_overlaps(x0, y0, x1 - x0, y1 - y0))
        mouse_hide();
    for (int py = y0; py < y1; py++) {
        int inset = corner_inset(py, y0, y1, r);
        blend_span(x0 + inset, py, (x1 - x0) - inset * 2, rgb, alpha);
        if (inset > 0) {
            blend_px(x0 + inset - 1, py, rgb, alpha * 110 / 255);
            blend_px(x1 - inset, py, rgb, alpha * 110 / 255);
        }
    }
    mark_dirty_rect(x0, y0, x1, y1);
}
static void rounded_rect(int x, int y, int w, int h, int radius, u32 rgb)
{
    rounded_rect_alpha(x, y, w, h, radius, rgb, 255);
}
static void rounded_frame_alpha(int x, int y, int w, int h, int radius,
                                u32 rgb, int alpha)
{
    if (!g_back || alpha <= 0)
        return;
    int x0 = sx(x), y0 = sy(y), x1 = sx(x + w), y1 = sy(y + h);
    int r = sw(radius);
    if (r > (x1 - x0) / 2) r = (x1 - x0) / 2;
    if (r > (y1 - y0) / 2) r = (y1 - y0) / 2;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)g_fb_w) x1 = (int)g_fb_w;
    if (y1 > (int)g_fb_h) y1 = (int)g_fb_h;
    if (cursor_overlaps(x0, y0, x1 - x0, y1 - y0))
        mouse_hide();
    for (int py = y0; py < y1; py++) {
        int inset = corner_inset(py, y0, y1, r);
        int inner_inset = corner_inset(py, y0 + 1, y1 - 1,
                                       r > 0 ? r - 1 : 0);
        int left_end = x0 + 1 + inner_inset;
        int right_start = x1 - 1 - inner_inset;
        if (py == y0 || py == y1 - 1) {
            blend_span(x0 + inset, py, (x1 - x0) - inset * 2, rgb, alpha);
        } else {
            blend_span(x0 + inset, py, left_end - (x0 + inset), rgb,
                       alpha);
            blend_span(right_start, py, (x1 - inset) - right_start, rgb,
                       alpha);
        }
        if (inset > 0) {
            blend_px(x0 + inset - 1, py, rgb, alpha * 110 / 255);
            blend_px(x1 - inset, py, rgb, alpha * 110 / 255);
        }
    }
    mark_dirty_rect(x0, y0, x1, y1);
}
/* Vertical-gradient rounded panel; interior rows are span-filled. */
static void rounded_gradient(int x, int y, int w, int h, int radius,
                             u32 top_rgb, u32 bot_rgb)
{
    int x0 = sx(x), y0 = sy(y), x1 = sx(x + w), y1 = sy(y + h);
    int r = sw(radius);
    if (r > (x1 - x0) / 2) r = (x1 - x0) / 2;
    if (r > (y1 - y0) / 2) r = (y1 - y0) / 2;
    for (int py = y0; py < y1; py++) {
        int t = (y1 - y0) > 1 ? (py - y0) * 255 / (y1 - y0 - 1) : 0;
        int rr = (int)((top_rgb >> 16) & 0xff) +
                 ((int)((bot_rgb >> 16) & 0xff) -
                  (int)((top_rgb >> 16) & 0xff)) * t / 255;
        int gg = (int)((top_rgb >> 8) & 0xff) +
                 ((int)((bot_rgb >> 8) & 0xff) -
                  (int)((top_rgb >> 8) & 0xff)) * t / 255;
        int bb = (int)(top_rgb & 0xff) +
                 ((int)(bot_rgb & 0xff) - (int)(top_rgb & 0xff)) * t / 255;
        u32 rgb = ((u32)rr << 16) | ((u32)gg << 8) | (u32)bb;
        int inset = 0;
        if (py < y0 + r) {
            int dy = (y0 + r) - py;
            inset = r - isqrt_int(r * r - dy * dy > 0 ? r * r - dy * dy : 0);
        } else if (py >= y1 - r) {
            int dy = py - (y1 - r - 1);
            inset = r - isqrt_int(r * r - dy * dy > 0 ? r * r - dy * dy : 0);
        }
        if (inset < 0) inset = 0;
        fill_rect_px(x0 + inset, py, (x1 - x0) - inset * 2, 1, rgb);
        /* AA the two edge pixels of corner rows */
        if (inset > 0 && g_back) {
            blend_px(x0 + inset - 1, py, rgb, 110);
            blend_px(x1 - inset, py, rgb, 110);
            mark_dirty_rect(x0, py, x1, py + 1);
        }
    }
}
/* One-pass soft shadow: alpha falls off with distance outside the
 * rounded rect, offset downward like a real drop shadow. */
static void soft_shadow(int x, int y, int w, int h, int radius)
{
    /* Shadows removed by user request: flat UI, and no shadow
     * remnants outside saved regions (launcher glitch). */
    (void)x; (void)y; (void)w; (void)h; (void)radius;
    return;
    if (!g_back)
        return;
    (void)radius;
    int x0 = sx(x), y0 = sy(y) + sw(7), x1 = sx(x + w), y1 = sy(y + h) + sw(7);
    int spread = sw(11);
    int bx0 = x0 - spread < 0 ? 0 : x0 - spread;
    int by0 = y0 - spread < 0 ? 0 : y0 - spread;
    int bx1 = x1 + spread > (int)g_fb_w ? (int)g_fb_w : x1 + spread;
    int by1 = y1 + spread > (int)g_fb_h ? (int)g_fb_h : y1 + spread;
    if (cursor_overlaps(bx0, by0, bx1 - bx0, by1 - by0))
        mouse_hide();
    /* Only the rim bands outside the rect need work; the interior is
     * covered by the window itself. */
    for (int py = by0; py < by1; py++) {
        int qy = py < y0 ? y0 - py : (py >= y1 ? py - y1 + 1 : 0);
        int px = bx0;
        while (px < bx1) {
            if (qy == 0 && px >= x0 && px < x1) {
                px = x1;                /* skip interior span */
                continue;
            }
            int qx = px < x0 ? x0 - px : (px >= x1 ? px - x1 + 1 : 0);
            int d = (qx && qy) ? isqrt_int(qx * qx + qy * qy)
                               : (qx > qy ? qx : qy);
            if (d < spread) {
                int alpha = 64 * (spread - d) / spread;
                alpha = alpha * alpha / 64;
                blend_px(px, py, 0x000000, alpha);
            }
            px++;
        }
    }
    mark_dirty_rect(bx0, by0, bx1, by1);
}

static const char *const g_cursor_bitmap[CURSOR_H] = {
    "X...........",
    "XX..........",
    "XWX.........",
    "XWWX........",
    "XWWWX.......",
    "XWWWWX......",
    "XWWWWWX.....",
    "XWWWWWWX....",
    "XWWWWWWWX...",
    "XWWWWWWWWX..",
    "XWWWWWWWWWX.",
    "XWWWWWWWWWWX",
    "XWWWWWWXXXXX",
    "XWWXWWX.....",
    "XWX.XWWX....",
    "XX..XWWX....",
    "X....XWWX...",
    "......XXX..."
};

/* Blend one framebuffer pixel of the cursor: the bitmap is sampled
 * bilinearly (coverage + darkness), so edges stay smooth at any
 * cursor scale instead of turning into blocks. */
static u32 cursor_blend(u32 under, int px, int py)
{
    int fx = ((px - g_mouse_x) * 256 + 128) / g_cursor_scale - 128;
    int fy = ((py - g_mouse_y) * 256 + 128) / g_cursor_scale - 128;
    int x0 = fx >> 8, y0 = fy >> 8;
    int tx = fx & 255, ty = fy & 255;
    int cov = 0, dark = 0;
    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 2; i++) {
            int bx = x0 + i, by = y0 + j;
            int w = (i ? tx : 256 - tx) * (j ? ty : 256 - ty) / 256;
            if (bx < 0 || bx >= CURSOR_W || by < 0 || by >= CURSOR_H)
                continue;
            char c = g_cursor_bitmap[by][bx];
            if (c == '.')
                continue;
            cov += w;
            if (c == 'X')
                dark += w;
        }
    if (cov <= 0)
        return under;
    if (cov > 256)
        cov = 256;
    int shade = 245 - (245 - 8) * dark / cov;   /* white .. near-black */
    int alpha = cov * 255 / 256;
    int dr, dg, db;
    if (g_pixel_format == 0) {
        dr = under & 0xff; dg = (under >> 8) & 0xff;
        db = (under >> 16) & 0xff;
    } else {
        db = under & 0xff; dg = (under >> 8) & 0xff;
        dr = (under >> 16) & 0xff;
    }
    int r = dr + ((shade - dr) * alpha >> 8);
    int g = dg + ((shade - dg) * alpha >> 8);
    int b = db + ((shade - db) * alpha >> 8);
    return color32(((u32)r << 16) | ((u32)g << 8) | (u32)b);
}
static void mouse_hide(void)
{
    if (!g_mouse_visible || !g_fb)
        return;
    if (g_back) {
        for (int row = 0; row < g_cursor_saved_h; row++) {
            u32 *p = g_back + (u64)(g_cursor_saved_y + row) * g_fb_pitch +
                     g_cursor_saved_x;
            for (int col = 0; col < g_cursor_saved_w; col++)
                p[col] = g_cursor_saved[row * (CURSOR_W * CURSOR_MAX_SCALE) + col];
        }
        mark_dirty(g_cursor_saved_x, g_cursor_saved_y,
                   g_cursor_saved_w, g_cursor_saved_h);
    } else {
        for (int row = 0; row < g_cursor_saved_h; row++) {
            volatile u32 *p = g_fb + (u64)(g_cursor_saved_y + row) * g_fb_pitch +
                              g_cursor_saved_x;
            for (int col = 0; col < g_cursor_saved_w; col++)
                p[col] = g_cursor_saved[row * (CURSOR_W * CURSOR_MAX_SCALE) + col];
        }
    }
    g_mouse_visible = 0;
}

static void mouse_show(void)
{
    if (g_mouse_visible || !g_fb)
        return;
    int w = CURSOR_W * g_cursor_scale;
    int h = CURSOR_H * g_cursor_scale;
    g_cursor_saved_x = g_mouse_x;
    g_cursor_saved_y = g_mouse_y;
    g_cursor_saved_w = w;
    g_cursor_saved_h = h;
    if (g_cursor_saved_x < 0) g_cursor_saved_x = 0;
    if (g_cursor_saved_y < 0) g_cursor_saved_y = 0;
    if (g_cursor_saved_x + g_cursor_saved_w > (int)g_fb_w)
        g_cursor_saved_w = (int)g_fb_w - g_cursor_saved_x;
    if (g_cursor_saved_y + g_cursor_saved_h > (int)g_fb_h)
        g_cursor_saved_h = (int)g_fb_h - g_cursor_saved_y;
    if (g_cursor_saved_w <= 0 || g_cursor_saved_h <= 0)
        return;

    /* Composite the cursor into the backbuffer and present it together
     * with whatever else changed, in one transfer. Drawing it straight
     * onto the framebuffer meant present() overwrote it and the next
     * mouse_hide() restored stale pixels over the new frame. */
    if (g_back) {
        for (int row = 0; row < g_cursor_saved_h; row++) {
            u32 *p = g_back + (u64)(g_cursor_saved_y + row) * g_fb_pitch +
                     g_cursor_saved_x;
            for (int col = 0; col < g_cursor_saved_w; col++)
                g_cursor_saved[row * (CURSOR_W * CURSOR_MAX_SCALE) + col] = p[col];
        }
        for (int py = g_cursor_saved_y;
             py < g_cursor_saved_y + g_cursor_saved_h; py++) {
            u32 *pp = g_back + (u64)py * g_fb_pitch;
            for (int px = g_cursor_saved_x;
                 px < g_cursor_saved_x + g_cursor_saved_w; px++)
                pp[px] = cursor_blend(pp[px], px, py);
        }
        g_mouse_visible = 1;
        mark_dirty(g_cursor_saved_x, g_cursor_saved_y,
                   g_cursor_saved_w, g_cursor_saved_h);
        present();
        return;
    }

    present();
    for (int row = 0; row < g_cursor_saved_h; row++) {
        volatile u32 *p = g_fb + (u64)(g_cursor_saved_y + row) * g_fb_pitch + g_cursor_saved_x;
        for (int col = 0; col < g_cursor_saved_w; col++)
            g_cursor_saved[row * (CURSOR_W * CURSOR_MAX_SCALE) + col] = p[col];
    }
    for (int py = g_cursor_saved_y;
         py < g_cursor_saved_y + g_cursor_saved_h; py++) {
        volatile u32 *pp = g_fb + (u64)py * g_fb_pitch;
        for (int px = g_cursor_saved_x;
             px < g_cursor_saved_x + g_cursor_saved_w; px++)
            pp[px] = cursor_blend(pp[px], px, py);
    }
    g_mouse_visible = 1;
}

/* --- text: antialiased ASCII + Japanese, UTF-8 aware ------------------ */
static int g_font_bold;
static int utf8_decode(const char *s, int *cp)
{
    unsigned char c = (unsigned char)s[0];
    if (c < 0x80) { *cp = c; return 1; }
    if ((c & 0xe0) == 0xc0 && ((unsigned char)s[1] & 0xc0) == 0x80) {
        *cp = ((c & 0x1f) << 6) | (s[1] & 0x3f);
        return 2;
    }
    if ((c & 0xf0) == 0xe0 && ((unsigned char)s[1] & 0xc0) == 0x80 &&
        ((unsigned char)s[2] & 0xc0) == 0x80) {
        *cp = ((c & 0x0f) << 12) | ((s[1] & 0x3f) << 6) | (s[2] & 0x3f);
        return 3;
    }
    if ((c & 0xf8) == 0xf0 && ((unsigned char)s[1] & 0xc0) == 0x80 &&
        ((unsigned char)s[2] & 0xc0) == 0x80 &&
        ((unsigned char)s[3] & 0xc0) == 0x80) {
        *cp = ((c & 0x07) << 18) | ((s[1] & 0x3f) << 12) |
              ((s[2] & 0x3f) << 6) | (s[3] & 0x3f);
        return 4;
    }
    *cp = 0xfffd;
    return 1;
}
static int glyph_advance(int cp, int scale, int spacing)
{
    if (cp >= 0xff61 && cp <= 0xff9f)   /* halfwidth kana */
        return 9 * scale + spacing;
    return (cp < 128 ? 9 : 18) * scale + spacing;
}
static int text_width(int scale, int spacing, const char *s)
{
    int w = 0;
    while (*s) {
        int cp;
        s += utf8_decode(s, &cp);
        w += glyph_advance(cp, scale, spacing);
    }
    return w;
}
static const unsigned char *jp_glyph(int cp)
{
    int lo = 0, hi = JP_GLYPH_COUNT - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (jp_codepoints[mid] == cp)
            return &jp_glyphs[mid][0][0];
        if (jp_codepoints[mid] < cp)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return NULL;
}
/* Blend one glyph cell (cell_w x 16, 4-bit alpha packed 2px/byte) into
 * the backbuffer, bilinearly sampled so scaled text stays smooth
 * instead of turning into blocks. This is what the old renderer got
 * wrong: it thresholded the alpha map and filled solid rectangles. */
static void draw_glyph_cell(int x, int y, int scale, u32 rgb,
                            const unsigned char *cell, int cell_w)
{
    int x0 = sx(x), x1 = sx(x + cell_w * scale);
    int y0 = sy(y), y1 = sy(y + 16 * scale);
    if (x1 <= x0) x1 = x0 + 1;
    if (y1 <= y0) y1 = y0 + 1;
    if (!g_back) {                      /* pre-backbuffer fallback */
        for (int row = 0; row < 16; row++)
            for (int col = 0; col < cell_w; col++) {
                u8 packed = cell[row * (cell_w / 2) + (col >> 1)];
                int a = (col & 1) ? (packed & 0x0f) : (packed >> 4);
                if (a >= 7)
                    fill_rect_px(sx(x + col * scale), sy(y + row * scale),
                                 sx(x + (col + 1) * scale) -
                                     sx(x + col * scale),
                                 sy(y + (row + 1) * scale) -
                                     sy(y + row * scale), rgb);
            }
        return;
    }
    int sr = (rgb >> 16) & 0xff, sg = (rgb >> 8) & 0xff, sb = rgb & 0xff;
    int rshift = g_pixel_format == 0 ? 0 : 16;
    int bshift = g_pixel_format == 0 ? 16 : 0;
    int out_w = x1 - x0, out_h = y1 - y0;
    if (out_w > 256) out_w = 256;
    if (out_h > 256) out_h = 256;
    /* source column + fraction for each output column */
    int col_src[256], col_frac[256];
    for (int i = 0; i < out_w; i++) {
        int f = ((i * 2 + 1) * cell_w * 128) / (x1 - x0) - 128;
        int c = f >> 8;
        if (c < 0) { c = 0; f = 0; }
        if (c >= cell_w - 1) { c = cell_w - 1; f = 0; }
        col_src[i] = c;
        col_frac[i] = f & 255;
    }
    for (int j = 0; j < out_h; j++) {
        int py = y0 + j;
        if (py < 0 || py >= (int)g_fb_h)
            continue;
        int f = ((j * 2 + 1) * 16 * 128) / (y1 - y0) - 128;
        int r0 = f >> 8;
        if (r0 < 0) { r0 = 0; f = 0; }
        if (r0 >= 15) { r0 = 15; f = 0; }
        int fy = f & 255;
        int r1 = r0 + 1 > 15 ? 15 : r0 + 1;
        const unsigned char *row0 = cell + r0 * (cell_w / 2);
        const unsigned char *row1 = cell + r1 * (cell_w / 2);
        u32 *dst = g_back + (u64)py * g_fb_pitch;
        for (int i = 0; i < out_w; i++) {
            int px = x0 + i;
            if (px < 0 || px >= (int)g_fb_w)
                continue;
            int c = col_src[i], fx = col_frac[i];
            int c1 = c + 1 > cell_w - 1 ? cell_w - 1 : c + 1;
            int a00 = (c & 1) ? (row0[c >> 1] & 0x0f) : (row0[c >> 1] >> 4);
            int a01 = (c1 & 1) ? (row0[c1 >> 1] & 0x0f) : (row0[c1 >> 1] >> 4);
            int a10 = (c & 1) ? (row1[c >> 1] & 0x0f) : (row1[c >> 1] >> 4);
            int a11 = (c1 & 1) ? (row1[c1 >> 1] & 0x0f) : (row1[c1 >> 1] >> 4);
            int a = ((a00 * (256 - fx) + a01 * fx) * (256 - fy) +
                     (a10 * (256 - fx) + a11 * fx) * fy) >> 8;
            /* a is 0..15*256; convert to 0..255 coverage */
            int alpha = a * 17 >> 8;
            if (g_font_bold)
                alpha += alpha * (255 - alpha) >> 8;
            if (alpha <= 0)
                continue;
            if (alpha >= 255) {
                dst[px] = color32(rgb);
                continue;
            }
            u32 d = dst[px];
            int dr = (d >> rshift) & 0xff;
            int dg = (d >> 8) & 0xff;
            int db = (d >> bshift) & 0xff;
            int ia = 255 - alpha;
            int r = (sr * alpha + dr * ia) >> 8;
            int g = (sg * alpha + dg * ia) >> 8;
            int b = (sb * alpha + db * ia) >> 8;
            dst[px] = ((u32)r << rshift) | ((u32)g << 8) |
                      ((u32)b << bshift);
        }
    }
}
static void draw_text(int x, int y, int scale, int spacing, u32 rgb,
                      const char *s)
{
    int tw = text_width(scale, spacing, s);
    if (g_back && cursor_overlaps(sx(x), sy(y), sx(x + tw) - sx(x),
                                  sy(y + 16 * scale) - sy(y)))
        mouse_hide();
    int cx = x;
    while (*s) {
        int cp;
        s += utf8_decode(s, &cp);
        if (cp >= 32 && cp <= 126) {
            draw_glyph_cell(cx, y, scale, rgb,
                            &font8x16_alpha[cp - 32][0][0], 8);
        } else if (cp >= 128) {
            const unsigned char *g = jp_glyph(cp);
            if (!g)
                g = jp_glyph(0x30fb);   /* ・ for unknown glyphs */
            if (g)
                draw_glyph_cell(cx, y, scale, rgb, g,
                                (cp >= 0xff61 && cp <= 0xff9f) ? 8 : 16);
        }
        cx += glyph_advance(cp, scale, spacing);
    }
    if (g_back)
        mark_dirty_rect(sx(x), sy(y), sx(x + tw), sy(y + 16 * scale));
}

static int g_ui_pump;           /* pump cursor during long waits */
static int g_mouse_pump_only;   /* move cursor, dispatch nothing */
static void mouse_poll(void);
static void stall_ms(u64 ms)
{
    if (g_ui_pump && ms > 0) {
        for (u64 i = 0; i < ms; i++) {
            g_mouse_pump_only = 1;
            mouse_poll();
            g_mouse_pump_only = 0;
            BS_FN(g_st, 248, efi_stall)(1000);
        }
        return;
    }
    BS_FN(g_st, 248, efi_stall)(ms * 1000);
}
/* Call from CPU-bound loops (image decode, HTML parse) so the
 * cursor keeps moving while the browser works. */
static void ui_pump(void)
{
    if (!g_ui_pump)
        return;
    static u64 last_pump;
    u64 now = read_tsc();
    if (g_tsc_per_ms && last_pump &&
        now - last_pump < g_tsc_per_ms * 8)
        return;
    last_pump = now;
    g_mouse_pump_only = 1;
    mouse_poll();
    g_mouse_pump_only = 0;
}

/* Wallpaper: flowing fabric ribbons - Windows-like in spirit (soft
 * abstract folds, calm blue) but an original MASSANGO composition:
 * teal/violet silk sweeping up to the right, no logo, no window pane.
 * Computed once per theme into the cached wallpaper buffer. */
/* palette per theme: base top, base bottom, band A, band B, highlight, glow */
static const int g_wall_pal[3][18] = {
    {6, 12, 26, 8, 18, 38, 10, 78, 94, 27, 37, 104,
     92, 192, 202, 14, 60, 76},                        /* bloom */
    {20, 10, 30, 30, 13, 26, 118, 54, 32, 88, 32, 78,
     232, 158, 96, 94, 42, 26},                       /* sunset */
    {14, 14, 16, 20, 19, 18, 78, 70, 50, 44, 48, 56,
     200, 182, 146, 58, 52, 36}                         /* graphite */
};
/* bands: center, slope, wave amp, wave phase, wave freq, sigma,
 * strength, palette offset */
static const int g_wall_bands[4][8] = {
    {660, -320, 95, 80, 850, 155, 155, 6},      /* main teal silk */
    {905, -300, 75, 430, 650, 215, 150, 9},     /* violet underlayer */
    {562, -330, 85, 125, 850, 42, 85, 12},     /* bright fold edge */
    {295, -180, 60, 700, 550, 185, 75, 15}      /* upper haze */
};
static int wall_sin1000(int phase)
{
    static const int quarter[25] = {
        0, 65, 131, 195, 259, 321, 383, 442, 500, 556, 609, 659, 707,
        752, 793, 831, 866, 897, 924, 947, 966, 981, 991, 998, 1000
    };
    phase %= 1000;
    if (phase < 0)
        phase += 1000;
    int quadrant = phase / 250;
    int t = phase % 250;
    if (quadrant == 1 || quadrant == 3)
        t = 250 - t;
    if (t >= 250)
        return (quadrant >= 2) ? -1000 : 1000;
    int idx = t * 24 / 250;
    int rem = t * 24 % 250;
    int val = quarter[idx] + (quarter[idx + 1] - quarter[idx]) * rem / 250;
    return (quadrant >= 2) ? -val : val;
}
static int wall_band_center(int band, int u)
{
    const int *b = g_wall_bands[band];
    return b[0] + b[1] * u / 1000 +
           b[2] * wall_sin1000(b[3] + b[4] * u / 1000) / 1000;
}
static void draw_background(void)
{
    mouse_hide();
    int w = (int)g_fb_w, h = (int)g_fb_h;
    if (g_wallpaper && g_back && g_wallpaper[0]) {
        for (int y = 0; y < h; y++) {
            u32 *dst = g_back + (u64)y * g_fb_pitch;
            u32 *src = g_wallpaper + (u64)y * g_fb_pitch;
            for (int x = 0; x < w; x++)
                dst[x] = src[x];
        }
        g_dirty_x0 = 0; g_dirty_y0 = 0;
        g_dirty_x1 = w; g_dirty_y1 = h;
        return;
    }
    int theme = g_theme >= 0 && g_theme < 3 ? g_theme : 0;
    const int *pal = g_wall_pal[theme];
    /* Band centers depend only on x: precompute per column. */
    static int centers[4][4096];
    int cols = w < 4096 ? w : 4096;
    for (int x = 0; x < cols; x++) {
        int u = w ? x * 1000 / w : 0;
        for (int i = 0; i < 4; i++)
            centers[i][x] = wall_band_center(i, u);
    }
    for (int y = 0; y < h; y++) {
        int v = h ? y * 1000 / h : 0;
        for (int x = 0; x < w; x++) {
            int u = w ? x * 1000 / w : 0;
            int r = pal[0] + (pal[3] - pal[0]) * v / 1000;
            int g = pal[1] + (pal[4] - pal[1]) * v / 1000;
            int b = pal[2] + (pal[5] - pal[2]) * v / 1000;
            /* soft glow, upper right */
            {
                int dx = (u - 790) * 16 / 9;
                int dy = v - 205;
                int d2 = (dx * dx + dy * dy) / 1000;
                int fall = 620 * 255 / (620 + d2);
                r += pal[15] * fall / 255;
                g += pal[16] * fall / 255;
                b += pal[17] * fall / 255;
            }
            /* fabric fold shading across the ribbons */
            int fold = 1000 + wall_sin1000(u * 5 + v / 2) * 45 / 1000;
            int cx = x < cols ? x : cols - 1;
            for (int i = 0; i < 4; i++) {
                const int *band = g_wall_bands[i];
                int d = v - centers[i][cx];
                int sigma = band[5];
                int fall = sigma * sigma * 255 / (sigma * sigma + d * d);
                fall = fall * (510 - fall) / 255;
                int add = fall * band[6] / 255 * fold / 1000;
                r += pal[band[7]] * add / 255;
                g += pal[band[7] + 1] * add / 255;
                b += pal[band[7] + 2] * add / 255;
                if (i == 0) {
                    /* lit upper edge of the main fold */
                    int hd = d + sigma * 7 / 10;
                    int hs = sigma / 3;
                    int hfall = hs * hs * 255 / (hs * hs + hd * hd);
                    int hadd = hfall * 38 / 255;
                    r += pal[12] * hadd / 255;
                    g += pal[13] * hadd / 255;
                    b += pal[14] * hadd / 255;
                }
            }
            /* vignette + dither grain against banding */
            int vd = ((u - 500) * (u - 500) + (v - 500) * (v - 500)) / 1000;
            int dark = vd * 42 / 500;
            r -= r * dark / 255;
            g -= g * dark / 255;
            b -= b * dark / 255;
            u32 hash = (u32)x * 374761393u ^ (u32)y * 668265263u;
            hash = (hash ^ (hash >> 13)) * 1274126177u;
            int grain = (int)((hash >> 28) & 7) - 3;
            r += grain; g += grain; b += grain;
            if (r < 0) r = 0; if (r > 255) r = 255;
            if (g < 0) g = 0; if (g > 255) g = 255;
            if (b < 0) b = 0; if (b > 255) b = 255;
            u32 rgb = ((u32)r << 16) | ((u32)g << 8) | (u32)b;
            if (g_back)
                g_back[(u64)y * g_fb_pitch + x] = color32(rgb);
            else
                g_fb[(u64)y * g_fb_pitch + x] = color32(rgb);
        }
    }
    if (g_wallpaper && g_back) {
        for (int y = 0; y < h; y++) {
            u32 *dst = g_wallpaper + (u64)y * g_fb_pitch;
            u32 *src = g_back + (u64)y * g_fb_pitch;
            for (int x = 0; x < w; x++)
                dst[x] = src[x];
        }
    }
    g_dirty_x0 = 0; g_dirty_y0 = 0;
    g_dirty_x1 = w; g_dirty_y1 = h;
}

/* Antialiased filled circle / ring / ellipse ring (design coords). */
static void circle_aa(int cx, int cy, int r, u32 rgb, int alpha)
{
    if (!g_back || r <= 0)
        return;
    int pcx = sx(cx), pcy = sy(cy), pr = sw(r);
    if (pr < 1) pr = 1;
    if (cursor_overlaps(pcx - pr - 1, pcy - pr - 1, pr * 2 + 2, pr * 2 + 2))
        mouse_hide();
    for (int py = pcy - pr - 1; py <= pcy + pr + 1; py++) {
        if (py < 0 || py >= (int)g_fb_h) continue;
        int dy = py - pcy;
        for (int px = pcx - pr - 1; px <= pcx + pr + 1; px++) {
            if (px < 0 || px >= (int)g_fb_w) continue;
            int dx = px - pcx;
            int d2 = dx * dx + dy * dy;
            int a = 0;
            if (d2 <= (pr - 1) * (pr - 1))
                a = alpha;
            else if (d2 < (pr + 1) * (pr + 1)) {
                int d = isqrt_int(d2);
                a = alpha * (pr + 1 - d) / 2;
                if (a > alpha) a = alpha;
            }
            if (a > 0)
                blend_px(px, py, rgb, a);
        }
    }
    mark_dirty_rect(pcx - pr - 1, pcy - pr - 1, pcx + pr + 2, pcy + pr + 2);
}
static void ring_aa(int cx, int cy, int r, int thick, u32 rgb, int alpha)
{
    if (!g_back || r <= 0)
        return;
    int pcx = sx(cx), pcy = sy(cy), pr = sw(r), pt = sw(thick);
    if (pt < 1) pt = 1;
    if (cursor_overlaps(pcx - pr - 1, pcy - pr - 1, pr * 2 + 2, pr * 2 + 2))
        mouse_hide();
    int inner = pr - pt;
    for (int py = pcy - pr - 1; py <= pcy + pr + 1; py++) {
        if (py < 0 || py >= (int)g_fb_h) continue;
        int dy = py - pcy;
        for (int px = pcx - pr - 1; px <= pcx + pr + 1; px++) {
            if (px < 0 || px >= (int)g_fb_w) continue;
            int dx = px - pcx;
            int d2 = dx * dx + dy * dy;
            if (d2 > (pr + 1) * (pr + 1))
                continue;
            int d = isqrt_int(d2);
            int a = 0;
            if (d <= pr && d >= inner)
                a = alpha;
            else if (d == pr + 1 || d == inner - 1)
                a = alpha / 2;
            if (a > 0)
                blend_px(px, py, rgb, a);
        }
    }
    mark_dirty_rect(pcx - pr - 1, pcy - pr - 1, pcx + pr + 2, pcy + pr + 2);
}
/* App icons shared by taskbar and desktop. kind: 0 start, 1 task view,
 * 2 terminal, 3 folder, 4 browser, 5 settings. s = half size. */
static void draw_app_icon(int cx, int cy, int s, int kind)
{
    if (kind == 0) {                    /* Start: four rounded panes */
        int q = s * 3 / 4, g = 2;
        rounded_rect(cx - q - g, cy - q - g, q, q, 3, 0x4cc2ff);
        rounded_rect(cx + g, cy - q - g, q, q, 3, 0x38a8e8);
        rounded_rect(cx - q - g, cy + g, q, q, 3, 0x38a8e8);
        rounded_rect(cx + g, cy + g, q, q, 3, 0x2b8fd4);
    } else if (kind == 1) {             /* task view: overlapping panes */
        rounded_rect_alpha(cx - s, cy - s * 2 / 3, s * 4 / 3, s * 4 / 3,
                           5, 0xffffff, 46);
        rounded_frame_alpha(cx - s, cy - s * 2 / 3, s * 4 / 3, s * 4 / 3,
                            5, COL_DIM, 200);
        rounded_rect(cx - s / 3, cy - s / 3, s * 4 / 3, s * 4 / 3, 5,
                     0x2a3648);
        rounded_frame_alpha(cx - s / 3, cy - s / 3, s * 4 / 3, s * 4 / 3,
                            5, COL_TEXT, 220);
    } else if (kind == 2) {             /* terminal */
        rounded_rect(cx - s, cy - s * 4 / 5, s * 2, s * 8 / 5, 6,
                     0x0d1219);
        rounded_frame_alpha(cx - s, cy - s * 4 / 5, s * 2, s * 8 / 5, 6,
                            COL_BORDER, 255);
        draw_text(cx - 10, cy - 9, 1, 0, COL_ACCENT, ">");
        rounded_rect(cx + 1, cy + 5, 9, 2, 1, COL_ACCENT);
    } else if (kind == 3) {             /* folder */
        rounded_rect(cx - s, cy - s * 3 / 4, s, s / 2, 4, 0xd9a94e);
        rounded_rect(cx - s, cy - s / 2, s * 2, s * 5 / 4, 5, COL_GOLD);
        rounded_rect(cx - s, cy - s / 4, s * 2, s, 5, 0xf0cd7e);
    } else if (kind == 4) {             /* browser: compass */
        circle_aa(cx, cy, s, 0x1f6fc4, 255);
        ring_aa(cx, cy, s, 2, 0x9fd4ff, 255);
        /* needle: red NE half, white SW half, drawn as tapering
         * dots along the diagonal so it reads at 22px */
        for (int i = 1; i <= s - 3; i++) {
            int r = (s - i) / 3 + 1;
            circle_aa(cx + i * 7 / 10, cy - i * 7 / 10, r,
                      0xe5484d, 255);
            circle_aa(cx - i * 7 / 10, cy + i * 7 / 10, r,
                      0xffffff, 255);
        }
        circle_aa(cx, cy, 2, 0x0d2c4a, 255);
        circle_aa(cx, cy, 1, 0xffffff, 255);
    } else if (kind == 6) {             /* nano: paper + pencil */
        rounded_rect(cx - s * 2 / 3, cy - s, s * 4 / 3, s * 2, 4,
                     0xe8edf4);
        for (int i = 0; i < 3; i++)
            rounded_rect(cx - s / 2, cy - s / 2 + i * (s / 2), s,
                         2, 1, 0x8fa3b8);
        for (int i = 0; i < s; i++)
            circle_aa(cx + i / 2, cy + s - i, 3, 0xe8a33d, 255);
    } else if (kind == 7) {             /* calc */
        rounded_rect(cx - s * 3 / 4, cy - s, s * 3 / 2, s * 2, 5,
                     0x2a3648);
        rounded_rect(cx - s / 2, cy - s * 3 / 4, s, s / 2, 3,
                     0xbfe8d8);
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++)
                circle_aa(cx - s / 2 + c * (s / 2), cy + r * (s / 2),
                          3, 0x9fb0c0, 255);
    } else if (kind == 8) {             /* info / neofetch */
        circle_aa(cx, cy, s, 0x2a9d8f, 255);
        draw_text(cx - 3, cy - 9, 1, 0, 0xffffff, "i");
    } else if (kind == 9) {             /* network */
        for (int i = 0; i < 4; i++) {
            int bh = s / 2 + i * (s / 2);
            rounded_rect(cx - s + i * (s / 2), cy + s - bh, s / 3,
                         bh, 2, COL_ACCENT);
        }
    } else if (kind == 10) {            /* lock */
        ring_aa(cx, cy - s / 3, s / 2, 3, 0x9fb0c0, 255);
        rounded_rect(cx - s * 2 / 3, cy - s / 4, s * 4 / 3,
                     s * 5 / 4, 5, COL_GOLD);
        circle_aa(cx, cy + s / 3, 3, 0x1a2432, 255);
    } else if (kind == 12) {            /* monitor */
        rounded_rect_alpha(cx - s, cy - s + 2, s * 2, s * 2 - 6, 4,
                           0x4cc2ff, 60);
        rounded_frame_alpha(cx - s, cy - s + 2, s * 2, s * 2 - 6, 4,
                            0x9fd8ff, 220);
        rect(cx - 2, cy + s - 4, 4, 5, 0x9fd8ff);
        rect(cx - s / 2, cy + s + 1, s, 3, 0x9fd8ff);
    } else if (kind == 13) {            /* speaker */
        rect(cx - s, cy - 3, 5, 7, 0xe8eef4);
        for (int i = 0; i < s - 4; i++) {
            int hh = 3 + i;
            rect(cx - s + 5 + i, cy - hh, 2, hh * 2 + 1, 0xe8eef4);
        }
        ring_aa(cx + 2, cy, s - 3, 2, COL_ACCENT, 255);
    } else if (kind == 14) {            /* palette */
        circle_aa(cx, cy, s, 0x2a3444, 255);
        circle_aa(cx - s / 2, cy - s / 2, 3, 0xff7eb6, 255);
        circle_aa(cx + s / 2, cy - s / 2, 3, 0x4cc2ff, 255);
        circle_aa(cx - s / 2, cy + s / 2, 3, 0xe8c15a, 255);
        circle_aa(cx + s / 2, cy + s / 2, 3, 0x46c26a, 255);
    } else if (kind == 15) {            /* mouse */
        rounded_rect_alpha(cx - s + 3, cy - s, s * 2 - 6, s * 2, 8,
                           0xe8eef4, 60);
        rounded_frame_alpha(cx - s + 3, cy - s, s * 2 - 6, s * 2, 8,
                            0xe8eef4, 220);
        rect(cx - 1, cy - s + 3, 2, 7, COL_ACCENT);
    } else if (kind == 11) {            /* battery */
        rounded_frame_alpha(cx - s, cy - s / 2, s * 2 - 4, s, 4,
                            COL_TEXT, 255);
        rounded_rect(cx + s - 2, cy - s / 4, 4, s / 2, 2, COL_DIM);
        rounded_rect(cx - s + 3, cy - s / 2 + 3, s, s - 6, 2,
                     0x46c26a);
    } else {                            /* settings gear */
        for (int i = 0; i < 8; i++) {
            static const int dx8[8] = {0, 7, 10, 7, 0, -7, -10, -7};
            static const int dy8[8] = {-10, -7, 0, 7, 10, 7, 0, -7};
            circle_aa(cx + dx8[i] * s / 12, cy + dy8[i] * s / 12,
                      s / 4 + 1, 0x9fb0c0, 255);
        }
        circle_aa(cx, cy, s * 3 / 4, 0x9fb0c0, 255);
        circle_aa(cx, cy, s / 3, 0x1a2432, 255);
    }
}

static void fmt_num(char *out, int cap, int value);
static void append_bounded(char *dst, int cap, const char *src);
static void draw_topbar(const char *right)
{
    /* Solid bar. The old floating translucent pill + offset shadow
     * read as a misaligned blur band; flat and opaque is cleaner and
     * cheaper to repaint. */
    rect(0, 0, 1280, 42, 0x111927);
    rect(0, 42, 1280, 1, 0x27344a);
    for (int i = 0; i < 5; i++) {
        int x = 16 + i * 44;
        if (i == g_workspace)
            rounded_rect(x, 9, 34, 24, 8, COL_ACCENT);
        else
            rounded_rect(x, 9, 34, 24, 8, 0x1e2a3c);
        char num[2] = {(char)('1' + i), 0};
        draw_text(x + 13, 11, 1, 0, i == g_workspace ? COL_BG_TOP : COL_DIM, num);
        int occupied = g_shell_ws == i;
        for (int a = 1; a < APP_COUNT; a++)
            if (g_app_ws[a] == i)
                occupied = 1;
        if (occupied && i != g_workspace)
            circle_aa(x + 17, 29, 2, COL_ACCENT, 255);
    }
    draw_text(640 - text_width(1, 4, "MASSANGO") / 2, 13, 1, 4, COL_TEXT, "MASSANGO");
    int right_w = text_width(1, 0, right);
    draw_text(1280 - 24 - right_w, 13, 1, 0, COL_DIM, right);
    if (g_fps_counter) {
        char fps[24];
        fps[0] = 0;
        fmt_num(fps, sizeof(fps), g_fps_measured);
        append_bounded(fps, sizeof(fps), " FPS");
        draw_text(1280 - 40 - right_w - text_width(1, 0, fps), 13, 1, 0,
                  COL_ACCENT, fps);
    }
}

static void draw_text_clipped(int x, int y, int max_w, u32 rgb, const char *s);
static void draw_window(int x, int y, int w, int h, const char *title,
                        int focused, int controls)
{
    soft_shadow(x, y, w, h, 16);
    rounded_gradient(x, y, w, h, 16, 0x1e2938, 0x151e2a);
    /* titlebar: lighter band with rounded top corners */
    rounded_rect(x, y, w, 46, 16, 0x232f42);
    rect(x + 1, y + 30, w - 2, 16, 0x1c2736);
    rect(x + 14, y + 30, w - 28, 1, 0x33445c);
    rounded_frame_alpha(x, y, w, h, 16, 0xffffff, focused ? 58 : 30);
    if (focused)
        rounded_frame_alpha(x, y, w, h, 16, COL_ACCENT, 70);
    draw_text_clipped(x + 14, y + 7, w - (controls ? 130 : 28),
                      focused ? COL_TEXT : COL_DIM, title);
    if (controls) {
        /* Windows-style caption buttons: minimize / maximize / close,
         * each 36 wide at the top-right. Click handling uses the same
         * geometry (window_control_at). */
        const char *glyphs[3] = {"-", "[]", "x"};
        for (int i = 0; i < 3; i++) {
            int bx = x + w - 108 + i * 36;
            rounded_rect_alpha(bx + 3, y + 4, 30, 23, 8,
                               i == 2 ? 0xc23b4e : 0xffffff,
                               i == 2 ? 190 : 26);
            draw_text(bx + (i == 1 ? 9 : 14), y + 7, 1, 0,
                      i == 2 ? 0xffffff : COL_TEXT, glyphs[i]);
        }
    }
}

/* 0 minimize, 1 maximize, 2 close, -1 none. Matches draw_window. */
static int window_control_at(int wx, int wy, int ww, int dx, int dy)
{
    if (dy < wy || dy >= wy + 30)
        return -1;
    for (int i = 0; i < 3; i++) {
        int bx = wx + ww - 108 + i * 36;
        if (dx >= bx && dx < bx + 36)
            return i;
    }
    return -1;
}
static void copy_bounded(char *dst, int cap, const char *src);
/* Windows 11-style taskbar: widgets left, centered Start/search/apps,
 * system tray + clock right. */
#define TASKBAR_Y 672
#define TASKBAR_H 48
#define TASKBAR_CENTER_X 432
static void draw_taskbar_icon(int x, int kind, int active)
{
    int y = TASKBAR_Y + 4;
    if (active)
        rounded_rect(x, y, 40, 40, 11, 0x27344a);
    draw_app_icon(x + 20, y + 19, 11, kind);
    if (active)
        rounded_rect(x + 13, TASKBAR_Y + TASKBAR_H - 4, 14, 3, 2,
                     COL_ACCENT);
}
static void aml_bridge_tables(void);
static void battery_poll(int force);
static int g_battery_percent;
static int g_battery_state;
static void fmt_num(char *out, int cap, int value);
static void fmt_hex(char *out, int cap, int value, int digits);
static void append_bounded(char *dst, int cap, const char *src);
static void draw_dock(void)
{
    /* Solid Windows-11-style taskbar: full width, opaque, no blur,
     * no shadow. Repainting it is a flat fill, so the clock tick and
     * hover states stay snappy. */
    rect(0, TASKBAR_Y, 1280, TASKBAR_H, 0x111927);
    rect(0, TASKBAR_Y, 1280, 1, 0x27344a);
    /* left widgets */
    draw_text(16, TASKBAR_Y + 7, 1, 0, COL_GOLD, "MASSANGO");
    efi_time now;
    char date[24];
    date[0] = 0;
    if (get_time(&now) == 0) {
        char tmp[8];
        tmp[0] = (char)('0' + (now.month / 10) % 10);
        tmp[1] = (char)('0' + now.month % 10);
        tmp[2] = '/';
        tmp[3] = (char)('0' + (now.day / 10) % 10);
        tmp[4] = (char)('0' + now.day % 10);
        tmp[5] = 0;
        copy_bounded(date, sizeof(date), tmp);
    }
    draw_text(16, TASKBAR_Y + 26, 1, 0, COL_DIM, date[0] ? date : "personal");
    /* centered group */
    int x = TASKBAR_CENTER_X;
    draw_taskbar_icon(x, 0, g_dock_active == 0);
    x += 48;
    /* search pill */
    rounded_rect(x, TASKBAR_Y + 8, 120, 33, 16, 0x1e2a3c);
    ring_aa(x + 20, TASKBAR_Y + 23, 6, 2, COL_DIM, 255);
    rounded_rect(x + 24, TASKBAR_Y + 28, 7, 3, 2, COL_DIM);
    draw_text(x + 38, TASKBAR_Y + 16, 1, 0, COL_DIM, "Search");
    x += 128;
    for (int i = 0; i < 5; i++) {
        draw_taskbar_icon(x, i + 1, g_dock_active == i + 1);
        int running = 0;
        if (i == 1 && g_shell_ws >= 0) running = 1;
        if (i == 2 && g_app_ws[APP_EXPLORER] >= 0) running = 1;
        if (i == 3 && g_app_ws[APP_BROWSER] >= 0) running = 1;
        if (i == 4 && g_app_ws[APP_SETTINGS] >= 0) running = 1;
        if (running && g_dock_active != i + 1)
            rounded_rect(x + 16, TASKBAR_Y + TASKBAR_H - 4, 8, 3, 2,
                         0x5b6b80);
        x += 48;
    }
    /* system tray */
    int tx = 1280 - 248;
    draw_text(tx, TASKBAR_Y + 16, 1, 0, COL_DIM, "^");
    /* network: signal bars, accent only when we actually have an IP */
    for (int i = 0; i < 4; i++) {
        int bh = 4 + i * 4;
        rounded_rect(tx + 24 + i * 7, TASKBAR_Y + 34 - bh, 5, bh, 2,
                     g_have_ip ? COL_ACCENT : 0x334155);
    }
    /* volume: small speaker + arcs, same visual size as the
     * network bars and battery beside it */
    {
        int vx = tx + 54, vy = TASKBAR_Y + 24;
        u32 vc = g_muted ? 0xe5484d : COL_TEXT;
        rounded_rect(vx, vy - 3, 4, 7, 2, vc);
        for (int i = 0; i < 5; i++) {
            int hh = 3 + i;
            rect(vx + 4 + i, vy - hh, 2, hh * 2 + 1, vc);
        }
        if (!g_muted && g_hda_volume > 0) {
            for (int arc = 0; arc < 2; arc++) {
                if (arc == 1 && g_hda_volume <= 50)
                    break;
                int r = 6 + arc * 4;
                for (int a = -50; a <= 50; a += 12) {
                    int rad = a * 1000 / 57;
                    int cx2 = 1000 - rad * rad / 2000;
                    int sx2 = rad - rad * rad * rad / 6000000;
                    int px = vx + 10 + r * cx2 / 1000;
                    int py = vy + r * sx2 / 1000;
                    circle_aa(px, py, 1, COL_DIM, 255);
                }
            }
        }
        if (g_muted) {
            for (int i = 0; i < 13; i++)
                circle_aa(vx + 1 + i, vy + 7 - i, 1, 0xe5484d, 255);
        }
    }
    /* battery: real level from ACPI _BST via the AML interpreter */
    battery_detect();
    aml_bridge_tables();
    if (g_battery_present == 1)
        battery_poll(0);
    if (g_battery_percent >= 0) {
        char pct[8];
        pct[0] = 0;
        fmt_num(pct, sizeof(pct), g_battery_percent);
        append_bounded(pct, sizeof(pct), "%");
        draw_text(tx + 122 - text_width(1, 0, pct), TASKBAR_Y + 16,
                  1, 0, COL_DIM, pct);
    }
    rounded_frame_alpha(tx + 126, TASKBAR_Y + 18, 25, 13, 4,
                        g_battery_present == 1 ? COL_TEXT : COL_DIM, 255);
    rounded_rect(tx + 152, TASKBAR_Y + 21, 3, 7, 2, COL_DIM);
    if (g_battery_present == 1 && g_battery_percent >= 0) {
        int fill_w = 19 * g_battery_percent / 100;
        u32 fill_col = g_battery_percent <= 15 ? 0xe5484d
                       : (g_battery_state & 2) ? 0x46c26a : COL_ACCENT;
        if (fill_w > 0)
            rounded_rect(tx + 129, TASKBAR_Y + 21, fill_w, 7, 2, fill_col);
        if (g_battery_state & 2)        /* charging bolt */
            draw_text(tx + 135, TASKBAR_Y + 15, 1, 0, 0xffe08a, "z");
    } else if (g_battery_present == 1) {
        draw_text(tx + 134, TASKBAR_Y + 16, 1, 0, COL_TEXT, "?");
    } else if (g_battery_present == 0) {
        rect(tx + 130, TASKBAR_Y + 27, 17, 2, COL_FAINT);
        rect(tx + 136, TASKBAR_Y + 21, 4, 8, COL_FAINT);
    }
    /* clock */
    char clock[16];
    clock[0] = 0;
    if (get_time(&now) == 0) {
        int hour = now.hour;
        if (g_clock12) {
            hour %= 12;
            if (hour == 0)
                hour = 12;
        }
        clock[0] = (char)('0' + (hour / 10) % 10);
        clock[1] = (char)('0' + hour % 10);
        clock[2] = ':';
        clock[3] = (char)('0' + (now.minute / 10) % 10);
        clock[4] = (char)('0' + now.minute % 10);
        clock[5] = 0;
    }
    draw_text(1280 - 72, TASKBAR_Y + 6, 1, 0, COL_TEXT,
              clock[0] ? clock : "--:--");
    draw_text(1280 - 72, TASKBAR_Y + 26, 1, 0, COL_DIM, date);
}

static void draw_splash(void)
{
    /* Calm black boot screen: wordmark, branding, thin loading bar.
     * No wallpaper gradient here. */
    mouse_hide();
    fill_rect_px(0, 0, (int)g_fb_w, (int)g_fb_h, 0x000000);
    draw_text(640 - text_width(5, 14, "MASSANGO") / 2, 270, 5, 14,
              0xf2f2f2, "MASSANGO");
    rect(640 - 32, 368, 64, 2, 0x3a3a3a);
    draw_text(640 - text_width(1, 2, "Powered by MASSANGO") / 2, 396, 1, 2,
              0x9a9a9a, "Powered by MASSANGO");
    rounded_rect_alpha(640 - 110, 470, 220, 6, 3, 0xffffff, 36);
    present();
    for (int i = 0; i < 20; i++) {
        rounded_rect(640 - 108 + i * 11, 471, 10, 4, 2, 0xd8d8d8);
        present();
        stall_ms(12);
    }
}
/* Boot stage marker under the splash bar: if boot ever stalls, the
 * last stage shown names the subsystem that hung. */
static int g_graphics;
static void boot_stage(const char *stage)
{
    if (!g_graphics)
        return;
    rect(440, 492, 400, 24, 0x000000);
    draw_text(640 - text_width(1, 1, stage) / 2, 496, 1, 1,
              0x777777, stage);
    present();
}

/* --- shell -------------------------------------------------------------- */
#define MAX_LINES 64
#define VISIBLE_LINES 21
#define LINE_LEN 110
#define MAX_HISTORY 32
static char g_lines[MAX_LINES][LINE_LEN];
static int g_line_count;
static int g_scroll_up;
static int g_prompt_y = 112;
static char g_input[80];
static int g_input_len;
static char g_history[MAX_HISTORY][80];
static int g_history_count;
static int g_history_pos = -1;

static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static int seq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
static int starts(const char *s, const char *prefix)
{
    while (*prefix) {
        if (*s++ != *prefix++) return 0;
    }
    return 1;
}
static void copy_bounded(char *dst, int cap, const char *src)
{
    int i = 0;
    while (src[i] && i < cap - 1) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}
static void append_bounded(char *dst, int cap, const char *src)
{
    int n = slen(dst);
    while (*src && n < cap - 1) dst[n++] = *src++;
    dst[n] = 0;
}
static void scopy(char *dst, const char *src) { copy_bounded(dst, LINE_LEN, src); }
static void sappend(char *dst, const char *src) { append_bounded(dst, LINE_LEN, src); }

/* Draw text truncated to max_w design pixels, with a trailing '>' when
 * it had to be cut. Prevents small windows spilling text outside. */
static void draw_text_clipped_s(int x, int y, int max_w, int scale,
                                u32 rgb, const char *s)
{
    if (max_w < 9)
        return;
    if (text_width(scale, 0, s) <= max_w) {
        draw_text(x, y, scale, 0, rgb, s);
        return;
    }
    char buf[256];
    int w = 0, oi = 0;
    const char *p = s;
    while (*p) {
        int cp;
        int n = utf8_decode(p, &cp);
        int adv = glyph_advance(cp, scale, 0);
        if (w + adv > max_w - 9 * scale ||
            oi + n >= (int)sizeof(buf) - 2)
            break;
        for (int i = 0; i < n; i++)
            buf[oi++] = p[i];
        w += adv;
        p += n;
    }
    buf[oi++] = '>';
    buf[oi] = 0;
    draw_text(x, y, scale, 0, rgb, buf);
}
static void draw_text_clipped(int x, int y, int max_w, u32 rgb,
                              const char *s)
{
    draw_text_clipped_s(x, y, max_w, 1, rgb, s);
}
#include "aml.h"
static void aml_bridge_tables(void)
{
    if (g_aml_table_count == 0 && g_aml_table_count_fwd > 0) {
        for (int i = 0; i < g_aml_table_count_fwd; i++) {
            g_aml_tables[i] = g_aml_tables_fwd[i];
            g_aml_table_lens[i] = g_aml_table_lens_fwd[i];
        }
        g_aml_table_count = g_aml_table_count_fwd;
    }
}
static const char *battery_status_text(char *buf, int cap)
{
    battery_detect();
    aml_bridge_tables();
    if (g_battery_present == 1) {
        battery_poll(0);
        if (g_battery_percent >= 0) {
            copy_bounded(buf, cap, "Battery: ");
            fmt_num(buf, cap, g_battery_percent);
            append_bounded(buf, cap, "%");
            if (g_battery_state & 2)
                append_bounded(buf, cap, " charging");
            else if (g_battery_state & 1)
                append_bounded(buf, cap, " discharging");
            else if (g_ac_online == 1)
                append_bounded(buf, cap, " AC");
            return buf;
        }
        copy_bounded(buf, cap, "Battery: present (level unknown)");
    } else if (g_battery_present == 0) {
        copy_bounded(buf, cap, "AC power (no battery)");
    } else {
        copy_bounded(buf, cap, "Battery: unknown");
    }
    return buf;
}

/* --- in-memory filesystem ----------------------------------------------- */
#define MAX_NODES 192
#define NODE_NAME_LEN 32
#define NODE_CONTENT_LEN 8192
typedef struct {
    char name[NODE_NAME_LEN];
    int parent;
    int is_dir;
    int used;
    char content[NODE_CONTENT_LEN];
} fs_node;
static fs_node g_nodes[MAX_NODES];
static int g_node_count;
static int g_cwd;
static int g_home_node;
static int g_fs_ready;

static int fs_add(int parent, const char *name, int is_dir, const char *content)
{
    if (g_node_count >= MAX_NODES)
        return -1;
    int idx = g_node_count++;
    copy_bounded(g_nodes[idx].name, NODE_NAME_LEN, name);
    g_nodes[idx].parent = parent;
    g_nodes[idx].is_dir = is_dir;
    g_nodes[idx].used = 1;
    g_nodes[idx].content[0] = 0;
    if (content)
        copy_bounded(g_nodes[idx].content, NODE_CONTENT_LEN, content);
    return idx;
}

static void fs_load_persistent(void);
static void fs_init(void)
{
    if (g_fs_ready)
        return;
    g_fs_ready = 1;
    int root = fs_add(-1, "/", 1, NULL);
    int home = fs_add(root, "home", 1, NULL);
    g_home_node = fs_add(home, "mass", 1, NULL);
    g_cwd = g_home_node;
    int atx = fs_add(g_home_node, "at-x", 1, NULL);
    fs_add(atx, "atx.py", 0, "# AT-X Splitter\n");
    fs_add(atx, "recordings", 1, NULL);
    int sotomi = fs_add(g_home_node, "sotomi", 1, NULL);
    fs_add(sotomi, "Cargo.toml", 0, "[package]\nname = \"sotomi\"\n");
    fs_add(sotomi, "README.md", 0, "# SotoMi\n");
    fs_add(g_home_node, "Videos", 1, NULL);
    int nas = fs_add(g_home_node, "NAS", 1, NULL);
    fs_add(nas, "anime", 1, NULL);
    fs_add(nas, "backup", 1, NULL);
    fs_add(g_home_node, "README.txt", 0,
           "MASSANGO OS\nPowered by MASSANGO\nType 'help'.\n");
    fs_add(g_home_node, "notes.txt", 0, "hello from MASSANGO OS\n");
    fs_add(root, "etc", 1, NULL);
    fs_add(root, "usr", 1, NULL);
    fs_add(root, "var", 1, NULL);
    /* Replace the defaults with the saved filesystem when the boot
     * volume has one; otherwise keep defaults and try to save them. */
    fs_load_persistent();
}

static void print_line(const char *s);
/* --- persistent storage on the boot volume (ESP) -------------------------
 * The whole filesystem + settings are serialized to \MASSANGO\FS.DAT on
 * the volume we booted from, via UEFI Simple File System. Nothing else
 * on the volume is touched. If anything fails we silently stay RAM-only
 * (g_storage_persistent = 0) instead of risking the boot. */
static int g_storage_persistent;
static int g_usb_takeover;   /* xHCI reset kills firmware FS access */
static int g_storage_loaded;
static u32 g_saved_hash;
#define FS_SERIAL_CAP (32 + MAX_NODES * (8 + NODE_NAME_LEN + NODE_CONTENT_LEN))
static u8 g_fs_serial[FS_SERIAL_CAP];

static const efi_guid loaded_image_guid = {
    0x5b1b31a1, 0x9562, 0x11d2,
    {0x8e, 0x3f, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};
static const efi_guid simple_fs_guid = {
    0x964e5b22, 0x6459, 0x11d3,
    {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};
static const efi_guid file_info_guid = {
    0x09576e92, 0x6d3f, 0x11d2,
    {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};
typedef efi_status (EFIAPI *sfs_open_volume)(void *sfs, void **root);
typedef efi_status (EFIAPI *file_open_fn)(void *file, void **new_file,
                                          const efi_char16 *name,
                                          u64 open_mode, u64 attributes);
typedef efi_status (EFIAPI *file_close_fn)(void *file);
typedef efi_status (EFIAPI *file_read_fn)(void *file, u64 *size, void *buf);
typedef efi_status (EFIAPI *file_write_fn)(void *file, u64 *size, void *buf);
typedef efi_status (EFIAPI *file_set_info_fn)(void *file, const efi_guid *type,
                                              u64 size, void *buf);
typedef efi_status (EFIAPI *file_flush_fn)(void *file);
#define EFI_FILE_MODE_READ   1
#define EFI_FILE_MODE_WRITE  2
#define EFI_FILE_MODE_CREATE 0x8000000000000000ULL
#define EFI_FILE_DIRECTORY   0x10

/* --- volume selection ---------------------------------------------------
 * The boot volume is NOT reliably reachable through LoadedImage alone:
 * after `update` chainloads the new image from memory its DeviceHandle
 * is NULL, and some firmware denies opening an existing directory with
 * WRITE mode. So scan every SimpleFileSystem volume, score them
 * (FS.DAT > "MASSANGO" label > boot device > \EFI\BOOT\BOOTX64.EFI),
 * and open directories read-first, creating only when missing.
 * `storage` prints the scan so a photo of it settles hardware reports. */
#define STOR_MAX_VOLS 16
#define STOR_FLAG_BOOT    1
#define STOR_FLAG_FSDAT   2
#define STOR_FLAG_BOOTX   4
#define STOR_FLAG_LABEL   8
#define STOR_FLAG_MASDIR  16
#define STOR_FLAG_FSDAT_ROOT 32
#define STOR_FLAG_FSDAT_BOOT 64
/* FS.DAT save locations, tried in this order on each volume. The
 * fallbacks need no directory creation (root) or use the directory
 * that already holds BOOTX64.EFI, for firmware where creating
 * \MASSANGO fails even though overwriting BOOTX64.EFI works. */
#define STOR_PATHS 3
static efi_handle g_stor_handles[STOR_MAX_VOLS];
static int g_stor_scores[STOR_MAX_VOLS];
static int g_stor_flags[STOR_MAX_VOLS];
static int g_stor_count;
static int g_stor_chosen = -1;
static int g_stor_scanned;
static u64 g_stor_bad_mask;         /* vol*3+path write-failed bits */
static int g_stor_path = -1;        /* FS.DAT path in use, -1 = none */
static efi_status g_stor_path_err[STOR_PATHS];  /* last attempt/path */
static int g_stor_path_vol[STOR_PATHS] = {-1, -1, -1};
static efi_status g_stor_err_root, g_stor_err_dir, g_stor_err_file,
                  g_stor_err_write;
/* Enumeration diagnostics for the "0 SFS volumes" hardware report:
 * recorded on every scan, printed by `storage`, so one photo shows
 * whether LocateHandleBuffer, the boot device, or the firmware's
 * driver connection is the failing step. */
static efi_status g_stor_diag_locate_err;
static int g_stor_diag_sfs_first;   /* SFS count before connect retry */
static int g_stor_diag_all, g_stor_diag_block, g_stor_diag_disk;
static int g_stor_diag_boot;        /* LoadedImage DeviceHandle present */
static efi_status g_stor_diag_boot_sfs_err;
static efi_status g_stor_diag_boot_open_err;
static int g_stor_diag_connect_tried, g_stor_diag_connect_ok;
static const efi_guid block_io_guid = {
    0x964e5b21, 0x6459, 0x11d3,
    {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};
static const efi_guid disk_io_guid = {
    0xce345171, 0xba0b, 0x11d2,
    {0x8e, 0x4f, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};

typedef efi_status (EFIAPI *file_delete_fn)(void *file);
typedef efi_status (EFIAPI *file_get_info_fn)(void *file,
                                              const efi_guid *type,
                                              u64 *size, void *buf);
static const efi_guid fs_info_guid = {
    0x09576e93, 0x6d3f, 0x11d2,
    {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};

static void file_close(void *file)
{
    if (file)
        (*(file_close_fn *)((char *)file + 16))(file);
}

static efi_status stor_open(void *parent, const efi_char16 *name,
                            u64 mode, u64 attr, void **out)
{
    *out = NULL;
    file_open_fn open = *(file_open_fn *)((char *)parent + 8);
    return open(parent, out, name, mode, attr);
}

/* Open a directory: read-only first (some firmware returns
 * ACCESS_DENIED for WRITE on an existing directory), create only
 * when it is missing. */
static efi_status stor_open_dir(void *parent, const efi_char16 *name,
                                int create, void **out)
{
    efi_status st = stor_open(parent, name, EFI_FILE_MODE_READ, 0, out);
    if (st == 0 && *out)
        return 0;
    if (!create)
        return st ? st : (efi_status)-1;
    st = stor_open(parent, name,
                   EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE |
                       EFI_FILE_MODE_CREATE,
                   EFI_FILE_DIRECTORY, out);
    if (st == 0 && *out)
        return 0;
    /* Some firmware wants CREATE without WRITE for directories. */
    efi_status st2 = stor_open(parent, name,
                               EFI_FILE_MODE_READ | EFI_FILE_MODE_CREATE,
                               EFI_FILE_DIRECTORY, out);
    return (st2 == 0 && *out) ? 0 : st;
}

static efi_handle stor_boot_device(void)
{
    if (!g_st || !g_image_handle)
        return NULL;
    efi_handle_protocol handle_protocol =
        BS_FN(g_st, 152, efi_handle_protocol);
    void *loaded = NULL;
    if (handle_protocol(g_image_handle, &loaded_image_guid, &loaded) != 0 ||
        !loaded)
        return NULL;
    return *(efi_handle *)((char *)loaded + 24);
}

static void *stor_root_of_handle(efi_handle handle, efi_status *err)
{
    efi_handle_protocol handle_protocol =
        BS_FN(g_st, 152, efi_handle_protocol);
    void *sfs = NULL;
    efi_status st = handle_protocol(handle, &simple_fs_guid, &sfs);
    if (st != 0 || !sfs) {
        /* Some firmware only answers OpenProtocol for SFS. */
        efi_open_protocol open_protocol =
            BS_FN(g_st, 280, efi_open_protocol);
        sfs = NULL;
        efi_status st2 = open_protocol(handle, &simple_fs_guid, &sfs,
                                       g_image_handle, NULL,
                                       1 /* BY_HANDLE_PROTOCOL */);
        if (st2 != 0 || !sfs) {
            if (err) *err = st ? st : (efi_status)-1;
            return NULL;
        }
        st = 0;
    }
    void *root = NULL;
    sfs_open_volume open_volume = *(sfs_open_volume *)((char *)sfs + 8);
    st = open_volume(sfs, &root);
    if (err) *err = st;
    return st == 0 ? root : NULL;
}

/* 1 when root/<a>[/<b>[/<c>]] opens read-only. */
static int stor_path_exists(void *root, const efi_char16 *a,
                            const efi_char16 *b, const efi_char16 *c)
{
    void *d1 = NULL, *d2 = NULL, *f = NULL;
    int ok = 0;
    if (stor_open_dir(root, a, 0, &d1) != 0)
        goto done;
    if (!b) { ok = 1; goto done; }
    if (c) {
        if (stor_open_dir(d1, b, 0, &d2) != 0)
            goto done;
        ok = stor_open(d2, c, EFI_FILE_MODE_READ, 0, &f) == 0 && f;
    } else {
        ok = stor_open(d1, b, EFI_FILE_MODE_READ, 0, &f) == 0 && f;
    }
done:
    file_close(f);
    file_close(d2);
    file_close(d1);
    return ok;
}

static int stor_label_is_massango(void *root)
{
    /* EFI_FILE_SYSTEM_INFO: Size, ReadOnly, VolumeSize, FreeSpace,
     * BlockSize, then VolumeLabel[] at offset 48. */
    u8 info[256];
    u64 size = sizeof(info);
    file_get_info_fn get_info = *(file_get_info_fn *)((char *)root + 64);
    if (get_info(root, &fs_info_guid, &size, info) != 0 || size < 64)
        return 0;
    const efi_char16 *label = (const efi_char16 *)(info + 48);
    const char *want = "MASSANGO";
    for (int i = 0; want[i]; i++)
        if (label[i] != (efi_char16)want[i])
            return 0;
    return label[8] == 0 || label[8] == ' ';
}

/* Count handles for a protocol (NULL = AllHandles); -1 on error. */
static int stor_count_handles(const efi_guid *guid)
{
    efi_locate_handle_buffer locate_handles =
        BS_FN(g_st, 312, efi_locate_handle_buffer);
    efi_free_pool free_pool = BS_FN(g_st, 72, efi_free_pool);
    u64 count = 0;
    efi_handle *handles = NULL;
    int type = guid ? 2 /* ByProtocol */ : 0 /* AllHandles */;
    if (locate_handles(type, guid, NULL, &count, &handles) != 0)
        return -1;
    if (handles)
        free_pool(handles);
    return (int)count;
}

/* Locate SFS handles. Primary: LocateHandleBuffer. Fallback:
 * LocateHandle (BS+176) into a static buffer, in case the buffer
 * variant misbehaves on this firmware. Caller frees *out only
 * when *from_pool is set. Returns count (0 = none). */
static int stor_locate_sfs(efi_handle **out, int *from_pool,
                           efi_status *err)
{
    static efi_handle static_buf[64];
    efi_locate_handle_buffer locate_handles =
        BS_FN(g_st, 312, efi_locate_handle_buffer);
    u64 count = 0;
    efi_handle *handles = NULL;
    efi_status st = locate_handles(2 /* ByProtocol */, &simple_fs_guid,
                                   NULL, &count, &handles);
    *err = st;
    if (st == 0 && handles && count > 0) {
        *out = handles;
        *from_pool = 1;
        return (int)count;
    }
    if (handles)
        BS_FN(g_st, 72, efi_free_pool)(handles);
    efi_locate_handle locate = BS_FN(g_st, 176, efi_locate_handle);
    u64 size = sizeof(static_buf);
    st = locate(2 /* ByProtocol */, &simple_fs_guid, NULL, &size,
                static_buf);
    if (st == 0 && size >= sizeof(efi_handle)) {
        *out = static_buf;
        *from_pool = 0;
        *err = 0;
        return (int)(size / sizeof(efi_handle));
    }
    *out = NULL;
    *from_pool = 0;
    return 0;
}

static void stor_scan(void)
{
    efi_handle prev = g_stor_chosen >= 0 ? g_stor_handles[g_stor_chosen]
                                         : NULL;
    g_stor_count = 0;
    g_stor_chosen = -1;
    g_stor_bad_mask = 0;
    g_stor_scanned = 1;
    g_stor_diag_locate_err = 0;
    g_stor_diag_sfs_first = -1;
    g_stor_diag_all = g_stor_diag_block = g_stor_diag_disk = -1;
    g_stor_diag_boot = 0;
    g_stor_diag_boot_sfs_err = 0;
    g_stor_diag_boot_open_err = 0;
    g_stor_diag_connect_tried = 0;
    g_stor_diag_connect_ok = 0;
    if (!g_st)
        return;
    efi_free_pool free_pool = BS_FN(g_st, 72, efi_free_pool);
    efi_handle boot = stor_boot_device();
    g_stor_diag_boot = boot != NULL;
    if (boot) {
        void *iface = NULL;
        g_stor_diag_boot_sfs_err =
            BS_FN(g_st, 152, efi_handle_protocol)(boot, &simple_fs_guid,
                                                  &iface);
        iface = NULL;
        g_stor_diag_boot_open_err =
            BS_FN(g_st, 280, efi_open_protocol)(boot, &simple_fs_guid,
                                                &iface, g_image_handle,
                                                NULL, 1);
        if (g_stor_diag_boot_open_err == 0 && iface)
            BS_FN(g_st, 288, efi_close_protocol)(boot, &simple_fs_guid,
                                                 g_image_handle, NULL);
    }
    efi_handle *handles = NULL;
    int from_pool = 0;
    int found = stor_locate_sfs(&handles, &from_pool,
                                &g_stor_diag_locate_err);
    g_stor_diag_sfs_first = found;
    if (found == 0) {
        /* Firmware loaded BOOTX64.EFI from the stick yet exposes no
         * SFS: the FAT driver may simply not be connected to the
         * partitions. Record handle counts, ConnectController the
         * BlockIO handles (recursive) plus the boot device, rescan.
         * (mouse_setup connect-alls later, but fs_init runs first
         * and `storage` still showed 0, so do it here, targeted.) */
        g_stor_diag_all = stor_count_handles(NULL);
        g_stor_diag_block = stor_count_handles(&block_io_guid);
        g_stor_diag_disk = stor_count_handles(&disk_io_guid);
        efi_connect_controller connect =
            BS_FN(g_st, 264, efi_connect_controller);
        efi_locate_handle_buffer locate_handles =
            BS_FN(g_st, 312, efi_locate_handle_buffer);
        u64 bcount = 0;
        efi_handle *bhandles = NULL;
        if (locate_handles(2, &block_io_guid, NULL, &bcount,
                           &bhandles) == 0 && bhandles) {
            for (u64 i = 0; i < bcount; i++) {
                g_stor_diag_connect_tried++;
                if (connect(bhandles[i], NULL, NULL, 1) == 0)
                    g_stor_diag_connect_ok++;
            }
            free_pool(bhandles);
        }
        if (boot) {
            g_stor_diag_connect_tried++;
            if (connect(boot, NULL, NULL, 1) == 0)
                g_stor_diag_connect_ok++;
        }
        found = stor_locate_sfs(&handles, &from_pool,
                                &g_stor_diag_locate_err);
    }
    if (found == 0) {
        /* Enumeration found nothing, but the boot device itself may
         * still answer SFS directly - use it alone. */
        if (boot && (g_stor_diag_boot_sfs_err == 0 ||
                     g_stor_diag_boot_open_err == 0)) {
            g_stor_handles[0] = boot;
            g_stor_scores[0] = 40;
            g_stor_flags[0] = STOR_FLAG_BOOT;
            g_stor_count = 1;
        }
        return;
    }
    u64 count = (u64)found;
    for (u64 i = 0; i < count && g_stor_count < STOR_MAX_VOLS; i++) {
        int idx = g_stor_count;
        g_stor_handles[idx] = handles[i];
        g_stor_scores[idx] = 0;
        g_stor_flags[idx] = 0;
        void *root = stor_root_of_handle(handles[i], NULL);
        if (root) {
            if (handles[i] == boot) {
                g_stor_flags[idx] |= STOR_FLAG_BOOT;
                g_stor_scores[idx] += 40;
            }
            if (stor_label_is_massango(root)) {
                g_stor_flags[idx] |= STOR_FLAG_LABEL;
                g_stor_scores[idx] += 80;
            }
            if (stor_path_exists(root, (const efi_char16 *)L"MASSANGO",
                                 (const efi_char16 *)L"FS.DAT", NULL))
                g_stor_flags[idx] |= STOR_FLAG_FSDAT | STOR_FLAG_MASDIR;
            else if (stor_path_exists(root,
                                      (const efi_char16 *)L"MASSANGO",
                                      NULL, NULL))
                g_stor_flags[idx] |= STOR_FLAG_MASDIR;
            void *rf = NULL;
            if (stor_open(root, (const efi_char16 *)L"FS.DAT",
                          EFI_FILE_MODE_READ, 0, &rf) == 0 && rf)
                g_stor_flags[idx] |= STOR_FLAG_FSDAT_ROOT;
            file_close(rf);
            if (stor_path_exists(root, (const efi_char16 *)L"EFI",
                                 (const efi_char16 *)L"BOOT",
                                 (const efi_char16 *)L"FS.DAT"))
                g_stor_flags[idx] |= STOR_FLAG_FSDAT_BOOT;
            if (g_stor_flags[idx] & (STOR_FLAG_FSDAT |
                                     STOR_FLAG_FSDAT_ROOT |
                                     STOR_FLAG_FSDAT_BOOT))
                g_stor_scores[idx] += 100;
            else if (g_stor_flags[idx] & STOR_FLAG_MASDIR)
                g_stor_scores[idx] += 60;
            if (stor_path_exists(root, (const efi_char16 *)L"EFI",
                                 (const efi_char16 *)L"BOOT",
                                 (const efi_char16 *)L"BOOTX64.EFI")) {
                g_stor_flags[idx] |= STOR_FLAG_BOOTX;
                g_stor_scores[idx] += 30;
            }
            file_close(root);
        }
        g_stor_count++;
    }
    if (from_pool)
        free_pool(handles);
    /* Sort descending by score (stable for equal scores). */
    for (int i = 0; i < g_stor_count; i++)
        for (int j = i + 1; j < g_stor_count; j++)
            if (g_stor_scores[j] > g_stor_scores[i]) {
                efi_handle th = g_stor_handles[i];
                g_stor_handles[i] = g_stor_handles[j];
                g_stor_handles[j] = th;
                int ts = g_stor_scores[i];
                g_stor_scores[i] = g_stor_scores[j];
                g_stor_scores[j] = ts;
                int tf = g_stor_flags[i];
                g_stor_flags[i] = g_stor_flags[j];
                g_stor_flags[j] = tf;
            }
    if (prev)
        for (int i = 0; i < g_stor_count; i++)
            if (g_stor_handles[i] == prev)
                g_stor_chosen = i;
}

/* Root of the chosen (or best-scored) volume; caller closes it.
 * Used for \EFI\BOOT access so updates land on the same stick. */
static void *fs_open_boot_volume(void)
{
    if (!g_st)
        return NULL;
    if (!g_stor_scanned)
        stor_scan();
    int start = g_stor_chosen >= 0 ? g_stor_chosen : 0;
    for (int n = 0; n < g_stor_count; n++) {
        int i = (start + n) % g_stor_count;
        if (g_stor_count > 1 && g_stor_scores[i] == 0 &&
            g_stor_chosen < 0)
            continue;           /* never guess an unrelated volume */
        void *root = stor_root_of_handle(g_stor_handles[i],
                                         &g_stor_err_root);
        if (root) {
            g_stor_chosen = i;
            return root;
        }
    }
    return NULL;
}

static const char *stor_path_name(int path)
{
    return path == 0 ? "\\MASSANGO\\FS.DAT" :
           path == 1 ? "\\FS.DAT" : "\\EFI\\BOOT\\FS.DAT";
}

/* Open FS.DAT at one fallback location on an open volume root.
 * Returns the file or NULL; *err gets the failing EFI status. */
static void *stor_open_data_on(void *root, int path, int create,
                               efi_status *err)
{
    u64 mode = create ? (EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE |
                         EFI_FILE_MODE_CREATE)
                      : EFI_FILE_MODE_READ;
    void *dir = NULL, *dir2 = NULL, *file = NULL;
    efi_status st;
    if (path == 1) {                    /* volume root: no dir step */
        st = stor_open(root, (const efi_char16 *)L"FS.DAT", mode, 0,
                       &file);
        *err = st;
        g_stor_err_file = st;
        return (st == 0 && file) ? file : NULL;
    }
    if (path == 0) {
        st = stor_open_dir(root, (const efi_char16 *)L"MASSANGO",
                           create, &dir);
    } else {
        st = stor_open_dir(root, (const efi_char16 *)L"EFI", create,
                           &dir);
        if (st == 0 && dir) {
            st = stor_open_dir(dir, (const efi_char16 *)L"BOOT",
                               create, &dir2);
            file_close(dir);
            dir = dir2;
        }
    }
    g_stor_err_dir = st;
    if (st != 0 || !dir) {
        *err = st ? st : (efi_status)-1;
        return NULL;
    }
    st = stor_open(dir, (const efi_char16 *)L"FS.DAT", mode, 0, &file);
    file_close(dir);
    g_stor_err_file = st;
    *err = st;
    return (st == 0 && file) ? file : NULL;
}

/* Open FS.DAT for writing on the best volume that accepts it,
 * trying \MASSANGO\FS.DAT, then \FS.DAT, then \EFI\BOOT\FS.DAT
 * on each volume. Scored volumes first; an unscored volume is only
 * a last resort so settings still persist somewhere. */
static void *fs_open_data_file(int create)
{
    if (!g_st)
        return NULL;
    if (!g_stor_scanned)
        stor_scan();
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < g_stor_count; i++) {
            if (pass == 0 && g_stor_scores[i] == 0)
                continue;
            if (pass == 1 && g_stor_scores[i] != 0)
                continue;
            for (int path = 0; path < STOR_PATHS; path++) {
                if (create &&
                    (g_stor_bad_mask & (1ULL << (i * STOR_PATHS + path))))
                    continue;
                if (!create && g_stor_count > 1) {
                    int flag = path == 0 ? STOR_FLAG_FSDAT :
                               path == 1 ? STOR_FLAG_FSDAT_ROOT :
                                           STOR_FLAG_FSDAT_BOOT;
                    if (!(g_stor_flags[i] & flag))
                        continue;
                }
                void *root = stor_root_of_handle(g_stor_handles[i],
                                                 &g_stor_err_root);
                if (!root)
                    continue;
                efi_status err = 0;
                void *file = stor_open_data_on(root, path, create,
                                               &err);
                file_close(root);
                g_stor_path_err[path] = err;
                g_stor_path_vol[path] = i;
                if (file) {
                    g_stor_chosen = i;
                    g_stor_path = path;
                    return file;
                }
            }
        }
    }
    return NULL;
}

static void do_storage(void)
{
    char line[LINE_LEN];
    if (!g_usb_takeover)
        stor_scan();
    scopy(line, "storage: ");
    sappend(line, g_storage_persistent ? "persistent" : "RAM only");
    if (g_stor_chosen >= 0) {
        sappend(line, "  volume ");
        fmt_num(line, LINE_LEN, g_stor_chosen);
        sappend(line, " of ");
        fmt_num(line, LINE_LEN, g_stor_count);
    }
    if (g_usb_takeover)
        sappend(line, "  (usb takeover: auto-save paused)");
    print_line(line);
    for (int i = 0; i < g_stor_count; i++) {
        scopy(line, "  vol");
        fmt_num(line, LINE_LEN, i);
        sappend(line, ": score=");
        fmt_num(line, LINE_LEN, g_stor_scores[i]);
        if (g_stor_flags[i] & STOR_FLAG_BOOT) sappend(line, " boot");
        if (g_stor_flags[i] & STOR_FLAG_LABEL) sappend(line, " label");
        if (g_stor_flags[i] & STOR_FLAG_FSDAT) sappend(line, " fs.dat");
        else if (g_stor_flags[i] & STOR_FLAG_MASDIR)
            sappend(line, " massango-dir");
        if (g_stor_flags[i] & STOR_FLAG_FSDAT_ROOT)
            sappend(line, " fs.dat@root");
        if (g_stor_flags[i] & STOR_FLAG_FSDAT_BOOT)
            sappend(line, " fs.dat@efi-boot");
        if (g_stor_flags[i] & STOR_FLAG_BOOTX) sappend(line, " bootx64");
        if (i == g_stor_chosen) sappend(line, " <- chosen");
        print_line(line);
    }
    if (g_stor_count == 0)
        print_line("  no SimpleFileSystem volumes found");
    if (g_stor_path >= 0) {
        scopy(line, "  save path: ");
        sappend(line, stor_path_name(g_stor_path));
        print_line(line);
    }
    for (int path = 0; path < STOR_PATHS; path++) {
        if (g_stor_path_vol[path] < 0)
            continue;
        scopy(line, "  tried ");
        sappend(line, stor_path_name(path));
        sappend(line, " vol");
        fmt_num(line, LINE_LEN, g_stor_path_vol[path]);
        sappend(line, " err=");
        fmt_hex(line, LINE_LEN, (int)g_stor_path_err[path], 8);
        print_line(line);
    }
    scopy(line, "  diag: sfs-locate err=");
    fmt_hex(line, LINE_LEN, (int)g_stor_diag_locate_err, 8);
    sappend(line, " first=");
    fmt_num(line, LINE_LEN, g_stor_diag_sfs_first);
    sappend(line, " all=");
    fmt_num(line, LINE_LEN, g_stor_diag_all);
    sappend(line, " blockio=");
    fmt_num(line, LINE_LEN, g_stor_diag_block);
    sappend(line, " diskio=");
    fmt_num(line, LINE_LEN, g_stor_diag_disk);
    print_line(line);
    scopy(line, "  diag: boot-device=");
    sappend(line, g_stor_diag_boot ? "yes" : "no");
    sappend(line, " boot-sfs err=");
    fmt_hex(line, LINE_LEN, (int)g_stor_diag_boot_sfs_err, 8);
    sappend(line, " boot-open err=");
    fmt_hex(line, LINE_LEN, (int)g_stor_diag_boot_open_err, 8);
    sappend(line, " connect=");
    fmt_num(line, LINE_LEN, g_stor_diag_connect_ok);
    sappend(line, "/");
    fmt_num(line, LINE_LEN, g_stor_diag_connect_tried);
    print_line(line);
    scopy(line, "  last errors root=");
    fmt_hex(line, LINE_LEN, (int)g_stor_err_root, 8);
    sappend(line, " dir=");
    fmt_hex(line, LINE_LEN, (int)g_stor_err_dir, 8);
    sappend(line, " file=");
    fmt_hex(line, LINE_LEN, (int)g_stor_err_file, 8);
    sappend(line, " write=");
    fmt_hex(line, LINE_LEN, (int)g_stor_err_write, 8);
    print_line(line);
}

static void put_u32(u8 *buf, int *pos, u32 v)
{
    buf[(*pos)++] = (u8)v;
    buf[(*pos)++] = (u8)(v >> 8);
    buf[(*pos)++] = (u8)(v >> 16);
    buf[(*pos)++] = (u8)(v >> 24);
}
static u32 get_u32(const u8 *buf, int *pos)
{
    u32 v = (u32)buf[*pos] | ((u32)buf[*pos + 1] << 8) |
            ((u32)buf[*pos + 2] << 16) | ((u32)buf[*pos + 3] << 24);
    *pos += 4;
    return v;
}
static u32 fs_checksum(const u8 *buf, int len)
{
    u32 hash = 2166136261u;
    for (int i = 0; i < len; i++) {
        hash ^= buf[i];
        hash *= 16777619u;
    }
    return hash;
}

/* Serialize filesystem + settings into g_fs_serial; returns length. */
static int fs_serialize(void)
{
    u8 *buf = g_fs_serial;
    int pos = 0;
    const char *magic = "MSNGFS01";
    for (int i = 0; i < 8; i++) buf[pos++] = (u8)magic[i];
    put_u32(buf, &pos, 5);                      /* version */
    put_u32(buf, &pos, (u32)g_node_count);
    put_u32(buf, &pos, (u32)g_cwd);
    put_u32(buf, &pos, (u32)g_home_node);
    buf[pos++] = (u8)g_mouse_sens;
    buf[pos++] = (u8)g_theme;
    buf[pos++] = (u8)g_workspace;
    buf[pos++] = (u8)g_hda_volume;
    buf[pos++] = (u8)g_muted;
    buf[pos++] = (u8)g_fps_target;
    buf[pos++] = (u8)g_fps_counter;
    buf[pos++] = (u8)g_clock12;
    buf[pos++] = (u8)g_animations;
    buf[pos++] = (u8)g_scroll_lines;
    buf[pos++] = (u8)g_cursor_pref;
    buf[pos++] = (u8)g_brightness;
    put_u32(buf, &pos, (u32)g_accent);
    put_u32(buf, &pos, (u32)g_saved_res_w);
    put_u32(buf, &pos, (u32)g_saved_res_h);
    buf[pos++] = (u8)g_ui_scale_pct;
    buf[pos++] = (u8)g_ip_static;               /* v4: static IPv4 */
    for (int i = 0; i < 4; i++) buf[pos++] = g_static_ip[i];
    for (int i = 0; i < 4; i++) buf[pos++] = g_static_mask[i];
    for (int i = 0; i < 4; i++) buf[pos++] = g_static_gw[i];
    for (int i = 0; i < 4; i++) buf[pos++] = g_static_dns[i];
    int url_len = slen(g_update_url);           /* v5: update URL */
    if (url_len > 255)
        url_len = 255;
    buf[pos++] = (u8)url_len;
    for (int i = 0; i < url_len; i++) buf[pos++] = (u8)g_update_url[i];
    int payload_start = pos + 8;                /* len + checksum slots */
    pos = payload_start;
    for (int i = 0; i < g_node_count; i++) {
        buf[pos++] = (u8)g_nodes[i].used;
        buf[pos++] = (u8)g_nodes[i].is_dir;
        buf[pos++] = (u8)g_nodes[i].parent;
        buf[pos++] = (u8)(g_nodes[i].parent >> 8);
        int name_len = slen(g_nodes[i].name);
        buf[pos++] = (u8)name_len;
        for (int j = 0; j < name_len; j++)
            buf[pos++] = (u8)g_nodes[i].name[j];
        int content_len = slen(g_nodes[i].content);
        buf[pos++] = (u8)content_len;
        buf[pos++] = (u8)(content_len >> 8);
        for (int j = 0; j < content_len; j++)
            buf[pos++] = (u8)g_nodes[i].content[j];
    }
    int at = payload_start - 8;
    put_u32(buf, &at, (u32)(pos - payload_start));
    put_u32(buf, &at, fs_checksum(buf + payload_start, pos - payload_start));
    return pos;
}

/* Validate and commit a serialized image. Returns 1 on success; on any
 * inconsistency the current filesystem is left untouched. */
static int fs_deserialize(const u8 *buf, int len)
{
    if (len < 36)
        return 0;
    const char *magic = "MSNGFS01";
    for (int i = 0; i < 8; i++)
        if (buf[i] != (u8)magic[i])
            return 0;
    int pos = 8;
    int version = (int)get_u32(buf, &pos);
    if (version < 1 || version > 5)
        return 0;
    int count = (int)get_u32(buf, &pos);
    int cwd = (int)get_u32(buf, &pos);
    int home = (int)get_u32(buf, &pos);
    int sens = buf[pos++];
    int theme = buf[pos++];
    int workspace = buf[pos++];
    int volume = 70, muted = 0, fps_target = 60, fps_counter = 0;
    int clock12 = 0, animations = 1, scroll_lines = 3, cursor_pref = 0;
    int brightness = 80;
    u32 accent = 0x7fd4c1;
    int res_w = 0, res_h = 0, ui_scale = 100;
    int ip_static = 0;
    u8 static_ip[4] = {0, 0, 0, 0}, static_mask[4] = {255, 255, 255, 0};
    u8 static_gw[4] = {0, 0, 0, 0}, static_dns[4] = {0, 0, 0, 0};
    char update_url[256];
    update_url[0] = 0;
    if (version >= 2) {
        if (pos + 21 > len)
            return 0;
        volume = buf[pos++];
        muted = buf[pos++];
        fps_target = buf[pos++];
        fps_counter = buf[pos++];
        clock12 = buf[pos++];
        animations = buf[pos++];
        scroll_lines = buf[pos++];
        cursor_pref = buf[pos++];
        brightness = buf[pos++];
        accent = get_u32(buf, &pos);
        res_w = (int)get_u32(buf, &pos);
        res_h = (int)get_u32(buf, &pos);
        if (version >= 3) {
            if (pos + 1 > len)
                return 0;
            ui_scale = buf[pos++];
        }
        if (version >= 4) {
            if (pos + 17 > len)
                return 0;
            ip_static = buf[pos++];
            for (int i = 0; i < 4; i++) static_ip[i] = buf[pos++];
            for (int i = 0; i < 4; i++) static_mask[i] = buf[pos++];
            for (int i = 0; i < 4; i++) static_gw[i] = buf[pos++];
            for (int i = 0; i < 4; i++) static_dns[i] = buf[pos++];
        }
        if (version >= 5) {
            if (pos + 1 > len)
                return 0;
            int url_len = buf[pos++];
            if (pos + url_len > len)
                return 0;
            for (int i = 0; i < url_len; i++)
                update_url[i] = (char)buf[pos++];
            update_url[url_len] = 0;
        }
    } else {
        pos++;                                  /* v1 reserved */
    }
    int payload_len = (int)get_u32(buf, &pos);
    u32 checksum = get_u32(buf, &pos);
    if (count < 3 || count > MAX_NODES || cwd < 0 || cwd >= count ||
        home < 0 || home >= count || payload_len < 0 ||
        pos + payload_len > len ||
        fs_checksum(buf + pos, payload_len) != checksum)
        return 0;
    static fs_node tmp[MAX_NODES];
    for (int i = 0; i < MAX_NODES; i++) {
        tmp[i].used = 0;
        tmp[i].name[0] = 0;
        tmp[i].content[0] = 0;
        tmp[i].parent = -1;
        tmp[i].is_dir = 0;
    }
    for (int i = 0; i < count; i++) {
        if (pos + 5 > len)
            return 0;
        tmp[i].used = buf[pos++] ? 1 : 0;
        tmp[i].is_dir = buf[pos++] ? 1 : 0;
        int parent = buf[pos] | (buf[pos + 1] << 8);
        pos += 2;
        if (parent >= 0x8000)
            parent -= 0x10000;
        tmp[i].parent = parent;
        int name_len = buf[pos++];
        if (name_len >= NODE_NAME_LEN || pos + name_len + 2 > len ||
            (i > 0 && (parent < 0 || parent >= count)) ||
            (i == 0 && parent != -1))
            return 0;
        for (int j = 0; j < name_len; j++)
            tmp[i].name[j] = (char)buf[pos++];
        tmp[i].name[name_len] = 0;
        int content_len = buf[pos] | (buf[pos + 1] << 8);
        pos += 2;
        if (content_len >= NODE_CONTENT_LEN || pos + content_len > len)
            return 0;
        for (int j = 0; j < content_len; j++)
            tmp[i].content[j] = (char)buf[pos++];
        tmp[i].content[content_len] = 0;
    }
    if (pos > len || !tmp[0].used || !tmp[0].is_dir ||
        !tmp[home].used || !tmp[cwd].used)
        return 0;
    for (int i = 0; i < MAX_NODES; i++)
        g_nodes[i] = tmp[i];
    g_node_count = count;
    g_cwd = cwd;
    g_home_node = home;
    if (sens >= 1 && sens <= 5)
        g_mouse_sens = sens;
    if (theme >= 0 && theme < 3)
        g_theme = theme;
    if (workspace >= 0 && workspace < 5)
        g_workspace = workspace;
    if (volume >= 0 && volume <= 100)
        g_hda_volume = volume;
    g_muted = muted ? 1 : 0;
    if (fps_target == 0 || fps_target == 30 || fps_target == 60 ||
        fps_target == 120)
        g_fps_target = fps_target;
    g_fps_counter = fps_counter ? 1 : 0;
    g_clock12 = clock12 ? 1 : 0;
    g_animations = animations ? 1 : 0;
    if (scroll_lines >= 1 && scroll_lines <= 5)
        g_scroll_lines = scroll_lines;
    if (cursor_pref >= 0 && cursor_pref <= 3)
        g_cursor_pref = cursor_pref;
    if (brightness >= 0 && brightness <= 100)
        g_brightness = brightness;
    if (accent)
        g_accent = (int)accent;
    if (res_w >= 640 && res_w <= 7680 && res_h >= 480 && res_h <= 4320) {
        g_saved_res_w = res_w;
        g_saved_res_h = res_h;
    }
    if (ui_scale >= 50 && ui_scale <= 150)
        g_ui_scale_pct = ui_scale;
    /* A corrupt static config must not strand the machine offline:
     * keep the values for display, but fall back to DHCP mode. */
    for (int i = 0; i < 4; i++) {
        g_static_ip[i] = static_ip[i];
        g_static_mask[i] = static_mask[i];
        g_static_gw[i] = static_gw[i];
        g_static_dns[i] = static_dns[i];
    }
    g_ip_static = ip_static &&
                  static_ip_valid(static_ip, static_mask, static_gw,
                                  static_dns, NULL);
    /* Accept only a plausible http(s) URL; anything else keeps the
     * compiled-in default rather than stranding updates. */
    if ((starts(update_url, "http://") ||
         starts(update_url, "https://")) && slen(update_url) > 10) {
        int ok = 1;
        for (int i = 0; update_url[i]; i++)
            if (update_url[i] <= ' ' || update_url[i] >= 127)
                ok = 0;
        if (ok && !seq(update_url, UPDATE_URL_OLD_LAN))
            copy_bounded(g_update_url, sizeof(g_update_url),
                         update_url);
    }
    return 1;
}

/* Save when the serialized state changed since the last save/load.
 * Returns 1 when storage is persistent (saved or already up to date). */
static int fs_save_if_changed(void)
{
    if (!g_fs_ready || !g_st || !g_image_handle)
        return 0;
    if (g_usb_takeover) {
        /* The boot stick sits on the xHCI we reset for the USB mouse,
         * so firmware Simple File System calls can fail or hang.
         * Stay RAM-only for this boot instead of risking a hang. */
        g_storage_persistent = 0;
        return 0;
    }
    int len = fs_serialize();
    u32 hash = fs_checksum(g_fs_serial, len);
    if (g_storage_persistent && hash == g_saved_hash)
        return 1;
    for (int attempt = 0; attempt < 8; attempt++) {
        void *file = fs_open_data_file(1);
        if (!file) {
            g_storage_persistent = 0;
            return 0;
        }
        /* Truncate, then write the whole image. */
        u8 info[128];
        for (int i = 0; i < 128; i++) info[i] = 0;
        *(u64 *)info = 80;                      /* Size (fixed part) */
        /* FileSize at +8 stays 0 = truncate. */
        file_set_info_fn set_info =
            *(file_set_info_fn *)((char *)file + 72);
        set_info(file, &file_info_guid, 80, info);
        u64 size = (u64)len;
        file_write_fn write = *(file_write_fn *)((char *)file + 40);
        efi_status st = write(file, &size, g_fs_serial);
        g_stor_err_write = st;
        (*(file_flush_fn *)((char *)file + 80))(file);
        file_close(file);
        if (st == 0 && size == (u64)len)
            break;
        /* This volume accepted the create but not the write (read-only
         * ESP etc.): blacklist it and try the next candidate. */
        if (g_stor_chosen >= 0 && g_stor_path >= 0)
            g_stor_bad_mask |=
                1ULL << (g_stor_chosen * STOR_PATHS + g_stor_path);
        if (attempt == 7) {
            g_storage_persistent = 0;
            return 0;
        }
    }
    g_saved_hash = hash;
    g_storage_persistent = 1;
    return 1;
}

/* ModificationTime from EFI_FILE_INFO as a sortable key (0 when the
 * firmware will not say). Layout: Size/FileSize/PhysicalSize (24),
 * CreateTime (16), LastAccessTime (16), ModificationTime at +56:
 * Year u16, Month/Day/Hour/Minute/Second u8 each. */
static u64 stor_file_mtime(void *file)
{
    u8 info[256];
    u64 size = sizeof(info);
    file_get_info_fn get_info = *(file_get_info_fn *)((char *)file + 64);
    if (get_info(file, &file_info_guid, &size, info) != 0 || size < 64)
        return 0;
    const u8 *t = info + 56;
    u64 year = (u64)(t[0] | (t[1] << 8));
    return (year << 40) | ((u64)t[2] << 32) | ((u64)t[3] << 24) |
           ((u64)t[4] << 16) | ((u64)t[5] << 8) | (u64)t[6];
}

static void fs_load_persistent(void)
{
    if (!g_st || !g_image_handle)
        return;
    if (!g_stor_scanned)
        stor_scan();
    /* Collect every FS.DAT copy (all fallback paths, scored volumes;
     * a lone volume always counts), newest first, and load the
     * first one that validates. */
    static void *cand_file[STOR_MAX_VOLS * STOR_PATHS];
    static int cand_vol[STOR_MAX_VOLS * STOR_PATHS];
    static int cand_path[STOR_MAX_VOLS * STOR_PATHS];
    static u64 cand_time[STOR_MAX_VOLS * STOR_PATHS];
    int ncand = 0;
    for (int i = 0; i < g_stor_count; i++) {
        if (g_stor_count > 1 && g_stor_scores[i] == 0)
            continue;           /* never load from an unrelated volume */
        for (int path = 0; path < STOR_PATHS; path++) {
            void *root = stor_root_of_handle(g_stor_handles[i],
                                             &g_stor_err_root);
            if (!root)
                continue;
            efi_status err = 0;
            void *file = stor_open_data_on(root, path, 0, &err);
            file_close(root);
            g_stor_path_err[path] = err;
            g_stor_path_vol[path] = i;
            if (!file)
                continue;
            cand_file[ncand] = file;
            cand_vol[ncand] = i;
            cand_path[ncand] = path;
            cand_time[ncand] = stor_file_mtime(file);
            ncand++;
        }
    }
    for (int i = 0; i < ncand; i++)
        for (int j = i + 1; j < ncand; j++)
            if (cand_time[j] > cand_time[i]) {
                void *tf = cand_file[i]; cand_file[i] = cand_file[j];
                cand_file[j] = tf;
                int tv = cand_vol[i]; cand_vol[i] = cand_vol[j];
                cand_vol[j] = tv;
                int tp = cand_path[i]; cand_path[i] = cand_path[j];
                cand_path[j] = tp;
                u64 tt = cand_time[i]; cand_time[i] = cand_time[j];
                cand_time[j] = tt;
            }
    int loaded = 0;
    for (int i = 0; i < ncand && !loaded; i++) {
        u64 size = FS_SERIAL_CAP;
        file_read_fn read = *(file_read_fn *)((char *)cand_file[i] + 32);
        efi_status st = read(cand_file[i], &size, g_fs_serial);
        if (st == 0 && size > 0 &&
            fs_deserialize(g_fs_serial, (int)size)) {
            g_storage_persistent = 1;
            g_storage_loaded = 1;
            g_saved_hash = fs_checksum(g_fs_serial, (int)size);
            g_stor_chosen = cand_vol[i];
            g_stor_path = cand_path[i];
            loaded = 1;
        }
    }
    for (int i = 0; i < ncand; i++)
        file_close(cand_file[i]);
    if (loaded)
        return;
    /* No saved image (or only corrupt ones): write a clean one from
     * the defaults, through the same fallback chain. */
    g_saved_hash = 0;
    fs_save_if_changed();
}

static int fs_find_child(int parent, const char *name, int name_len)
{
    for (int i = 0; i < g_node_count; i++) {
        if (!g_nodes[i].used || g_nodes[i].parent != parent)
            continue;
        if (slen(g_nodes[i].name) == name_len) {
            int same = 1;
            for (int j = 0; j < name_len; j++)
                if (g_nodes[i].name[j] != name[j])
                    same = 0;
            if (same)
                return i;
        }
    }
    return -1;
}

static int fs_resolve(const char *path)
{
    fs_init();
    if (!path || path[0] == 0)
        return g_cwd;
    int node;
    const char *p = path;
    if (p[0] == '/') {
        node = 0;
        p++;
    } else if (p[0] == '~' && (p[1] == 0 || p[1] == '/')) {
        node = g_home_node;
        p++;
        if (*p == '/') p++;
    } else {
        node = g_cwd;
    }
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != '/') p++;
        int len = (int)(p - start);
        if (len == 1 && start[0] == '.') {
            continue;
        } else if (len == 2 && start[0] == '.' && start[1] == '.') {
            if (g_nodes[node].parent >= 0)
                node = g_nodes[node].parent;
        } else {
            int child = fs_find_child(node, start, len);
            if (child < 0)
                return -1;
            node = child;
        }
    }
    return node;
}

static int fs_resolve_parent(const char *path, char *name, int name_cap)
{
    fs_init();
    int len = slen(path);
    while (len > 1 && path[len - 1] == '/')
        len--;
    int slash = -1;
    for (int i = 0; i < len; i++)
        if (path[i] == '/')
            slash = i;
    if (slash < 0) {
        if (len >= name_cap)
            return -1;
        for (int i = 0; i < len; i++) name[i] = path[i];
        name[len] = 0;
        return g_cwd;
    }
    if (len - slash - 1 >= name_cap || slash == len - 1)
        return -1;
    for (int i = slash + 1; i < len; i++)
        name[i - slash - 1] = path[i];
    name[len - slash - 1] = 0;
    char parent_path[80];
    int plen = slash == 0 ? 1 : slash;
    if (plen >= (int)sizeof(parent_path))
        return -1;
    for (int i = 0; i < plen; i++) parent_path[i] = path[i];
    parent_path[plen] = 0;
    return fs_resolve(parent_path);
}

static void fs_node_path(int node, char *out, int cap)
{
    if (node == 0) {
        copy_bounded(out, cap, "/");
        return;
    }
    char parts[12][NODE_NAME_LEN];
    int count = 0;
    int cur = node;
    while (cur > 0 && count < 12) {
        copy_bounded(parts[count++], NODE_NAME_LEN, g_nodes[cur].name);
        cur = g_nodes[cur].parent;
    }
    out[0] = 0;
    for (int i = count - 1; i >= 0; i--) {
        append_bounded(out, cap, "/");
        append_bounded(out, cap, parts[i]);
    }
}

static char g_cwd_buf[80];
static const char *cwd_path(void)
{
    fs_init();
    char full[80];
    fs_node_path(g_cwd, full, sizeof(full));
    if (seq(full, "/home/mass")) {
        copy_bounded(g_cwd_buf, sizeof(g_cwd_buf), "~");
    } else if (starts(full, "/home/mass/")) {
        copy_bounded(g_cwd_buf, sizeof(g_cwd_buf), "~");
        append_bounded(g_cwd_buf, sizeof(g_cwd_buf), full + 10);
    } else {
        copy_bounded(g_cwd_buf, sizeof(g_cwd_buf), full);
    }
    return g_cwd_buf;
}

static void con_print(const char *s)
{
    efi_char16 buf[LINE_LEN + 4];
    int i = 0;
    while (s[i] && i < LINE_LEN) { buf[i] = (efi_char16)(u8)s[i]; i++; }
    buf[i++] = '\r';
    buf[i++] = '\n';
    buf[i] = 0;
    efi_output_string out = *(efi_output_string *)((char *)g_st->con_out + 8);
    out(g_st->con_out, buf);
}

static void make_prompt(char *prompt, const char *input)
{
    scopy(prompt, "mass@massango:");
    sappend(prompt, cwd_path());
    sappend(prompt, "$ ");
    sappend(prompt, input);
}

static int g_tooltip_shown;
static int g_tooltip_region;
static void tooltip_restore(void);
static int g_tip_w;
static int shell_cols(void)
{
    int cols = (g_win_w - 48) / 9;
    if (cols < 10) cols = 10;
    if (cols > LINE_LEN - 1) cols = LINE_LEN - 1;
    return cols;
}
static int shell_rows(void)
{
    /* history rows that fit above the prompt line */
    int rows = (g_win_h - 48 - 28) / 22;
    if (rows < 1) rows = 1;
    return rows;
}
static int shell_wrapped_rows(int cols)
{
    int total = 0;
    for (int i = 0; i < g_line_count; i++) {
        int len = slen(g_lines[i]);
        total += len > 0 ? (len + cols - 1) / cols : 1;
    }
    return total;
}

/* Full shell chrome. Drawn once when entering the shell; typing must not
 * call this, otherwise the whole framebuffer visibly reloads per key. */
static void draw_desktop_icons(void)
{
    const char *labels[4] = {"Explorer", "Terminal", "Browser", "Settings"};
    static const int kinds[4] = {3, 2, 4, 5};
    for (int i = 0; i < 4; i++) {
        int x = 36, y = 70 + i * 104;
        rounded_rect_alpha(x, y, 76, 76, 18, 0x10161f, 150);
        rounded_frame_alpha(x, y, 76, 76, 18, 0xffffff, 36);
        draw_app_icon(x + 38, y + 38, 19, kinds[i]);
        draw_text(x + 38 - text_width(1, 0, labels[i]) / 2, y + 84, 1, 0,
                  COL_TEXT, labels[i]);
    }
    draw_text(640 - text_width(2, 2, "MASSANGO") / 2, 300, 2, 2,
              COL_TEXT, "MASSANGO");
    draw_text(640 - text_width(1, 0, "Win+Q shell   Win+E explorer   Win launcher   Win+L lock") / 2,
              348, 1, 0, COL_DIM, "Win+Q shell   Win+E explorer   Win launcher   Win+L lock");
}
static void draw_shell_static(void)
{
    /* A full redraw invalidates any tooltip/popup pixels and their
     * saved backgrounds; restoring them later would paint stale
     * screen over the new one. */
    g_tooltip_shown = 0;
    g_tooltip_region = -1;
    g_popup = 0;
    mouse_hide();
    if (!g_shell_open) {
        draw_background();
        draw_topbar("desktop");
        draw_desktop_icons();
        draw_dock();
        mouse_show();
        return;
    }
    apply_layout();
    draw_background();
    draw_topbar(g_tiling ? "tiling" : "shell");
    draw_desktop_icons();       /* stay visible beside the window */
    draw_window(g_win_x, g_win_y, g_win_w, g_win_h,
                "kitty - fish  (MASSANGO shell)", 1, 1);
    if (g_tiling) {
        int sx2 = g_win_x + g_win_w + 8;
        int sw2 = 1280 - 16 - sx2;
        draw_window(sx2, 54, sw2, 600, "status", 0, 0);
        char line[64];
        int ly = 110;
        const char *items[5] = {"AT-X Splitter", "SotoMi", "MASSANGO OS",
                                "Win+F  free window", "Win+right-drag  split"};
        for (int i = 0; i < 5; i++) {
            draw_text_clipped(sx2 + 20, ly, sw2 - 40, COL_DIM, items[i]);
            ly += 34;
        }
        copy_bounded(line, sizeof(line), "workspace ");
        line[10] = (char)('1' + g_workspace);
        line[11] = 0;
        draw_text_clipped(sx2 + 20, ly, sw2 - 40, COL_GOLD, line);
    }
    draw_dock();
    mouse_show();
}

/* Redraw only the terminal interior. Used after Enter / clear / scroll.
 * Lines wrap to the current window width and only as many rows as fit
 * are shown, so shrinking the window never spills text outside it. */
static void draw_prompt_tail(int x, int y, int cols, const char *input)
{
    char prompt[LINE_LEN];
    make_prompt(prompt, input);
    int len = slen(prompt);
    const char *show = prompt;
    char tail[LINE_LEN];
    if (len > cols) {
        /* keep the tail (what is being typed) visible */
        copy_bounded(tail, sizeof(tail), prompt + (len - cols + 1));
        tail[0] = '<';
        show = tail;
    }
    draw_text(x, y, 1, 0, COL_TEXT, show);
    if (g_cursor_on)
        rect(x + text_width(1, 0, show), y, 8, 16, COL_ACCENT);
}
static void render_shell_content(const char *input)
{
    if (!g_shell_open)
        return;
    if (g_tooltip_shown) {
        g_tooltip_shown = 0;
        tooltip_restore();
    }
    mouse_hide();
    apply_layout();
    rect(g_win_x + 2, g_win_y + 32, g_win_w - 4, g_win_h - 34, COL_WINDOW);
    int cols = shell_cols();
    int rows = shell_rows();
    int total = shell_wrapped_rows(cols);
    int max_scroll = total > rows ? total - rows : 0;
    if (g_scroll_up > max_scroll)
        g_scroll_up = max_scroll;
    if (g_scroll_up < 0)
        g_scroll_up = 0;
    int start_row = total > rows ? total - rows - g_scroll_up : 0;
    int y = g_win_y + 48;
    int row_idx = 0;
    int shown = 0;
    for (int i = 0; i < g_line_count && shown < rows; i++) {
        int len = slen(g_lines[i]);
        int chunks = len > 0 ? (len + cols - 1) / cols : 1;
        u32 col = starts(g_lines[i], "mass@") ? COL_DIM : COL_TEXT;
        for (int c = 0; c < chunks && shown < rows; c++, row_idx++) {
            if (row_idx < start_row)
                continue;
            char chunk[LINE_LEN];
            int n = 0;
            for (int k = c * cols; k < len && n < cols; k++)
                chunk[n++] = g_lines[i][k];
            chunk[n] = 0;
            draw_text(g_win_x + 24, y, 1, 0, col, chunk);
            y += 22;
            shown++;
        }
    }
    if (y > g_win_y + g_win_h - 30)
        y = g_win_y + g_win_h - 30;
    g_prompt_y = y;
    draw_prompt_tail(g_win_x + 24, y, cols, input);
    mouse_show();
}

/* Redraw only the prompt/input line. This is the per-keypress path. */
static void render_input_line(const char *input)
{
    if (!g_shell_open || g_popup || g_lock_open || g_tooltip_shown)
        return;
    mouse_hide();
    if (g_prompt_y < g_win_y + 40 || g_prompt_y > g_win_y + g_win_h - 24) {
        render_shell_content(input);
        return;
    }
    rect(g_win_x + 16, g_prompt_y - 3, g_win_w - 32, 22, COL_WINDOW);
    draw_prompt_tail(g_win_x + 24, g_prompt_y, shell_cols(), input);
    mouse_show();
}

/* Full shell/desktop redraw + content, presented once. */
static void redraw_shell_full(void)
{
    g_no_present = 1;
    draw_shell_static();
    render_shell_content(g_input);
    g_no_present = 0;
    present();
}
/* Copy a design-space rect back from the cached wallpaper. Partial
 * redraws of the translucent pill bars must start from the wallpaper
 * again: painting alpha + shadow over the previous frame accumulates
 * (corners darken on every workspace switch), and a solid strip
 * under the floating taskbar cuts the wallpaper off in a hard band.
 * Returns 0 when there is no valid cache yet. */
static __attribute__((unused)) int restore_wallpaper_rect(int dx, int dy, int dw, int dh)
{
    if (!g_back || !g_wallpaper || !g_wallpaper[0])
        return 0;
    int x = sx(dx), y = sy(dy);
    int w = sx(dx + dw) - x, h = sy(dy + dh) - y;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)g_fb_w) w = (int)g_fb_w - x;
    if (y + h > (int)g_fb_h) h = (int)g_fb_h - y;
    if (w <= 0 || h <= 0)
        return 0;
    for (int row = 0; row < h; row++) {
        u32 *dst = g_back + (u64)(y + row) * g_fb_pitch + x;
        u32 *src = g_wallpaper + (u64)(y + row) * g_fb_pitch + x;
        for (int col = 0; col < w; col++)
            dst[col] = src[col];
    }
    mark_dirty_rect(x, y, x + w, y + h);
    return 1;
}
static void redraw_topbar(void)
{
    mouse_hide();
    draw_topbar(!g_shell_open ? "desktop" : g_tiling ? "tiling" : "shell");
    mouse_show();
}

static void redraw_dock(void)
{
    mouse_hide();
    draw_dock();
    mouse_show();
}

static void print_line(const char *s)
{
    if (!g_graphics) {
        con_print(s);
        return;
    }
    if (g_line_count >= MAX_LINES) {
        for (int i = 1; i < MAX_LINES; i++)
            scopy(g_lines[i - 1], g_lines[i]);
        g_line_count = MAX_LINES - 1;
    }
    scopy(g_lines[g_line_count++], s);
    g_scroll_up = 0;
}

static void print_prompt_echo(const char *input)
{
    char line[LINE_LEN];
    scopy(line, "mass@massango:");
    sappend(line, cwd_path());
    sappend(line, "$ ");
    sappend(line, input);
    print_line(line);
}

static void print_error(const char *cmd, const char *arg, const char *why)
{
    char msg[LINE_LEN];
    scopy(msg, cmd);
    sappend(msg, ": ");
    if (arg && arg[0]) {
        sappend(msg, arg);
        sappend(msg, ": ");
    }
    sappend(msg, why);
    print_line(msg);
}

static const char *const g_commands[] = {
    "help", "about", "uname", "whoami", "hostname", "date",
    "ls", "cd", "pwd", "mkdir", "touch", "cat", "rm", "rmdir",
    "mv", "cp", "echo", "notepad", "nano", "grep", "head", "tail", "wc",
    "find", "tree", "df", "free", "ps", "neofetch", "fastfetch", "man",
    "which", "sudo", "pacman", "dmesg", "env", "id", "poweroff", "shutdown",
    "lspci", "ip", "dhcp", "ping", "dns", "wifi", "mouse", "browser", "chrome", "google-chrome", "explorer", "launcher", "history", "clear", "reboot",
    "settings", "sync", "storage", "theme", "calc", "uptime", "version", "curl", "gpu", "usb", "audio", "beep",
    "terminal", "lock", "files", "start", "battery", "update", "reload",
    NULL
};

static void notepad_editor(const char *path);
static int ps2_keyboard_poll(efi_input_key *key);
static int g_ps2_alt;

static void do_ls(const char *arg)
{
    int node = arg[0] ? fs_resolve(arg) : g_cwd;
    if (node < 0) {
        print_error("ls", arg, "No such file or directory");
        return;
    }
    if (!g_nodes[node].is_dir) {
        print_line(g_nodes[node].name);
        return;
    }
    char line[LINE_LEN];
    line[0] = 0;
    int any = 0;
    for (int i = 0; i < g_node_count; i++) {
        if (!g_nodes[i].used || g_nodes[i].parent != node)
            continue;
        any = 1;
        if (slen(line) + slen(g_nodes[i].name) + 4 >= LINE_LEN) {
            print_line(line);
            line[0] = 0;
        }
        if (line[0]) sappend(line, "  ");
        sappend(line, g_nodes[i].name);
        if (g_nodes[i].is_dir) sappend(line, "/");
    }
    if (any)
        print_line(line);
}

static void do_cd(const char *arg)
{
    int node = arg[0] ? fs_resolve(arg) : g_home_node;
    if (node < 0) {
        print_error("cd", arg, "No such directory");
        return;
    }
    if (!g_nodes[node].is_dir) {
        print_error("cd", arg, "Not a directory");
        return;
    }
    g_cwd = node;
}

static int fs_create(const char *cmd, const char *path, int is_dir)
{
    char name[NODE_NAME_LEN];
    int parent = fs_resolve_parent(path, name, sizeof(name));
    if (parent < 0 || !g_nodes[parent].is_dir || name[0] == 0 ||
        seq(name, ".") || seq(name, "..")) {
        print_error(cmd, path, "No such directory");
        return -1;
    }
    int existing = fs_find_child(parent, name, slen(name));
    if (existing >= 0) {
        if (is_dir)
            print_error(cmd, path, "File exists");
        return existing;
    }
    int idx = fs_add(parent, name, is_dir, NULL);
    if (idx < 0)
        print_error(cmd, path, "Filesystem full");
    return idx;
}

static void do_cat(const char *arg)
{
    int node = fs_resolve(arg);
    if (node < 0) {
        print_error("cat", arg, "No such file");
        return;
    }
    if (g_nodes[node].is_dir) {
        print_error("cat", arg, "Is a directory");
        return;
    }
    const char *p = g_nodes[node].content;
    if (!*p)
        return;
    char line[LINE_LEN];
    int n = 0;
    while (*p) {
        if (*p == '\n' || n >= LINE_LEN - 1) {
            line[n] = 0;
            print_line(line);
            n = 0;
            if (*p == '\n') p++;
            continue;
        }
        line[n++] = *p++;
    }
    if (n > 0) {
        line[n] = 0;
        print_line(line);
    }
}

static void do_date(void)
{
    efi_time t;
    if (get_time(&t) != 0) {
        print_line("date: clock unavailable");
        return;
    }
    char out[40];
    int vals[6] = {t.year, t.month, t.day, t.hour, t.minute, t.second};
    int pos = 0;
    for (int i = 0; i < 6; i++) {
        if (i == 1 || i == 2) out[pos++] = '-';
        if (i == 3) out[pos++] = ' ';
        if (i > 3) out[pos++] = ':';
        if (i == 0) {
            out[pos++] = (char)('0' + (vals[i] / 1000) % 10);
            out[pos++] = (char)('0' + (vals[i] / 100) % 10);
        }
        out[pos++] = (char)('0' + (vals[i] / 10) % 10);
        out[pos++] = (char)('0' + vals[i] % 10);
    }
    out[pos] = 0;
    print_line(out);
}

static void do_echo(char *arg)
{
    /* echo text > file / echo text >> file */
    char *redir = NULL;
    int append = 0;
    for (char *p = arg; *p; p++) {
        if (*p == '>') {
            redir = p;
            append = (p[1] == '>');
            break;
        }
    }
    if (!redir) {
        print_line(arg);
        return;
    }
    char *path = redir + (append ? 2 : 1);
    while (*path == ' ') path++;
    char *end = redir;
    while (end > arg && end[-1] == ' ') end--;
    *end = 0;
    if (!*path) {
        print_line("echo: missing file after >");
        return;
    }
    int node = fs_resolve(path);
    if (node < 0)
        node = fs_create("echo", path, 0);
    if (node < 0)
        return;
    if (g_nodes[node].is_dir) {
        print_error("echo", path, "Is a directory");
        return;
    }
    if (!append)
        g_nodes[node].content[0] = 0;
    append_bounded(g_nodes[node].content, NODE_CONTENT_LEN, arg);
    append_bounded(g_nodes[node].content, NODE_CONTENT_LEN, "\n");
}

/* --- network: PCI scan + UEFI Simple Network + tiny IP stack ------------ */
static u8 inb(u16 port);
static void outb(u16 port, u8 value);
static void outl(u16 port, u32 value)
{
    __asm__ volatile("outl %0, %1" : : "a"(value), "Nd"(port));
}
static u32 inl(u16 port)
{
    u32 value;
    __asm__ volatile("inl %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static const efi_guid snp_guid = {
    0xa19832b9, 0xac25, 0x11d3,
    {0x9a, 0x2d, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d}
};

typedef efi_status (EFIAPI *snp_start)(void *snp);
typedef efi_status (EFIAPI *snp_initialize)(void *snp, u64 rx, u64 tx);
typedef efi_status (EFIAPI *snp_receive_filters)(void *snp, u32 enable, u32 disable,
                                                 u8 reset_mcast, u64 count, void *list);
typedef efi_status (EFIAPI *snp_get_status)(void *snp, u32 *interrupt, void **tx_buf);
typedef efi_status (EFIAPI *snp_transmit)(void *snp, u64 header_size, u64 buffer_size,
                                          void *buffer, void *src, void *dst, u16 *protocol);
typedef efi_status (EFIAPI *snp_receive)(void *snp, u64 *header_size, u64 *buffer_size,
                                         void *buffer, void *src, void *dst, u16 *protocol);

static void *g_snp;
static int g_net_tried;
static u8 g_mac[6];
static u8 g_ip[4], g_netmask[4], g_gateway[4], g_dns[4], g_dns2[4];
static int g_have_ip;

static void fmt_num(char *out, int cap, int value)
{
    char tmp[16];
    int n = 0;
    if (value == 0) tmp[n++] = '0';
    while (value > 0) {
        tmp[n++] = (char)('0' + value % 10);
        value /= 10;
    }
    int pos = slen(out);
    for (int i = n - 1; i >= 0 && pos < cap - 1; i--)
        out[pos++] = tmp[i];
    out[pos] = 0;
}
static void fmt_hex(char *out, int cap, int value, int digits)
{
    static const char hexd[] = "0123456789abcdef";
    int pos = slen(out);
    for (int i = digits - 1; i >= 0 && pos < cap - 1; i--)
        out[pos++] = hexd[(value >> (i * 4)) & 0xf];
    out[pos] = 0;
}
static void fmt_ip(char *out, int cap, const u8 ip[4])
{
    for (int i = 0; i < 4; i++) {
        if (i) append_bounded(out, cap, ".");
        fmt_num(out, cap, ip[i]);
    }
}
static void fmt_mac(char *out, int cap, const u8 mac[6])
{
    for (int i = 0; i < 6; i++) {
        if (i) append_bounded(out, cap, ":");
        fmt_hex(out, cap, mac[i], 2);
    }
}
static int parse_ip(const char *s, u8 ip[4])
{
    for (int part = 0; part < 4; part++) {
        if (*s < '0' || *s > '9') return 0;
        int v = 0;
        while (*s >= '0' && *s <= '9') {
            v = v * 10 + (*s++ - '0');
            if (v > 255) return 0;
        }
        ip[part] = (u8)v;
        if (part < 3) {
            if (*s++ != '.') return 0;
        }
    }
    return *s == 0;
}

static u32 pci_read32(int bus, int dev, int fn, int off)
{
    outl(0xcf8, 0x80000000u | ((u32)bus << 16) | ((u32)dev << 11) |
                    ((u32)fn << 8) | (u32)(off & 0xfc));
    return inl(0xcfc);
}

static const char *pci_vendor_name(int vendor)
{
    switch (vendor) {
    case 0x8086: return "Intel";
    case 0x10ec: return "Realtek";
    case 0x168c: return "Qualcomm/Atheros";
    case 0x17cb: return "Qualcomm";
    case 0x14e4: return "Broadcom";
    case 0x14c3: return "MediaTek";
    case 0x10de: return "NVIDIA";
    case 0x1002: return "AMD/ATI";
    case 0x1022: return "AMD";
    case 0x1af4: return "Virtio";
    case 0x1234: return "QEMU";
    default: return "unknown";
    }
}

static void do_lspci(void)
{
    int shown = 0;
    for (int bus = 0; bus < 256; bus++) {
        for (int dev = 0; dev < 32; dev++) {
            for (int fn = 0; fn < 8; fn++) {
                u32 id = pci_read32(bus, dev, fn, 0);
                int vendor = id & 0xffff;
                if (vendor == 0xffff || vendor == 0)
                    continue;
                int device = (id >> 16) & 0xffff;
                u32 cls = pci_read32(bus, dev, fn, 8);
                int class_code = (cls >> 24) & 0xff;
                int subclass = (cls >> 16) & 0xff;
                if (class_code != 0x02 && class_code != 0x03 &&
                    class_code != 0x01 && class_code != 0x0c)
                    continue;
                char line[LINE_LEN];
                line[0] = 0;
                fmt_hex(line, LINE_LEN, bus, 2);
                append_bounded(line, LINE_LEN, ":");
                fmt_hex(line, LINE_LEN, dev, 2);
                append_bounded(line, LINE_LEN, ".");
                fmt_num(line, LINE_LEN, fn);
                append_bounded(line, LINE_LEN, " ");
                append_bounded(line, LINE_LEN,
                               class_code == 0x02 ? (subclass == 0x80 ? "Network(WiFi?)"
                                                : "Network")
                               : class_code == 0x03 ? "Display"
                               : class_code == 0x01 ? "Storage" : "USB/Serial");
                append_bounded(line, LINE_LEN, " ");
                append_bounded(line, LINE_LEN, pci_vendor_name(vendor));
                append_bounded(line, LINE_LEN, " ");
                if (vendor == 0x8086 && device == 0x2723)
                    append_bounded(line, LINE_LEN, "Wi-Fi 6 AX200 ");
                else if (vendor == 0x8086 && device == 0x0d4f)
                    append_bounded(line, LINE_LEN, "Ethernet I219-V ");
                else if (vendor == 0x8086 && device == 0x9b41)
                    append_bounded(line, LINE_LEN, "UHD Graphics 630 ");
                fmt_hex(line, LINE_LEN, vendor, 4);
                append_bounded(line, LINE_LEN, ":");
                fmt_hex(line, LINE_LEN, device, 4);
                print_line(line);
                shown++;
            }
        }
    }
    if (!shown)
        print_line("lspci: no PCI devices found");
}


static void pci_write32(int bus, int dev, int fn, int off, u32 value)
{
    outl(0xcf8, 0x80000000u | ((u32)bus << 16) | ((u32)dev << 11) |
                    ((u32)fn << 8) | (u32)(off & 0xfc));
    outl(0xcfc, value);
}

/* Intel Wi-Fi 6 AX200 (8086:2723) native-driver first step: locate the
 * device, enable MMIO + bus mastering, and read identification registers.
 * Full operation needs Intel firmware (iwlwifi-cc-a0-*.ucode) loaded into
 * the device plus the iwlwifi command/queue machinery. */
static void do_wifi_probe(void)
{
    for (int bus = 0; bus < 256; bus++) {
        for (int dev = 0; dev < 32; dev++) {
            u32 id = pci_read32(bus, dev, 0, 0);
            if (id != 0x27238086u)
                continue;
            u32 cls = pci_read32(bus, dev, 0, 8);
            u32 sub = pci_read32(bus, dev, 0, 0x2c);
            u32 bar0_lo = pci_read32(bus, dev, 0, 0x10);
            u32 bar0_hi = pci_read32(bus, dev, 0, 0x14);
            u64 bar = ((u64)bar0_hi << 32) | (bar0_lo & ~0xfu);
            u32 command = pci_read32(bus, dev, 0, 4);
            pci_write32(bus, dev, 0, 4, command | 0x06); /* MEM + bus master */

            char line[LINE_LEN];
            scopy(line, "wlan0: Intel Wi-Fi 6 AX200 at ");
            fmt_hex(line, LINE_LEN, bus, 2);
            sappend(line, ":");
            fmt_hex(line, LINE_LEN, dev, 2);
            sappend(line, ".0 rev ");
            fmt_hex(line, LINE_LEN, cls & 0xff, 2);
            print_line(line);

            scopy(line, "  subsystem ");
            fmt_hex(line, LINE_LEN, sub & 0xffff, 4);
            sappend(line, ":");
            fmt_hex(line, LINE_LEN, (sub >> 16) & 0xffff, 4);
            sappend(line, "  BAR0 0x");
            fmt_hex(line, LINE_LEN, (int)(bar >> 32), 8);
            fmt_hex(line, LINE_LEN, (int)bar, 8);
            print_line(line);

            if (bar && bar < 0x100000000ull * 256) {
                volatile u32 *mmio = (volatile u32 *)(u64)bar;
                u32 hw_rev = mmio[0x028 / 4];       /* CSR_HW_REV */
                u32 gp_cntrl = mmio[0x024 / 4];     /* CSR_GP_CNTRL */
                u32 eeprom_gp = mmio[0x02c / 4];    /* CSR_EEPROM_GP */
                scopy(line, "  CSR_HW_REV 0x");
                fmt_hex(line, LINE_LEN, (int)hw_rev, 8);
                sappend(line, "  GP_CNTRL 0x");
                fmt_hex(line, LINE_LEN, (int)gp_cntrl, 8);
                print_line(line);
                scopy(line, "  EEPROM_GP 0x");
                fmt_hex(line, LINE_LEN, (int)eeprom_gp, 8);
                sappend(line, (gp_cntrl & 0x1) ? "  (MAC clock ready)"
                                               : "  (MAC clock not ready)");
                print_line(line);
            }
            print_line("  next: load iwlwifi firmware, then queues/scan/WPA2");
            return;
        }
    }
    print_line("wifi: Intel AX200 (8086:2723) not found");
}

/* --- native Intel I219-V (e1000e) Ethernet driver ----------------------- */
typedef efi_status (EFIAPI *efi_allocate_pages)(int type, int memory_type,
                                                u64 pages, u64 *address);
static int g_net_backend;               /* 1 = UEFI SNP, 2 = I219-V */
static volatile u32 *g_i219_mmio;
static u8 *g_i219_rx_ring, *g_i219_tx_ring;
static u8 *g_i219_rx_buf, *g_i219_tx_buf;
static int g_i219_rx_tail, g_i219_tx_tail;
#define I219_RING 64
#define I219_BUF 2048

static u32 i219_read(int reg) { return g_i219_mmio[reg / 4]; }
static void i219_write(int reg, u32 value) { g_i219_mmio[reg / 4] = value; }

static u8 *alloc_dma(int bytes)
{
    efi_allocate_pages allocate = BS_FN(g_st, 40, efi_allocate_pages);
    u64 addr = 0;
    u64 pages = (u64)((bytes + 4095) / 4096);
    if (allocate(0 /* AnyPages */, 2 /* LoaderData */, pages, &addr) != 0)
        return NULL;
    u8 *p = (u8 *)(u64)addr;
    for (int i = 0; i < bytes; i++) p[i] = 0;
    return p;
}

static int i219_init(void)
{
    if (g_net_backend == 2)
        return 1;
    for (int bus = 0; bus < 256; bus++) {
        for (int dev = 0; dev < 32; dev++) {
            for (int fn = 0; fn < 8; fn++) {
                if (pci_read32(bus, dev, fn, 0) != 0x0d4f8086u)
                    continue;
                u32 bar_lo = pci_read32(bus, dev, fn, 0x10);
                u32 bar_hi = pci_read32(bus, dev, fn, 0x14);
                u64 bar = ((u64)bar_hi << 32) | (bar_lo & ~0xfu);
                if (!bar)
                    return 0;
                u32 command = pci_read32(bus, dev, fn, 4);
                pci_write32(bus, dev, fn, 4, command | 0x06);
                g_i219_mmio = (volatile u32 *)(u64)bar;

                /* Reset, mask interrupts (we poll). */
                i219_write(0x00d8, 0xffffffffu);        /* IMC */
                i219_write(0x0000, i219_read(0x0000) | (1u << 26)); /* CTRL.RST */
                stall_ms(20);
                i219_write(0x00d8, 0xffffffffu);
                (void)i219_read(0x00c0);                /* clear ICR */

                /* MAC from RAL/RAH, else EEPROM words 0..2 via EERD. */
                u32 ral = i219_read(0x5400);
                u32 rah = i219_read(0x5404);
                if (rah & (1u << 31)) {
                    g_mac[0] = ral & 0xff; g_mac[1] = (ral >> 8) & 0xff;
                    g_mac[2] = (ral >> 16) & 0xff; g_mac[3] = (ral >> 24) & 0xff;
                    g_mac[4] = rah & 0xff; g_mac[5] = (rah >> 8) & 0xff;
                } else {
                    for (int w = 0; w < 3; w++) {
                        i219_write(0x0014, 1u | ((u32)w << 8)); /* EERD */
                        u32 v = 0;
                        for (int t = 0; t < 1000; t++) {
                            v = i219_read(0x0014);
                            if (v & (1u << 4)) break;
                            stall_ms(1);
                        }
                        g_mac[w * 2] = (v >> 16) & 0xff;
                        g_mac[w * 2 + 1] = (v >> 24) & 0xff;
                    }
                    i219_write(0x5400, ral);
                    i219_write(0x5404, rah | (1u << 31));
                }

                g_i219_rx_ring = alloc_dma(I219_RING * 16);
                g_i219_tx_ring = alloc_dma(I219_RING * 16);
                g_i219_rx_buf = alloc_dma(I219_RING * I219_BUF);
                g_i219_tx_buf = alloc_dma(I219_RING * I219_BUF);
                if (!g_i219_rx_ring || !g_i219_tx_ring ||
                    !g_i219_rx_buf || !g_i219_tx_buf)
                    return 0;
                for (int i = 0; i < I219_RING; i++) {
                    u64 *rx_desc = (u64 *)(g_i219_rx_ring + i * 16);
                    rx_desc[0] = (u64)(g_i219_rx_buf + i * I219_BUF);
                    rx_desc[1] = 0;
                    u64 *tx_desc = (u64 *)(g_i219_tx_ring + i * 16);
                    tx_desc[0] = (u64)(g_i219_tx_buf + i * I219_BUF);
                    tx_desc[1] = 0;
                }
                /* Clear multicast table. */
                for (int i = 0; i < 128; i++)
                    i219_write(0x5200 + i * 4, 0);

                i219_write(0x2800, (u32)(u64)g_i219_rx_ring);        /* RDBAL */
                i219_write(0x2804, (u32)((u64)g_i219_rx_ring >> 32));
                i219_write(0x2808, I219_RING * 16);                  /* RDLEN */
                i219_write(0x2810, 0);                               /* RDH */
                i219_write(0x2818, I219_RING - 1);                   /* RDT */
                g_i219_rx_tail = I219_RING - 1;
                i219_write(0x0100, (1u << 1) | (1u << 15) | (1u << 26)); /* RCTL EN|BAM|SECRC */

                i219_write(0x3800, (u32)(u64)g_i219_tx_ring);        /* TDBAL */
                i219_write(0x3804, (u32)((u64)g_i219_tx_ring >> 32));
                i219_write(0x3808, I219_RING * 16);                  /* TDLEN */
                i219_write(0x3810, 0);                               /* TDH */
                i219_write(0x3818, 0);                               /* TDT */
                g_i219_tx_tail = 0;
                i219_write(0x0410, 10 | (8u << 10) | (6u << 20));    /* TIPG */
                i219_write(0x0400, (1u << 1) | (1u << 3) |
                                   (0x10u << 4) | (0x40u << 12));    /* TCTL */

                /* Set link up, auto speed detect. */
                u32 ctrl = i219_read(0x0000);
                ctrl |= (1u << 6) | (1u << 5);                       /* SLU|ASDE */
                ctrl &= ~(1u << 3);                                  /* LRST off */
                i219_write(0x0000, ctrl);
                g_net_backend = 2;
                return 1;
            }
        }
    }
    return 0;
}

static int i219_link_up(void)
{
    return g_net_backend == 2 && (i219_read(0x0008) & (1u << 1));
}

static int i219_send(const u8 *frame, int len)
{
    if (len > I219_BUF)
        return 0;
    int idx = g_i219_tx_tail;
    u8 *buf = g_i219_tx_buf + idx * I219_BUF;
    for (int i = 0; i < len; i++) buf[i] = frame[i];
    u8 *desc = g_i219_tx_ring + idx * 16;
    desc[8] = len & 0xff;
    desc[9] = (len >> 8) & 0xff;
    desc[10] = 0;                       /* CSO */
    desc[11] = 0x01 | 0x02 | 0x08;      /* EOP | IFCS | RS */
    desc[12] = 0;                       /* status, cleared by us */
    desc[13] = 0;
    desc[14] = 0; desc[15] = 0;
    __asm__ volatile("mfence" ::: "memory");
    g_i219_tx_tail = (idx + 1) % I219_RING;
    i219_write(0x3818, (u32)g_i219_tx_tail);    /* TDT */
    for (int t = 0; t < 100; t++) {
        if (desc[12] & 0x01)                    /* DD */
            return 1;
        stall_ms(1);
    }
    return 1;   /* queued even if DD is slow */
}

static int i219_recv(u8 *buf, int cap, int timeout_ms)
{
    for (int waited = 0; waited <= timeout_ms; waited++) {
        int idx = (g_i219_rx_tail + 1) % I219_RING;
        u8 *desc = g_i219_rx_ring + idx * 16;
        if (desc[12] & 0x01) {                  /* DD */
            int len = desc[8] | (desc[9] << 8);
            u8 *src = g_i219_rx_buf + idx * I219_BUF;
            int n = len < cap ? len : cap;
            for (int i = 0; i < n; i++) buf[i] = src[i];
            desc[8] = 0; desc[9] = 0; desc[12] = 0; desc[13] = 0;
            __asm__ volatile("mfence" ::: "memory");
            g_i219_rx_tail = idx;
            i219_write(0x2818, (u32)idx);       /* RDT */
            return n;
        }
        stall_ms(1);
    }
    return -1;
}

static int net_init(void)
{
    if (g_snp || g_net_backend == 2)
        return 1;
    if (g_net_tried)
        return 0;
    g_net_tried = 1;

    efi_locate_handle_buffer locate_handles =
        BS_FN(g_st, 312, efi_locate_handle_buffer);
    efi_open_protocol open_protocol = BS_FN(g_st, 280, efi_open_protocol);
    efi_free_pool free_pool = BS_FN(g_st, 72, efi_free_pool);
    efi_connect_controller connect_controller =
        BS_FN(g_st, 264, efi_connect_controller);

    u64 count = 0;
    efi_handle *handles = NULL;
    if (locate_handles(0, NULL, NULL, &count, &handles) == 0 && handles) {
        for (u64 i = 0; i < count; i++)
            connect_controller(handles[i], NULL, NULL, 1);
        free_pool(handles);
    }
    count = 0;
    handles = NULL;
    if (locate_handles(2, &snp_guid, NULL, &count, &handles) != 0 || !handles)
        return i219_init();
    for (u64 i = 0; i < count && !g_snp; i++) {
        void *snp = NULL;
        if (open_protocol(handles[i], &snp_guid, &snp, g_image_handle, NULL, 1) == 0 && snp) {
            snp_start start = *(snp_start *)((char *)snp + 8);
            snp_initialize initialize = *(snp_initialize *)((char *)snp + 24);
            start(snp);
            if (initialize(snp, 0, 0) == 0) {
                snp_receive_filters filters =
                    *(snp_receive_filters *)((char *)snp + 48);
                filters(snp, 0x01 | 0x04, 0, 0, 0, NULL);
                g_snp = snp;
            }
        }
    }
    free_pool(handles);
    if (!g_snp)
        return i219_init();
    /* Mode -> CurrentAddress at offset 16*32 + 5*4 + 4*4 ... compute:
     * State,HwAddrSize,MediaHdrSize,MaxPkt,NvRamSize,NvRamAccess,
     * RxMask,RxSetting,MaxMCast,MCastCount = 10*u32, then
     * MCastFilter[16][32], then CurrentAddress[32]. */
    char *mode = *(char **)((char *)g_snp + 120);
    u8 *current = (u8 *)(mode + 10 * 4 + 16 * 32);
    for (int i = 0; i < 6; i++)
        g_mac[i] = current[i];
    g_net_backend = 1;
    return 1;
}

static int eth_send(const u8 dst[6], u16 ethertype, const u8 *payload, int len)
{
    static u8 frame[1600];
    if (!net_init() || len + 14 > (int)sizeof(frame))
        return 0;
    for (int i = 0; i < 6; i++) {
        frame[i] = dst[i];
        frame[6 + i] = g_mac[i];
    }
    frame[12] = (u8)(ethertype >> 8);
    frame[13] = (u8)ethertype;
    for (int i = 0; i < len; i++)
        frame[14 + i] = payload[i];
    int total = len + 14;
    if (total < 60) total = 60;
    if (g_net_backend == 2)
        return i219_send(frame, total);
    snp_transmit transmit = *(snp_transmit *)((char *)g_snp + 96);
    snp_get_status get_status = *(snp_get_status *)((char *)g_snp + 88);
    if (transmit(g_snp, 0, (u64)total, frame, NULL, NULL, NULL) != 0)
        return 0;
    for (int i = 0; i < 100; i++) {
        void *tx_buf = NULL;
        get_status(g_snp, NULL, &tx_buf);
        if (tx_buf)
            break;
        stall_ms(1);
    }
    return 1;
}

static int eth_recv(u8 *buf, int cap, int timeout_ms)
{
    if (!net_init())
        return -1;
    if (g_net_backend == 2)
        return i219_recv(buf, cap, timeout_ms);
    snp_receive receive = *(snp_receive *)((char *)g_snp + 104);
    for (int waited = 0; waited <= timeout_ms; waited++) {
        u64 size = (u64)cap;
        if (receive(g_snp, NULL, &size, buf, NULL, NULL, NULL) == 0)
            return (int)size;
        stall_ms(1);
    }
    return -1;
}

static u16 ip_checksum(const u8 *data, int len)
{
    u32 sum = 0;
    for (int i = 0; i + 1 < len; i += 2)
        sum += (u32)((data[i] << 8) | data[i + 1]);
    if (len & 1)
        sum += (u32)(data[len - 1] << 8);
    while (sum >> 16)
        sum = (sum & 0xffff) + (sum >> 16);
    return (u16)~sum;
}

static u8 g_arp_cache_ip[8][4];
static u8 g_arp_cache_mac[8][6];
static int g_arp_cache_count;
static int arp_resolve(const u8 target[4], u8 mac_out[6])
{
    for (int i = 0; i < g_arp_cache_count; i++) {
        int same = 1;
        for (int j = 0; j < 4; j++)
            if (g_arp_cache_ip[i][j] != target[j])
                same = 0;
        if (same) {
            for (int j = 0; j < 6; j++)
                mac_out[j] = g_arp_cache_mac[i][j];
            return 1;
        }
    }
    static const u8 broadcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    u8 req[28];
    req[0] = 0; req[1] = 1;             /* Ethernet */
    req[2] = 0x08; req[3] = 0x00;       /* IPv4 */
    req[4] = 6; req[5] = 4;
    req[6] = 0; req[7] = 1;             /* request */
    for (int i = 0; i < 6; i++) {
        req[8 + i] = g_mac[i];
        req[18 + i] = 0;
    }
    for (int i = 0; i < 4; i++) {
        req[14 + i] = g_ip[i];
        req[24 + i] = target[i];
    }
    if (!eth_send(broadcast, 0x0806, req, 28))
        return 0;
    static u8 buf[1600];
    for (int tries = 0; tries < 20; tries++) {
        int n = eth_recv(buf, sizeof(buf), 100);
        if (n < 42)
            continue;
        if (buf[12] != 0x08 || buf[13] != 0x06)
            continue;
        const u8 *arp = buf + 14;
        if (arp[6] != 0 || arp[7] != 2)
            continue;
        int same = 1;
        for (int i = 0; i < 4; i++)
            if (arp[14 + i] != target[i])
                same = 0;
        if (same) {
            for (int i = 0; i < 6; i++)
                mac_out[i] = arp[8 + i];
            if (g_arp_cache_count < 8) {
                for (int i = 0; i < 4; i++)
                    g_arp_cache_ip[g_arp_cache_count][i] = target[i];
                for (int i = 0; i < 6; i++)
                    g_arp_cache_mac[g_arp_cache_count][i] = mac_out[i];
                g_arp_cache_count++;
            }
            return 1;
        }
    }
    return 0;
}

static int ip_send(const u8 dst_ip[4], u8 protocol, const u8 *payload, int len)
{
    u8 next_hop[4];
    int have_mask = g_netmask[0] || g_netmask[1] || g_netmask[2] ||
                    g_netmask[3];
    int have_gw = g_gateway[0] || g_gateway[1] || g_gateway[2] ||
                  g_gateway[3];
    int same_subnet = g_have_ip;
    if (have_mask) {
        for (int i = 0; i < 4; i++)
            if ((dst_ip[i] & g_netmask[i]) != (g_ip[i] & g_netmask[i]))
                same_subnet = 0;
    } else {
        /* No netmask from DHCP: assume /24 rather than treating the
         * whole Internet as on-link (which made ARP for 1.1.1.1 fail). */
        same_subnet = g_have_ip && dst_ip[0] == g_ip[0] &&
                      dst_ip[1] == g_ip[1] && dst_ip[2] == g_ip[2];
    }
    for (int i = 0; i < 4; i++)
        next_hop[i] = (same_subnet || !have_gw) ? dst_ip[i] : g_gateway[i];
    u8 dst_mac[6];
    static const u8 broadcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    if (dst_ip[0] == 255 && dst_ip[1] == 255 && dst_ip[2] == 255 && dst_ip[3] == 255) {
        for (int i = 0; i < 6; i++) dst_mac[i] = broadcast[i];
    } else if (!arp_resolve(next_hop, dst_mac)) {
        return 0;
    }
    static u8 packet[1600];
    int total = 20 + len;
    if (total > (int)sizeof(packet))
        return 0;
    packet[0] = 0x45;
    packet[1] = 0;
    packet[2] = (u8)(total >> 8);
    packet[3] = (u8)total;
    packet[4] = 0x4d; packet[5] = 0x53; /* "MS" id */
    packet[6] = 0x40; packet[7] = 0;    /* DF */
    packet[8] = 64;
    packet[9] = protocol;
    packet[10] = 0; packet[11] = 0;
    for (int i = 0; i < 4; i++) {
        packet[12 + i] = g_ip[i];
        packet[16 + i] = dst_ip[i];
    }
    u16 csum = ip_checksum(packet, 20);
    packet[10] = (u8)(csum >> 8);
    packet[11] = (u8)csum;
    for (int i = 0; i < len; i++)
        packet[20 + i] = payload[i];
    return eth_send(dst_mac, 0x0800, packet, total);
}

static int udp_send(const u8 dst_ip[4], u16 src_port, u16 dst_port,
                    const u8 *payload, int len)
{
    static u8 packet[1600];
    int total = 8 + len;
    packet[0] = (u8)(src_port >> 8); packet[1] = (u8)src_port;
    packet[2] = (u8)(dst_port >> 8); packet[3] = (u8)dst_port;
    packet[4] = (u8)(total >> 8); packet[5] = (u8)total;
    packet[6] = 0; packet[7] = 0;       /* checksum optional for IPv4 */
    for (int i = 0; i < len; i++)
        packet[8 + i] = payload[i];
    return ip_send(dst_ip, 17, packet, total);
}

/* Wait for a UDP packet to our port. Returns payload length or -1. */
static int udp_recv(u16 our_port, u8 *out, int cap, u8 src_ip[4], int timeout_ms)
{
    static u8 buf[1600];
    for (int waited = 0; waited < timeout_ms; waited += 10) {
        int n = eth_recv(buf, sizeof(buf), 10);
        if (n < 14 + 20 + 8)
            continue;
        if (buf[12] != 0x08 || buf[13] != 0x00)
            continue;
        const u8 *ip = buf + 14;
        if ((ip[0] >> 4) != 4 || ip[9] != 17)
            continue;
        int ihl = (ip[0] & 0x0f) * 4;
        const u8 *udp = ip + ihl;
        int dst_port = (udp[2] << 8) | udp[3];
        if (dst_port != our_port)
            continue;
        int udp_len = (udp[4] << 8) | udp[5];
        int payload = udp_len - 8;
        if (payload < 0) payload = 0;
        if (payload > cap) payload = cap;
        for (int i = 0; i < payload; i++)
            out[i] = udp[8 + i];
        if (src_ip)
            for (int i = 0; i < 4; i++)
                src_ip[i] = ip[12 + i];
        return payload;
    }
    return -1;
}

static int dhcp_option(const u8 *reply, int n, int want, int *len_out)
{
    int p = 240;
    while (p < n && reply[p] != 255) {
        int code = reply[p++];
        if (code == 0)
            continue;
        if (p >= n)
            break;
        int olen = reply[p++];
        if (p + olen > n)
            break;
        if (code == want) {
            *len_out = olen;
            return p;
        }
        p += olen;
    }
    return -1;
}
static void do_dhcp(void)
{
    if (!net_init()) {
        print_line("dhcp: no network device (UEFI Simple Network not found)");
        print_line("Try 'lspci' and tell me the Network line.");
        return;
    }
    static u8 msg[512];
    static u8 reply[1500];      /* some routers send long option lists */
    u8 offered[4] = {0, 0, 0, 0};
    u8 server[4] = {0, 0, 0, 0};

    for (int phase = 0; phase < 2; phase++) {
        for (int i = 0; i < (int)sizeof(msg); i++) msg[i] = 0;
        msg[0] = 1;                     /* BOOTREQUEST */
        msg[1] = 1;                     /* Ethernet */
        msg[2] = 6;
        msg[4] = 0x4d; msg[5] = 0x41; msg[6] = 0x53; msg[7] = 0x53; /* xid */
        msg[10] = 0x80;                 /* broadcast flag */
        for (int i = 0; i < 6; i++)
            msg[28 + i] = g_mac[i];
        msg[236] = 99; msg[237] = 130; msg[238] = 83; msg[239] = 99;
        int o = 240;
        msg[o++] = 53; msg[o++] = 1; msg[o++] = phase == 0 ? 1 : 3;
        if (phase == 1) {
            msg[o++] = 50; msg[o++] = 4;
            for (int i = 0; i < 4; i++) msg[o++] = offered[i];
            msg[o++] = 54; msg[o++] = 4;
            for (int i = 0; i < 4; i++) msg[o++] = server[i];
        }
        msg[o++] = 55; msg[o++] = 6;    /* parameter request list */
        msg[o++] = 1; msg[o++] = 3; msg[o++] = 6;
        msg[o++] = 15; msg[o++] = 51; msg[o++] = 28;
        msg[o++] = 255;
        static const u8 broadcast_ip[4] = {255, 255, 255, 255};
        print_line(phase == 0 ? "dhcp: discovering..." : "dhcp: requesting...");
        if (!udp_send(broadcast_ip, 68, 67, msg, o)) {
            print_line("dhcp: send failed");
            return;
        }
        int n = -1;
        u8 src[4];
        for (int tries = 0; tries < 10 && n < 0; tries++) {
            int got = udp_recv(68, reply, sizeof(reply), src, 500);
            if (got < 240 || reply[0] != 2)
                continue;
            if (reply[4] != 0x4d || reply[5] != 0x41 ||
                reply[6] != 0x53 || reply[7] != 0x53)
                continue;               /* not our transaction */
            int mac_ok = 1;
            for (int i = 0; i < 6; i++)
                if (reply[28 + i] != g_mac[i])
                    mac_ok = 0;
            if (!mac_ok)
                continue;
            int olen = 0;
            int type_off = dhcp_option(reply, got, 53, &olen);
            int type = type_off >= 0 && olen >= 1 ? reply[type_off] : 0;
            if (type == 6) {            /* NAK */
                print_line("dhcp: server refused the request (NAK)");
                return;
            }
            if (type != (phase == 0 ? 2 : 5))
                continue;               /* OFFER in phase 0, ACK in 1 */
            n = got;
        }
        if (n < 240) {
            print_line("dhcp: no reply (link down? WiFi not associated?)");
            return;
        }
        for (int i = 0; i < 4; i++)
            offered[i] = reply[16 + i];
        /* Parse options from BOTH offer and ACK: some servers only
         * put DNS/gateway in one of them. ACK values win. */
        int olen = 0, off;
        if ((off = dhcp_option(reply, n, 54, &olen)) >= 0 && olen >= 4)
            for (int i = 0; i < 4; i++) server[i] = reply[off + i];
        if ((off = dhcp_option(reply, n, 1, &olen)) >= 0 && olen >= 4)
            for (int i = 0; i < 4; i++) g_netmask[i] = reply[off + i];
        if ((off = dhcp_option(reply, n, 3, &olen)) >= 0 && olen >= 4)
            for (int i = 0; i < 4; i++) g_gateway[i] = reply[off + i];
        if ((off = dhcp_option(reply, n, 6, &olen)) >= 0 && olen >= 4) {
            for (int i = 0; i < 4; i++) g_dns[i] = reply[off + i];
            if (olen >= 8)
                for (int i = 0; i < 4; i++) g_dns2[i] = reply[off + 4 + i];
        }
    }
    for (int i = 0; i < 4; i++)
        g_ip[i] = offered[i];
    g_have_ip = 1;
    g_arp_cache_count = 0;
    if (g_ip_static) {
        /* Running dhcp by hand means "use DHCP from now on"; the
         * static values stay saved for 'ip static'. */
        g_ip_static = 0;
        fs_save_if_changed();
        print_line("dhcp: switched from static to DHCP (saved; 'ip static' reverts)");
    }
    char line[LINE_LEN];
    scopy(line, "dhcp: leased ");
    fmt_ip(line, LINE_LEN, g_ip);
    sappend(line, " gw ");
    fmt_ip(line, LINE_LEN, g_gateway);
    sappend(line, " dns ");
    fmt_ip(line, LINE_LEN, g_dns);
    if (g_dns2[0] || g_dns2[1] || g_dns2[2] || g_dns2[3]) {
        sappend(line, ", ");
        fmt_ip(line, LINE_LEN, g_dns2);
    }
    print_line(line);
    if (!(g_dns[0] || g_dns[1] || g_dns[2] || g_dns[3]))
        print_line("dhcp: server gave no DNS - falling back to 1.1.1.1");
}

/* ARP probe: is another host already using our static address?
 * Returns 1 when a reply from a different MAC shows up. */
static int arp_conflict(const u8 ip[4])
{
    static const u8 broadcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    u8 req[28];
    for (int i = 0; i < 28; i++) req[i] = 0;
    req[1] = 1; req[2] = 0x08; req[3] = 0x00;
    req[4] = 6; req[5] = 4; req[7] = 1;         /* request */
    for (int i = 0; i < 6; i++)
        req[8 + i] = g_mac[i];
    /* sender IP stays 0.0.0.0 (probe); target is the address. */
    for (int i = 0; i < 4; i++)
        req[24 + i] = ip[i];
    if (!eth_send(broadcast, 0x0806, req, 28))
        return 0;
    static u8 buf[1600];
    for (int tries = 0; tries < 2; tries++) {
        int n = eth_recv(buf, sizeof(buf), 100);
        if (n < 42 || buf[12] != 0x08 || buf[13] != 0x06)
            continue;
        const u8 *arp = buf + 14;
        if (arp[6] != 0 || arp[7] != 2)         /* reply only */
            continue;
        int same_ip = 1, same_mac = 1;
        for (int i = 0; i < 4; i++)
            if (arp[14 + i] != ip[i]) same_ip = 0;
        for (int i = 0; i < 6; i++)
            if (arp[8 + i] != g_mac[i]) same_mac = 0;
        if (same_ip && !same_mac)
            return 1;
    }
    return 0;
}
/* Gratuitous ARP so the router/switch learn the new address at once. */
static void arp_announce(void)
{
    static const u8 broadcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    u8 req[28];
    for (int i = 0; i < 28; i++) req[i] = 0;
    req[1] = 1; req[2] = 0x08; req[3] = 0x00;
    req[4] = 6; req[5] = 4; req[7] = 2;         /* reply */
    for (int i = 0; i < 6; i++) {
        req[8 + i] = g_mac[i];
        req[18 + i] = g_mac[i];
    }
    for (int i = 0; i < 4; i++) {
        req[14 + i] = g_ip[i];
        req[24 + i] = g_ip[i];
    }
    eth_send(broadcast, 0x0806, req, 28);
}
/* Make the saved static config the live address. Returns 1 when a
 * network device exists (address applied, link or not). */
static int apply_static_ip(int probe)
{
    if (!g_ip_static ||
        !static_ip_valid(g_static_ip, g_static_mask, g_static_gw,
                         g_static_dns, NULL))
        return 0;
    if (!net_init())
        return 0;
    if (probe && arp_conflict(g_static_ip))
        print_line("ip: WARNING another host already uses this address (ARP reply)");
    for (int i = 0; i < 4; i++) {
        g_ip[i] = g_static_ip[i];
        g_netmask[i] = g_static_mask[i];
        g_gateway[i] = g_static_gw[i];
        g_dns[i] = g_static_dns[i];
        g_dns2[i] = 0;
    }
    g_have_ip = 1;
    g_arp_cache_count = 0;
    arp_announce();
    return 1;
}
static void print_static_summary(const char *verb)
{
    char line[LINE_LEN];
    scopy(line, verb);
    fmt_ip(line, LINE_LEN, g_static_ip);
    sappend(line, "/");
    fmt_num(line, LINE_LEN, mask_prefix(g_static_mask));
    sappend(line, " gw ");
    if (ip4_is_zero(g_static_gw)) sappend(line, "(none)");
    else fmt_ip(line, LINE_LEN, g_static_gw);
    sappend(line, " dns ");
    if (ip4_is_zero(g_static_dns)) sappend(line, "(auto)");
    else fmt_ip(line, LINE_LEN, g_static_dns);
    print_line(line);
}
static void ip_usage(void)
{
    print_line("usage: ip                          show address + mode");
    print_line("       ip set <ip>[/prefix] [gw] [dns]");
    print_line("       ip set <ip> <mask> [gw] [dns]   (mask e.g. 255.255.255.0)");
    print_line("       ip dhcp                     back to DHCP (runs it now)");
    print_line("       ip static                   re-apply the saved static IP");
    print_line("example: ip set 192.168.1.50/24 192.168.1.1 1.1.1.1");
    print_line("defaults: /24, gw = subnet .1, dns = gw. Saved to FS.DAT,");
    print_line("applied at boot instead of DHCP. gw/dns 0.0.0.0 = none.");
}
static void do_ip_cmd(char *arg);
static void do_ip_addr(void)
{
    if (!net_init()) {
        print_line("wlan0/eth0: no UEFI network device found");
        print_line("Run 'lspci' - a native WiFi driver needs the chipset ID.");
        return;
    }
    char line[LINE_LEN];
    scopy(line, g_net_backend == 2 ? "eth0 (I219-V native): mac " : "net0: mac ");
    fmt_mac(line, LINE_LEN, g_mac);
    if (g_net_backend == 2)
        sappend(line, i219_link_up() ? "  link up" : "  link down (cable?)");
    print_line(line);
    if (!g_have_ip && g_ip_static)
        apply_static_ip(0);
    if (g_have_ip) {
        scopy(line, "      inet ");
        fmt_ip(line, LINE_LEN, g_ip);
        sappend(line, " mask ");
        fmt_ip(line, LINE_LEN, g_netmask);
        sappend(line, g_ip_static ? "  (static)" : "  (dhcp)");
        print_line(line);
        scopy(line, "      gw ");
        fmt_ip(line, LINE_LEN, g_gateway);
        sappend(line, " dns ");
        fmt_ip(line, LINE_LEN, g_dns);
        if (g_dns2[0] || g_dns2[1] || g_dns2[2] || g_dns2[3]) {
            sappend(line, ", ");
            fmt_ip(line, LINE_LEN, g_dns2);
        }
        print_line(line);
    } else {
        print_line(g_ip_static
                       ? "      inet (static configured, no device yet)"
                       : "      inet (none - run 'dhcp' or 'ip set <ip>[/24]')");
    }
}

static void do_ip_cmd(char *arg)
{
    /* Split arg into up to 6 space-separated tokens, in place. */
    char *tok[6];
    int ntok = 0;
    char *p = arg;
    while (*p && ntok < 6) {
        while (*p == ' ') p++;
        if (!*p) break;
        tok[ntok++] = p;
        while (*p && *p != ' ') p++;
        if (*p) *p++ = 0;
    }
    if (ntok == 0 || seq(tok[0], "addr") || seq(tok[0], "show")) {
        do_ip_addr();
        if (!ip4_is_zero(g_static_ip) && !g_ip_static)
            print_static_summary("      saved static (not active): ");
        return;
    }
    if (seq(tok[0], "dhcp")) {
        int was_static = g_ip_static;
        g_ip_static = 0;
        fs_save_if_changed();
        if (was_static)
            print_line("ip: mode = dhcp (saved)");
        do_dhcp();
        return;
    }
    if (seq(tok[0], "static")) {
        if (!static_ip_valid(g_static_ip, g_static_mask, g_static_gw,
                             g_static_dns, NULL)) {
            print_line("ip: no valid saved static IP yet");
            ip_usage();
            return;
        }
        g_ip_static = 1;
        fs_save_if_changed();
        if (apply_static_ip(1))
            print_static_summary("ip: static ");
        else
            print_line("ip: static saved, but no network device found");
        return;
    }
    if (!seq(tok[0], "set") || ntok < 2) {
        ip_usage();
        return;
    }
    u8 ip[4], mask[4] = {255, 255, 255, 0}, gw[4] = {0, 0, 0, 0};
    u8 dns[4] = {0, 0, 0, 0};
    int has_prefix = 0, next = 2;
    if (!parse_ip_cidr(tok[1], ip, mask, &has_prefix)) {
        print_line("ip: bad address (want e.g. 192.168.1.50 or 192.168.1.50/24)");
        return;
    }
    if (!has_prefix && ntok > 2) {
        /* ip set <ip> <mask> [gw] [dns] */
        if (!parse_ipv4(tok[2], mask)) {
            print_line("ip: bad netmask (want e.g. 255.255.255.0, or use /24)");
            return;
        }
        next = 3;
    }
    int have_gw = 0, have_dns = 0;
    if (ntok > next) {
        if (!parse_ipv4(tok[next], gw)) {
            print_line("ip: bad gateway address");
            return;
        }
        have_gw = 1;
        next++;
    }
    if (ntok > next) {
        if (!parse_ipv4(tok[next], dns)) {
            print_line("ip: bad DNS address");
            return;
        }
        have_dns = 1;
        next++;
    }
    if (ntok > next) {
        print_line("ip: too many arguments");
        ip_usage();
        return;
    }
    if (!have_gw) {
        /* Default gateway: subnet .1, unless that is us. */
        for (int i = 0; i < 4; i++)
            gw[i] = ip[i] & mask[i];
        gw[3] |= 1;
        if (ip4_equal(gw, ip)) {
            gw[0] = gw[1] = gw[2] = gw[3] = 0;
            print_line("ip: note - no default gateway (subnet .1 is this IP); pass gw explicitly");
        }
    }
    if (!have_dns)
        for (int i = 0; i < 4; i++)
            dns[i] = gw[i];
    const char *why = NULL;
    if (!static_ip_valid(ip, mask, gw, dns, &why)) {
        char line[LINE_LEN];
        scopy(line, "ip: ");
        sappend(line, why ? why : "invalid static config");
        print_line(line);
        return;
    }
    for (int i = 0; i < 4; i++) {
        g_static_ip[i] = ip[i];
        g_static_mask[i] = mask[i];
        g_static_gw[i] = gw[i];
        g_static_dns[i] = dns[i];
    }
    g_ip_static = 1;
    int saved = fs_save_if_changed();
    if (apply_static_ip(1))
        print_static_summary("ip: static ");
    else {
        print_static_summary("ip: static saved (no device yet): ");
    }
    print_line(saved ? "ip: saved to FS.DAT - applied at boot instead of DHCP"
                     : "ip: WARNING could not save to FS.DAT (RAM only this boot)");
    if (ip4_is_zero(gw))
        print_line("ip: no gateway - only the local subnet is reachable");
}
static int dns_resolve(const char *name, u8 ip_out[4]);
static void do_ping(const char *arg)
{
    u8 target[4];
    if (!g_have_ip) {
        print_line("ping: no IP yet - run 'dhcp' or 'ip set <ip>[/24]'");
        return;
    }
    if (!parse_ip(arg, target)) {
        if (!dns_resolve(arg, target)) {
            print_line("ping: cannot resolve host (try 'dns example.com')");
            return;
        }
        char resolved[LINE_LEN];
        scopy(resolved, "ping: ");
        sappend(resolved, arg);
        sappend(resolved, " -> ");
        fmt_ip(resolved, LINE_LEN, target);
        print_line(resolved);
    }
    u8 icmp[32];
    icmp[0] = 8; icmp[1] = 0; icmp[2] = 0; icmp[3] = 0;
    icmp[4] = 0x4d; icmp[5] = 0x53; icmp[6] = 0; icmp[7] = 1;
    for (int i = 8; i < 32; i++) icmp[i] = (u8)i;
    u16 csum = ip_checksum(icmp, 32);
    icmp[2] = (u8)(csum >> 8); icmp[3] = (u8)csum;
    char line[LINE_LEN];
    scopy(line, "ping ");
    sappend(line, arg);
    sappend(line, " ...");
    print_line(line);
    if (!ip_send(target, 1, icmp, 32)) {
        print_line("ping: send/ARP failed");
        return;
    }
    static u8 buf[1600];
    for (int tries = 0; tries < 30; tries++) {
        int n = eth_recv(buf, sizeof(buf), 100);
        if (n < 14 + 20 + 8) continue;
        if (buf[12] != 0x08 || buf[13] != 0x00) continue;
        const u8 *ip = buf + 14;
        if (ip[9] != 1) continue;
        int ihl = (ip[0] & 0x0f) * 4;
        const u8 *reply = ip + ihl;
        if (reply[0] == 0 && reply[4] == 0x4d && reply[5] == 0x53) {
            scopy(line, "reply from ");
            fmt_ip(line, LINE_LEN, ip + 12);
            sappend(line, ": icmp_seq=1");
            print_line(line);
            return;
        }
    }
    print_line("ping: no reply");
}

static int dns_query(const u8 server[4], const char *name, u8 ip_out[4],
                     int timeout_ms)
{
    static u8 query[512];
    int o = 0;
    query[o++] = 0x4d; query[o++] = 0x53;
    query[o++] = 0x01; query[o++] = 0x00;
    query[o++] = 0; query[o++] = 1;
    query[o++] = 0; query[o++] = 0;
    query[o++] = 0; query[o++] = 0;
    query[o++] = 0; query[o++] = 0;
    const char *p = name;
    while (*p) {
        const char *dot = p;
        while (*dot && *dot != '.') dot++;
        int len = (int)(dot - p);
        if (len == 0 || len > 63)
            return 0;
        query[o++] = (u8)len;
        for (int i = 0; i < len; i++) query[o++] = (u8)p[i];
        p = *dot ? dot + 1 : dot;
    }
    query[o++] = 0;
    query[o++] = 0; query[o++] = 1;     /* A */
    query[o++] = 0; query[o++] = 1;     /* IN */
    if (!udp_send(server, 53053, 53, query, o))
        return 0;
    static u8 reply[1024];
    int n = udp_recv(53053, reply, sizeof(reply), NULL, timeout_ms);
    if (n < 12)
        return 0;
    if (reply[0] != 0x4d || reply[1] != 0x53)
        return 0;                       /* not our query */
    if (!(reply[2] & 0x80))
        return 0;                       /* not a response */
    if (reply[3] & 0x0f)
        return 0;                       /* rcode error */
    int qd = (reply[4] << 8) | reply[5];
    int an = (reply[6] << 8) | reply[7];
    int pos = 12;
    for (int i = 0; i < qd && pos < n; i++) {
        while (pos < n && reply[pos]) {
            if ((reply[pos] & 0xc0) == 0xc0) { pos += 1; break; }
            pos += reply[pos] + 1;
        }
        pos += 5;
    }
    for (int i = 0; i < an && pos + 10 <= n; i++) {
        if ((reply[pos] & 0xc0) == 0xc0) pos += 2;
        else {
            while (pos < n && reply[pos]) pos += reply[pos] + 1;
            pos += 1;
        }
        if (pos + 10 > n) break;
        int type = (reply[pos] << 8) | reply[pos + 1];
        int rdlen = (reply[pos + 8] << 8) | reply[pos + 9];
        pos += 10;
        if (type == 1 && rdlen == 4 && pos + 4 <= n) {
            for (int j = 0; j < 4; j++)
                ip_out[j] = reply[pos + j];
            return 1;
        }
        pos += rdlen;
    }
    return 0;
}
static int dns_resolve(const char *name, u8 ip_out[4])
{
    if (!g_have_ip)
        return 0;
    /* Candidates in order: DHCP DNS, secondary, gateway (many home
     * routers proxy DNS), then 1.1.1.1. Zero/duplicate entries skip. */
    static const u8 fallback[4] = {1, 1, 1, 1};
    const u8 *candidates[4] = {g_dns, g_dns2, g_gateway, fallback};
    for (int c = 0; c < 4; c++) {
        const u8 *server = candidates[c];
        if (!(server[0] || server[1] || server[2] || server[3]))
            continue;
        int dup = 0;
        for (int k = 0; k < c; k++) {
            int same = 1;
            for (int i = 0; i < 4; i++)
                if (candidates[k][i] != server[i])
                    same = 0;
            if (same)
                dup = 1;
        }
        if (dup)
            continue;
        int attempts = c == 0 ? 2 : 1;
        for (int a = 0; a < attempts; a++)
            if (dns_query(server, name, ip_out, c == 0 ? 2000 : 1200))
                return 1;
    }
    return 0;
}

static void do_dns(const char *name)
{
    if (!g_have_ip) {
        print_line("dns: no IP yet - run 'dhcp' or 'ip set <ip>[/24]'");
        return;
    }
    char qline[LINE_LEN];
    scopy(qline, "dns: querying ");
    if (g_dns[0] || g_dns[1] || g_dns[2] || g_dns[3])
        fmt_ip(qline, LINE_LEN, g_dns);
    else
        sappend(qline, "1.1.1.1 (no DNS from DHCP)");
    sappend(qline, " for ");
    sappend(qline, name);
    sappend(qline, " ...");
    print_line(qline);
    u8 ip[4];
    if (!dns_resolve(name, ip)) {
        print_line("dns: no reply / no A record (tried DHCP DNS, gateway, 1.1.1.1)");
        return;
    }
    char line[LINE_LEN];
    scopy(line, name);
    sappend(line, " -> ");
    fmt_ip(line, LINE_LEN, ip);
    print_line(line);
}

/* --- TCP client + tiny HTTP text browser -------------------------------- */
static int dns_resolve(const char *name, u8 ip_out[4]);

static u16 tcp_checksum(const u8 src[4], const u8 dst[4],
                        const u8 *segment, int len)
{
    u32 sum = 0;
    for (int i = 0; i < 4; i += 2) {
        sum += (u32)((src[i] << 8) | src[i + 1]);
        sum += (u32)((dst[i] << 8) | dst[i + 1]);
    }
    sum += 6 + (u32)len;
    for (int i = 0; i + 1 < len; i += 2)
        sum += (u32)((segment[i] << 8) | segment[i + 1]);
    if (len & 1)
        sum += (u32)(segment[len - 1] << 8);
    while (sum >> 16)
        sum = (sum & 0xffff) + (sum >> 16);
    return (u16)~sum;
}

static int tcp_send_segment(const u8 dst_ip[4], u16 src_port, u16 dst_port,
                            u32 seq, u32 ack, u8 flags,
                            const u8 *payload, int len)
{
    static u8 segment[1600];
    int syn = (flags & 0x02) && len == 0;
    int hdr = syn ? 24 : 20;            /* SYN carries an MSS option */
    int total = hdr + len;
    if (total > (int)sizeof(segment))
        return 0;
    segment[0] = (u8)(src_port >> 8); segment[1] = (u8)src_port;
    segment[2] = (u8)(dst_port >> 8); segment[3] = (u8)dst_port;
    segment[4] = (u8)(seq >> 24); segment[5] = (u8)(seq >> 16);
    segment[6] = (u8)(seq >> 8); segment[7] = (u8)seq;
    segment[8] = (u8)(ack >> 24); segment[9] = (u8)(ack >> 16);
    segment[10] = (u8)(ack >> 8); segment[11] = (u8)ack;
    segment[12] = (u8)(hdr << 2);
    if (syn) {
        segment[20] = 2; segment[21] = 4;       /* MSS */
        segment[22] = 0x05; segment[23] = 0xb4; /* 1460 */
    }
    segment[13] = flags;
    segment[14] = 0xfa; segment[15] = 0xf0;     /* window 64240 */
    segment[16] = 0; segment[17] = 0;
    segment[18] = 0; segment[19] = 0;
    for (int i = 0; i < len; i++)
        segment[hdr + i] = payload[i];
    u16 csum = tcp_checksum(g_ip, dst_ip, segment, total);
    segment[16] = (u8)(csum >> 8);
    segment[17] = (u8)csum;
    return ip_send(dst_ip, 6, segment, total);
}

/* Receive one TCP segment for our port. Returns payload length or -1. */
static int tcp_recv_segment(u16 our_port, u8 *out, int cap,
                            u32 *seq_out, u8 *flags_out, int timeout_ms)
{
    static u8 buf[1600];
    for (int waited = 0; waited < timeout_ms; waited += 10) {
        int n = eth_recv(buf, sizeof(buf), 10);
        if (n < 14 + 20 + 20)
            continue;
        if (buf[12] != 0x08 || buf[13] != 0x00)
            continue;
        const u8 *ip = buf + 14;
        if ((ip[0] >> 4) != 4 || ip[9] != 6)
            continue;
        int ihl = (ip[0] & 0x0f) * 4;
        int ip_total = (ip[2] << 8) | ip[3];
        const u8 *tcp = ip + ihl;
        int dst_port = (tcp[2] << 8) | tcp[3];
        if (dst_port != our_port)
            continue;
        int tcp_hlen = (tcp[12] >> 4) * 4;
        int payload = ip_total - ihl - tcp_hlen;
        if (payload < 0) payload = 0;
        if (seq_out)
            *seq_out = ((u32)tcp[4] << 24) | ((u32)tcp[5] << 16) |
                       ((u32)tcp[6] << 8) | tcp[7];
        if (flags_out)
            *flags_out = tcp[13];
        int copy = payload < cap ? payload : cap;
        for (int i = 0; i < copy; i++)
            out[i] = tcp[tcp_hlen + i];
        return copy;
    }
    return -1;
}

static int ci_starts(const char *s, const char *prefix);
static int hex_val(char c);
static char g_http_buf[10485760];
/* 1 when headers + Content-Length body (or the final chunk) arrived. */
static int http_response_complete(const char *buf, int total)
{
    int header_end = -1;
    long content_length = -1;
    int chunked = 0;
    for (int i = 0; i + 3 < total; i++) {
        if (buf[i] == '\r' && buf[i + 1] == '\n' &&
            buf[i + 2] == '\r' && buf[i + 3] == '\n') {
            header_end = i + 4;
            break;
        }
    }
    if (header_end < 0)
        return 0;
    for (int i = 0; i < header_end; i++) {
        if ((i == 0 || buf[i - 1] == '\n') &&
            ci_starts(buf + i, "Content-Length:")) {
            const char *q = buf + i + 15;
            while (*q == ' ')
                q++;
            content_length = 0;
            while (*q >= '0' && *q <= '9')
                content_length = content_length * 10 + (*q++ - '0');
        }
        if ((i == 0 || buf[i - 1] == '\n') &&
            ci_starts(buf + i, "Transfer-Encoding:") &&
            ci_starts(buf + i + 18, " chunked"))
            chunked = 1;
    }
    if (content_length >= 0)
        return total >= header_end + content_length;
    if (chunked && total >= 5) {
        const char *tail = buf + total - 5;
        if (tail[0] == '0' && tail[1] == '\r' && tail[2] == '\n' &&
            tail[3] == '\r' && tail[4] == '\n')
            return 1;
    }
    return 0;
}



/* --- cookie jar (session only, RAM) -----------------------------------
 * RFC 6265 subset: Set-Cookie parsing, Domain (host-only vs subdomain),
 * Path, Secure, Max-Age (<=0 deletes). Expires dates are not parsed;
 * cookies live until reboot, which is enough for login sessions while
 * the machine stays on. HttpOnly/SameSite need no client action here. */
#define COOKIE_MAX 64
typedef struct {
    char domain[80];
    char name[64];
    char value[512];
    char path[128];
    u8 secure;
    u8 host_only;
    u8 used;
} cookie_entry;
static cookie_entry g_cookies[COOKIE_MAX];
static char ck_lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}
static int ck_ci_equal(const char *a, const char *b)
{
    while (*a && *b) {
        if (ck_lower(*a) != ck_lower(*b))
            return 0;
        a++; b++;
    }
    return *a == *b;
}
static int ck_domain_match(const char *host, const char *domain,
                           int host_only)
{
    if (ck_ci_equal(host, domain))
        return 1;
    if (host_only)
        return 0;
    int hl = slen(host), dl = slen(domain);
    if (hl <= dl || host[hl - dl - 1] != '.')
        return 0;
    return ck_ci_equal(host + hl - dl, domain);
}
static int ck_path_match(const char *req_path, const char *cookie_path)
{
    /* compare against the path part only (drop ?query) */
    int rl = 0;
    while (req_path[rl] && req_path[rl] != '?')
        rl++;
    int cl = slen(cookie_path);
    if (rl < cl)
        return 0;
    for (int i = 0; i < cl; i++)
        if (req_path[i] != cookie_path[i])
            return 0;
    if (rl == cl || cookie_path[cl - 1] == '/')
        return 1;
    return req_path[cl] == '/';
}
/* Build "Cookie: a=b; c=d\r\n" for this request, or "" if none match. */
static void cookie_header(const char *host, const char *path,
                          int is_https, char *out, int cap)
{
    out[0] = 0;
    int any = 0;
    for (int i = 0; i < COOKIE_MAX; i++) {
        cookie_entry *c = &g_cookies[i];
        if (!c->used)
            continue;
        if (c->secure && !is_https)
            continue;
        if (!ck_domain_match(host, c->domain, c->host_only))
            continue;
        if (!ck_path_match(path, c->path))
            continue;
        if (!any) {
            append_bounded(out, cap, "Cookie: ");
            any = 1;
        } else {
            append_bounded(out, cap, "; ");
        }
        append_bounded(out, cap, c->name);
        append_bounded(out, cap, "=");
        append_bounded(out, cap, c->value);
    }
    if (any)
        append_bounded(out, cap, "\r\n");
}
static void ck_trim_copy(char *dst, int cap, const char *src, int len)
{
    while (len > 0 && (src[0] == ' ' || src[0] == '\t')) {
        src++; len--;
    }
    while (len > 0 && (src[len - 1] == ' ' || src[len - 1] == '\t' ||
                       src[len - 1] == '\r' || src[len - 1] == '\n'))
        len--;
    if (len >= cap)
        len = cap - 1;
    for (int i = 0; i < len; i++)
        dst[i] = src[i];
    dst[len] = 0;
}
static void cookie_store_one(const char *line, const char *host,
                             const char *req_path, int is_https)
{
    /* first pair: name=value */
    const char *semi = line;
    while (*semi && *semi != ';' && *semi != '\r' && *semi != '\n')
        semi++;
    const char *eq = line;
    while (eq < semi && *eq != '=')
        eq++;
    if (eq >= semi)
        return;
    char name[64], value[512];
    ck_trim_copy(name, sizeof(name), line, (int)(eq - line));
    ck_trim_copy(value, sizeof(value), eq + 1, (int)(semi - eq - 1));
    if (!name[0])
        return;
    if (value[0] == '"' && slen(value) >= 2 &&
        value[slen(value) - 1] == '"') {
        value[slen(value) - 1] = 0;
        for (int i = 0; value[i]; i++)
            value[i] = value[i + 1];
    }
    char domain[80], path[128];
    copy_bounded(domain, sizeof(domain), host);
    /* default-path: directory of the request path */
    copy_bounded(path, sizeof(path), "/");
    {
        int last = -1;
        for (int i = 0; req_path[i] && req_path[i] != '?'; i++)
            if (req_path[i] == '/')
                last = i;
        if (last > 0)
            ck_trim_copy(path, sizeof(path), req_path, last);
    }
    int host_only = 1, secure = 0;
    long max_age = 1;
    const char *p = semi;
    while (*p == ';') {
        p++;
        const char *end = p;
        while (*end && *end != ';' && *end != '\r' && *end != '\n')
            end++;
        const char *ae = p;
        while (ae < end && *ae != '=')
            ae++;
        char aname[32], aval[160];
        ck_trim_copy(aname, sizeof(aname), p, (int)(ae - p));
        aval[0] = 0;
        if (ae < end)
            ck_trim_copy(aval, sizeof(aval), ae + 1,
                         (int)(end - ae - 1));
        if (ck_ci_equal(aname, "domain") && aval[0]) {
            const char *d = aval[0] == '.' ? aval + 1 : aval;
            /* a site may only set cookies for itself / a parent */
            if (!ck_domain_match(host, d, 0))
                return;
            copy_bounded(domain, sizeof(domain), d);
            host_only = 0;
        } else if (ck_ci_equal(aname, "path") && aval[0] == '/') {
            copy_bounded(path, sizeof(path), aval);
        } else if (ck_ci_equal(aname, "secure")) {
            secure = 1;
        } else if (ck_ci_equal(aname, "max-age") && aval[0]) {
            long v = 0;
            int neg = 0, any_digit = 0;
            const char *q = aval;
            if (*q == '-') { neg = 1; q++; }
            while (*q >= '0' && *q <= '9') {
                v = v * 10 + (*q++ - '0');
                any_digit = 1;
            }
            if (any_digit)
                max_age = neg ? -v : v;
        }
        p = end;
    }
    for (int i = 0; domain[i]; i++)
        domain[i] = ck_lower(domain[i]);
    if (secure && !is_https && !ck_ci_equal(host, "localhost") &&
        !seq(host, "127.0.0.1"))
        return;                 /* Secure cookies need HTTPS */
    int slot = -1, free_slot = -1;
    for (int i = 0; i < COOKIE_MAX; i++) {
        cookie_entry *c = &g_cookies[i];
        if (!c->used) {
            if (free_slot < 0)
                free_slot = i;
            continue;
        }
        if (seq(c->name, name) && ck_ci_equal(c->domain, domain) &&
            seq(c->path, path))
            slot = i;
    }
    if (max_age <= 0) {
        if (slot >= 0)
            g_cookies[slot].used = 0;
        return;
    }
    if (slot < 0)
        slot = free_slot;
    if (slot < 0) {             /* jar full: evict round-robin */
        static int evict;
        slot = evict;
        evict = (evict + 1) % COOKIE_MAX;
    }
    cookie_entry *c = &g_cookies[slot];
    copy_bounded(c->domain, sizeof(c->domain), domain);
    copy_bounded(c->name, sizeof(c->name), name);
    copy_bounded(c->value, sizeof(c->value), value);
    copy_bounded(c->path, sizeof(c->path), path);
    c->secure = (u8)secure;
    c->host_only = (u8)host_only;
    c->used = 1;
}
static void cookie_store_headers(const char *buf, int total,
                                 const char *host, const char *path,
                                 int is_https)
{
    int header_end = total;
    for (int i = 0; i + 3 < total; i++) {
        if (buf[i] == '\r' && buf[i + 1] == '\n' &&
            buf[i + 2] == '\r' && buf[i + 3] == '\n') {
            header_end = i;
            break;
        }
    }
    for (int i = 0; i < header_end; i++) {
        if ((i == 0 || buf[i - 1] == '\n') &&
            ci_starts(buf + i, "Set-Cookie:")) {
            const char *v = buf + i + 11;
            while (*v == ' ')
                v++;
            /* cookie_store_one stops at CR/LF/; itself, but the
             * value must not run past the header block */
            char line[1024];
            int li = 0;
            while (v + li < buf + header_end && v[li] != '\r' &&
                   v[li] != '\n' && li < (int)sizeof(line) - 1) {
                line[li] = v[li];
                li++;
            }
            line[li] = 0;
            cookie_store_one(line, host, path, is_https);
        }
    }
}

/* Build one HTTP request. post_body != NULL means POST with an
 * application/x-www-form-urlencoded body (form submission); NULL is a
 * plain GET. Pure string work so tools/form_test.c can verify it. */
static void build_http_request(char *request, int cap, int is_https,
                               const char *host, const char *path,
                               const char *post_body, const char *referer)
{
    copy_bounded(request, cap, post_body ? "POST " : "GET ");
    append_bounded(request, cap, path);
    append_bounded(request, cap, is_https ? " HTTP/1.1\r\nHost: "
                                          : " HTTP/1.0\r\nHost: ");
    append_bounded(request, cap, host);
    append_bounded(request, cap,
                   "\r\nUser-Agent: Mozilla/5.0 (compatible; "
                   "MASSANGO-Browser/1.15.18)\r\n"
                   "Accept: text/html,application/xhtml+xml,image/png,"
                   "image/jpeg,image/gif,text/plain;q=0.8,*/*;q=0.5\r\n"
                   "Accept-Language: ja,en;q=0.8\r\n"
                   "Accept-Encoding: identity\r\n"
                   "Connection: close\r\n");
    if (referer && referer[0] &&
        (ci_starts(referer, "http://") || ci_starts(referer, "https://"))) {
        append_bounded(request, cap, "Referer: ");
        append_bounded(request, cap, referer);
        append_bounded(request, cap, "\r\n");
    }
    {
        char ck[2048];
        cookie_header(host, path, is_https, ck, sizeof(ck));
        append_bounded(request, cap, ck);
    }
    if (post_body) {
        append_bounded(request, cap, "Origin: ");
        append_bounded(request, cap, is_https ? "https://" : "http://");
        append_bounded(request, cap, host);
        append_bounded(request, cap,
                       "\r\nContent-Type: "
                       "application/x-www-form-urlencoded\r\n"
                       "Content-Length: ");
        fmt_num(request, cap, slen(post_body));
        append_bounded(request, cap, "\r\n");
    }
    append_bounded(request, cap, "\r\n");
    if (post_body)
        append_bounded(request, cap, post_body);
}
/* 307/308 keep method+body; 301/302/303 turn a POST into a GET. */
static int redirect_keeps_post(int status_code)
{
    return status_code == 307 || status_code == 308;
}
static int form_method_is_post(const char *method)
{
    return method && ci_starts(method, "post") &&
           (method[4] == 0 || method[4] == ' ' || method[4] == '\t');
}

static int http_request(const u8 dst_ip[4], u16 dst_port,
                        const char *host, const char *path,
                        const char *post_body, const char *referer)
{
    static u16 next_port = 40000;
    u16 src_port = next_port++;
    u32 seq = 0x4d530001u;
    u32 ack = 0;
    u8 payload[1600];
    u32 peer_seq = 0;
    u8 flags = 0;
    int got_synack = 0;
    for (int tries = 0; tries < 6 && !got_synack; tries++) {
        if (tries % 2 == 0 &&
            !tcp_send_segment(dst_ip, src_port, dst_port, seq, 0, 0x02,
                              NULL, 0)) {
            print_line("browser: connect send failed");
            return -1;
        }
        int n = tcp_recv_segment(src_port, payload, sizeof(payload),
                                 &peer_seq, &flags, 1000);
        if (n >= 0 && (flags & 0x12) == 0x12)
            got_synack = 1;
        else if (n >= 0 && (flags & 0x04)) {
            print_line("browser: connection refused");
            return -1;
        }
    }
    if (!got_synack) {
        print_line("browser: connect timeout");
        return -1;
    }
    seq += 1;
    ack = peer_seq + 1;
    tcp_send_segment(dst_ip, src_port, dst_port, seq, ack, 0x10, NULL, 0);

    static char request[4096];
    build_http_request(request, sizeof(request), 0, host, path,
                       post_body, referer);
    int req_len = slen(request);
    tcp_send_segment(dst_ip, src_port, dst_port, seq, ack, 0x18,
                     (const u8 *)request, req_len);
    seq += (u32)req_len;

    int total = 0;
    int resent = 0;
    for (int idle = 0; idle < 8;) {
        int n = tcp_recv_segment(src_port, payload, sizeof(payload),
                                 &peer_seq, &flags, 1000);
        if (n < 0) {
            idle++;
            if (total > 0 && idle >= 3)
                break;
            if (total == 0 && !resent && idle >= 2) {
                /* Request may have been lost: send it once more. */
                resent = 1;
                tcp_send_segment(dst_ip, src_port, dst_port,
                                 seq - (u32)req_len, ack, 0x18,
                                 (const u8 *)request, req_len);
            }
            continue;
        }
        if (flags & 0x04)
            break;
        if (n > 0 && peer_seq > ack) {
            /* Out of order: drop and dup-ACK so the peer retransmits
             * the missing segment instead of corrupting the stream. */
            tcp_send_segment(dst_ip, src_port, dst_port, seq, ack, 0x10,
                             NULL, 0);
            continue;
        }
        idle = 0;
        int offset = 0;
        if (n > 0 && peer_seq < ack)
            offset = (int)(ack - peer_seq);     /* duplicate prefix */
        if (offset < n) {
            int copy = n - offset;
            if (total + copy >= (int)sizeof(g_http_buf) - 1)
                copy = (int)sizeof(g_http_buf) - 1 - total;
            for (int i = 0; i < copy; i++)
                g_http_buf[total + i] = (char)payload[offset + i];
            total += copy;
            ack = peer_seq + (u32)n;
            tcp_send_segment(dst_ip, src_port, dst_port, seq, ack, 0x10,
                             NULL, 0);
            if (http_response_complete(g_http_buf, total))
                break;
        }
        if ((flags & 0x01) && peer_seq + (u32)n <= ack) {   /* FIN */
            ack = peer_seq + (u32)n + 1;
            tcp_send_segment(dst_ip, src_port, dst_port, seq, ack, 0x11,
                             NULL, 0);
            break;
        }
    }
    g_http_buf[total] = 0;
    cookie_store_headers(g_http_buf, total, host, path, 0);
    return total;
}

static int http_get(const u8 dst_ip[4], u16 dst_port,
                    const char *host, const char *path)
{
    return http_request(dst_ip, dst_port, host, path, NULL, NULL);
}

/* --- crypto for TLS 1.3: SHA-256, HMAC/HKDF, AES-GCM, X25519 ----------- */
typedef unsigned __int128 u128;
static u32 rotr32(u32 x, int n) { return (x >> n) | (x << (32 - n)); }

typedef struct { u32 h[8]; u64 len; u8 buf[64]; int buflen; } sha256_ctx;
static const u32 sha256_k[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};
static void sha256_block(sha256_ctx *c, const u8 *p)
{
    u32 w[64];
    for (int i = 0; i < 16; i++)
        w[i] = ((u32)p[i*4] << 24) | ((u32)p[i*4+1] << 16) |
               ((u32)p[i*4+2] << 8) | p[i*4+3];
    for (int i = 16; i < 64; i++) {
        u32 s0 = rotr32(w[i-15],7) ^ rotr32(w[i-15],18) ^ (w[i-15] >> 3);
        u32 s1 = rotr32(w[i-2],17) ^ rotr32(w[i-2],19) ^ (w[i-2] >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    u32 a=c->h[0],b=c->h[1],d=c->h[3],e=c->h[4],f=c->h[5],g=c->h[6],h=c->h[7],cc=c->h[2];
    for (int i = 0; i < 64; i++) {
        u32 S1 = rotr32(e,6) ^ rotr32(e,11) ^ rotr32(e,25);
        u32 ch = (e & f) ^ (~e & g);
        u32 t1 = h + S1 + ch + sha256_k[i] + w[i];
        u32 S0 = rotr32(a,2) ^ rotr32(a,13) ^ rotr32(a,22);
        u32 maj = (a & b) ^ (a & cc) ^ (b & cc);
        u32 t2 = S0 + maj;
        h=g; g=f; f=e; e=d+t1; d=cc; cc=b; b=a; a=t1+t2;
    }
    c->h[0]+=a; c->h[1]+=b; c->h[2]+=cc; c->h[3]+=d;
    c->h[4]+=e; c->h[5]+=f; c->h[6]+=g; c->h[7]+=h;
}
static void sha256_init(sha256_ctx *c)
{
    static const u32 h0[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                              0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    for (int i = 0; i < 8; i++) c->h[i] = h0[i];
    c->len = 0; c->buflen = 0;
}
static void sha256_update(sha256_ctx *c, const u8 *data, int len)
{
    c->len += (u64)len;
    while (len > 0) {
        int take = 64 - c->buflen;
        if (take > len) take = len;
        for (int i = 0; i < take; i++) c->buf[c->buflen + i] = data[i];
        c->buflen += take;
        data += take;
        len -= take;
        if (c->buflen == 64) {
            sha256_block(c, c->buf);
            c->buflen = 0;
        }
    }
}
static void sha256_final(sha256_ctx *c, u8 out[32])
{
    u64 bits = c->len * 8;
    u8 pad = 0x80;
    sha256_update(c, &pad, 1);
    u8 zero = 0;
    while (c->buflen != 56)
        sha256_update(c, &zero, 1);
    u8 lenbuf[8];
    for (int i = 0; i < 8; i++) lenbuf[i] = (u8)(bits >> (56 - i * 8));
    /* update without counting length again: feed manually */
    for (int i = 0; i < 8; i++) c->buf[c->buflen++] = lenbuf[i];
    sha256_block(c, c->buf);
    for (int i = 0; i < 8; i++) {
        out[i*4] = (u8)(c->h[i] >> 24);
        out[i*4+1] = (u8)(c->h[i] >> 16);
        out[i*4+2] = (u8)(c->h[i] >> 8);
        out[i*4+3] = (u8)c->h[i];
    }
}
static void sha256(const u8 *data, int len, u8 out[32])
{
    sha256_ctx c;
    sha256_init(&c);
    sha256_update(&c, data, len);
    sha256_final(&c, out);
}
static void hmac_sha256(const u8 *key, int key_len,
                        const u8 *data, int len, u8 out[32])
{
    u8 k[64], pad[64];
    for (int i = 0; i < 64; i++) k[i] = 0;
    if (key_len > 64) sha256(key, key_len, k);
    else for (int i = 0; i < key_len; i++) k[i] = key[i];
    sha256_ctx c;
    sha256_init(&c);
    for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x36;
    sha256_update(&c, pad, 64);
    sha256_update(&c, data, len);
    u8 inner[32];
    sha256_final(&c, inner);
    sha256_init(&c);
    for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x5c;
    sha256_update(&c, pad, 64);
    sha256_update(&c, inner, 32);
    sha256_final(&c, out);
}
static void hkdf_extract(const u8 *salt, int salt_len,
                         const u8 *ikm, int ikm_len, u8 out[32])
{
    static const u8 zeros[32] = {0};
    if (!salt) { salt = zeros; salt_len = 32; }
    hmac_sha256(salt, salt_len, ikm, ikm_len, out);
}
static void hkdf_expand(const u8 prk[32], const u8 *info, int info_len,
                        u8 *out, int out_len)
{
    u8 t[32];
    int done = 0;
    u8 counter = 1;
    while (done < out_len) {
        u8 buf[512];
        int o = 0;
        if (done > 0) {
            for (int i = 0; i < 32; i++) buf[o++] = t[i];
        }
        for (int i = 0; i < info_len && o < 500; i++) buf[o++] = info[i];
        buf[o++] = counter++;
        hmac_sha256(prk, 32, buf, o, t);
        int take = out_len - done;
        if (take > 32) take = 32;
        for (int i = 0; i < take; i++) out[done + i] = t[i];
        done += take;
    }
}
static void hkdf_expand_label(const u8 secret[32], const char *label,
                              const u8 *context, int context_len,
                              u8 *out, int out_len)
{
    u8 info[128];
    int o = 0;
    info[o++] = (u8)(out_len >> 8);
    info[o++] = (u8)out_len;
    int label_len = 6 + slen(label);
    info[o++] = (u8)label_len;
    const char *prefix = "tls13 ";
    for (int i = 0; i < 6; i++) info[o++] = (u8)prefix[i];
    for (int i = 0; label[i]; i++) info[o++] = (u8)label[i];
    info[o++] = (u8)context_len;
    for (int i = 0; i < context_len; i++) info[o++] = context[i];
    hkdf_expand(secret, info, o, out, out_len);
}
static void derive_secret(const u8 secret[32], const char *label,
                          const u8 transcript_hash[32], u8 out[32])
{
    hkdf_expand_label(secret, label, transcript_hash, 32, out, 32);
}

/* AES-128 */
static const u8 aes_sbox[256] = {
0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
};
static u8 xtime(u8 x) { return (u8)((x << 1) ^ ((x & 0x80) ? 0x1b : 0)); }
static void aes128_encrypt(const u8 key[16], const u8 in[16], u8 out[16])
{
    u8 rk[176];
    for (int i = 0; i < 16; i++) rk[i] = key[i];
    static const u8 rcon[10] = {1,2,4,8,16,32,64,128,27,54};
    for (int i = 4; i < 44; i++) {
        u8 t[4] = {rk[(i-1)*4], rk[(i-1)*4+1], rk[(i-1)*4+2], rk[(i-1)*4+3]};
        if (i % 4 == 0) {
            u8 tmp = t[0];
            t[0] = aes_sbox[t[1]] ^ rcon[i/4 - 1];
            t[1] = aes_sbox[t[2]];
            t[2] = aes_sbox[t[3]];
            t[3] = aes_sbox[tmp];
        }
        for (int j = 0; j < 4; j++)
            rk[i*4+j] = rk[(i-4)*4+j] ^ t[j];
    }
    u8 s[16];
    for (int i = 0; i < 16; i++) s[i] = in[i] ^ rk[i];
    for (int round = 1; round <= 10; round++) {
        for (int i = 0; i < 16; i++) s[i] = aes_sbox[s[i]];
        u8 t[16];
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 4; c++)
                t[c*4+r] = s[((c+r)%4)*4+r];
        for (int i = 0; i < 16; i++) s[i] = t[i];
        if (round < 10) {
            for (int c = 0; c < 4; c++) {
                u8 *a = s + c*4;
                u8 a0=a[0],a1=a[1],a2=a[2],a3=a[3];
                a[0] = xtime(a0) ^ (xtime(a1)^a1) ^ a2 ^ a3;
                a[1] = a0 ^ xtime(a1) ^ (xtime(a2)^a2) ^ a3;
                a[2] = a0 ^ a1 ^ xtime(a2) ^ (xtime(a3)^a3);
                a[3] = (xtime(a0)^a0) ^ a1 ^ a2 ^ xtime(a3);
            }
        }
        for (int i = 0; i < 16; i++) s[i] ^= rk[round*16+i];
    }
    for (int i = 0; i < 16; i++) out[i] = s[i];
}

/* AES-128-GCM */
static void ghash_mul(u8 x[16], const u8 h[16])
{
    u8 z[16] = {0};
    u8 v[16];
    for (int i = 0; i < 16; i++) v[i] = h[i];
    for (int i = 0; i < 16; i++) {
        for (int bit = 7; bit >= 0; bit--) {
            if ((x[i] >> bit) & 1)
                for (int j = 0; j < 16; j++) z[j] ^= v[j];
            int lsb = v[15] & 1;
            for (int j = 15; j > 0; j--)
                v[j] = (u8)((v[j] >> 1) | ((v[j-1] & 1) << 7));
            v[0] >>= 1;
            if (lsb) v[0] ^= 0xe1;
        }
    }
    for (int i = 0; i < 16; i++) x[i] = z[i];
}
static void gcm_crypt(const u8 key[16], const u8 nonce[12],
                      const u8 *aad, int aad_len,
                      const u8 *in, int len, u8 *out, u8 tag[16], int encrypt)
{
    u8 h[16], j0[16], s[16] = {0};
    u8 zero[16] = {0};
    aes128_encrypt(key, zero, h);
    for (int i = 0; i < 12; i++) j0[i] = nonce[i];
    j0[12] = 0; j0[13] = 0; j0[14] = 0; j0[15] = 1;
    /* GHASH over AAD and ciphertext */
    const u8 *ct = encrypt ? out : in;
    for (int pass = 0; pass < 2; pass++) {
        const u8 *data = pass == 0 ? aad : ct;
        int dlen = pass == 0 ? aad_len : len;
        if (pass == 1 && encrypt) {
            /* need ciphertext first: do CTR below before GHASH pass 1 */
        }
        if (pass == 0) {
            for (int off = 0; off < dlen; off += 16) {
                for (int i = 0; i < 16 && off + i < dlen; i++)
                    s[i] ^= data[off + i];
                ghash_mul(s, h);
            }
        }
    }
    /* CTR encryption starting at counter 2 */
    u8 counter[16];
    for (int i = 0; i < 16; i++) counter[i] = j0[i];
    for (int off = 0; off < len; off += 16) {
        u32 ctr = ((u32)counter[12] << 24) | ((u32)counter[13] << 16) |
                  ((u32)counter[14] << 8) | counter[15];
        ctr++;
        counter[12] = (u8)(ctr >> 24); counter[13] = (u8)(ctr >> 16);
        counter[14] = (u8)(ctr >> 8); counter[15] = (u8)ctr;
        u8 keystream[16];
        aes128_encrypt(key, counter, keystream);
        for (int i = 0; i < 16 && off + i < len; i++)
            out[off + i] = in[off + i] ^ keystream[i];
    }
    for (int off = 0; off < len; off += 16) {
        for (int i = 0; i < 16 && off + i < len; i++)
            s[i] ^= ct[off + i];
        ghash_mul(s, h);
    }
    u8 lenblock[16] = {0};
    u64 aad_bits = (u64)aad_len * 8, ct_bits = (u64)len * 8;
    for (int i = 0; i < 8; i++) {
        lenblock[i] = (u8)(aad_bits >> (56 - i * 8));
        lenblock[8 + i] = (u8)(ct_bits >> (56 - i * 8));
    }
    for (int i = 0; i < 16; i++) s[i] ^= lenblock[i];
    ghash_mul(s, h);
    u8 ej0[16];
    aes128_encrypt(key, j0, ej0);
    for (int i = 0; i < 16; i++) tag[i] = s[i] ^ ej0[i];
}

/* X25519, radix-51 field arithmetic */
typedef u64 fe[5];
static void fe_copy(fe out, const fe in) { for (int i = 0; i < 5; i++) out[i] = in[i]; }
static void fe_0(fe out) { for (int i = 0; i < 5; i++) out[i] = 0; }
static void fe_1(fe out) { fe_0(out); out[0] = 1; }
static void fe_add(fe out, const fe a, const fe b)
{ for (int i = 0; i < 5; i++) out[i] = a[i] + b[i]; }
static void fe_sub(fe out, const fe a, const fe b)
{
    static const u64 two_p[5] = {
        0xffffffffffffffdaULL, 0xffffffffffffffffULL, 0xffffffffffffffffULL,
        0xffffffffffffffffULL, 0xffffffffffffffffULL
    };
    /* 2p in radix51 is not simply that; use limb-wise +2^52ish offsets */
    (void)two_p;
    out[0] = a[0] + 0x000fffffffffffdaULL - b[0];
    for (int i = 1; i < 5; i++)
        out[i] = a[i] + 0x000ffffffffffffeULL - b[i];
}
static void fe_carry(fe h)
{
    u64 c;
    c = h[0] >> 51; h[1] += c; h[0] &= (1ULL << 51) - 1;
    c = h[1] >> 51; h[2] += c; h[1] &= (1ULL << 51) - 1;
    c = h[2] >> 51; h[3] += c; h[2] &= (1ULL << 51) - 1;
    c = h[3] >> 51; h[4] += c; h[3] &= (1ULL << 51) - 1;
    c = h[4] >> 51; h[0] += c * 19; h[4] &= (1ULL << 51) - 1;
    c = h[0] >> 51; h[1] += c; h[0] &= (1ULL << 51) - 1;
}
static void fe_mul(fe out, const fe a_in, const fe b_in)
{
    fe a, b;
    fe_copy(a, a_in); fe_copy(b, b_in);
    fe_carry(a); fe_carry(a);
    fe_carry(b); fe_carry(b);
    u128 s0,s1,s2,s3,s4;
    u64 b1_19 = b[1] * 19, b2_19 = b[2] * 19, b3_19 = b[3] * 19, b4_19 = b[4] * 19;
    s0 = (u128)a[0]*b[0] + (u128)a[1]*b4_19 + (u128)a[2]*b3_19 + (u128)a[3]*b2_19 + (u128)a[4]*b1_19;
    s1 = (u128)a[0]*b[1] + (u128)a[1]*b[0] + (u128)a[2]*b4_19 + (u128)a[3]*b3_19 + (u128)a[4]*b2_19;
    s2 = (u128)a[0]*b[2] + (u128)a[1]*b[1] + (u128)a[2]*b[0] + (u128)a[3]*b4_19 + (u128)a[4]*b3_19;
    s3 = (u128)a[0]*b[3] + (u128)a[1]*b[2] + (u128)a[2]*b[1] + (u128)a[3]*b[0] + (u128)a[4]*b4_19;
    s4 = (u128)a[0]*b[4] + (u128)a[1]*b[3] + (u128)a[2]*b[2] + (u128)a[3]*b[1] + (u128)a[4]*b[0];
    u64 c;
    c = (u64)(s0 >> 51); out[0] = (u64)s0 & ((1ULL << 51) - 1); s1 += c;
    c = (u64)(s1 >> 51); out[1] = (u64)s1 & ((1ULL << 51) - 1); s2 += c;
    c = (u64)(s2 >> 51); out[2] = (u64)s2 & ((1ULL << 51) - 1); s3 += c;
    c = (u64)(s3 >> 51); out[3] = (u64)s3 & ((1ULL << 51) - 1); s4 += c;
    c = (u64)(s4 >> 51); out[4] = (u64)s4 & ((1ULL << 51) - 1);
    out[0] += c * 19;
    c = out[0] >> 51; out[1] += c; out[0] &= (1ULL << 51) - 1;
}
static void fe_sq(fe out, const fe a) { fe_mul(out, a, a); }
static void fe_invert(fe out, const fe z)
{
    /* z^(p-2), p-2 = 2^255-21: bits 5..254 and 0,1,3 set */
    fe result;
    fe_1(result);
    for (int t = 254; t >= 0; t--) {
        fe_sq(result, result);
        if (t >= 5 || t == 0 || t == 1 || t == 3)
            fe_mul(result, result, z);
    }
    fe_copy(out, result);
}
static void fe_cswap(fe a, fe b, u64 swap)
{
    u64 mask = ~swap + 1;
    for (int i = 0; i < 5; i++) {
        u64 x = mask & (a[i] ^ b[i]);
        a[i] ^= x;
        b[i] ^= x;
    }
}
static void fe_frombytes(fe out, const u8 s[32])
{
    fe_0(out);
    for (int i = 0; i < 5; i++) {
        int bitpos = i * 51;
        u64 v = 0;
        for (int b = 0; b < 51; b++) {
            int pos = bitpos + b;
            if (pos < 255 && ((s[pos >> 3] >> (pos & 7)) & 1))
                v |= 1ULL << b;
        }
        out[i] = v;
    }
}
static void fe_tobytes(u8 s[32], fe h_in)
{
    fe h;
    fe_copy(h, h_in);
    fe_carry(h);
    fe_carry(h);
    fe_carry(h);
    fe t;
    static const u64 p[5] = {
        (1ULL << 51) - 19, (1ULL << 51) - 1, (1ULL << 51) - 1,
        (1ULL << 51) - 1, (1ULL << 51) - 1
    };
    i64 borrow = 0;
    for (int i = 0; i < 5; i++) {
        i64 diff = (i64)h[i] - (i64)p[i] - borrow;
        borrow = diff < 0 ? 1 : 0;
        t[i] = (u64)(diff < 0 ? diff + (i64)(1ULL << 51) : diff);
    }
    u64 mask = borrow ? 0 : ~0ULL;
    for (int i = 0; i < 5; i++)
        h[i] = (h[i] & ~mask) | (t[i] & mask);
    for (int i = 0; i < 32; i++) s[i] = 0;
    for (int i = 0; i < 5; i++) {
        int bitpos = i * 51;
        for (int b = 0; b < 51; b++) {
            int pos = bitpos + b;
            if (pos < 256 && ((h[i] >> b) & 1))
                s[pos >> 3] |= (u8)(1u << (pos & 7));
        }
    }
}
static void x25519(u8 out[32], const u8 scalar_in[32], const u8 point[32])
{
    u8 scalar[32];
    for (int i = 0; i < 32; i++) scalar[i] = scalar_in[i];
    scalar[0] &= 248;
    scalar[31] &= 127;
    scalar[31] |= 64;
    fe x1, x2, z2, x3, z3, tmp0;
    fe_frombytes(x1, point);
    fe_1(x2); fe_0(z2);
    fe_copy(x3, x1); fe_1(z3);
    u64 swap = 0;
    for (int t = 254; t >= 0; t--) {
        u64 bit = (scalar[t >> 3] >> (t & 7)) & 1;
        swap ^= bit;
        fe_cswap(x2, x3, swap);
        fe_cswap(z2, z3, swap);
        swap = bit;
        fe A, AA, B, BB, E, C, D, DA, CB;
        fe_add(A, x2, z2);
        fe_sq(AA, A);
        fe_sub(B, x2, z2);
        fe_sq(BB, B);
        fe_sub(E, AA, BB);
        fe_add(C, x3, z3);
        fe_sub(D, x3, z3);
        fe_mul(DA, D, A);
        fe_mul(CB, C, B);
        fe_add(tmp0, DA, CB);
        fe_sq(x3, tmp0);
        fe_sub(tmp0, DA, CB);
        fe_sq(tmp0, tmp0);
        fe_mul(z3, x1, tmp0);
        fe_mul(x2, AA, BB);
        {
            u128 carry = 0;
            for (int i = 0; i < 5; i++) {
                u128 v = (u128)E[i] * 121665 + carry;
                tmp0[i] = (u64)v & ((1ULL << 51) - 1);
                carry = v >> 51;
            }
            tmp0[0] += (u64)carry * 19;
        }
        fe_add(tmp0, tmp0, AA);
        fe_mul(z2, E, tmp0);
    }
    fe_cswap(x2, x3, swap);
    fe_cswap(z2, z3, swap);
    fe_invert(z2, z2);
    fe_mul(x2, x2, z2);
    fe_tobytes(out, x2);
}

/* --- TLS 1.3 client (X25519 + AES-128-GCM-SHA256, cert not verified) --- */
typedef struct {
    u8 ip[4];
    u16 src_port, dst_port;
    u32 seq, ack;
    u8 rx[8192];
    int rx_len, rx_pos;
    int closed;
} tcp_conn;

static int tcp_connect(tcp_conn *c, const u8 dst_ip[4], u16 dst_port)
{
    static u16 next_port = 41000;
    for (int i = 0; i < 4; i++) c->ip[i] = dst_ip[i];
    c->src_port = next_port++;
    c->dst_port = dst_port;
    c->seq = 0x4d530001u + c->src_port;
    c->ack = 0;
    c->rx_len = 0;
    c->rx_pos = 0;
    c->closed = 0;
    u8 payload[1600];
    u32 peer_seq = 0;
    u8 flags = 0;
    for (int tries = 0; tries < 6; tries++) {
        if (tries % 2 == 0 &&
            !tcp_send_segment(dst_ip, c->src_port, dst_port, c->seq, 0,
                              0x02, NULL, 0))
            return 0;
        int n = tcp_recv_segment(c->src_port, payload, sizeof(payload),
                                 &peer_seq, &flags, 1000);
        if (n >= 0 && (flags & 0x12) == 0x12) {
            c->seq += 1;
            c->ack = peer_seq + 1;
            tcp_send_segment(dst_ip, c->src_port, dst_port, c->seq, c->ack,
                             0x10, NULL, 0);
            return 1;
        }
        if (n >= 0 && (flags & 0x04))
            return 0;
    }
    return 0;
}

static int tcp_write(tcp_conn *c, const u8 *data, int len)
{
    int sent = 0;
    while (sent < len) {
        int chunk = len - sent;
        if (chunk > 1200) chunk = 1200;
        if (!tcp_send_segment(c->ip, c->src_port, c->dst_port, c->seq, c->ack,
                              0x18, data + sent, chunk))
            return 0;
        c->seq += (u32)chunk;
        sent += chunk;
    }
    return 1;
}

static int tcp_read(tcp_conn *c, u8 *out, int len)
{
    int done = 0;
    int stalls = 0;
    while (done < len) {
        if (c->rx_pos < c->rx_len) {
            int take = c->rx_len - c->rx_pos;
            if (take > len - done) take = len - done;
            for (int i = 0; i < take; i++)
                out[done + i] = c->rx[c->rx_pos + i];
            c->rx_pos += take;
            done += take;
            continue;
        }
        if (c->closed || stalls > 6)
            break;
        u32 peer_seq = 0;
        u8 flags = 0;
        int n = tcp_recv_segment(c->src_port, c->rx, sizeof(c->rx),
                                 &peer_seq, &flags, 3000);
        if (n < 0) {
            stalls++;
            continue;
        }
        if (flags & 0x04) {
            c->closed = 1;
            break;
        }
        if (n > 0 && peer_seq > c->ack) {
            /* Gap: drop, dup-ACK, wait for retransmission. Appending
             * anyway would corrupt the TLS record stream. */
            tcp_send_segment(c->ip, c->src_port, c->dst_port, c->seq,
                             c->ack, 0x10, NULL, 0);
            stalls++;
            continue;
        }
        stalls = 0;
        int offset = 0;
        if (n > 0 && peer_seq < c->ack)
            offset = (int)(c->ack - peer_seq);
        if (offset > 0) {
            if (offset >= n) {
                n = 0;
            } else {
                for (int i = 0; i < n - offset; i++)
                    c->rx[i] = c->rx[offset + i];
                n -= offset;
            }
        }
        c->rx_len = n;
        c->rx_pos = 0;
        if (n > 0 || (flags & 0x01)) {
            c->ack = peer_seq + (u32)(n + offset) +
                     ((flags & 0x01) ? 1 : 0);
            tcp_send_segment(c->ip, c->src_port, c->dst_port, c->seq,
                             c->ack, 0x10, NULL, 0);
        }
        if (flags & 0x01)
            c->closed = 1;
    }
    return done;
}

static u32 g_random_counter;
static void fill_random(u8 *out, int len)
{
    /* Weak entropy (time + MAC + counter): functional, not cryptographic. */
    u8 seed[64];
    int o = 0;
    efi_time now;
    if (get_time(&now) == 0) {
        seed[o++] = (u8)now.year; seed[o++] = (u8)(now.year >> 8);
        seed[o++] = now.month; seed[o++] = now.day;
        seed[o++] = now.hour; seed[o++] = now.minute; seed[o++] = now.second;
        seed[o++] = (u8)now.nanosecond; seed[o++] = (u8)(now.nanosecond >> 8);
        seed[o++] = (u8)(now.nanosecond >> 16);
    }
    for (int i = 0; i < 6; i++) seed[o++] = g_mac[i];
    g_random_counter += 0x9e3779b9u;
    seed[o++] = (u8)g_random_counter;
    seed[o++] = (u8)(g_random_counter >> 8);
    seed[o++] = (u8)(g_random_counter >> 16);
    seed[o++] = (u8)(g_random_counter >> 24);
    int done = 0;
    while (done < len) {
        u8 hash[32];
        sha256(seed, o, hash);
        int take = len - done;
        if (take > 32) take = 32;
        for (int i = 0; i < take; i++) out[done + i] = hash[i];
        done += take;
        seed[0] ^= 0xa5;
        g_random_counter++;
    }
}

typedef struct {
    tcp_conn tcp;
    u8 client_key[16], client_iv[12];
    u8 server_key[16], server_iv[12];
    u64 client_seq, server_seq;
    u8 plain[17000];
    int plain_len, plain_pos;
} tls_conn;

static int tls_send_record(tls_conn *t, u8 type, const u8 *data, int len,
                           int encrypted)
{
    static u8 record[17500];
    if (!encrypted) {
        record[0] = type;
        record[1] = 0x03; record[2] = 0x03;
        record[3] = (u8)(len >> 8); record[4] = (u8)len;
        for (int i = 0; i < len; i++) record[5 + i] = data[i];
        return tcp_write(&t->tcp, record, 5 + len);
    }
    /* inner plaintext = data || type */
    static u8 inner[17000];
    for (int i = 0; i < len; i++) inner[i] = data[i];
    inner[len] = type;
    int inner_len = len + 1;
    int total = inner_len + 16;
    record[0] = 23;
    record[1] = 0x03; record[2] = 0x03;
    record[3] = (u8)(total >> 8); record[4] = (u8)total;
    u8 nonce[12];
    for (int i = 0; i < 12; i++) nonce[i] = t->client_iv[i];
    for (int i = 0; i < 8; i++)
        nonce[11 - i] ^= (u8)(t->client_seq >> (i * 8));
    u8 tag[16];
    gcm_crypt(t->client_key, nonce, record, 5, inner, inner_len,
              record + 5, tag, 1);
    for (int i = 0; i < 16; i++) record[5 + inner_len + i] = tag[i];
    t->client_seq++;
    return tcp_write(&t->tcp, record, 5 + total);
}

/* Read one record. Returns type and payload length, or -1. */
static int tls_read_record(tls_conn *t, u8 *type_out, u8 *out, int cap,
                           int encrypted)
{
    u8 header[5];
    if (tcp_read(&t->tcp, header, 5) != 5)
        return -1;
    int len = (header[3] << 8) | header[4];
    if (len > cap + 16 || len < 0)
        return -1;
    static u8 payload[17500];
    if (tcp_read(&t->tcp, payload, len) != len)
        return -1;
    if (!encrypted || header[0] != 23) {
        *type_out = header[0];
        int copy = len < cap ? len : cap;
        for (int i = 0; i < copy; i++) out[i] = payload[i];
        return copy;
    }
    if (len < 17)
        return -1;
    u8 nonce[12];
    for (int i = 0; i < 12; i++) nonce[i] = t->server_iv[i];
    for (int i = 0; i < 8; i++)
        nonce[11 - i] ^= (u8)(t->server_seq >> (i * 8));
    u8 tag[16];
    static u8 plain[17000];
    gcm_crypt(t->server_key, nonce, header, 5, payload, len - 16,
              plain, tag, 0);
    int tag_ok = 1;
    for (int i = 0; i < 16; i++)
        if (tag[i] != payload[len - 16 + i])
            tag_ok = 0;
    if (!tag_ok) {
        print_line("tls: record authentication failed (key mismatch?)");
        return -1;
    }
    t->server_seq++;
    int plain_len = len - 16;
    while (plain_len > 0 && plain[plain_len - 1] == 0)
        plain_len--;
    if (plain_len < 1)
        return -1;
    *type_out = plain[plain_len - 1];
    plain_len--;
    int copy = plain_len < cap ? plain_len : cap;
    for (int i = 0; i < copy; i++) out[i] = plain[i];
    return copy;
}

static void tls_set_keys(tls_conn *t, const u8 client_secret[32],
                         const u8 server_secret[32])
{
    hkdf_expand_label(client_secret, "key", NULL, 0, t->client_key, 16);
    hkdf_expand_label(client_secret, "iv", NULL, 0, t->client_iv, 12);
    hkdf_expand_label(server_secret, "key", NULL, 0, t->server_key, 16);
    hkdf_expand_label(server_secret, "iv", NULL, 0, t->server_iv, 12);
    t->client_seq = 0;
    t->server_seq = 0;
}

static int tls_connect(tls_conn *t, const u8 ip[4], u16 port, const char *host)
{
    if (!tcp_connect(&t->tcp, ip, port)) {
        print_line("tls: tcp connect failed");
        return 0;
    }
    u8 private_key[32], public_key[32];
    fill_random(private_key, 32);
    static const u8 base_point[32] = {9};
    x25519(public_key, private_key, base_point);

    /* ClientHello */
    static u8 hello[1024];
    int o = 0;
    hello[o++] = 1;                     /* handshake type */
    int len_pos = o;
    o += 3;
    hello[o++] = 0x03; hello[o++] = 0x03;
    fill_random(hello + o, 32);
    o += 32;
    hello[o++] = 32;                    /* legacy session id */
    fill_random(hello + o, 32);
    o += 32;
    hello[o++] = 0; hello[o++] = 2;     /* cipher suites */
    hello[o++] = 0x13; hello[o++] = 0x01;
    hello[o++] = 1; hello[o++] = 0;     /* compression */
    int ext_len_pos = o;
    o += 2;
    int ext_start = o;
    /* server_name */
    int host_len = slen(host);
    hello[o++] = 0; hello[o++] = 0;
    int sn_len = 2 + 1 + 2 + host_len;
    hello[o++] = (u8)(sn_len >> 8); hello[o++] = (u8)sn_len;
    hello[o++] = (u8)((sn_len - 2) >> 8); hello[o++] = (u8)(sn_len - 2);
    hello[o++] = 0;
    hello[o++] = (u8)(host_len >> 8); hello[o++] = (u8)host_len;
    for (int i = 0; i < host_len; i++) hello[o++] = (u8)host[i];
    /* ALPN: http/1.1 */
    hello[o++] = 0; hello[o++] = 16;
    hello[o++] = 0; hello[o++] = 11;
    hello[o++] = 0; hello[o++] = 9;
    hello[o++] = 8;
    {
        const char *alpn = "http/1.1";
        for (int i = 0; i < 8; i++) hello[o++] = (u8)alpn[i];
    }
    /* ec_point_formats: uncompressed */
    hello[o++] = 0; hello[o++] = 11;
    hello[o++] = 0; hello[o++] = 2;
    hello[o++] = 1; hello[o++] = 0;
    /* supported_versions */
    hello[o++] = 0; hello[o++] = 43;
    hello[o++] = 0; hello[o++] = 3;
    hello[o++] = 2; hello[o++] = 0x03; hello[o++] = 0x04;
    /* supported_groups */
    hello[o++] = 0; hello[o++] = 10;
    hello[o++] = 0; hello[o++] = 4;
    hello[o++] = 0; hello[o++] = 2; hello[o++] = 0; hello[o++] = 29;
    /* signature_algorithms */
    hello[o++] = 0; hello[o++] = 13;
    hello[o++] = 0; hello[o++] = 8;
    hello[o++] = 0; hello[o++] = 6;
    hello[o++] = 0x08; hello[o++] = 0x04;
    hello[o++] = 0x04; hello[o++] = 0x03;
    hello[o++] = 0x04; hello[o++] = 0x01;
    /* key_share */
    hello[o++] = 0; hello[o++] = 51;
    hello[o++] = 0; hello[o++] = 38;
    hello[o++] = 0; hello[o++] = 36;
    hello[o++] = 0; hello[o++] = 29;
    hello[o++] = 0; hello[o++] = 32;
    for (int i = 0; i < 32; i++) hello[o++] = public_key[i];
    int ext_len = o - ext_start;
    hello[ext_len_pos] = (u8)(ext_len >> 8);
    hello[ext_len_pos + 1] = (u8)ext_len;
    int hello_len = o - 4;
    hello[len_pos] = (u8)(hello_len >> 16);
    hello[len_pos + 1] = (u8)(hello_len >> 8);
    hello[len_pos + 2] = (u8)hello_len;

    sha256_ctx transcript;
    sha256_init(&transcript);
    sha256_update(&transcript, hello, o);
    if (!tls_send_record(t, 22, hello, o, 0))
        return 0;

    /* ServerHello (skip change_cipher_spec) */
    static u8 record[17000];
    u8 type = 0;
    int n = -1;
    for (int tries = 0; tries < 4; tries++) {
        n = tls_read_record(t, &type, record, sizeof(record), 0);
        if (n >= 0 && type == 22)
            break;
        if (n >= 2 && type == 21) {
            char aline[LINE_LEN];
            scopy(aline, "tls: server alert ");
            fmt_num(aline, LINE_LEN, record[1]);
            sappend(aline, " (handshake rejected)");
            print_line(aline);
            return 0;
        }
        if (n < 0)
            break;
    }
    if (n < 4 || record[0] != 2) {
        print_line("tls: no ServerHello (TLS 1.3 required)");
        return 0;
    }
    sha256_update(&transcript, record, n);
    /* parse extensions for key_share */
    int pos = 4 + 2 + 32;
    if (pos >= n) return 0;
    pos += 1 + record[pos];             /* session id */
    pos += 2 + 1;                       /* cipher + compression */
    if (pos + 2 > n) return 0;
    int server_ext_len = (record[pos] << 8) | record[pos + 1];
    pos += 2;
    int ext_end = pos + server_ext_len;
    u8 peer_public[32];
    int found_share = 0;
    while (pos + 4 <= ext_end && pos + 4 <= n) {
        int ext_type = (record[pos] << 8) | record[pos + 1];
        int ext_size = (record[pos + 2] << 8) | record[pos + 3];
        if (ext_type == 51 && ext_size >= 36) {
            for (int i = 0; i < 32; i++)
                peer_public[i] = record[pos + 4 + 4 + i];
            found_share = 1;
        }
        pos += 4 + ext_size;
    }
    if (!found_share) {
        print_line("tls: no X25519 key share from server");
        return 0;
    }
    u8 shared[32];
    x25519(shared, private_key, peer_public);

    u8 empty_hash[32];
    sha256(NULL, 0, empty_hash);
    u8 zeros[32] = {0};
    u8 early_secret[32], derived[32], handshake_secret[32];
    hkdf_extract(NULL, 0, zeros, 32, early_secret);
    derive_secret(early_secret, "derived", empty_hash, derived);
    hkdf_extract(derived, 32, shared, 32, handshake_secret);
    sha256_ctx transcript_copy = transcript;
    u8 transcript_hash[32];
    sha256_final(&transcript_copy, transcript_hash);
    u8 client_hs[32], server_hs[32];
    derive_secret(handshake_secret, "c hs traffic", transcript_hash, client_hs);
    derive_secret(handshake_secret, "s hs traffic", transcript_hash, server_hs);
    tls_set_keys(t, client_hs, server_hs);

    /* Encrypted handshake until server Finished */
    int got_finished = 0;
    static u8 hs_buf[17000];
    int hs_len = 0;
    for (int tries = 0; tries < 16 && !got_finished; tries++) {
        n = tls_read_record(t, &type, record, sizeof(record), 1);
        if (n < 0)
            break;
        if (type == 20)
            continue;
        if (type != 22) {
            print_line("tls: unexpected record in handshake");
            return 0;
        }
        for (int i = 0; i < n && hs_len < (int)sizeof(hs_buf); i++)
            hs_buf[hs_len++] = record[i];
        int p = 0;
        while (p + 4 <= hs_len) {
            int msg_len = (hs_buf[p + 1] << 16) | (hs_buf[p + 2] << 8) |
                          hs_buf[p + 3];
            if (p + 4 + msg_len > hs_len)
                break;
            sha256_update(&transcript, hs_buf + p, 4 + msg_len);
            if (hs_buf[p] == 20)
                got_finished = 1;
            p += 4 + msg_len;
        }
        /* keep any partial message */
        int remain = hs_len - p;
        for (int i = 0; i < remain; i++)
            hs_buf[i] = hs_buf[p + i];
        hs_len = remain;
    }
    if (!got_finished) {
        print_line("tls: handshake did not finish");
        return 0;
    }

    /* Application secrets from transcript through server Finished */
    transcript_copy = transcript;
    sha256_final(&transcript_copy, transcript_hash);
    u8 master_secret[32], client_app[32], server_app[32];
    derive_secret(handshake_secret, "derived", empty_hash, derived);
    hkdf_extract(derived, 32, zeros, 32, master_secret);
    derive_secret(master_secret, "c ap traffic", transcript_hash, client_app);
    derive_secret(master_secret, "s ap traffic", transcript_hash, server_app);

    /* Client Finished, encrypted with handshake keys */
    u8 finished_key[32], verify_data[32];
    hkdf_expand_label(client_hs, "finished", NULL, 0, finished_key, 32);
    hmac_sha256(finished_key, 32, transcript_hash, 32, verify_data);
    u8 finished_msg[36];
    finished_msg[0] = 20;
    finished_msg[1] = 0; finished_msg[2] = 0; finished_msg[3] = 32;
    for (int i = 0; i < 32; i++) finished_msg[4 + i] = verify_data[i];
    /* middlebox compatibility CCS */
    u8 ccs = 1;
    tls_send_record(t, 20, &ccs, 1, 0);
    if (!tls_send_record(t, 22, finished_msg, 36, 1))
        return 0;

    tls_set_keys(t, client_app, server_app);
    t->plain_len = 0;
    t->plain_pos = 0;
    print_line("tls: TLS 1.3 connected (certificate not verified yet)");
    return 1;
}

static int tls_write(tls_conn *t, const u8 *data, int len)
{
    return tls_send_record(t, 23, data, len, 1);
}

static int tls_read(tls_conn *t, u8 *out, int cap)
{
    for (;;) {
        if (t->plain_pos < t->plain_len) {
            int take = t->plain_len - t->plain_pos;
            if (take > cap) take = cap;
            for (int i = 0; i < take; i++)
                out[i] = t->plain[t->plain_pos + i];
            t->plain_pos += take;
            return take;
        }
        u8 type = 0;
        int n = tls_read_record(t, &type, t->plain, sizeof(t->plain), 1);
        if (n < 0)
            return -1;
        if (type == 23) {
            t->plain_len = n;
            t->plain_pos = 0;
            if (n == 0)
                continue;
        } else if (type == 21) {
            return -1;                  /* alert / close_notify */
        }
        /* ignore new session tickets etc. */
    }
}

static int https_request(const u8 dst_ip[4], u16 dst_port,
                         const char *host, const char *path,
                         const char *post_body, const char *referer)
{
    static tls_conn tls;
    if (!tls_connect(&tls, dst_ip, dst_port, host)) {
        print_line("tls: retrying once...");
        if (!tls_connect(&tls, dst_ip, dst_port, host))
            return -1;
    }
    static char request[4096];
    build_http_request(request, sizeof(request), 1, host, path,
                       post_body, referer);
    if (!tls_write(&tls, (const u8 *)request, slen(request)))
        return -1;
    int total = 0;
    for (;;) {
        int room = (int)sizeof(g_http_buf) - 1 - total;
        if (room <= 0)
            break;
        int n = tls_read(&tls, (u8 *)g_http_buf + total, room);
        if (n <= 0)
            break;
        total += n;
        if (http_response_complete(g_http_buf, total))
            break;
    }
    g_http_buf[total] = 0;
    cookie_store_headers(g_http_buf, total, host, path, 1);
    return total;
}

static int https_get(const u8 dst_ip[4], u16 dst_port,
                     const char *host, const char *path)
{
    return https_request(dst_ip, dst_port, host, path, NULL, NULL);
}

/* --- browser core: fetch + HTML layout --------------------------------
 * A page is a list of visual lines; each line holds up to PAGE_MAX_SEGS
 * inline segments (text run + link + color + bold), so a paragraph with
 * links inside wraps as one paragraph, like a real browser, instead of
 * one line per text node. Kinds: 0 text, 1 h1, 2 h2, 3 link, 4 title,
 * 5 input, 6 hr, 7 button, 8 quote, 9 code, 10 spacer, 11 image,
 * 12 h3-h6. */
#define PAGE_MAX_LINES 2048
#define PAGE_MAX_SEGS 6
typedef struct {
    char text[112];
    char href[320];
    u32 color;
    u32 bg;
    u8 bold;
    u8 link;
} page_seg;
static page_seg g_page_segs[PAGE_MAX_LINES][PAGE_MAX_SEGS];
static u8 g_page_seg_count[PAGE_MAX_LINES];
static char g_page_lines[PAGE_MAX_LINES][192];  /* plain text of line */
static u8 g_page_kind[PAGE_MAX_LINES];
static char g_page_href[PAGE_MAX_LINES][320];   /* first link, if any */
static u32 g_page_color[PAGE_MAX_LINES];
static u32 g_page_bg[PAGE_MAX_LINES];
static u8 g_page_size[PAGE_MAX_LINES];  /* 0 normal 1 large 2 small */
static u8 g_page_align[PAGE_MAX_LINES]; /* 0 left 1 center 2 right */
static u8 g_page_indent[PAGE_MAX_LINES];
static u8 g_page_line_height[PAGE_MAX_LINES]; /* px, 0 = default */
static int g_page_count;
/* Decoded <img> bitmaps (0xAARRGGBB), filled by browser_load_images. */
#define IMG_SLOTS 6
#define IMG_MAX_W 512
#define IMG_MAX_H 320
static u32 g_img_px[IMG_SLOTS][IMG_MAX_W * IMG_MAX_H];
static int g_img_w[IMG_SLOTS], g_img_h[IMG_SLOTS];
static char g_img_src[IMG_SLOTS][320];
static int g_img_count;
static signed char g_page_img[PAGE_MAX_LINES];  /* slot or -1 */
static signed char g_page_field[PAGE_MAX_LINES]; /* form field or -1 */
static signed char g_page_button[PAGE_MAX_LINES]; /* submitter or -1/-2/-3 */
static u32 g_page_bg_color;             /* body background, 0 = default */
static u32 g_cur_color, g_cur_bg;
static int g_cur_size, g_cur_align, g_cur_indent;
static int g_cur_line_height;   /* px, 0 = default */
static char g_js_redirect[256];
static char g_meta_refresh[256];
static char g_form_action[256];
static char g_form_name[64];
static char g_form_extra[512];
static char g_form_query[256];
static char g_form_placeholder[96];
static int g_form_method_post;  /* <form method=post> on current page */
/* Editable fields of the page's (first) form, in document order.
 * Login forms need user+password together, so one shared edit buffer
 * was not enough. Fields beyond the cap keep their initial value via
 * g_form_extra instead of becoming editable. */
#define FORM_MAX_FIELDS 8
#define FORM_MAX_OPTIONS 16
typedef struct {
    char name[64];
    char value[256];
    char placeholder[96];
    int password;
    int is_select;
    int is_multiple;            /* <select multiple> */
    int opt_count;
    int opt_sel;                /* cursor / chosen index, -1 = none */
    unsigned opt_mask;          /* multiple: selected option bits */
    char opt_value[FORM_MAX_OPTIONS][128];
    char opt_label[FORM_MAX_OPTIONS][96];
    char opt_group[FORM_MAX_OPTIONS][64]; /* <optgroup label> */
} form_field;
static form_field g_form_fields[FORM_MAX_FIELDS];
static int g_form_field_count;
static int g_form_focus;        /* field being edited, -1 = none */
/* Submit buttons of the page's form, in document order. Only the
 * clicked one (or, on Enter, the first = HTML default button) sends
 * its name=value; type=button/reset never submit. formaction /
 * formmethod on the button override the form's action/method. */
#define FORM_MAX_BUTTONS 8
typedef struct {
    char name[64];
    char value[256];
    char formaction[256];       /* resolved URL, "" = use form action */
    int formmethod;             /* -1 = form's, 0 = GET, 1 = POST */
    int is_image;               /* <input type=image>: sends name.x/y */
    int click_x, click_y;       /* click offset in the button rect */
} form_button;
static form_button g_form_buttons[FORM_MAX_BUTTONS];
static int g_form_button_count;
static int g_form_submit_idx;   /* chosen submitter, -1 = none yet */
static void url_encode(const char *in, char *out, int cap)
{
    static const char hexd[] = "0123456789ABCDEF";
    int oi = 0;
    for (int i = 0; in[i] && oi < cap - 4; i++) {
        unsigned char c = (unsigned char)in[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~') {
            out[oi++] = (char)c;
        } else if (c == ' ') {
            out[oi++] = '+';
        } else {
            out[oi++] = '%';
            out[oi++] = hexd[c >> 4];
            out[oi++] = hexd[c & 15];
        }
    }
    out[oi] = 0;
}
/* name=value plus already-encoded hidden fields (extra), urlencoded.
 * Field name is encoded too; extra comes pre-encoded from the parser. */
static void form_build_body(const char *name, const char *value,
                            const char *extra, char *out, int cap)
{
    char enc[512];
    url_encode(name && name[0] ? name : "q", enc, sizeof(enc));
    copy_bounded(out, cap, enc);
    append_bounded(out, cap, "=");
    url_encode(value ? value : "", enc, sizeof(enc));
    append_bounded(out, cap, enc);
    if (extra && extra[0]) {
        append_bounded(out, cap, "&");
        append_bounded(out, cap, extra);
    }
}
/* All editable fields (document order) plus hidden/checked extras.
 * Nameless fields are editable but, per HTML, never submitted. */
static void form_build_all_body(char *out, int cap)
{
    out[0] = 0;
    if (g_form_field_count == 0) {
        form_build_body(g_form_name, g_form_query, g_form_extra,
                        out, cap);
        return;
    }
    for (int i = 0; i < g_form_field_count; i++) {
        if (!g_form_fields[i].name[0])
            continue;
        if (g_form_fields[i].is_select &&
            g_form_fields[i].is_multiple) {
            /* one name=value per selected option, document order;
             * nothing selected sends nothing (HTML rule). */
            for (int o = 0; o < g_form_fields[i].opt_count; o++) {
                if (!(g_form_fields[i].opt_mask & (1u << o)))
                    continue;
                char pair[768];
                form_build_body(g_form_fields[i].name,
                                g_form_fields[i].opt_value[o], "",
                                pair, sizeof(pair));
                if (out[0])
                    append_bounded(out, cap, "&");
                append_bounded(out, cap, pair);
            }
            continue;
        }
        char pair[768];
        form_build_body(g_form_fields[i].name,
                        g_form_fields[i].value, "", pair,
                        sizeof(pair));
        if (out[0])
            append_bounded(out, cap, "&");
        append_bounded(out, cap, pair);
    }
    if (g_form_extra[0]) {
        if (out[0])
            append_bounded(out, cap, "&");
        append_bounded(out, cap, g_form_extra);
    }
    if (g_form_submit_idx >= 0 &&
        g_form_submit_idx < g_form_button_count &&
        g_form_buttons[g_form_submit_idx].is_image) {
        /* type=image sends click coordinates instead of value:
         * name.x/name.y, or bare x/y when nameless (HTML rule).
         * Keyboard submission clicks at 0,0. */
        form_button *b = &g_form_buttons[g_form_submit_idx];
        char pair[256], num[16];
        pair[0] = 0;
        if (b->name[0]) {
            char enc[192];
            url_encode(b->name, enc, sizeof(enc));
            append_bounded(pair, sizeof(pair), enc);
            append_bounded(pair, sizeof(pair), ".");
        }
        append_bounded(pair, sizeof(pair), "x=");
        num[0] = 0;
        fmt_num(num, sizeof(num), b->click_x > 0 ? b->click_x : 0);
        append_bounded(pair, sizeof(pair), num);
        append_bounded(pair, sizeof(pair), "&");
        if (b->name[0]) {
            char enc[192];
            url_encode(b->name, enc, sizeof(enc));
            append_bounded(pair, sizeof(pair), enc);
            append_bounded(pair, sizeof(pair), ".");
        }
        append_bounded(pair, sizeof(pair), "y=");
        num[0] = 0;
        fmt_num(num, sizeof(num), b->click_y > 0 ? b->click_y : 0);
        append_bounded(pair, sizeof(pair), num);
        if (out[0])
            append_bounded(out, cap, "&");
        append_bounded(out, cap, pair);
    } else if (g_form_submit_idx >= 0 &&
        g_form_submit_idx < g_form_button_count &&
        g_form_buttons[g_form_submit_idx].name[0]) {
        char pair[768];
        form_build_body(g_form_buttons[g_form_submit_idx].name,
                        g_form_buttons[g_form_submit_idx].value, "",
                        pair, sizeof(pair));
        if (out[0])
            append_bounded(out, cap, "&");
        append_bounded(out, cap, pair);
    }
}
/* Register one submit button; returns its index or -1 past the cap
 * (such a button still submits, just without its name=value). */
static int form_button_add(const char *name, const char *value,
                           const char *formaction, int formmethod,
                           int is_image)
{
    if (g_form_button_count >= FORM_MAX_BUTTONS)
        return -1;
    int idx = g_form_button_count++;
    copy_bounded(g_form_buttons[idx].name, 64, name ? name : "");
    copy_bounded(g_form_buttons[idx].value, 256, value ? value : "");
    copy_bounded(g_form_buttons[idx].formaction, 256,
                 formaction ? formaction : "");
    g_form_buttons[idx].formmethod = formmethod;
    g_form_buttons[idx].is_image = is_image;
    g_form_buttons[idx].click_x = 0;
    g_form_buttons[idx].click_y = 0;
    return idx;
}
/* <button> type: missing/invalid means submit; only button/reset/
 * menu opt out. <input> needs an explicit type=submit. */
static int form_button_is_submit(const char *type)
{
    if (!type || !type[0])
        return 1;
    return !(ci_starts(type, "button") && type[6] == 0) &&
           !(ci_starts(type, "reset") && type[5] == 0) &&
           !(ci_starts(type, "menu") && type[4] == 0);
}
static int form_input_is_submit(const char *type)
{
    return type && ci_starts(type, "submit") && type[6] == 0;
}
static int form_input_is_image(const char *type)
{
    return type && ci_starts(type, "image") && type[5] == 0;
}
/* Keep a multiple select's value = first selected option ("" if
 * none), so generic field code still sees a sensible value. */
static void form_select_sync_value(form_field *f)
{
    f->value[0] = 0;
    for (int o = 0; o < f->opt_count; o++)
        if (f->opt_mask & (1u << o)) {
            copy_bounded(f->value, sizeof(f->value),
                         f->opt_value[o]);
            return;
        }
}
/* Add one <option> to a select field. value NULL means the label
 * itself is the submitted value (HTML rule). Single select: first
 * option is the default, selected overrides. Multiple: no default,
 * every selected attribute counts. group is the optgroup label. */
static void form_select_add(int idx, const char *value,
                            const char *label, int selected,
                            const char *group)
{
    if (idx < 0 || idx >= g_form_field_count)
        return;
    form_field *f = &g_form_fields[idx];
    if (!f->is_select || f->opt_count >= FORM_MAX_OPTIONS)
        return;
    int o = f->opt_count++;
    copy_bounded(f->opt_label[o], sizeof(f->opt_label[o]),
                 label ? label : "");
    copy_bounded(f->opt_value[o], sizeof(f->opt_value[o]),
                 value ? value : (label ? label : ""));
    copy_bounded(f->opt_group[o], sizeof(f->opt_group[o]),
                 group ? group : "");
    if (f->is_multiple) {
        if (f->opt_sel < 0)
            f->opt_sel = o;
        if (selected) {
            f->opt_mask |= (1u << o);
            form_select_sync_value(f);
        }
    } else if (o == 0 || selected) {
        f->opt_sel = o;
        f->opt_mask = (1u << o);
        copy_bounded(f->value, sizeof(f->value), f->opt_value[o]);
    }
}
/* Cycle a select (click / arrow keys), wrapping. Single: the
 * choice moves. Multiple: only the cursor moves; Space toggles
 * the cursor option via form_select_toggle. */
static int form_select_cycle(int idx, int dir)
{
    if (idx < 0 || idx >= g_form_field_count)
        return -1;
    form_field *f = &g_form_fields[idx];
    if (!f->is_select || f->opt_count == 0)
        return -1;
    int n = f->opt_count;
    f->opt_sel = ((f->opt_sel + dir) % n + n) % n;
    if (f->is_multiple) {
        form_select_sync_value(f);
    } else {
        f->opt_mask = (1u << f->opt_sel);
        copy_bounded(f->value, sizeof(f->value),
                     f->opt_value[f->opt_sel]);
    }
    return f->opt_sel;
}
static int form_select_toggle(int idx)
{
    if (idx < 0 || idx >= g_form_field_count)
        return -1;
    form_field *f = &g_form_fields[idx];
    if (!f->is_select || !f->is_multiple || f->opt_sel < 0 ||
        f->opt_sel >= f->opt_count)
        return -1;
    f->opt_mask ^= (1u << f->opt_sel);
    form_select_sync_value(f);
    return f->opt_sel;
}
/* Trimmed copy (option labels / textarea initial value). */
static void form_trim_copy(char *out, int cap, const char *in)
{
    while (in && (*in == ' ' || *in == '\t' || *in == '\n' ||
                  *in == '\r'))
        in++;
    copy_bounded(out, cap, in ? in : "");
    int len = slen(out);
    while (len > 0 && (out[len - 1] == ' ' || out[len - 1] == '\t' ||
                       out[len - 1] == '\n' || out[len - 1] == '\r'))
        out[--len] = 0;
}
/* What a field shows: password values are masked, never echoed;
 * a select shows the chosen option's label, not its value. */
static void form_field_display(int idx, const char *value,
                               char *out, int cap)
{
    if (idx >= 0 && idx < g_form_field_count &&
        g_form_fields[idx].is_select &&
        g_form_fields[idx].opt_sel >= 0) {
        form_field *f = &g_form_fields[idx];
        if (f->is_multiple) {
            /* [cursor] selected, selected... ("-" when none) */
            out[0] = 0;
            append_bounded(out, cap, "[");
            if (f->opt_group[f->opt_sel][0]) {
                append_bounded(out, cap, f->opt_group[f->opt_sel]);
                append_bounded(out, cap, " / ");
            }
            append_bounded(out, cap, f->opt_label[f->opt_sel]);
            append_bounded(out, cap, "] ");
            int any = 0;
            for (int o = 0; o < f->opt_count; o++) {
                if (!(f->opt_mask & (1u << o)))
                    continue;
                if (any)
                    append_bounded(out, cap, ", ");
                append_bounded(out, cap, f->opt_label[o]);
                any = 1;
            }
            if (!any)
                append_bounded(out, cap, "-");
            return;
        }
        out[0] = 0;
        if (f->opt_group[f->opt_sel][0]) {
            append_bounded(out, cap, f->opt_group[f->opt_sel]);
            append_bounded(out, cap, " / ");
        }
        append_bounded(out, cap, f->opt_label[f->opt_sel]);
        return;
    }
    if (idx < 0 || idx >= g_form_field_count ||
        !g_form_fields[idx].password) {
        copy_bounded(out, cap, value ? value : "");
        return;
    }
    int oi = 0;
    for (int i = 0; value && value[i] && oi < cap - 1; i++)
        if (((unsigned char)value[i] & 0xc0) != 0x80)
            out[oi++] = '*';
    out[oi] = 0;
}
/* Enter/Tab in a field: next field index, or -1 to submit. */
static int form_next_focus(int cur, int count)
{
    return (cur >= 0 && cur + 1 < count) ? cur + 1 : -1;
}
static char g_page_title[128];
static char g_browser_url[384];
static char g_browser_status[192];
static char g_browser_log[10][160];
static int g_browser_log_count;
static void run_browser_gui(const char *url);
static void launch_app(int app, const char *arg);

static void browser_log_line(const char *text)
{
    if (g_browser_log_count < 10)
        copy_bounded(g_browser_log[g_browser_log_count++], 160, text);
    print_line(text);
}
static void page_line_begin(int kind)
{
    int i = g_page_count;
    g_page_kind[i] = (u8)kind;
    g_page_lines[i][0] = 0;
    g_page_href[i][0] = 0;
    g_page_color[i] = g_cur_color;
    g_page_bg[i] = g_cur_bg;
    g_page_size[i] = (u8)g_cur_size;
    g_page_align[i] = (u8)g_cur_align;
    g_page_indent[i] = (u8)g_cur_indent;
    g_page_line_height[i] = (u8)g_cur_line_height;
    g_page_seg_count[i] = 0;
    g_page_img[i] = -1;
    g_page_field[i] = -1;
    g_page_button[i] = -1;
}
static void page_line_add_seg(const page_seg *seg, const char *text)
{
    int i = g_page_count;
    if (g_page_seg_count[i] >= PAGE_MAX_SEGS)
        return;
    page_seg *d = &g_page_segs[i][g_page_seg_count[i]++];
    copy_bounded(d->text, sizeof(d->text), text);
    copy_bounded(d->href, sizeof(d->href), seg->href);
    d->color = seg->color;
    d->bg = seg->bg;
    d->bold = seg->bold;
    d->link = seg->link;
    append_bounded(g_page_lines[i], 192, text);
    if (seg->link && seg->href[0] && !g_page_href[i][0])
        copy_bounded(g_page_href[i], 320, seg->href);
}
static void page_add_line(const char *text, int kind, const char *href)
{
    if (g_page_count >= PAGE_MAX_LINES)
        return;
    if (!text[0] && kind != 10 && kind != 6)
        return;
    page_line_begin(kind);
    page_seg seg;
    seg.href[0] = 0;
    if (href)
        copy_bounded(seg.href, sizeof(seg.href), href);
    seg.color = 0;
    seg.bg = 0;
    seg.bold = (kind == 1 || kind == 2 || kind == 12) ? 1 : 0;
    seg.link = href && href[0] ? 1 : 0;
    page_line_add_seg(&seg, text);
    g_page_count++;
}
static void page_add_spacer(void)
{
    if (g_page_count == 0 || g_page_count >= PAGE_MAX_LINES)
        return;
    if (g_page_kind[g_page_count - 1] == 10)
        return;
    page_add_line("", 10, "");
}
/* n spacer lines (12px each) for CSS vertical margin/padding.
 * Unlike page_add_spacer these stack; none at the very top. */
static void page_add_spacers(int n)
{
    if (g_page_count == 0)
        return;
    if (n > 8)
        n = 8;
    for (int i = 0; i < n; i++)
        page_add_line("", 10, "");
}
/* Wrap a paragraph of inline segments into visual lines. Breaks at
 * spaces and between Japanese glyphs; ASCII words stay whole unless
 * longer than a line. */
#define PAGE_WRAP_UNITS 100
static void page_add_segments(const page_seg *segs, int nseg, int kind)
{
    int max_units = (kind == 1 || g_cur_size == 1)
                        ? PAGE_WRAP_UNITS / 2
                        : PAGE_WRAP_UNITS;
    max_units -= g_cur_indent * 2;
    if (max_units < 20)
        max_units = 20;
    int line_open = 0;
    int col = 0;
    for (int si = 0; si < nseg; si++) {
        const char *p = segs[si].text;
        while (*p) {
            /* next token */
            const char *tok = p;
            int tok_bytes, tok_units, is_space = 0;
            if (*p == ' ') {
                while (*p == ' ')
                    p++;
                tok_bytes = (int)(p - tok);
                tok_units = kind == 9 ? tok_bytes : 1;
                is_space = 1;
            } else if ((unsigned char)*p < 128) {
                while (*p && *p != ' ' && (unsigned char)*p < 128)
                    p++;
                tok_bytes = (int)(p - tok);
                tok_units = tok_bytes;
            } else {
                int cp;
                tok_bytes = utf8_decode(p, &cp);
                p += tok_bytes;
                tok_units = (cp >= 0xff61 && cp <= 0xff9f) ? 1 : 2;
            }
            if (is_space && col == 0 && kind != 9)
                continue;
            /* split over-long ASCII words */
            while (tok_units > max_units) {
                if (col > 0) {
                    g_page_count++;
                    line_open = 0;
                    col = 0;
                }
                if (!line_open) {
                    if (g_page_count >= PAGE_MAX_LINES)
                        return;
                    page_line_begin(kind);
                    line_open = 1;
                }
                char chunk[128];
                int take = max_units < 120 ? max_units : 120;
                for (int i = 0; i < take; i++)
                    chunk[i] = tok[i];
                chunk[take] = 0;
                page_line_add_seg(&segs[si], chunk);
                g_page_count++;
                line_open = 0;
                tok += take;
                tok_bytes -= take;
                tok_units -= take;
            }
            if (col > 0 && col + tok_units > max_units) {
                g_page_count++;
                line_open = 0;
                col = 0;
                if (is_space)
                    continue;
            }
            if (!line_open) {
                if (g_page_count >= PAGE_MAX_LINES)
                    return;
                page_line_begin(kind);
                line_open = 1;
            }
            char chunk[160];
            int take = tok_bytes < 150 ? tok_bytes : 150;
            for (int i = 0; i < take; i++)
                chunk[i] = tok[i];
            chunk[take] = 0;
            /* merge into the last segment when style matches */
            int li = g_page_count;
            int merged = 0;
            if (g_page_seg_count[li] > 0) {
                page_seg *last =
                    &g_page_segs[li][g_page_seg_count[li] - 1];
                if (last->link == segs[si].link &&
                    last->bold == segs[si].bold &&
                    last->color == segs[si].color &&
                    last->bg == segs[si].bg &&
                    seq(last->href, segs[si].href) &&
                    slen(last->text) + take < 110) {
                    append_bounded(last->text, sizeof(last->text),
                                   chunk);
                    append_bounded(g_page_lines[li], 192, chunk);
                    merged = 1;
                }
            }
            if (!merged) {
                if (g_page_seg_count[li] >= PAGE_MAX_SEGS) {
                    /* line full of segments: wrap early */
                    g_page_count++;
                    if (g_page_count >= PAGE_MAX_LINES)
                        return;
                    page_line_begin(kind);
                    col = 0;
                    if (is_space) {
                        line_open = 1;
                        continue;
                    }
                }
                page_line_add_seg(&segs[si], chunk);
            }
            col += tok_units;
        }
    }
    if (line_open)
        g_page_count++;
}
static void page_add_wrapped(const char *text, int kind, const char *href)
{
    page_seg seg;
    copy_bounded(seg.text, sizeof(seg.text), text);
    seg.href[0] = 0;
    if (href)
        copy_bounded(seg.href, sizeof(seg.href), href);
    seg.color = 0;
    seg.bg = 0;
    seg.bold = (kind == 1 || kind == 2 || kind == 12) ? 1 : 0;
    seg.link = href && href[0] ? 1 : 0;
    /* long single-run text: feed in slices so seg.text cap is safe */
    if (slen(text) <= 110) {
        page_add_segments(&seg, 1, kind);
        return;
    }
    char slice[112];
    const char *p = text;
    while (*p) {
        int n = 0;
        while (p[n] && n < 100) {
            int cp;
            int step = utf8_decode(p + n, &cp);
            if (n + step > 104)
                break;
            n += step;
        }
        for (int i = 0; i < n; i++)
            slice[i] = p[i];
        slice[n] = 0;
        copy_bounded(seg.text, sizeof(seg.text), slice);
        page_add_segments(&seg, 1, kind);
        p += n;
        while (*p == ' ')
            p++;
    }
}
static int ci_starts(const char *s, const char *prefix)
{
    while (*prefix) {
        char a = *s, b = *prefix;
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
        if (a != b)
            return 0;
        s++;
        prefix++;
    }
    return 1;
}
static void resolve_href(const char *base_url, const char *href,
                         char *out, int cap)
{
    if (ci_starts(href, "http://") || ci_starts(href, "https://")) {
        copy_bounded(out, cap, href);
        return;
    }
    /* origin = scheme://host[:port] */
    char origin[160];
    int oi = 0;
    const char *p = base_url;
    int slashes = 0;
    while (*p && oi < 158) {
        if (*p == '/')
            slashes++;
        if (slashes >= 3)
            break;
        origin[oi++] = *p++;
    }
    origin[oi] = 0;
    const char *base_path = p;          /* starts with / or empty */
    char joined[384];
    if (href[0] == '/' && href[1] == '/') {
        copy_bounded(out, cap, ci_starts(base_url, "http://") ? "http:"
                                                               : "https:");
        append_bounded(out, cap, href);
        return;
    } else if (href[0] == '/') {
        copy_bounded(joined, sizeof(joined), href);
    } else if (href[0] == '?' ) {
        copy_bounded(joined, sizeof(joined),
                     base_path[0] ? base_path : "/");
        char *q = joined;
        while (*q && *q != '?' && *q != '#')
            q++;
        *q = 0;
        append_bounded(joined, sizeof(joined), href);
    } else if (href[0] == '#' || href[0] == 0) {
        copy_bounded(out, cap, base_url);
        return;
    } else {
        /* relative to the directory of the base path */
        copy_bounded(joined, sizeof(joined),
                     base_path[0] ? base_path : "/");
        int len = slen(joined);
        while (len > 0 && joined[len - 1] != '/')
            joined[--len] = 0;
        if (len == 0)
            copy_bounded(joined, sizeof(joined), "/");
        append_bounded(joined, sizeof(joined), href);
    }
    /* normalize . and .. segments (query/fragment kept as-is) */
    char norm[384];
    int ni = 0;
    norm[0] = 0;
    const char *q = joined;
    while (*q && *q != '?' && *q != '#') {
        if (q[0] == '/' && q[1] == '.' && q[2] == '/') {
            q += 2;
            continue;
        }
        if (q[0] == '/' && q[1] == '.' && q[2] == '.' &&
            (q[3] == '/' || q[3] == 0 || q[3] == '?' || q[3] == '#')) {
            while (ni > 0 && norm[ni - 1] != '/')
                ni--;
            if (ni > 0)
                ni--;
            q += 3;
            continue;
        }
        if (ni < (int)sizeof(norm) - 1)
            norm[ni++] = *q;
        q++;
    }
    norm[ni] = 0;
    if (!norm[0])
        copy_bounded(norm, sizeof(norm), "/");
    copy_bounded(out, cap, origin);
    append_bounded(out, cap, norm);
    if (*q == '?')
        append_bounded(out, cap, q);
}
static int hex_val(char c);
/* --- CSS subset -------------------------------------------------------- */
typedef struct {
    u32 color, bg;
    int size, align, hidden, bold;
    int indent;                 /* own margin/padding-left, units */
    int space_top;              /* own margin/padding-top, spacers */
    int space_bottom;           /* own margin/padding-bottom, -1 unset */
    int line_height;            /* px, 0 = normal; inherited */
} css_style;
typedef struct {
    char sel[48];
    css_style st;
    int has_color, has_bg, has_size, has_align, has_hidden;
    int has_indent, has_space_top, has_space_bottom;
    int has_line_height;
} css_rule;
#define CSS_MAX_RULES 2048
static css_rule g_css[CSS_MAX_RULES];
static int g_css_count;
/* CSS custom properties (--x) collected from any rule, last wins */
static char g_css_var_name[256][40];
static char g_css_var_val[256][64];
static int g_css_var_count;
static const char *css_var_lookup(const char *name)
{
    for (int i = g_css_var_count - 1; i >= 0; i--)
        if (seq(g_css_var_name[i], name))
            return g_css_var_val[i];
    return NULL;
}
static u32 css_color_value(const char *v)
{
    while (*v == ' ')
        v++;
    if (ci_starts(v, "var(")) {
        char name[40];
        int ni = 0;
        v += 4;
        while (*v == ' ')
            v++;
        while (*v && *v != ',' && *v != ')' && ni < 39)
            name[ni++] = *v++;
        name[ni] = 0;
        while (ni > 0 && name[ni - 1] == ' ')
            name[--ni] = 0;
        const char *resolved = css_var_lookup(name);
        if (resolved)
            return css_color_value(resolved);
        if (*v == ',')                  /* fallback value */
            return css_color_value(v + 1);
        return 0;
    }
    if (*v == '#') {
        v++;
        int n = 0;
        u32 val = 0;
        while (hex_val(*v) >= 0 && n < 6) {
            val = val * 16 + (u32)hex_val(*v++);
            n++;
        }
        if (n == 3) {
            u32 r = (val >> 8) & 0xf, g = (val >> 4) & 0xf, b = val & 0xf;
            return (r * 17 << 16) | (g * 17 << 8) | (b * 17);
        }
        return val;
    }
    if (ci_starts(v, "rgb(") || ci_starts(v, "rgba(")) {
        /* both rgb(1,2,3) and Tailwind rgb(1 2 3/var(--a,1)) */
        int rgb[3] = {0, 0, 0};
        int idx = 0;
        v += ci_starts(v, "rgba(") ? 5 : 4;
        while (*v && idx < 3) {
            while (*v == ' ' || *v == ',')
                v++;
            if (!(*v >= '0' && *v <= '9'))
                break;
            int num = 0;
            while (*v >= '0' && *v <= '9')
                num = num * 10 + (*v++ - '0');
            if (*v == '%')
                num = num * 255 / 100;
            rgb[idx++] = num > 255 ? 255 : num;
            while (*v && *v != ',' && *v != ')' && *v != ' ' &&
                   *v != '/')
                v++;
        }
        if (idx < 3)
            return 0;
        return ((u32)rgb[0] << 16) | ((u32)rgb[1] << 8) | (u32)rgb[2];
    }
    static const struct { const char *name; u32 rgb; } names[] = {
        {"black", 0x111111}, {"white", 0xf2f2f2}, {"red", 0xe5484d},
        {"green", 0x46a758}, {"blue", 0x3e8ef7}, {"yellow", 0xf5d90a},
        {"orange", 0xf76b15}, {"purple", 0x8e4ec6}, {"pink", 0xe93d82},
        {"gray", 0x8b8d98}, {"grey", 0x8b8d98}, {"teal", 0x12a594},
        {"cyan", 0x00a2c7}, {"brown", 0xad5700}, {"navy", 0x1c3d8f},
        {"silver", 0xc0c0c0}, {"gold", 0xe8c476}, {"lime", 0x99d52a},
        {"magenta", 0xd6409f}, {"maroon", 0x8c2b2b}, {NULL, 0}
    };
    for (int i = 0; names[i].name; i++)
        if (ci_starts(v, names[i].name))
            return names[i].rgb;
    return 0;
}
/* CSS length -> px*100. em/rem use a 16px root, %/vw a ~800px
 * column; auto/var()/calc()/negative -> 0. */
static int css_length_px100(const char *v)
{
    while (*v == ' ')
        v++;
    if (ci_starts(v, "auto") || ci_starts(v, "var(") ||
        ci_starts(v, "calc("))
        return 0;
    if (*v == '-')
        return 0;
    if (*v == '+')
        v++;
    int num = 0, frac = 0, fdig = 0;
    while (*v >= '0' && *v <= '9')
        num = num * 10 + (*v++ - '0');
    if (*v == '.') {
        v++;
        while (*v >= '0' && *v <= '9' && fdig < 2) {
            frac = frac * 10 + (*v++ - '0');
            fdig++;
        }
        while (*v >= '0' && *v <= '9')
            v++;
    }
    while (fdig < 2) {
        frac *= 10;
        fdig++;
    }
    int val100 = num * 100 + frac;
    int px100;
    if (ci_starts(v, "rem") || ci_starts(v, "em"))
        px100 = val100 * 16;
    else if (ci_starts(v, "ch"))
        px100 = val100 * 8;
    else if (*v == '%' || ci_starts(v, "vw"))
        px100 = val100 * 8;
    else
        px100 = val100;         /* px / pt / unitless */
    return px100;
}
/* indent units: 1 unit = 9px on screen, capped */
static int css_length_units(const char *v)
{
    int units = (css_length_px100(v) + 450) / 900;
    return units > 24 ? 24 : units;
}
/* vertical space: spacer lines of 12px, capped at 8 (96px) */
static int css_space_lines(const char *v)
{
    int lines = (css_length_px100(v) + 600) / 1200;
    return lines > 8 ? 8 : lines;
}
/* margin/padding shorthand token for side 0=top 1=right 2=bottom
 * 3=left: 1 value = all, 2 = vertical/horizontal, 3 = top/horiz/
 * bottom, 4 = top/right/bottom/left. */
static void css_shorthand_tok(const char *v, int side, char *out,
                              int cap)
{
    char toks[4][32];
    int n = 0;
    while (*v && n < 4) {
        while (*v == ' ')
            v++;
        if (!*v)
            break;
        int ti = 0;
        while (*v && *v != ' ' && ti < 31)
            toks[n][ti++] = *v++;
        toks[n][ti] = 0;
        while (*v && *v != ' ')
            v++;
        n++;
    }
    int idx = 0;
    if (n == 2)
        idx = (side == 0 || side == 2) ? 0 : 1;
    else if (n == 3)
        idx = side == 0 ? 0 : (side == 2 ? 2 : 1);
    else if (n >= 4)
        idx = side;
    copy_bounded(out, cap, n ? toks[idx] : "0");
}
static int css_shorthand_left_units(const char *v)
{
    char tok[32];
    css_shorthand_tok(v, 3, tok, sizeof(tok));
    return css_length_units(tok);
}
static int css_shorthand_space_lines(const char *v, int side)
{
    char tok[32];
    css_shorthand_tok(v, side, tok, sizeof(tok));
    return css_space_lines(tok);
}
/* line-height -> px (0 = normal). Unitless/% are multiples of an
 * 18px base (1.5 = the 27px default line); px/em/rem are lengths.
 * Clamped so glyphs never overlap badly or lines run away. */
static int css_line_height_px(const char *v)
{
    while (*v == ' ')
        v++;
    if (ci_starts(v, "normal") || ci_starts(v, "initial") ||
        ci_starts(v, "var(") || ci_starts(v, "calc(") || *v == '-')
        return 0;
    int px;
    if (ci_starts(v, "inherit"))
        return -1;              /* caller keeps inherited value */
    /* scan the number to see what unit follows */
    const char *q = v;
    int digits = 0;
    while ((*q >= '0' && *q <= '9') || *q == '.') {
        if (*q >= '0' && *q <= '9')
            digits++;
        q++;
    }
    if (!digits)
        return 0;
    if (*q == '%') {
        int p100 = css_length_px100(v) / 8;   /* percent * 100 */
        px = p100 > 40000 ? 72 : p100 * 18 / 10000;
    }
    else if (ci_starts(q, "px") || ci_starts(q, "em") ||
             ci_starts(q, "rem") || ci_starts(q, "pt"))
        px = css_length_px100(v) / 100;
    else                        /* unitless multiplier */
        px = css_length_px100(v) * 18 / 100;
    if (px < 14)
        px = 14;
    return px > 72 ? 72 : px;
}
static void css_apply_decls(const char *decls, css_style *st,
                            int *has_color, int *has_bg, int *has_size,
                            int *has_align, int *has_hidden,
                            int *has_indent, int *has_space_top,
                            int *has_space_bottom,
                            int *has_line_height)
{
    const char *p = decls;
    /* margin-top + padding-top in one block add up; the first
     * vertical declaration replaces any inherited/rule value. */
    int seen_top = 0, seen_bottom = 0;
    while (*p) {
        while (*p == ' ' || *p == ';' || *p == '\n' || *p == '\t' ||
               *p == '\r')
            p++;
        if (!*p)
            break;
        char prop[32];
        int pi = 0;
        while (*p && *p != ':' && *p != ';' && pi < 31)
            prop[pi++] = *p++;
        prop[pi] = 0;
        while (pi > 0 && prop[pi - 1] == ' ')
            prop[--pi] = 0;
        if (*p != ':') {
            while (*p && *p != ';')
                p++;
            continue;
        }
        p++;
        char val[128];
        int vi = 0;
        while (*p && *p != ';' && vi < 127)
            val[vi++] = *p++;
        val[vi] = 0;
        while (*p && *p != ';')
            p++;
        {
            int lead = 0;
            while (val[lead] == ' ' || val[lead] == '\t')
                lead++;
            if (lead) {
                int k = 0;
                while (val[lead + k]) {
                    val[k] = val[lead + k];
                    k++;
                }
                val[k] = 0;
            }
        }
        if (prop[0] == '-' && prop[1] == '-') {
            if (g_css_var_count < 256) {
                copy_bounded(g_css_var_name[g_css_var_count], 40, prop);
                const char *vv = val;
                while (*vv == ' ')
                    vv++;
                copy_bounded(g_css_var_val[g_css_var_count], 64, vv);
                g_css_var_count++;
            }
        } else if (seq(prop, "color")) {
            u32 c = css_color_value(val);
            if (c) { st->color = c; if (has_color) *has_color = 1; }
        } else if (seq(prop, "background-color") ||
                   seq(prop, "background")) {
            u32 c = css_color_value(val);
            if (c) { st->bg = c; if (has_bg) *has_bg = 1; }
        } else if (seq(prop, "font-size")) {
            int num = 0;
            const char *q = val;
            while (*q == ' ')
                q++;
            while (*q >= '0' && *q <= '9')
                num = num * 10 + (*q++ - '0');
            if (ci_starts(val, "large") || ci_starts(val, "x-large") ||
                num >= 22)
                st->size = 1;
            else if (ci_starts(val, "small") || (num > 0 && num <= 12))
                st->size = 2;
            else
                st->size = 0;
            if (has_size) *has_size = 1;
        } else if (seq(prop, "font-weight")) {
            st->bold = ci_starts(val, "bold") || ci_starts(val, "6") ||
                       ci_starts(val, "7") || ci_starts(val, "8");
        } else if (seq(prop, "text-align")) {
            st->align = ci_starts(val, "center") ? 1
                        : (ci_starts(val, "right") ||
                           ci_starts(val, "end")) ? 2 : 0;
            if (has_align) *has_align = 1;
        } else if (seq(prop, "margin-left") ||
                   seq(prop, "padding-left") ||
                   seq(prop, "margin-inline-start") ||
                   seq(prop, "padding-inline-start") ||
                   seq(prop, "text-indent")) {
            st->indent = css_length_units(val);
            if (has_indent) *has_indent = 1;
        } else if (seq(prop, "margin-top") ||
                   seq(prop, "padding-top") ||
                   seq(prop, "margin-block-start") ||
                   seq(prop, "padding-block-start")) {
            int lines = css_space_lines(val);
            st->space_top = seen_top ? st->space_top + lines : lines;
            if (st->space_top > 8) st->space_top = 8;
            seen_top = 1;
            if (has_space_top) *has_space_top = 1;
        } else if (seq(prop, "margin-bottom") ||
                   seq(prop, "padding-bottom") ||
                   seq(prop, "margin-block-end") ||
                   seq(prop, "padding-block-end")) {
            int lines = css_space_lines(val);
            st->space_bottom = seen_bottom
                                   ? st->space_bottom + lines
                                   : lines;
            if (st->space_bottom > 8) st->space_bottom = 8;
            seen_bottom = 1;
            if (has_space_bottom) *has_space_bottom = 1;
        } else if (seq(prop, "margin") || seq(prop, "padding")) {
            st->indent = css_shorthand_left_units(val);
            if (has_indent) *has_indent = 1;
            int top = css_shorthand_space_lines(val, 0);
            int bottom = css_shorthand_space_lines(val, 2);
            st->space_top = seen_top ? st->space_top + top : top;
            if (st->space_top > 8) st->space_top = 8;
            seen_top = 1;
            if (has_space_top) *has_space_top = 1;
            st->space_bottom = seen_bottom
                                   ? st->space_bottom + bottom
                                   : bottom;
            if (st->space_bottom > 8) st->space_bottom = 8;
            seen_bottom = 1;
            if (has_space_bottom) *has_space_bottom = 1;
        } else if (seq(prop, "line-height")) {
            int lh = css_line_height_px(val);
            if (lh >= 0) {
                st->line_height = lh;
                if (has_line_height) *has_line_height = 1;
            }
        } else if (seq(prop, "font")) {
            /* font: [style] size[/line-height] family */
            for (const char *q = val; *q; q++)
                if (*q == '/') {
                    int lh = css_line_height_px(q + 1);
                    if (lh >= 0) {
                        st->line_height = lh;
                        if (has_line_height) *has_line_height = 1;
                    }
                    break;
                }
        } else if (seq(prop, "display")) {
            st->hidden = ci_starts(val, "none");
            if (has_hidden) *has_hidden = 1;
        } else if (seq(prop, "visibility")) {
            st->hidden = ci_starts(val, "hidden");
            if (has_hidden) *has_hidden = 1;
        }
    }
}
static void parse_css(const char *css)
{
    const char *p = css;
    while (*p && g_css_count < CSS_MAX_RULES) {
        /* skip comments and whitespace */
        if (p[0] == '/' && p[1] == '*') {
            p += 2;
            while (*p && !(p[0] == '*' && p[1] == '/'))
                p++;
            if (*p) p += 2;
            continue;
        }
        if (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r') {
            p++;
            continue;
        }
        if (*p == '@') {
            int is_media = ci_starts(p, "@media") ||
                           ci_starts(p, "@supports");
            while (*p && *p != '{' && *p != ';')
                p++;
            if (*p == '{') {
                if (is_media) {
                    /* apply inner rules unconditionally: our
                     * viewport is a desktop window anyway */
                    p++;
                    continue;
                }
                int depth = 0;
                while (*p) {
                    if (*p == '{') depth++;
                    else if (*p == '}' && --depth == 0) { p++; break; }
                    p++;
                }
            } else if (*p == ';')
                p++;
            continue;
        }
        if (*p == '}') {                /* end of @media block */
            p++;
            continue;
        }
        char sel[48];
        int si = 0;
        while (*p && *p != '{' && *p != '}') {
            if (si < 47)
                sel[si++] = *p;
            p++;
        }
        sel[si] = 0;
        if (*p != '{') {
            if (*p == '}')
                p++;
            continue;
        }
        p++;
        static char decls[8192];
        int di = 0;
        int depth = 1;
        while (*p && depth > 0) {
            if (*p == '{') depth++;
            else if (*p == '}') {
                depth--;
                if (depth == 0) { p++; break; }
            }
            if (di < 8180)
                decls[di++] = *p;
            p++;
        }
        decls[di] = 0;
        /* selector list: take each comma part */
        char *part = sel;
        for (;;) {
            char *comma = part;
            while (*comma && *comma != ',')
                comma++;
            int last = *comma == 0;
            *comma = 0;
            while (*part == ' ')
                part++;
            int len = slen(part);
            while (len > 0 && part[len - 1] == ' ')
                part[--len] = 0;
            /* keep only the last simple selector of a descendant chain */
            char *simple = part;
            for (char *q = part; *q; q++)
                if (*q == ' ' || *q == '>')
                    simple = q + 1;
            if (simple[0] && g_css_count < CSS_MAX_RULES) {
                css_rule *r = &g_css[g_css_count];
                int wi = 0;
                for (int ri = 0; simple[ri] &&
                     wi < (int)sizeof(r->sel) - 1; ri++) {
                    if (simple[ri] == '\\' && simple[ri + 1])
                        ri++;
                    r->sel[wi++] = simple[ri];
                }
                r->sel[wi] = 0;
                for (int ri = 1; r->sel[ri]; ri++)
                    if (r->sel[ri] == ':') {
                        r->sel[ri] = 0;
                        break;
                    }
                r->st.color = 0; r->st.bg = 0; r->st.size = 0;
                r->st.align = 0; r->st.hidden = 0; r->st.bold = 0;
                r->st.indent = 0;
                r->st.space_top = 0; r->st.space_bottom = 0;
                r->st.line_height = 0;
                r->has_color = r->has_bg = r->has_size = 0;
                r->has_align = r->has_hidden = r->has_indent = 0;
                r->has_space_top = r->has_space_bottom = 0;
                r->has_line_height = 0;
                css_apply_decls(decls, &r->st, &r->has_color, &r->has_bg,
                                &r->has_size, &r->has_align, &r->has_hidden,
                                &r->has_indent, &r->has_space_top,
                                &r->has_space_bottom,
                                &r->has_line_height);
                g_css_count++;
            }
            if (last)
                break;
            part = comma + 1;
        }
    }
}
static int css_selector_matches(const char *sel, const char *tag,
                                const char *cls, const char *id)
{
    /* forms: tag, .cls, #id, tag.cls, * */
    if (seq(sel, "*"))
        return 1;
    if (sel[0] == '.') {
        /* class list may hold several names */
        const char *want = sel + 1;
        int wlen = slen(want);
        const char *p = cls;
        while (*p) {
            while (*p == ' ')
                p++;
            const char *start = p;
            while (*p && *p != ' ')
                p++;
            if ((int)(p - start) == wlen) {
                int same = 1;
                for (int i = 0; i < wlen; i++)
                    if (start[i] != want[i])
                        same = 0;
                if (same)
                    return 1;
            }
        }
        return 0;
    }
    if (sel[0] == '#')
        return seq(sel + 1, id);
    const char *dot = sel;
    while (*dot && *dot != '.')
        dot++;
    if (*dot == '.') {
        char t[24];
        int ti = 0;
        while (sel + ti < dot && ti < 23) {
            t[ti] = sel[ti];
            ti++;
        }
        t[ti] = 0;
        return ci_starts(tag, t) && slen(tag) == ti &&
               css_selector_matches(dot, tag, cls, id);
    }
    return ci_starts(sel, tag) && slen(sel) == slen(tag);
}

static void decode_chunked_inplace(char *body)
{
    char *src = body, *dst = body;
    for (;;) {
        int size = 0, any = 0;
        while (hex_val(*src) >= 0) {
            size = size * 16 + hex_val(*src++);
            any = 1;
        }
        while (*src && *src != '\n')
            src++;
        if (*src == '\n')
            src++;
        if (!any || size == 0)
            break;
        for (int i = 0; i < size && src[i]; i++)
            *dst++ = src[i];
        src += size;
        while (*src == '\r' || *src == '\n')
            src++;
    }
    *dst = 0;
}
/* --- subresource fetch (CSS/JS/iframe) --------------------------------- */
static int fetch_url_raw(const char *url, char *out, int cap)
{
    const char *p = url;
    int use_https = 1;
    if (ci_starts(p, "http://")) { p += 7; use_https = 0; }
    else if (ci_starts(p, "https://")) p += 8;
    else
        return -1;
    char host[80], path[512];
    int hi = 0;
    while (*p && *p != '/' && *p != ':' && hi < 79)
        host[hi++] = *p++;
    host[hi] = 0;
    int port = use_https ? 443 : 80;
    if (*p == ':') {
        p++;
        port = 0;
        while (*p >= '0' && *p <= '9')
            port = port * 10 + (*p++ - '0');
    }
    copy_bounded(path, sizeof(path), *p ? p : "/");
    if (!host[0] || !g_have_ip)
        return -1;
    u8 ip[4];
    if (!parse_ip(host, ip) && !dns_resolve(host, ip))
        return -1;
    int n = use_https ? https_get(ip, (u16)port, host, path)
                      : http_get(ip, (u16)port, host, path);
    if (n <= 0)
        return -1;
    char *body = g_http_buf;
    for (int i = 0; g_http_buf[i]; i++) {
        if (g_http_buf[i] == '\r' && g_http_buf[i + 1] == '\n' &&
            g_http_buf[i + 2] == '\r' && g_http_buf[i + 3] == '\n') {
            body = g_http_buf + i + 4;
            break;
        }
        if (g_http_buf[i] == '\n' && g_http_buf[i + 1] == '\n') {
            body = g_http_buf + i + 2;
            break;
        }
    }
    for (int i = 0; g_http_buf[i] && g_http_buf + i < body; i++)
        if (ci_starts(g_http_buf + i, "\nTransfer-Encoding:") &&
            ci_starts(g_http_buf + i + 19, " chunked"))
            decode_chunked_inplace(body);
    copy_bounded(out, cap, body);
    return slen(out);
}


/* --- PNG images -------------------------------------------------------
 * From-scratch DEFLATE inflate + PNG decoder: color types 0 (gray),
 * 2 (RGB), 3 (palette), 4 (gray+alpha), 6 (RGBA); bit depths 1/2/4/8
 * for gray/palette, 8/16 for color; non-interlaced only (Adam7 falls
 * back to the placeholder). Decoded images are box-averaged down to
 * fit IMG_MAX_W x IMG_MAX_H and stored as 0xAARRGGBB. */
#define IMG_FILE_CAP 9437184
#define IMG_RAW_CAP 6291456
static u8 g_img_file[IMG_FILE_CAP];
static u8 g_img_raw[IMG_RAW_CAP];

typedef struct {
    const u8 *data;
    int len;
    int pos;
    u32 bitbuf;
    int bitcnt;
} inflate_state;
static int inflate_bits(inflate_state *s, int need)
{
    while (s->bitcnt < need) {
        if (s->pos >= s->len)
            return -1;
        s->bitbuf |= (u32)s->data[s->pos++] << s->bitcnt;
        s->bitcnt += 8;
    }
    int v = (int)(s->bitbuf & ((need == 32) ? 0xffffffffu
                                            : ((1u << need) - 1u)));
    s->bitbuf >>= need;
    s->bitcnt -= need;
    return v;
}
typedef struct {
    short counts[16];
    short symbols[288];
} huff_table;
static int huff_build(huff_table *h, const u8 *lengths, int n)
{
    for (int i = 0; i < 16; i++)
        h->counts[i] = 0;
    for (int i = 0; i < n; i++)
        h->counts[lengths[i]]++;
    if (h->counts[0] == n)
        return -1;
    int left = 1;
    for (int len = 1; len < 16; len++) {
        left <<= 1;
        left -= h->counts[len];
        if (left < 0)
            return -1;
    }
    short offs[16];
    offs[1] = 0;
    for (int len = 1; len < 15; len++)
        offs[len + 1] = (short)(offs[len] + h->counts[len]);
    for (int i = 0; i < n; i++)
        if (lengths[i])
            h->symbols[offs[lengths[i]]++] = (short)i;
    return 0;
}
static int huff_decode(inflate_state *s, const huff_table *h)
{
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++) {
        int bit = inflate_bits(s, 1);
        if (bit < 0)
            return -1;
        code |= bit;
        int count = h->counts[len];
        if (code - first < count)
            return h->symbols[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return -1;
}
static const short g_len_base[29] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
};
static const u8 g_len_extra[29] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
    3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
};
static const short g_dist_base[30] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
    257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
    8193, 12289, 16385, 24577
};
static const u8 g_dist_extra[30] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
    7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
};
/* Inflate a raw DEFLATE stream. Returns bytes written or -1. */
static int inflate_raw(const u8 *src, int src_len, u8 *dst, int dst_cap)
{
    inflate_state s;
    s.data = src; s.len = src_len; s.pos = 0;
    s.bitbuf = 0; s.bitcnt = 0;
    int out = 0;
    for (;;) {
        int bfinal = inflate_bits(&s, 1);
        int btype = inflate_bits(&s, 2);
        if (bfinal < 0 || btype < 0 || btype == 3)
            return -1;
        if (btype == 0) {
            s.bitbuf = 0;
            s.bitcnt = 0;
            if (s.pos + 4 > s.len)
                return -1;
            int len = s.data[s.pos] | (s.data[s.pos + 1] << 8);
            int nlen = s.data[s.pos + 2] | (s.data[s.pos + 3] << 8);
            s.pos += 4;
            if (len != (nlen ^ 0xffff) || s.pos + len > s.len ||
                out + len > dst_cap)
                return -1;
            for (int i = 0; i < len; i++)
                dst[out++] = s.data[s.pos++];
        } else {
            huff_table lit, dist;
            if (btype == 1) {
                u8 lengths[288];
                for (int i = 0; i < 144; i++) lengths[i] = 8;
                for (int i = 144; i < 256; i++) lengths[i] = 9;
                for (int i = 256; i < 280; i++) lengths[i] = 7;
                for (int i = 280; i < 288; i++) lengths[i] = 8;
                if (huff_build(&lit, lengths, 288) != 0)
                    return -1;
                for (int i = 0; i < 30; i++) lengths[i] = 5;
                if (huff_build(&dist, lengths, 30) != 0)
                    return -1;
            } else {
                int hlit = inflate_bits(&s, 5);
                int hdist = inflate_bits(&s, 5);
                int hclen = inflate_bits(&s, 4);
                if (hlit < 0 || hdist < 0 || hclen < 0)
                    return -1;
                hlit += 257;
                hdist += 1;
                hclen += 4;
                static const u8 order[19] = {
                    16, 17, 18, 0, 8, 7, 9, 6, 10, 5,
                    11, 4, 12, 3, 13, 2, 14, 1, 15
                };
                u8 clen[19];
                for (int i = 0; i < 19; i++)
                    clen[i] = 0;
                for (int i = 0; i < hclen; i++) {
                    int v = inflate_bits(&s, 3);
                    if (v < 0)
                        return -1;
                    clen[order[i]] = (u8)v;
                }
                huff_table ctab;
                if (huff_build(&ctab, clen, 19) != 0)
                    return -1;
                u8 lengths[288 + 32];
                int total = hlit + hdist;
                int i = 0;
                while (i < total) {
                    int sym = huff_decode(&s, &ctab);
                    if (sym < 0)
                        return -1;
                    if (sym < 16) {
                        lengths[i++] = (u8)sym;
                    } else if (sym == 16) {
                        if (i == 0)
                            return -1;
                        int rep = inflate_bits(&s, 2);
                        if (rep < 0)
                            return -1;
                        rep += 3;
                        if (i + rep > total)
                            return -1;
                        while (rep-- > 0) {
                            lengths[i] = lengths[i - 1];
                            i++;
                        }
                    } else {
                        int rep = inflate_bits(&s, sym == 17 ? 3 : 7);
                        if (rep < 0)
                            return -1;
                        rep += sym == 17 ? 3 : 11;
                        if (i + rep > total)
                            return -1;
                        while (rep-- > 0)
                            lengths[i++] = 0;
                    }
                }
                if (huff_build(&lit, lengths, hlit) != 0)
                    return -1;
                if (huff_build(&dist, lengths + hlit, hdist) != 0)
                    return -1;
            }
            for (;;) {
                int sym = huff_decode(&s, &lit);
                if (sym < 0)
                    return -1;
                if (sym < 256) {
                    if (out >= dst_cap)
                        return -1;
                    dst[out++] = (u8)sym;
                } else if (sym == 256) {
                    break;
                } else {
                    int li = sym - 257;
                    if (li >= 29)
                        return -1;
                    int length = g_len_base[li];
                    if (g_len_extra[li]) {
                        int e = inflate_bits(&s, g_len_extra[li]);
                        if (e < 0)
                            return -1;
                        length += e;
                    }
                    int dsym = huff_decode(&s, &dist);
                    if (dsym < 0 || dsym >= 30)
                        return -1;
                    int distance = g_dist_base[dsym];
                    if (g_dist_extra[dsym]) {
                        int e = inflate_bits(&s, g_dist_extra[dsym]);
                        if (e < 0)
                            return -1;
                        distance += e;
                    }
                    if (distance > out || out + length > dst_cap)
                        return -1;
                    for (int i = 0; i < length; i++) {
                        dst[out] = dst[out - distance];
                        out++;
                    }
                }
            }
        }
        if (bfinal)
            break;
    }
    return out;
}
static u32 png_be32(const u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) |
           ((u32)p[2] << 8) | (u32)p[3];
}
/* Decode PNG bytes in g_img_file[0..len) into image slot. 1 = ok. */
static int png_decode(const u8 *data, int len, int slot)
{
    static const u8 sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    if (len < 8)
        return 0;
    for (int i = 0; i < 8; i++)
        if (data[i] != sig[i])
            return 0;
    int w = 0, h = 0, depth = 0, ctype = -1, interlace = 0;
    u8 palette[256][3];
    u8 trns_alpha[256];
    int palette_n = 0, trns_n = 0;
    int trns_gray = -1, trns_r = -1, trns_g = -1, trns_b = -1;
    /* Gather IDAT payloads in place at the front of a scratch copy:
     * compaction only moves bytes backward, so it is safe in g_img_file
     * when data == g_img_file (the only caller). Host tests pass their
     * own buffer, so copy first when needed. */
    u8 *work = g_img_file;
    if (data != g_img_file) {
        if (len > IMG_FILE_CAP)
            return 0;
        for (int i = 0; i < len; i++)
            work[i] = data[i];
    }
    int idat_len = 0;
    int pos = 8;
    while (pos + 12 <= len) {
        u32 clen = png_be32(work + pos);
        const u8 *type = work + pos + 4;
        const u8 *body = work + pos + 8;
        if (clen > (u32)(len - pos - 12))
            return 0;
        if (type[0] == 'I' && type[1] == 'H' && type[2] == 'D' &&
            type[3] == 'R' && clen >= 13) {
            w = (int)png_be32(body);
            h = (int)png_be32(body + 4);
            depth = body[8];
            ctype = body[9];
            interlace = body[12];
        } else if (type[0] == 'P' && type[1] == 'L' &&
                   type[2] == 'T' && type[3] == 'E') {
            palette_n = (int)(clen / 3);
            if (palette_n > 256)
                palette_n = 256;
            for (int i = 0; i < palette_n; i++) {
                palette[i][0] = body[i * 3];
                palette[i][1] = body[i * 3 + 1];
                palette[i][2] = body[i * 3 + 2];
            }
        } else if (type[0] == 't' && type[1] == 'R' &&
                   type[2] == 'N' && type[3] == 'S') {
            if (ctype == 3) {
                trns_n = (int)clen;
                if (trns_n > 256)
                    trns_n = 256;
                for (int i = 0; i < trns_n; i++)
                    trns_alpha[i] = body[i];
            } else if (ctype == 0 && clen >= 2) {
                trns_gray = (body[0] << 8) | body[1];
            } else if (ctype == 2 && clen >= 6) {
                trns_r = (body[0] << 8) | body[1];
                trns_g = (body[2] << 8) | body[3];
                trns_b = (body[4] << 8) | body[5];
            }
        } else if (type[0] == 'I' && type[1] == 'D' &&
                   type[2] == 'A' && type[3] == 'T') {
            for (u32 i = 0; i < clen; i++)
                work[idat_len++] = body[i];
        } else if (type[0] == 'I' && type[1] == 'E' &&
                   type[2] == 'N' && type[3] == 'D') {
            break;
        }
        pos += 12 + (int)clen;
    }
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192 || interlace != 0 ||
        idat_len < 2)
        return 0;
    int channels;
    switch (ctype) {
    case 0: channels = 1; break;
    case 2: channels = 3; break;
    case 3: channels = 1; break;
    case 4: channels = 2; break;
    case 6: channels = 4; break;
    default: return 0;
    }
    if (ctype == 0 || ctype == 3) {
        if (depth != 1 && depth != 2 && depth != 4 && depth != 8 &&
            !(ctype == 0 && depth == 16))
            return 0;
    } else if (depth != 8 && depth != 16) {
        return 0;
    }
    int bits_per_px = channels * depth;
    int row_bytes = (w * bits_per_px + 7) / 8;
    int filter_bpp = (bits_per_px + 7) / 8;
    if (filter_bpp < 1)
        filter_bpp = 1;
    if ((long)h * (row_bytes + 1) > IMG_RAW_CAP)
        return 0;
    /* zlib stream: 2-byte header, raw deflate, adler32 (unchecked). */
    int raw_len = inflate_raw(work + 2, idat_len - 2, g_img_raw,
                              IMG_RAW_CAP);
    if (raw_len < h * (row_bytes + 1))
        return 0;
    /* Unfilter in place, row by row. */
    for (int y = 0; y < h; y++) {
        if ((y & 0x3f) == 0) ui_pump();
        u8 *row = g_img_raw + y * (row_bytes + 1) + 1;
        const u8 *prev = y ? g_img_raw + (y - 1) * (row_bytes + 1) + 1
                           : NULL;
        int filter = g_img_raw[y * (row_bytes + 1)];
        for (int i = 0; i < row_bytes; i++) {
            int a = i >= filter_bpp ? row[i - filter_bpp] : 0;
            int b = prev ? prev[i] : 0;
            int c = (prev && i >= filter_bpp) ? prev[i - filter_bpp] : 0;
            int v = row[i];
            switch (filter) {
            case 0: break;
            case 1: v += a; break;
            case 2: v += b; break;
            case 3: v += (a + b) / 2; break;
            case 4: {
                int p = a + b - c;
                int pa = p > a ? p - a : a - p;
                int pb = p > b ? p - b : b - p;
                int pc = p > c ? p - c : c - p;
                v += (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
                break;
            }
            default: return 0;
            }
            row[i] = (u8)v;
        }
    }
    /* Destination size: fit the box, never upscale. */
    int dw = w, dh = h;
    if (dw > IMG_MAX_W) {
        dh = dh * IMG_MAX_W / dw;
        dw = IMG_MAX_W;
    }
    if (dh > IMG_MAX_H) {
        dw = dw * IMG_MAX_H / dh;
        dh = IMG_MAX_H;
    }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    int maxval = depth == 16 ? 65535 : ((1 << depth) - 1);
    for (int dy = 0; dy < dh; dy++) {
        int sy0 = dy * h / dh;
        int sy1 = (dy + 1) * h / dh;
        if (sy1 <= sy0)
            sy1 = sy0 + 1;
        for (int dx = 0; dx < dw; dx++) {
            int sx0 = dx * w / dw;
            int sx1 = (dx + 1) * w / dw;
            if (sx1 <= sx0)
                sx1 = sx0 + 1;
            /* Cap the averaging box so huge sources stay fast. */
            int stepx = (sx1 - sx0) > 8 ? (sx1 - sx0) / 8 : 1;
            int stepy = (sy1 - sy0) > 8 ? (sy1 - sy0) / 8 : 1;
            long sr = 0, sg = 0, sb = 0, sa = 0;
            int cnt = 0;
            for (int yy = sy0; yy < sy1; yy += stepy) {
                const u8 *row = g_img_raw + yy * (row_bytes + 1) + 1;
                for (int xx = sx0; xx < sx1; xx += stepx) {
                    int r = 0, g = 0, b = 0, a = 255;
                    if (depth < 8) {
                        int bitpos = xx * depth;
                        int byte = row[bitpos / 8];
                        int shift = 8 - depth - (bitpos % 8);
                        int v = (byte >> shift) & maxval;
                        if (ctype == 3) {
                            if (v < palette_n) {
                                r = palette[v][0];
                                g = palette[v][1];
                                b = palette[v][2];
                            }
                            if (v < trns_n)
                                a = trns_alpha[v];
                        } else {
                            r = g = b = v * 255 / maxval;
                            if (v == trns_gray)
                                a = 0;
                        }
                    } else {
                        const u8 *px = row + xx * channels *
                                       (depth / 8);
                        int v[4] = { 0, 0, 0, 255 };
                        for (int ch = 0; ch < channels; ch++)
                            v[ch] = depth == 16
                                ? ((px[ch * 2] << 8) | px[ch * 2 + 1])
                                : px[ch];
                        if (ctype == 0) {
                            r = g = b = depth == 16 ? v[0] >> 8 : v[0];
                            if (v[0] == trns_gray)
                                a = 0;
                        } else if (ctype == 3) {
                            int idx = v[0];
                            if (idx < palette_n) {
                                r = palette[idx][0];
                                g = palette[idx][1];
                                b = palette[idx][2];
                            }
                            if (idx < trns_n)
                                a = trns_alpha[idx];
                        } else if (ctype == 4) {
                            r = g = b = depth == 16 ? v[0] >> 8 : v[0];
                            a = depth == 16 ? v[1] >> 8 : v[1];
                        } else {
                            r = depth == 16 ? v[0] >> 8 : v[0];
                            g = depth == 16 ? v[1] >> 8 : v[1];
                            b = depth == 16 ? v[2] >> 8 : v[2];
                            if (ctype == 6)
                                a = depth == 16 ? v[3] >> 8 : v[3];
                            else if (v[0] == trns_r && v[1] == trns_g &&
                                     v[2] == trns_b)
                                a = 0;
                        }
                    }
                    sr += (long)r * a;
                    sg += (long)g * a;
                    sb += (long)b * a;
                    sa += a;
                    cnt++;
                }
            }
            int a = cnt ? (int)(sa / cnt) : 255;
            int r = sa ? (int)(sr / sa) : 0;
            int g = sa ? (int)(sg / sa) : 0;
            int b = sa ? (int)(sb / sa) : 0;
            g_img_px[slot][dy * IMG_MAX_W + dx] =
                ((u32)a << 24) | ((u32)r << 16) | ((u32)g << 8) |
                (u32)b;
        }
    }
    g_img_w[slot] = dw;
    g_img_h[slot] = dh;
    return 1;
}
/* --- JPEG images ------------------------------------------------------
 * From-scratch baseline JPEG decoder: SOF0/SOF1, 8-bit, 1/3/4
 * components (gray, YCbCr/RGB, Adobe CMYK/YCCK), any sampling up to
 * 4x4, restart markers. Progressive (SOF2) falls back to the
 * placeholder. Decoding streams MCU by MCU into box-average
 * accumulators, so full-size photos (e.g. 5184x3456) need no
 * full-resolution plane. Output fits IMG_MAX_W x IMG_MAX_H. */
static const u8 jpg_zigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};
/* (Cu/2)*cos((2x+1)*u*pi/16) scaled by 4096, [x][u]. */
static const short jpg_idct_tab[8][8] = {
    {1448, 2009, 1892, 1703, 1448, 1138, 784, 400},
    {1448, 1703, 784, -400, -1448, -2009, -1892, -1138},
    {1448, 1138, -784, -2009, -1448, 400, 1892, 1703},
    {1448, 400, -1892, -1138, 1448, 1703, -784, -2009},
    {1448, -400, -1892, 1138, 1448, -1703, -784, 2009},
    {1448, -1138, -784, 2009, -1448, -400, 1892, -1703},
    {1448, -1703, 784, 400, -1448, 2009, -1892, 1138},
    {1448, -2009, 1892, -1703, 1448, -1138, 784, -400},
};
typedef struct {
    int mincode[17];
    int maxcode[17];
    int valptr[17];
    u8 vals[256];
    int ok;
} jpg_huff;
typedef struct {
    int id, h, v, tq, td, ta, dc_pred;
} jpg_comp;
typedef struct {
    const u8 *data;
    int len, pos;
    u32 bitbuf;
    int bitcnt;
    int marker; /* pending marker byte after 0xFF, or -1 */
} jpg_bits;
static void jpg_fill(jpg_bits *b)
{
    while (b->bitcnt <= 24) {
        int byte;
        if (b->marker >= 0 || b->pos >= b->len) {
            byte = 0xff; /* pad with 1 bits past the scan */
        } else if (b->data[b->pos] == 0xff) {
            if (b->pos + 1 < b->len && b->data[b->pos + 1] == 0) {
                byte = 0xff;
                b->pos += 2;
            } else if (b->pos + 1 < b->len &&
                       b->data[b->pos + 1] == 0xff) {
                b->pos++; /* fill byte */
                continue;
            } else {
                b->marker = (b->pos + 1 < b->len)
                                ? b->data[b->pos + 1] : 0xd9;
                byte = 0xff;
            }
        } else {
            byte = b->data[b->pos++];
        }
        b->bitbuf |= (u32)byte << (24 - b->bitcnt);
        b->bitcnt += 8;
    }
}
static int jpg_getbits(jpg_bits *b, int n)
{
    if (n == 0)
        return 0;
    jpg_fill(b);
    int v = (int)(b->bitbuf >> (32 - n));
    b->bitbuf <<= n;
    b->bitcnt -= n;
    return v;
}
static int jpg_huff_decode(jpg_bits *b, const jpg_huff *h)
{
    int code = jpg_getbits(b, 1);
    for (int l = 1; l <= 16; l++) {
        if (h->maxcode[l] >= 0 && code <= h->maxcode[l])
            return h->vals[h->valptr[l] + code - h->mincode[l]];
        code = (code << 1) | jpg_getbits(b, 1);
    }
    return -1;
}
static int jpg_receive_extend(jpg_bits *b, int s)
{
    if (s == 0)
        return 0;
    int v = jpg_getbits(b, s);
    if (v < (1 << (s - 1)))
        v -= (1 << s) - 1;
    return v;
}
static int jpg_clamp(int v)
{
    return v < 0 ? 0 : (v > 255 ? 255 : v);
}
/* Dequantized coefficients (natural order) -> 8x8 samples +128. */
static void jpg_idct_block(const int *coef, u8 *out)
{
    int any_ac = 0;
    for (int i = 1; i < 64; i++)
        if (coef[i])
            any_ac = 1;
    if (!any_ac) {
        int v = jpg_clamp(((coef[0] + 4) >> 3) + 128);
        for (int i = 0; i < 64; i++)
            out[i] = (u8)v;
        return;
    }
    int tmp[64];
    for (int y = 0; y < 8; y++) {
        const int *row = coef + y * 8;
        int nz = 0;
        for (int u = 0; u < 8; u++)
            if (row[u])
                nz = 1;
        for (int x = 0; x < 8; x++) {
            if (!nz) {
                tmp[y * 8 + x] = 0;
                continue;
            }
            int s = 512;
            for (int u = 0; u < 8; u++)
                s += row[u] * jpg_idct_tab[x][u];
            tmp[y * 8 + x] = s >> 10; /* value * 4 */
        }
    }
    for (int x = 0; x < 8; x++) {
        for (int y = 0; y < 8; y++) {
            int s = 8192;
            for (int v = 0; v < 8; v++)
                s += tmp[v * 8 + x] * jpg_idct_tab[y][v];
            out[y * 8 + x] = (u8)jpg_clamp((s >> 14) + 128);
        }
    }
}
static int jpg_sum[IMG_MAX_W * IMG_MAX_H * 3];
static short jpg_dx[16384];
static u8 jpg_blocks[4][16][64];
/* Decode JPEG bytes into image slot. 1 = ok. */
static int jpeg_decode(const u8 *data, int len, int slot)
{
    if (len < 4 || data[0] != 0xff || data[1] != 0xd8)
        return 0;
    static u16 qt[4][64];
    static jpg_huff huff[2][4];
    jpg_comp comp[4];
    int qt_ok[4] = { 0, 0, 0, 0 };
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 4; j++)
            huff[i][j].ok = 0;
    int w = 0, h = 0, ncomp = 0, restart = 0, adobe = -1;
    int pos = 2;
    while (pos + 4 <= len) {
        if (data[pos] != 0xff) { /* resync */
            pos++;
            continue;
        }
        int marker = data[pos + 1];
        if (marker == 0xff || marker == 0) {
            pos++;
            continue;
        }
        pos += 2;
        if (marker == 0xd9)
            break;
        if (marker >= 0xd0 && marker <= 0xd7)
            continue;
        if (pos + 2 > len)
            return 0;
        int seglen = (data[pos] << 8) | data[pos + 1];
        if (seglen < 2 || pos + seglen > len)
            return 0;
        const u8 *seg = data + pos + 2;
        int segn = seglen - 2;
        if (marker == 0xdb) { /* DQT */
            int p = 0;
            while (p < segn) {
                int pq = seg[p] >> 4, tq = seg[p] & 15;
                p++;
                if (tq > 3)
                    return 0;
                if (pq == 0) {
                    if (p + 64 > segn)
                        return 0;
                    for (int i = 0; i < 64; i++)
                        qt[tq][i] = seg[p + i];
                    p += 64;
                } else {
                    if (p + 128 > segn)
                        return 0;
                    for (int i = 0; i < 64; i++)
                        qt[tq][i] = (u16)((seg[p + 2 * i] << 8) |
                                          seg[p + 2 * i + 1]);
                    p += 128;
                }
                qt_ok[tq] = 1;
            }
        } else if (marker == 0xc4) { /* DHT */
            int p = 0;
            while (p < segn) {
                int tc = seg[p] >> 4, th = seg[p] & 15;
                p++;
                if (tc > 1 || th > 3 || p + 16 > segn)
                    return 0;
                jpg_huff *hf = &huff[tc][th];
                int total = 0;
                for (int i = 0; i < 16; i++)
                    total += seg[p + i];
                if (total > 256 || p + 16 + total > segn)
                    return 0;
                int code = 0, k = 0;
                for (int l = 1; l <= 16; l++) {
                    int cnt = seg[p + l - 1];
                    if (cnt) {
                        hf->valptr[l] = k;
                        hf->mincode[l] = code;
                        hf->maxcode[l] = code + cnt - 1;
                        k += cnt;
                        code = (code + cnt) << 1;
                    } else {
                        hf->maxcode[l] = -1;
                        code <<= 1;
                    }
                }
                for (int i = 0; i < total; i++)
                    hf->vals[i] = seg[p + 16 + i];
                hf->ok = 1;
                p += 16 + total;
            }
        } else if (marker == 0xdd) { /* DRI */
            if (segn >= 2)
                restart = (seg[0] << 8) | seg[1];
        } else if (marker == 0xee) { /* APP14 Adobe */
            if (segn >= 12 && seg[0] == 'A' && seg[1] == 'd' &&
                seg[2] == 'o' && seg[3] == 'b' && seg[4] == 'e')
                adobe = seg[11];
        } else if (marker == 0xc0 || marker == 0xc1) { /* SOF0/1 */
            if (segn < 6 || seg[0] != 8)
                return 0;
            h = (seg[1] << 8) | seg[2];
            w = (seg[3] << 8) | seg[4];
            ncomp = seg[5];
            if (w < 1 || h < 1 || w > 16384 || h > 16384 ||
                (ncomp != 1 && ncomp != 3 && ncomp != 4) ||
                segn < 6 + 3 * ncomp)
                return 0;
            for (int i = 0; i < ncomp; i++) {
                comp[i].id = seg[6 + 3 * i];
                comp[i].h = seg[7 + 3 * i] >> 4;
                comp[i].v = seg[7 + 3 * i] & 15;
                comp[i].tq = seg[8 + 3 * i];
                comp[i].dc_pred = 0;
                if (comp[i].h < 1 || comp[i].h > 4 ||
                    comp[i].v < 1 || comp[i].v > 4 ||
                    comp[i].tq > 3)
                    return 0;
            }
        } else if (marker == 0xc2) { /* progressive: placeholder */
            return 0;
        } else if (marker == 0xda) { /* SOS: decode the scan */
            if (!w || segn < 1)
                return 0;
            int ns = seg[0];
            if (ns < 1 || ns > 4 || segn < 1 + 2 * ns)
                return 0;
            int scan_idx[4];
            for (int i = 0; i < ns; i++) {
                int id = seg[1 + 2 * i];
                int tt = seg[2 + 2 * i];
                scan_idx[i] = -1;
                for (int j = 0; j < ncomp; j++)
                    if (comp[j].id == id)
                        scan_idx[i] = j;
                if (scan_idx[i] < 0)
                    return 0;
                comp[scan_idx[i]].td = tt >> 4;
                comp[scan_idx[i]].ta = tt & 15;
                if (comp[scan_idx[i]].td > 3 ||
                    comp[scan_idx[i]].ta > 3 ||
                    !huff[0][comp[scan_idx[i]].td].ok ||
                    !huff[1][comp[scan_idx[i]].ta].ok ||
                    !qt_ok[comp[scan_idx[i]].tq])
                    return 0;
            }
            /* Destination size: fit the box, never upscale. */
            int dw = w, dh = h;
            if (dw > IMG_MAX_W) {
                dh = dh * IMG_MAX_W / dw;
                dw = IMG_MAX_W;
            }
            if (dh > IMG_MAX_H) {
                dw = dw * IMG_MAX_H / dh;
                dh = IMG_MAX_H;
            }
            if (dw < 1) dw = 1;
            if (dh < 1) dh = 1;
            for (int i = 0; i < dw * dh * 3; i++)
                jpg_sum[i] = 0;
            for (int x = 0; x < w; x++)
                jpg_dx[x] = (short)(x * dw / w);
            int hmax = 1, vmax = 1;
            if (ns > 1)
                for (int i = 0; i < ns; i++) {
                    jpg_comp *c = &comp[scan_idx[i]];
                    if (c->h > hmax) hmax = c->h;
                    if (c->v > vmax) vmax = c->v;
                }
            int mcux = (w + 8 * hmax - 1) / (8 * hmax);
            int mcuy = (h + 8 * vmax - 1) / (8 * vmax);
            /* Per-component sample maps inside one MCU. */
            int xmap[4][32], ymap[4][32];
            for (int i = 0; i < ns; i++) {
                jpg_comp *c = &comp[scan_idx[i]];
                int ch = ns > 1 ? c->h : 1;
                int cv = ns > 1 ? c->v : 1;
                for (int x = 0; x < 8 * hmax; x++)
                    xmap[i][x] = x * ch / hmax;
                for (int y = 0; y < 8 * vmax; y++)
                    ymap[i][y] = y * cv / vmax;
            }
            jpg_bits bits;
            bits.data = data;
            bits.len = len;
            bits.pos = pos + seglen;
            bits.bitbuf = 0;
            bits.bitcnt = 0;
            bits.marker = -1;
            int mcu_total = mcux * mcuy;
            for (int mcu = 0; mcu < mcu_total; mcu++) {
                if ((mcu & 0xff) == 0) ui_pump();
                if (restart && mcu && mcu % restart == 0) {
                    /* Align to byte, consume RSTn, reset DC. */
                    int drop = bits.bitcnt % 8;
                    bits.bitbuf <<= drop;
                    bits.bitcnt -= drop;
                    if (bits.marker >= 0xd0 && bits.marker <= 0xd7) {
                        bits.pos += 2;
                        bits.marker = -1;
                        bits.bitbuf = 0;
                        bits.bitcnt = 0;
                    } else {
                        /* Scan forward for the restart marker. */
                        bits.bitbuf = 0;
                        bits.bitcnt = 0;
                        bits.marker = -1;
                        while (bits.pos + 1 < len &&
                               !(data[bits.pos] == 0xff &&
                                 data[bits.pos + 1] >= 0xd0 &&
                                 data[bits.pos + 1] <= 0xd7))
                            bits.pos++;
                        if (bits.pos + 1 < len)
                            bits.pos += 2;
                    }
                    for (int i = 0; i < ncomp; i++)
                        comp[i].dc_pred = 0;
                }
                int mx = mcu % mcux, my = mcu / mcux;
                for (int i = 0; i < ns; i++) {
                    jpg_comp *c = &comp[scan_idx[i]];
                    int bh = ns > 1 ? c->h : 1;
                    int bv = ns > 1 ? c->v : 1;
                    for (int by = 0; by < bv; by++)
                        for (int bx = 0; bx < bh; bx++) {
                            int coef[64];
                            for (int k = 0; k < 64; k++)
                                coef[k] = 0;
                            int s = jpg_huff_decode(
                                &bits, &huff[0][c->td]);
                            if (s < 0 || s > 15)
                                return 0;
                            c->dc_pred +=
                                jpg_receive_extend(&bits, s);
                            coef[0] = c->dc_pred * qt[c->tq][0];
                            int k = 1;
                            while (k < 64) {
                                int rs = jpg_huff_decode(
                                    &bits, &huff[1][c->ta]);
                                if (rs < 0)
                                    return 0;
                                int run = rs >> 4, sz = rs & 15;
                                if (sz == 0) {
                                    if (run != 15)
                                        break; /* EOB */
                                    k += 16;
                                } else {
                                    k += run;
                                    if (k >= 64)
                                        return 0;
                                    int v = jpg_receive_extend(
                                        &bits, sz);
                                    coef[jpg_zigzag[k]] =
                                        v * qt[c->tq][k];
                                    k++;
                                }
                            }
                            jpg_idct_block(
                                coef,
                                jpg_blocks[i][by * bh + bx]);
                        }
                }
                /* Convert this MCU's pixels into the accumulators. */
                for (int by = 0; by < 8 * vmax; by++) {
                    int sy = my * 8 * vmax + by;
                    if (sy >= h)
                        break;
                    int dy = sy * dh / h;
                    int *sumrow = jpg_sum + dy * dw * 3;
                    for (int bx = 0; bx < 8 * hmax; bx++) {
                        int sx = mx * 8 * hmax + bx;
                        if (sx >= w)
                            break;
                        int samp[4];
                        for (int i = 0; i < ns; i++) {
                            jpg_comp *c = &comp[scan_idx[i]];
                            int bh = ns > 1 ? c->h : 1;
                            int cx = xmap[i][bx];
                            int cy = ymap[i][by];
                            samp[i] = jpg_blocks[i]
                                [(cy / 8) * bh + cx / 8]
                                [(cy % 8) * 8 + cx % 8];
                        }
                        int r, g, b;
                        if (ns == 1) {
                            r = g = b = samp[0];
                        } else if (ns == 3 &&
                                   comp[0].id == 'R' &&
                                   comp[1].id == 'G' &&
                                   comp[2].id == 'B') {
                            r = samp[0]; g = samp[1]; b = samp[2];
                        } else if (ns == 4 && adobe == 0) {
                            /* Adobe CMYK: samples inverted. */
                            int cc = 255 - samp[0];
                            int mm = 255 - samp[1];
                            int yy = 255 - samp[2];
                            int kk = 255 - samp[3];
                            r = (255 - cc) * (255 - kk) / 255;
                            g = (255 - mm) * (255 - kk) / 255;
                            b = (255 - yy) * (255 - kk) / 255;
                        } else {
                            int yy = samp[0];
                            int cb = samp[1] - 128;
                            int cr = samp[2] - 128;
                            r = jpg_clamp(yy + ((91881 * cr +
                                                 32768) >> 16));
                            g = jpg_clamp(yy - ((22554 * cb +
                                                 46802 * cr +
                                                 32768) >> 16));
                            b = jpg_clamp(yy + ((116130 * cb +
                                                 32768) >> 16));
                            if (ns == 4) { /* YCCK, K inverted */
                                int kk = samp[3];
                                r = r * kk / 255;
                                g = g * kk / 255;
                                b = b * kk / 255;
                            }
                        }
                        int *dst = sumrow + jpg_dx[sx] * 3;
                        dst[0] += r;
                        dst[1] += g;
                        dst[2] += b;
                    }
                }
            }
            for (int dy = 0; dy < dh; dy++) {
                int y0 = (dy * h + dh - 1) / dh;
                int y1 = ((dy + 1) * h + dh - 1) / dh;
                if (dy == 0)
                    y0 = 0;
                for (int dx = 0; dx < dw; dx++) {
                    int x0 = (dx * w + dw - 1) / dw;
                    int x1 = ((dx + 1) * w + dw - 1) / dw;
                    if (dx == 0)
                        x0 = 0;
                    int cnt = (x1 - x0) * (y1 - y0);
                    if (cnt < 1)
                        cnt = 1;
                    int *s = jpg_sum + (dy * dw + dx) * 3;
                    g_img_px[slot][dy * IMG_MAX_W + dx] =
                        0xff000000u |
                        ((u32)jpg_clamp(s[0] / cnt) << 16) |
                        ((u32)jpg_clamp(s[1] / cnt) << 8) |
                        (u32)jpg_clamp(s[2] / cnt);
                }
            }
            g_img_w[slot] = dw;
            g_img_h[slot] = dh;
            return 1;
        }
        pos += seglen;
    }
    return 0;
}
/* --- GIF images -------------------------------------------------------
 * From-scratch GIF87a/89a decoder: first frame only (animated GIFs
 * show frame 1), global/local palettes, transparency from the
 * graphic control extension, interlaced rows, LZW. The frame is
 * composited onto the logical screen size and box-averaged down to
 * fit IMG_MAX_W x IMG_MAX_H, stored as 0xAARRGGBB. */
static int gif_le16(const u8 *p) { return p[0] | (p[1] << 8); }
/* Skip a chain of data sub-blocks; returns new pos or -1. */
static int gif_skip_blocks(const u8 *data, int len, int pos)
{
    for (;;) {
        if (pos >= len)
            return -1;
        int n = data[pos++];
        if (n == 0)
            return pos;
        pos += n;
        if (pos > len)
            return -1;
    }
}
static int gif_decode(const u8 *data, int len, int slot)
{
    if (len < 14 || data[0] != 'G' || data[1] != 'I' || data[2] != 'F' ||
        data[3] != '8' || (data[4] != '7' && data[4] != '9') ||
        data[5] != 'a')
        return 0;
    int cw = gif_le16(data + 6), ch = gif_le16(data + 8);
    if (cw <= 0 || ch <= 0 || cw > 8192 || ch > 8192 ||
        (long)cw * ch > IMG_RAW_CAP)
        return 0;
    u8 palette[256][3];
    int palette_n = 0;
    int pos = 13;
    if (data[10] & 0x80) {
        palette_n = 2 << (data[10] & 7);
        if (pos + palette_n * 3 > len)
            return 0;
        for (int i = 0; i < palette_n; i++) {
            palette[i][0] = data[pos + i * 3];
            palette[i][1] = data[pos + i * 3 + 1];
            palette[i][2] = data[pos + i * 3 + 2];
        }
        pos += palette_n * 3;
    }
    int trans_idx = -1;
    for (;;) {
        if (pos >= len)
            return 0;
        u8 intro = data[pos++];
        if (intro == 0x3b) /* trailer: no image */
            return 0;
        if (intro == 0x21) { /* extension */
            if (pos >= len)
                return 0;
            u8 label = data[pos++];
            if (label == 0xf9) { /* graphic control */
                if (pos >= len)
                    return 0;
                int n = data[pos];
                if (n >= 4 && pos + 1 + n <= len) {
                    if (data[pos + 1] & 1)
                        trans_idx = data[pos + 4];
                    else
                        trans_idx = -1;
                }
            }
            pos = gif_skip_blocks(data, len, pos);
            if (pos < 0)
                return 0;
            continue;
        }
        if (intro != 0x2c || pos + 9 > len)
            return 0;
        int fx = gif_le16(data + pos), fy = gif_le16(data + pos + 2);
        int fw = gif_le16(data + pos + 4), fh = gif_le16(data + pos + 6);
        u8 ipacked = data[pos + 8];
        pos += 9;
        if (fw <= 0 || fh <= 0 || fx + fw > cw || fy + fh > ch)
            return 0;
        if (ipacked & 0x80) {
            palette_n = 2 << (ipacked & 7);
            if (pos + palette_n * 3 > len)
                return 0;
            for (int i = 0; i < palette_n; i++) {
                palette[i][0] = data[pos + i * 3];
                palette[i][1] = data[pos + i * 3 + 1];
                palette[i][2] = data[pos + i * 3 + 2];
            }
            pos += palette_n * 3;
        }
        if (palette_n == 0 || pos >= len)
            return 0;
        int min_code = data[pos++];
        if (min_code < 2 || min_code > 8)
            return 0;
        /* Canvas of palette indices; 0xff = untouched (transparent). */
        for (long i = 0; i < (long)cw * ch; i++)
            g_img_raw[i] = 0xff;
        /* LZW over data sub-blocks. */
        static short lzw_prefix[4096];
        static u8 lzw_suffix[4096], lzw_stack[4096];
        int clear = 1 << min_code, eoi = clear + 1;
        int code_size = min_code + 1, next_code = eoi + 1;
        int prev_code = -1, prev_first = 0;
        int block_left = 0, bitbuf = 0, bitcnt = 0;
        long out_px = 0, total_px = (long)fw * fh;
        int interlace = (ipacked & 0x40) != 0;
        static const int il_start[4] = { 0, 4, 2, 1 };
        static const int il_step[4] = { 8, 8, 4, 2 };
        while (out_px < total_px) {
            while (bitcnt < code_size) {
                if (block_left == 0) {
                    if (pos >= len)
                        return 0;
                    block_left = data[pos++];
                    if (block_left == 0)
                        return 0; /* ended before full frame */
                }
                if (pos >= len)
                    return 0;
                bitbuf |= data[pos++] << bitcnt;
                bitcnt += 8;
                block_left--;
            }
            int code = bitbuf & ((1 << code_size) - 1);
            bitbuf >>= code_size;
            bitcnt -= code_size;
            if (code == clear) {
                code_size = min_code + 1;
                next_code = eoi + 1;
                prev_code = -1;
                continue;
            }
            if (code == eoi)
                break;
            int in_code = code, sp = 0;
            if (code > next_code || (code == next_code && prev_code < 0))
                return 0;
            if (code == next_code) {
                lzw_stack[sp++] = (u8)prev_first;
                code = prev_code;
            }
            while (code > eoi) {
                if (sp >= 4096)
                    return 0;
                lzw_stack[sp++] = lzw_suffix[code];
                code = lzw_prefix[code];
            }
            if (code >= palette_n && code >= clear)
                return 0;
            int first = code;
            lzw_stack[sp++] = (u8)code;
            if (prev_code >= 0 && next_code < 4096) {
                lzw_prefix[next_code] = (short)prev_code;
                lzw_suffix[next_code] = (u8)first;
                next_code++;
                if (next_code > (1 << code_size) - 1 && code_size < 12)
                    code_size++;
            }
            prev_code = in_code;
            prev_first = first;
            while (sp > 0 && out_px < total_px) {
                u8 idx = lzw_stack[--sp];
                long n = out_px++;
                int row = (int)(n / fw), col = (int)(n % fw);
                if (interlace) {
                    int r = row, y = 0;
                    for (int p = 0; p < 4; p++) {
                        int rows = (fh - il_start[p] + il_step[p] - 1) /
                                   il_step[p];
                        if (fh <= il_start[p])
                            rows = 0;
                        if (r < rows) {
                            y = il_start[p] + r * il_step[p];
                            break;
                        }
                        r -= rows;
                    }
                    row = y;
                }
                g_img_raw[(long)(fy + row) * cw + fx + col] = idx;
            }
        }
        if (out_px < total_px)
            return 0;
        /* Box-average down to fit, premultiplied by alpha like PNG. */
        int dw = cw, dh = ch;
        if (dw > IMG_MAX_W) {
            dh = dh * IMG_MAX_W / dw;
            dw = IMG_MAX_W;
        }
        if (dh > IMG_MAX_H) {
            dw = dw * IMG_MAX_H / dh;
            dh = IMG_MAX_H;
        }
        if (dw < 1) dw = 1;
        if (dh < 1) dh = 1;
        for (int dy = 0; dy < dh; dy++) {
            int sy0 = dy * ch / dh, sy1 = (dy + 1) * ch / dh;
            if (sy1 <= sy0) sy1 = sy0 + 1;
            for (int dx = 0; dx < dw; dx++) {
                int sx0 = dx * cw / dw, sx1 = (dx + 1) * cw / dw;
                if (sx1 <= sx0) sx1 = sx0 + 1;
                int stepx = (sx1 - sx0) > 8 ? (sx1 - sx0) / 8 : 1;
                int stepy = (sy1 - sy0) > 8 ? (sy1 - sy0) / 8 : 1;
                long sr = 0, sg = 0, sb = 0, sa = 0;
                int cnt = 0;
                for (int yy = sy0; yy < sy1; yy += stepy)
                    for (int xx = sx0; xx < sx1; xx += stepx) {
                        u8 idx = g_img_raw[(long)yy * cw + xx];
                        int a = (idx == 0xff && trans_idx != 0xff) ||
                                        (int)idx == trans_idx
                                    ? 0
                                    : 255;
                        /* Untouched canvas is transparent unless the
                         * frame covered it (idx 0xff from a real
                         * 256-color palette is ambiguous; the frame
                         * rect check below resolves it). */
                        if (xx < fx || xx >= fx + fw || yy < fy ||
                            yy >= fy + fh)
                            a = 0;
                        else if ((int)idx == trans_idx)
                            a = 0;
                        else
                            a = 255;
                        int r = 0, g = 0, b = 0;
                        if (idx < palette_n) {
                            r = palette[idx][0];
                            g = palette[idx][1];
                            b = palette[idx][2];
                        }
                        sr += (long)r * a;
                        sg += (long)g * a;
                        sb += (long)b * a;
                        sa += a;
                        cnt++;
                    }
                int a = cnt ? (int)(sa / cnt) : 255;
                int r = sa ? (int)(sr / sa) : 0;
                int g = sa ? (int)(sg / sa) : 0;
                int b = sa ? (int)(sb / sa) : 0;
                g_img_px[slot][dy * IMG_MAX_W + dx] =
                    ((u32)a << 24) | ((u32)r << 16) | ((u32)g << 8) |
                    (u32)b;
            }
        }
        g_img_w[slot] = dw;
        g_img_h[slot] = dh;
        return 1;
    }
}
/* Binary-safe chunked decode; returns decoded length. */
static int decode_chunked_binary(u8 *body, int len)
{
    int src = 0, dst = 0;
    for (;;) {
        int size = 0, any = 0;
        while (src < len && hex_val((char)body[src]) >= 0) {
            size = size * 16 + hex_val((char)body[src++]);
            any = 1;
        }
        while (src < len && body[src] != '\n')
            src++;
        if (src < len)
            src++;
        if (!any || size == 0 || src + size > len)
            break;
        for (int i = 0; i < size; i++)
            body[dst++] = body[src++];
        while (src < len && (body[src] == '\r' || body[src] == '\n'))
            src++;
    }
    return dst;
}
/* Fetch a URL as bytes (images), following up to 3 redirects.
 * Returns body length or -1. */
static int fetch_url_binary(const char *url_in, u8 *out, int cap)
{
    char url[384];
    copy_bounded(url, sizeof(url), url_in);
    for (int hop = 0; hop < 4; hop++) {
        const char *p = url;
        int use_https = 1;
        if (ci_starts(p, "http://")) { p += 7; use_https = 0; }
        else if (ci_starts(p, "https://")) p += 8;
        else
            return -1;
        char host[80], path[512];
        int hi = 0;
        while (*p && *p != '/' && *p != ':' && hi < 79)
            host[hi++] = *p++;
        host[hi] = 0;
        int port = use_https ? 443 : 80;
        if (*p == ':') {
            p++;
            port = 0;
            while (*p >= '0' && *p <= '9')
                port = port * 10 + (*p++ - '0');
        }
        copy_bounded(path, sizeof(path), *p ? p : "/");
        if (!host[0] || !g_have_ip)
            return -1;
        u8 ip[4];
        if (!parse_ip(host, ip) && !dns_resolve(host, ip))
            return -1;
        int n = use_https ? https_get(ip, (u16)port, host, path)
                          : http_get(ip, (u16)port, host, path);
        if (n <= 0)
            return -1;
        int body_off = -1;
        for (int i = 0; i + 3 < n; i++) {
            if (g_http_buf[i] == '\r' && g_http_buf[i + 1] == '\n' &&
                g_http_buf[i + 2] == '\r' && g_http_buf[i + 3] == '\n') {
                body_off = i + 4;
                break;
            }
        }
        if (body_off < 0)
            return -1;
        int status = 0;
        if (starts(g_http_buf, "HTTP/")) {
            const char *sp = g_http_buf;
            while (*sp && *sp != ' ')
                sp++;
            while (*sp == ' ')
                sp++;
            while (*sp >= '0' && *sp <= '9')
                status = status * 10 + (*sp++ - '0');
        }
        if (status >= 300 && status < 400) {
            char location[320];
            location[0] = 0;
            for (int i = 0; i < body_off; i++) {
                if (ci_starts(g_http_buf + i, "\nLocation:")) {
                    const char *lp = g_http_buf + i + 10;
                    while (*lp == ' ')
                        lp++;
                    int li = 0;
                    while (*lp && *lp != '\r' && *lp != '\n' &&
                           li < 318)
                        location[li++] = *lp++;
                    location[li] = 0;
                }
            }
            if (!location[0])
                return -1;
            char next[384];
            resolve_href(url, location, next, sizeof(next));
            copy_bounded(url, sizeof(url), next);
            continue;
        }
        if (status != 200)
            return -1;
        int chunked = 0;
        for (int i = 0; i < body_off; i++)
            if (ci_starts(g_http_buf + i, "\nTransfer-Encoding:") &&
                ci_starts(g_http_buf + i + 19, " chunked"))
                chunked = 1;
        u8 *body = (u8 *)g_http_buf + body_off;
        int body_len = n - body_off;
        if (chunked)
            body_len = decode_chunked_binary(body, body_len);
        if (body_len > cap)
            body_len = cap;
        for (int i = 0; i < body_len; i++)
            out[i] = body[i];
        return body_len;
    }
    return -1;
}
/* After a page parse: fetch + decode up to IMG_SLOTS PNG/JPEG/GIF <img>s. */
static void browser_load_images(void)
{
    g_img_count = 0;
    for (int i = 0; i < g_page_count; i++) {
        if (g_page_kind[i] != 11 || !g_page_href[i][0])
            continue;
        int slot = -1;
        for (int s = 0; s < g_img_count; s++)
            if (seq(g_img_src[s], g_page_href[i]))
                slot = s;
        if (slot < 0) {
            if (g_img_count >= IMG_SLOTS)
                continue;
            /* PNG/JPEG/GIF only; skip other extensions quietly so
             * the slots go to images we can actually show. */
            const char *u = g_page_href[i];
            int ul = slen(u);
            int is_img = 0;
            const char *exts[4] = { ".png", ".jpg", ".jpeg", ".gif" };
            for (int e = 0; e < 4; e++) {
                int el = slen(exts[e]);
                for (int k = 0; k + el <= ul; k++)
                    if (ci_starts(u + k, exts[e]) &&
                        (u[k + el] == 0 || u[k + el] == '?' ||
                         u[k + el] == '#'))
                        is_img = 1;
            }
            if (!is_img)
                continue;
            int n = fetch_url_binary(u, g_img_file, IMG_FILE_CAP);
            if (n <= 0)
                continue;
            int ok;
            if (n >= 2 && g_img_file[0] == 0xff && g_img_file[1] == 0xd8)
                ok = jpeg_decode(g_img_file, n, g_img_count);
            else if (n >= 4 && g_img_file[0] == 'G' &&
                     g_img_file[1] == 'I' && g_img_file[2] == 'F')
                ok = gif_decode(g_img_file, n, g_img_count);
            else
                ok = png_decode(g_img_file, n, g_img_count);
            if (!ok)
                continue;
            slot = g_img_count++;
            copy_bounded(g_img_src[slot], 320, u);
            char line[160];
            scopy(line, "img: ");
            fmt_num(line, sizeof(line), g_img_w[slot]);
            sappend(line, "x");
            fmt_num(line, sizeof(line), g_img_h[slot]);
            sappend(line, " ");
            sappend(line, u);
            browser_log_line(line);
        }
        g_page_img[i] = (signed char)slot;
    }
}

/* --- JS-lite ------------------------------------------------------------
 * A small interpreter for the JS that simple pages actually use:
 * variables, string concatenation, arithmetic/comparison/logical
 * operators, ternary, if/else, for/while loops, user functions with
 * parameters and return, document.write, textContent / innerHTML
 * assignment, location redirects. Values travel as strings with a
 * number/string flag, so '5'+3 concatenates and 5+3 adds, like JS.
 * String methods, index access, flat arrays (literal, index,
 * length, join/push/pop/slice/concat/indexOf/includes/reverse,
 * String.split, for-of) and flat objects (literal, dot/bracket
 * access and assignment, Object.keys/values, hasOwnProperty,
 * for-in, spread, JSON.stringify/parse) work. Arrow functions and
 * function expressions are values (kind 3) and array callbacks
 * map/filter/forEach/find/findIndex/some/every/reduce/sort run
 * them; default and ...rest parameters work. Closures see
 * globals only (no captured locals). DOM
 * trees, classes,
 * async and frameworks are beyond this stage and are skipped, with
 * <noscript>
 * content shown instead. A statement budget keeps hostile or broken
 * scripts from hanging the page load. */
typedef struct { char name[32]; char val[256]; int is_num;
                 int is_arr; } js_var;
static js_var g_js_vars[64];
static int g_js_var_count;
typedef struct {
    char name[32];
    char params[4][32];
    char defaults[4][128];      /* default-value expr, if any */
    int has_default[4];
    int rest_index;             /* param index of ...rest, or -1 */
    int param_count;
    char body[2048];
} js_func;
static js_func g_js_funcs[32];
static int g_js_anon_seq;
static int g_js_func_count;
static char g_js_write[8192];
static int g_js_write_len;
static int g_js_budget;         /* statements left this page */
static int g_js_call_depth;
static int g_js_returning;
static char g_js_return_val[512];
static int g_js_return_is_num;
static int g_js_return_is_arr;
static int g_js_of_depth;
static const char *js_lookup(const char *name)
{
    for (int i = 0; i < g_js_var_count; i++)
        if (seq(g_js_vars[i].name, name))
            return g_js_vars[i].val;
    return "";
}
/* is_num tracks JS number-vs-string so '5'+3 concatenates while
 * 5+3 adds, and s='' built up with s+=i stays a string. */
static void js_set_full(const char *name, const char *val,
                        int is_num, int is_arr)
{
    for (int i = 0; i < g_js_var_count; i++)
        if (seq(g_js_vars[i].name, name)) {
            copy_bounded(g_js_vars[i].val, 256, val);
            g_js_vars[i].is_num = is_num;
            g_js_vars[i].is_arr = is_arr;
            return;
        }
    if (g_js_var_count < 64) {
        copy_bounded(g_js_vars[g_js_var_count].name, 32, name);
        copy_bounded(g_js_vars[g_js_var_count].val, 256, val);
        g_js_vars[g_js_var_count].is_num = is_num;
        g_js_vars[g_js_var_count].is_arr = is_arr;
        g_js_var_count++;
    }
}
static void js_set_typed(const char *name, const char *val, int is_num)
{
    js_set_full(name, val, is_num, 0);
}
static void js_set(const char *name, const char *val)
{
    js_set_typed(name, val, 0);
}
static int js_var_is_num(const char *name)
{
    for (int i = 0; i < g_js_var_count; i++)
        if (seq(g_js_vars[i].name, name))
            return g_js_vars[i].is_num;
    return 0;
}
static int js_var_is_arr(const char *name)
{
    for (int i = 0; i < g_js_var_count; i++)
        if (seq(g_js_vars[i].name, name))
            return g_js_vars[i].is_arr;
    return 0;
}
/* Arrays travel as one string: elements joined by \x1f (unit
 * separator, absent from page text). Empty string + is_arr = [].
 * Display form replaces the separator with ',' like JS toString.
 * Nested arrays flatten to their display form as one element.
 * The is_arr field is really a value kind: 0 scalar, 1 array,
 * 2 object. Objects travel as \x1d + entries joined by \x1f,
 * each entry key \x1e value; empty object is just "\x1d".
 * Nested objects flatten to "[object Object]" as a value, and
 * property value types are not tracked (a numeric-looking value
 * acts as a number), mirroring arrays. Kind 3 is a function:
 * the value is \x1c + the registered function name. */
#define JS_ARR_SEP '\x1f'
#define JS_OBJ_MARK '\x1d'
#define JS_KV_SEP '\x1e'
#define JS_FN_MARK '\x1c'
static int js_arr_count(const char *enc)
{
    if (!enc[0])
        return 0;
    int n = 1;
    for (int i = 0; enc[i]; i++)
        if (enc[i] == JS_ARR_SEP)
            n++;
    return n;
}
static int js_arr_get(const char *enc, int idx, char *out, int cap)
{
    if (idx < 0)
        return 0;
    const char *p = enc;
    for (int i = 0; i < idx; i++) {
        while (*p && *p != JS_ARR_SEP)
            p++;
        if (!*p)
            return 0;
        p++;
    }
    int oi = 0;
    while (p[oi] && p[oi] != JS_ARR_SEP && oi < cap - 1) {
        out[oi] = p[oi];
        oi++;
    }
    out[oi] = 0;
    return 1;
}
static void js_arr_join(const char *enc, const char *sep,
                        char *out, int cap)
{
    int oi = 0;
    for (int i = 0; enc[i] && oi < cap - 1; i++) {
        if (enc[i] == JS_ARR_SEP) {
            for (int j = 0; sep[j] && oi < cap - 1; j++)
                out[oi++] = sep[j];
        } else {
            out[oi++] = enc[i];
        }
    }
    out[oi] = 0;
}
static void js_arr_display(const char *enc, char *out, int cap)
{
    if (enc[0] == JS_FN_MARK) {
        copy_bounded(out, cap, "function() { [native code] }");
        return;
    }
    if (enc[0] == JS_OBJ_MARK) {
        copy_bounded(out, cap, "[object Object]");
        return;
    }
    js_arr_join(enc, ",", out, cap);
}
/* Object helpers over the \x1dkey\x1eval\x1f... encoding. */
static int js_obj_get(const char *enc, const char *key,
                      char *out, int cap)
{
    if (enc[0] != JS_OBJ_MARK)
        return 0;
    const char *p = enc + 1;
    while (*p) {
        const char *kv = p;
        while (*kv && *kv != JS_KV_SEP && *kv != JS_ARR_SEP)
            kv++;
        if (*kv == JS_KV_SEP) {
            int klen = (int)(kv - p);
            int match = slen(key) == klen;
            for (int i = 0; match && i < klen; i++)
                if (p[i] != key[i])
                    match = 0;
            if (match) {
                const char *v = kv + 1;
                int oi = 0;
                while (v[oi] && v[oi] != JS_ARR_SEP && oi < cap - 1) {
                    out[oi] = v[oi];
                    oi++;
                }
                out[oi] = 0;
                return 1;
            }
        }
        while (*p && *p != JS_ARR_SEP)
            p++;
        if (*p == JS_ARR_SEP)
            p++;
    }
    if (cap > 0)
        out[0] = 0;
    return 0;
}
static void js_obj_set(char *enc, int cap, const char *key,
                       const char *val)
{
    char rebuilt[512];
    rebuilt[0] = JS_OBJ_MARK;
    rebuilt[1] = 0;
    int made = 0, replaced = 0;
    const char *p = enc[0] == JS_OBJ_MARK ? enc + 1 : enc;
    while (*p) {
        const char *kv = p;
        while (*kv && *kv != JS_KV_SEP && *kv != JS_ARR_SEP)
            kv++;
        const char *entry_end = kv;
        while (*entry_end && *entry_end != JS_ARR_SEP)
            entry_end++;
        int klen = (int)(kv - p);
        int match = *kv == JS_KV_SEP && slen(key) == klen;
        for (int i = 0; match && i < klen; i++)
            if (p[i] != key[i])
                match = 0;
        if (made) {
            char sep[2] = { JS_ARR_SEP, 0 };
            append_bounded(rebuilt, sizeof(rebuilt), sep);
        }
        if (match) {
            append_bounded(rebuilt, sizeof(rebuilt), key);
            char kvsep[2] = { JS_KV_SEP, 0 };
            append_bounded(rebuilt, sizeof(rebuilt), kvsep);
            append_bounded(rebuilt, sizeof(rebuilt), val);
            replaced = 1;
        } else {
            char entry[512];
            int n = (int)(entry_end - p);
            if (n > 511) n = 511;
            for (int i = 0; i < n; i++)
                entry[i] = p[i];
            entry[n] = 0;
            append_bounded(rebuilt, sizeof(rebuilt), entry);
        }
        made++;
        p = *entry_end == JS_ARR_SEP ? entry_end + 1 : entry_end;
    }
    if (!replaced) {
        if (made) {
            char sep[2] = { JS_ARR_SEP, 0 };
            append_bounded(rebuilt, sizeof(rebuilt), sep);
        }
        append_bounded(rebuilt, sizeof(rebuilt), key);
        char kvsep[2] = { JS_KV_SEP, 0 };
        append_bounded(rebuilt, sizeof(rebuilt), kvsep);
        append_bounded(rebuilt, sizeof(rebuilt), val);
    }
    copy_bounded(enc, cap, rebuilt);
}
static void js_obj_delete(char *enc, int cap, const char *key)
{
    char rebuilt[512];
    rebuilt[0] = JS_OBJ_MARK;
    rebuilt[1] = 0;
    int made = 0;
    const char *p = enc[0] == JS_OBJ_MARK ? enc + 1 : enc;
    while (*p) {
        const char *kv = p;
        while (*kv && *kv != JS_KV_SEP && *kv != JS_ARR_SEP)
            kv++;
        const char *entry_end = kv;
        while (*entry_end && *entry_end != JS_ARR_SEP)
            entry_end++;
        int klen = (int)(kv - p);
        int match = *kv == JS_KV_SEP && slen(key) == klen;
        for (int i = 0; match && i < klen; i++)
            if (p[i] != key[i])
                match = 0;
        if (!match) {
            if (made) {
                char sep[2] = { JS_ARR_SEP, 0 };
                append_bounded(rebuilt, sizeof(rebuilt), sep);
            }
            char entry[512];
            int n = (int)(entry_end - p);
            if (n > 511) n = 511;
            for (int i = 0; i < n; i++)
                entry[i] = p[i];
            entry[n] = 0;
            append_bounded(rebuilt, sizeof(rebuilt), entry);
            made++;
        }
        p = *entry_end == JS_ARR_SEP ? entry_end + 1 : entry_end;
    }
    copy_bounded(enc, cap, rebuilt);
}
/* Keys (values=0) or values (values=1) as an array encoding. */
static void js_obj_keys(const char *enc, int values,
                        char *out, int cap)
{
    out[0] = 0;
    if (enc[0] != JS_OBJ_MARK)
        return;
    const char *p = enc + 1;
    int made = 0;
    while (*p) {
        const char *kv = p;
        while (*kv && *kv != JS_KV_SEP && *kv != JS_ARR_SEP)
            kv++;
        const char *entry_end = kv;
        while (*entry_end && *entry_end != JS_ARR_SEP)
            entry_end++;
        const char *from = values && *kv == JS_KV_SEP ? kv + 1 : p;
        const char *to = values ? entry_end : kv;
        if (made) {
            char sep[2] = { JS_ARR_SEP, 0 };
            append_bounded(out, cap, sep);
        }
        char el[512];
        int n = (int)(to - from);
        if (n > 511) n = 511;
        for (int i = 0; i < n; i++)
            el[i] = from[i];
        el[n] = 0;
        append_bounded(out, cap, el);
        made++;
        p = *entry_end == JS_ARR_SEP ? entry_end + 1 : entry_end;
    }
}
/* Merge src object entries into dst (spread / Object.assign). */
static void js_obj_merge(char *dst, int cap, const char *src)
{
    char keys[512];
    js_obj_keys(src, 0, keys, sizeof(keys));
    int count = js_arr_count(keys);
    for (int i = 0; i < count; i++) {
        char key[256], val[512];
        js_arr_get(keys, i, key, sizeof(key));
        if (js_obj_get(src, key, val, sizeof(val)))
            js_obj_set(dst, cap, key, val);
    }
}
static int js_is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}
static int js_is_ident(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '$';
}
/* Strict number: [+-] digits [. digits] [eE [+-] digits]. */
static int js_parse_num(const char *s, double *out)
{
    while (js_is_space(*s))
        s++;
    int neg = 0;
    if (*s == '+' || *s == '-') {
        neg = *s == '-';
        s++;
    }
    double v = 0;
    int digits = 0;
    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (*s++ - '0');
        digits++;
    }
    if (*s == '.') {
        s++;
        double scale = 0.1;
        while (*s >= '0' && *s <= '9') {
            v += (*s++ - '0') * scale;
            scale *= 0.1;
            digits++;
        }
    }
    if (!digits)
        return 0;
    if (*s == 'e' || *s == 'E') {
        const char *save = s;
        s++;
        int eneg = 0;
        if (*s == '+' || *s == '-') {
            eneg = *s == '-';
            s++;
        }
        if (*s < '0' || *s > '9') {
            s = save;
        } else {
            int e = 0;
            while (*s >= '0' && *s <= '9')
                e = e * 10 + (*s++ - '0');
            if (e > 300)
                e = 300;
            while (e-- > 0)
                v = eneg ? v / 10 : v * 10;
        }
    }
    while (js_is_space(*s))
        s++;
    if (*s)
        return 0;
    *out = neg ? -v : v;
    return 1;
}
static void js_fmt_num(double v, char *out, int cap)
{
    if (v != v) {                       /* NaN */
        copy_bounded(out, cap, "NaN");
        return;
    }
    if (v > 1e15 || v < -1e15) {
        copy_bounded(out, cap, v > 0 ? "Infinity" : "-Infinity");
        return;
    }
    int oi = 0;
    if (v < 0) {
        if (oi < cap - 1)
            out[oi++] = '-';
        v = -v;
    }
    long long ip = (long long)v;
    double frac = v - (double)ip;
    char rev[24];
    int ri = 0;
    if (ip == 0)
        rev[ri++] = '0';
    while (ip > 0) {
        rev[ri++] = (char)('0' + (int)(ip % 10));
        ip /= 10;
    }
    while (ri > 0 && oi < cap - 1)
        out[oi++] = rev[--ri];
    if (frac > 0.0000005) {
        char digits[8];
        int di = 0;
        for (int i = 0; i < 6; i++) {
            frac *= 10;
            int d = (int)frac;
            if (d > 9)
                d = 9;
            digits[di++] = (char)('0' + d);
            frac -= d;
        }
        while (di > 0 && digits[di - 1] == '0')
            di--;
        if (di > 0 && oi < cap - 1) {
            out[oi++] = '.';
            for (int i = 0; i < di && oi < cap - 1; i++)
                out[oi++] = digits[i];
        }
    }
    out[oi] = 0;
}
static int js_truthy(const char *s)
{
    if (!s[0] || seq(s, "false") || seq(s, "null") ||
        seq(s, "undefined") || seq(s, "NaN"))
        return 0;
    double v;
    if (js_parse_num(s, &v))
        return v != 0;
    return 1;
}
static int js_strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}
/* JSON.stringify for scalars / flat arrays / flat objects.
 * Numeric, true, false and null values stay unquoted. */
static void js_json_quote(const char *s, char *out, int cap)
{
    int oi = 0;
    if (oi < cap - 1) out[oi++] = '"';
    for (int i = 0; s[i] && oi < cap - 2; i++) {
        char c = s[i];
        if (c == '"' || c == '\\') {
            out[oi++] = '\\';
            if (oi < cap - 1) out[oi++] = c;
        } else if (c == '\n') {
            out[oi++] = '\\';
            if (oi < cap - 1) out[oi++] = 'n';
        } else if (c == '\r' || c == '\t') {
            out[oi++] = '\\';
            if (oi < cap - 1) out[oi++] = c == '\r' ? 'r' : 't';
        } else if ((unsigned char)c < 0x20) {
            continue;           /* control chars: drop */
        } else {
            out[oi++] = c;
        }
    }
    if (oi < cap - 1) out[oi++] = '"';
    out[oi] = 0;
}
static void js_json_value(const char *v, char *out, int cap)
{
    double d;
    if (js_parse_num(v, &d) || seq(v, "true") || seq(v, "false") ||
        seq(v, "null"))
        copy_bounded(out, cap, v);
    else
        js_json_quote(v, out, cap);
}
static void js_json_stringify(const char *enc, int kind,
                              char *out, int cap)
{
    if (kind == 2) {
        char keys[512];
        js_obj_keys(enc, 0, keys, sizeof(keys));
        int count = js_arr_count(keys);
        copy_bounded(out, cap, "{");
        for (int i = 0; i < count; i++) {
            char key[256], val[512], q[512], jv[512];
            js_arr_get(keys, i, key, sizeof(key));
            js_obj_get(enc, key, val, sizeof(val));
            js_json_quote(key, q, sizeof(q));
            js_json_value(val, jv, sizeof(jv));
            if (i) append_bounded(out, cap, ",");
            append_bounded(out, cap, q);
            append_bounded(out, cap, ":");
            append_bounded(out, cap, jv);
        }
        append_bounded(out, cap, "}");
    } else if (kind == 1) {
        int count = js_arr_count(enc);
        copy_bounded(out, cap, "[");
        for (int i = 0; i < count; i++) {
            char el[512], jv[512];
            js_arr_get(enc, i, el, sizeof(el));
            js_json_value(el, jv, sizeof(jv));
            if (i) append_bounded(out, cap, ",");
            append_bounded(out, cap, jv);
        }
        append_bounded(out, cap, "]");
    } else {
        js_json_value(enc, out, cap);
    }
}
/* JSON.parse for flat objects/arrays/scalars. Nested containers
 * flatten to their JSON text as the value. Returns the kind. */
static int g_js_json_depth;
static int js_json_parse_at(const char **pp, char *out, int cap)
{
    if (++g_js_json_depth > 16) {
        g_js_json_depth--;
        out[0] = 0;
        return 0;
    }
    const char *p = *pp;
    while (js_is_space(*p)) p++;
    out[0] = 0;
    if (*p == '{') {
        p++;
        out[0] = JS_OBJ_MARK;
        out[1] = 0;
        for (;;) {
            while (js_is_space(*p)) p++;
            if (*p == '}') { p++; break; }
            if (!*p) break;
            char key[256];
            int kkind = 0;
            js_json_parse_at(&p, key, sizeof(key));
            (void)kkind;
            while (js_is_space(*p)) p++;
            if (*p == ':') p++;
            char val[512];
            int vkind = js_json_parse_at(&p, val, sizeof(val));
            if (vkind) {
                char disp[512];
                js_json_stringify(val, vkind, disp, sizeof(disp));
                copy_bounded(val, sizeof(val), disp);
            }
            js_obj_set(out, cap, key, val);
            while (js_is_space(*p)) p++;
            if (*p == ',') { p++; continue; }
            if (*p == '}') { p++; break; }
            if (!*p) break;
        }
        *pp = p;
        g_js_json_depth--;
        return 2;
    }
    if (*p == '[') {
        p++;
        out[0] = 0;
        int made = 0;
        for (;;) {
            while (js_is_space(*p)) p++;
            if (*p == ']') { p++; break; }
            if (!*p) break;
            char el[512];
            int ekind = js_json_parse_at(&p, el, sizeof(el));
            if (ekind) {
                char disp[512];
                js_json_stringify(el, ekind, disp, sizeof(disp));
                copy_bounded(el, sizeof(el), disp);
            }
            if (made) {
                char sep[2] = { JS_ARR_SEP, 0 };
                append_bounded(out, cap, sep);
            }
            append_bounded(out, cap, el);
            made++;
            while (js_is_space(*p)) p++;
            if (*p == ',') { p++; continue; }
            if (*p == ']') { p++; break; }
            if (!*p) break;
        }
        *pp = p;
        g_js_json_depth--;
        return 1;
    }
    if (*p == '"') {
        p++;
        int oi = 0;
        while (*p && *p != '"') {
            char c = *p++;
            if (c == '\\' && *p) {
                char e = *p++;
                if (e == 'n') c = '\n';
                else if (e == 't') c = ' ';
                else if (e == 'r') c = '\r';
                else if (e == 'u') {
                    long cp = 0;
                    for (int i = 0; i < 4 && *p; i++, p++) {
                        cp <<= 4;
                        if (*p >= '0' && *p <= '9') cp += *p - '0';
                        else if (*p >= 'a' && *p <= 'f')
                            cp += *p - 'a' + 10;
                        else if (*p >= 'A' && *p <= 'F')
                            cp += *p - 'A' + 10;
                    }
                    char enc[8];
                    int ei = 0;
                    if (cp < 0x80) {
                        enc[ei++] = (char)cp;
                    } else if (cp < 0x800) {
                        enc[ei++] = (char)(0xC0 | (cp >> 6));
                        enc[ei++] = (char)(0x80 | (cp & 0x3F));
                    } else {
                        enc[ei++] = (char)(0xE0 | (cp >> 12));
                        enc[ei++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                        enc[ei++] = (char)(0x80 | (cp & 0x3F));
                    }
                    enc[ei] = 0;
                    for (int i = 0; enc[i] && oi < cap - 1; i++)
                        out[oi++] = enc[i];
                    continue;
                } else {
                    c = e;
                }
            }
            if (oi < cap - 1)
                out[oi++] = c;
        }
        if (*p == '"') p++;
        out[oi] = 0;
        *pp = p;
        g_js_json_depth--;
        return 0;
    }
    int oi = 0;
    while (*p && *p != ',' && *p != '}' && *p != ']' &&
           !js_is_space(*p)) {
        if (oi < cap - 1)
            out[oi++] = *p;
        p++;
    }
    out[oi] = 0;
    *pp = p;
    g_js_json_depth--;
    return 0;
}
/* Expression parser: ternary > || > && > comparison > + - > * / %
 * > unary > primary. All values travel as strings in 512B buffers. */
typedef struct { const char *p; const char *base; int is_num;
                 int is_arr; } js_parser;
static void js_parse_expr(js_parser *ps, char *out, int cap);
static void js_eval_full(const char *expr, char *out, int cap,
                         const char *base_url, int *is_num,
                         int *is_arr);
static void js_exec_range(const char *p, const char *end,
                          const char *base_url);
static void js_skip_ws(js_parser *ps)
{
    for (;;) {
        while (js_is_space(*ps->p))
            ps->p++;
        if (ps->p[0] == '/' && ps->p[1] == '/') {
            while (*ps->p && *ps->p != '\n')
                ps->p++;
            continue;
        }
        if (ps->p[0] == '/' && ps->p[1] == '*') {
            ps->p += 2;
            while (*ps->p && !(ps->p[0] == '*' && ps->p[1] == '/'))
                ps->p++;
            if (*ps->p)
                ps->p += 2;
            continue;
        }
        return;
    }
}
static int js_eat(js_parser *ps, const char *tok)
{
    js_skip_ws(ps);
    int n = slen(tok);
    for (int i = 0; i < n; i++)
        if (ps->p[i] != tok[i])
            return 0;
    ps->p += n;
    return 1;
}
/* Parse a raw parameter list ("a, b = 2, ...rest") into fn.
 * Segments split at top-level commas only, so defaults may hold
 * calls, arrays and objects. Destructuring params are skipped
 * (not counted) for now. */
static void js_parse_params(js_func *fn, const char *params)
{
    fn->param_count = 0;
    fn->rest_index = -1;
    for (int i = 0; i < 4; i++) {
        fn->params[i][0] = 0;
        fn->defaults[i][0] = 0;
        fn->has_default[i] = 0;
    }
    const char *p = params;
    while (*p && fn->param_count < 4) {
        const char *seg = p;
        int depth = 0;
        char quote = 0;
        while (*p) {
            char c = *p;
            if (quote) {
                if (c == quote && p[-1] != '\\')
                    quote = 0;
            } else if (c == '\'' || c == '"' || c == '`') {
                quote = c;
            } else if (c == '(' || c == '[' || c == '{') {
                depth++;
            } else if (c == ')' || c == ']' || c == '}') {
                depth--;
            } else if (c == ',' && depth == 0) {
                break;
            }
            p++;
        }
        const char *seg_end = p;
        if (*p == ',')
            p++;
        const char *q = seg;
        while (q < seg_end && js_is_space(*q))
            q++;
        if (q >= seg_end)
            continue;
        int idx = fn->param_count;
        if (q + 2 < seg_end && q[0] == '.' && q[1] == '.' &&
            q[2] == '.') {
            fn->rest_index = idx;
            q += 3;
            while (q < seg_end && js_is_space(*q))
                q++;
        }
        if (q >= seg_end || *q == '{' || *q == '[')
            continue;           /* destructuring: not yet */
        int pi = 0;
        while (q < seg_end && js_is_ident(*q) && pi < 31)
            fn->params[idx][pi++] = *q++;
        fn->params[idx][pi] = 0;
        if (!pi) {
            if (fn->rest_index == idx)
                fn->rest_index = -1;
            continue;
        }
        while (q < seg_end && js_is_space(*q))
            q++;
        if (q < seg_end && *q == '=' && q + 1 < seg_end &&
            q[1] != '>' && q[1] != '=') {
            q++;
            while (q < seg_end && js_is_space(*q))
                q++;
            const char *dend = seg_end;
            while (dend > q && js_is_space(dend[-1]))
                dend--;
            int di = 0;
            while (q < dend && di < 127)
                fn->defaults[idx][di++] = *q++;
            fn->defaults[idx][di] = 0;
            fn->has_default[idx] = di > 0;
        }
        fn->param_count++;
    }
}
/* Call a user function; args already evaluated. Params shadow globals
 * and are restored afterwards. A missing/undefined argument takes
 * the parameter's default expression (evaluated after earlier
 * params are bound, so b = a * 2 works); ...rest collects the
 * remaining arguments into an array. Returns 1 when the function
 * exists. */
static int js_call(const char *name, char args[][256],
                   const int *arg_is_num, const int *arg_is_arr,
                   int argc, char *out, int cap, int *out_is_num,
                   int *out_is_arr, const char *base_url)
{
    js_func *fn = NULL;
    for (int i = 0; i < g_js_func_count; i++)
        if (seq(g_js_funcs[i].name, name))
            fn = &g_js_funcs[i];
    if (!fn || g_js_call_depth >= 8 || g_js_budget <= 0)
        return 0;
    char saved[4][256];
    int saved_is_num[4];
    int saved_is_arr[4];
    int existed[4];
    for (int i = 0; i < fn->param_count; i++) {
        existed[i] = 0;
        saved[i][0] = 0;
        for (int j = 0; j < g_js_var_count; j++)
            if (seq(g_js_vars[j].name, fn->params[i])) {
                existed[i] = 1;
                saved_is_num[i] = g_js_vars[j].is_num;
                saved_is_arr[i] = g_js_vars[j].is_arr;
                copy_bounded(saved[i], 256, g_js_vars[j].val);
            }
        if (i == fn->rest_index) {
            char rest[256];
            rest[0] = 0;
            for (int j = i; j < argc; j++) {
                char one[256];
                if (arg_is_arr[j])
                    js_arr_display(args[j], one, sizeof(one));
                else
                    copy_bounded(one, sizeof(one), args[j]);
                if (j > i) {
                    int rl = slen(rest);
                    if (rl < 254) {
                        rest[rl] = JS_ARR_SEP;
                        rest[rl + 1] = 0;
                    }
                }
                append_bounded(rest, sizeof(rest), one);
            }
            js_set_full(fn->params[i], rest, 0, 1);
        } else if ((i >= argc || seq(args[i], "undefined")) &&
                   fn->has_default[i]) {
            char val[256];
            int d_is_num = 0, d_is_arr = 0;
            js_eval_full(fn->defaults[i], val, sizeof(val),
                         base_url, &d_is_num, &d_is_arr);
            js_set_full(fn->params[i], val, d_is_num, d_is_arr);
        } else {
            js_set_full(fn->params[i], i < argc ? args[i] : "",
                        i < argc ? arg_is_num[i] : 0,
                        i < argc ? arg_is_arr[i] : 0);
        }
    }
    int outer_returning = g_js_returning;
    int outer_is_num = g_js_return_is_num;
    int outer_is_arr = g_js_return_is_arr;
    char outer_val[512];
    copy_bounded(outer_val, sizeof(outer_val), g_js_return_val);
    g_js_returning = 0;
    g_js_return_val[0] = 0;
    g_js_return_is_num = 0;
    g_js_return_is_arr = 0;
    g_js_call_depth++;
    js_exec_range(fn->body, fn->body + slen(fn->body), base_url);
    g_js_call_depth--;
    copy_bounded(out, cap, g_js_return_val);
    *out_is_num = g_js_return_is_num;
    *out_is_arr = g_js_return_is_arr;
    g_js_returning = outer_returning;
    g_js_return_is_num = outer_is_num;
    g_js_return_is_arr = outer_is_arr;
    copy_bounded(g_js_return_val, sizeof(g_js_return_val), outer_val);
    for (int i = 0; i < fn->param_count; i++) {
        if (existed[i]) {
            js_set_full(fn->params[i], saved[i], saved_is_num[i],
                        saved_is_arr[i]);
        } else {
            for (int j = 0; j < g_js_var_count; j++)
                if (seq(g_js_vars[j].name, fn->params[i])) {
                    g_js_vars[j].val[0] = 0;
                    g_js_vars[j].is_arr = 0;
                }
        }
    }
    return 1;
}


/* Register a function value (arrow / function expression) and
 * write its kind-3 encoding (\x1c + name) to out. params is the
 * raw "(a, b)" inside text; body is statement text. Default and
 * rest params are kept; destructuring is skipped. */
static void js_register_fn(const char *name, const char *params,
                           const char *body, char *out, int cap)
{
    char reg[32];
    if (name && name[0]) {
        copy_bounded(reg, sizeof(reg), name);
    } else {
        /* __fn<N> without printf */
        char num[16];
        js_fmt_num((double)g_js_anon_seq++, num, sizeof(num));
        copy_bounded(reg, sizeof(reg), "__fn");
        append_bounded(reg, sizeof(reg), num);
    }
    js_func *fn = NULL;
    for (int i = 0; i < g_js_func_count; i++)
        if (seq(g_js_funcs[i].name, reg))
            fn = &g_js_funcs[i];
    if (!fn && g_js_func_count < 32)
        fn = &g_js_funcs[g_js_func_count++];
    if (!fn) {                          /* table full: empty value */
        out[0] = 0;
        return;
    }
    copy_bounded(fn->name, 32, reg);
    js_parse_params(fn, params);
    copy_bounded(fn->body, sizeof(fn->body), body);
    out[0] = JS_FN_MARK;
    out[1] = 0;
    append_bounded(out, cap, reg);
}
/* Capture an arrow/function body at ps->p into body: a { block }
 * verbatim inside, or an expression wrapped as return (...);.
 * Expression capture stops at a top-level , ) ] } ; or the ':' of
 * an enclosing ternary. */
static void js_capture_fn_body(js_parser *ps, char *body, int cap)
{
    js_skip_ws(ps);
    body[0] = 0;
    if (*ps->p == '{') {
        ps->p++;
        int depth = 1, oi = 0;
        char quote = 0;
        while (*ps->p && depth > 0) {
            char c = *ps->p;
            if (quote) {
                if (c == quote && ps->p[-1] != '\\')
                    quote = 0;
            } else if (c == '\'' || c == '"' || c == '`') {
                quote = c;
            } else if (c == '{') {
                depth++;
            } else if (c == '}' && --depth == 0) {
                ps->p++;
                break;
            }
            if (oi < cap - 1)
                body[oi++] = c;
            ps->p++;
        }
        body[oi] = 0;
        return;
    }
    copy_bounded(body, cap, "return (");
    int oi = slen(body);
    int depth = 0, qdepth = 0;
    char quote = 0;
    while (*ps->p) {
        char c = *ps->p;
        if (quote) {
            if (c == quote && ps->p[-1] != '\\')
                quote = 0;
        } else if (c == '\'' || c == '"' || c == '`') {
            quote = c;
        } else if (c == '(' || c == '[' || c == '{') {
            depth++;
        } else if (c == ')' || c == ']' || c == '}') {
            if (depth == 0)
                break;
            depth--;
        } else if (depth == 0 && (c == ',' || c == ';' ||
                                  c == '\n')) {
            break;
        } else if (depth == 0 && c == '?' && ps->p[1] != '.') {
            qdepth++;
        } else if (depth == 0 && c == ':') {
            if (qdepth == 0)
                break;
            qdepth--;
        }
        if (oi < cap - 3)
            body[oi++] = c;
        ps->p++;
    }
    body[oi] = 0;
    append_bounded(body, cap, ");");
}

/* String/array methods (byte offsets; ASCII case folding;
 * charAt/index return one whole UTF-8 character). Returns 1 when
 * the method is known. replace() takes a plain string needle and
 * replaces the first occurrence, like JS with a string pattern. */
static int js_utf8_len(unsigned char c)
{
    if (c < 0x80) return 1;
    if ((c & 0xE0) == 0xC0) return 2;
    if ((c & 0xF0) == 0xE0) return 3;
    if ((c & 0xF8) == 0xF0) return 4;
    return 1;
}
static int js_arg_int(char args[][256], int argc, int i, int dflt)
{
    double v;
    if (i >= argc || !js_parse_num(args[i], &v))
        return dflt;
    return (int)v;
}
static void js_copy_range(const char *base, int from, int to,
                          char *out, int cap)
{
    int n = slen(base);
    if (from < 0) from = 0;
    if (to > n) to = n;
    if (to < from) to = from;
    int oi = 0;
    for (int i = from; i < to && oi < cap - 1; i++)
        out[oi++] = base[i];
    out[oi] = 0;
}
static int js_str_method(const char *base, int base_is_arr,
                         const char *m, char args[][256], int argc,
                         const int *arg_is_arr, const char *base_url,
                         char *out, int cap, int *is_num, int *is_arr)
{
    int n = slen(base);
    *is_num = 0;
    *is_arr = 0;
    if (base_is_arr == 2) {
        if (seq(m, "toString") || seq(m, "valueOf")) {
            copy_bounded(out, cap, "[object Object]");
        } else if (seq(m, "hasOwnProperty")) {
            char tmp[512];
            copy_bounded(out, cap,
                         argc > 0 &&
                         js_obj_get(base, args[0], tmp, sizeof(tmp))
                             ? "true" : "false");
        } else {
            return 0;
        }
        return 1;
    }
    if (base_is_arr == 1) {
        int count = js_arr_count(base);
        if (seq(m, "join")) {
            js_arr_join(base, argc > 0 ? args[0] : ",", out, cap);
        } else if (seq(m, "toString") || seq(m, "valueOf")) {
            js_arr_display(base, out, cap);
        } else if (seq(m, "indexOf") || seq(m, "lastIndexOf") ||
                   seq(m, "includes")) {
            const char *needle = argc > 0 ? args[0] : "";
            int found = -1;
            for (int i = 0; i < count; i++) {
                char el[256];
                js_arr_get(base, i, el, sizeof(el));
                if (seq(el, needle)) {
                    found = i;
                    if (!seq(m, "lastIndexOf"))
                        break;
                }
            }
            if (seq(m, "includes"))
                copy_bounded(out, cap, found >= 0 ? "true" : "false");
            else {
                js_fmt_num((double)found, out, cap);
                *is_num = 1;
            }
        } else if (seq(m, "map") || seq(m, "filter") ||
                   seq(m, "forEach") || seq(m, "find") ||
                   seq(m, "findIndex") || seq(m, "some") ||
                   seq(m, "every") || seq(m, "reduce") ||
                   seq(m, "sort")) {
            /* Callback methods: cb(element, index, array);
             * reduce cb(acc, element, index). sort returns a
             * sorted copy (the variable is not mutated). */
            char enc[512];
            copy_bounded(enc, sizeof(enc), base);
            const char *cb = argc > 0 && arg_is_arr &&
                             arg_is_arr[0] == 3 &&
                             args[0][0] == JS_FN_MARK
                                 ? args[0] + 1 : NULL;
            if (seq(m, "sort")) {
                char els[32][256];
                int cnt = count < 32 ? count : 32;
                for (int i = 0; i < cnt; i++)
                    js_arr_get(enc, i, els[i], sizeof(els[i]));
                for (int i = 0; i < cnt; i++)
                    for (int j = i + 1; j < cnt; j++) {
                        int swap;
                        if (cb) {
                            char cargs[4][256];
                            int cnum[4] = {0, 0, 0, 0};
                            int carr[4] = {0, 0, 0, 0};
                            double dv;
                            copy_bounded(cargs[0], 256, els[i]);
                            copy_bounded(cargs[1], 256, els[j]);
                            cnum[0] = js_parse_num(els[i], &dv);
                            cnum[1] = js_parse_num(els[j], &dv);
                            char res[512];
                            int rn = 0, ra = 0;
                            js_call(cb, cargs, cnum, carr, 2,
                                    res, sizeof(res), &rn, &ra,
                                    base_url);
                            swap = js_parse_num(res, &dv) && dv > 0;
                        } else {
                            swap = js_strcmp(els[i], els[j]) > 0;
                        }
                        if (swap) {
                            char tmp[256];
                            copy_bounded(tmp, sizeof(tmp), els[i]);
                            copy_bounded(els[i], sizeof(els[i]),
                                         els[j]);
                            copy_bounded(els[j], sizeof(els[j]),
                                         tmp);
                        }
                    }
                out[0] = 0;
                for (int i = 0; i < cnt; i++) {
                    if (i) {
                        char sep[2] = { JS_ARR_SEP, 0 };
                        append_bounded(out, cap, sep);
                    }
                    append_bounded(out, cap, els[i]);
                }
                *is_arr = 1;
                return 1;
            }
            if (!cb)
                return 0;
            if (seq(m, "reduce")) {
                char acc[512];
                int acc_num = 0, acc_arr = 0, start = 0;
                if (argc > 1) {
                    copy_bounded(acc, sizeof(acc), args[1]);
                    acc_arr = arg_is_arr ? arg_is_arr[1] : 0;
                    double dv;
                    acc_num = !acc_arr && js_parse_num(acc, &dv);
                } else if (count > 0) {
                    js_arr_get(enc, 0, acc, sizeof(acc));
                    double dv;
                    acc_num = js_parse_num(acc, &dv);
                    start = 1;
                } else {
                    copy_bounded(out, cap, "undefined");
                    return 1;
                }
                for (int i = start; i < count; i++) {
                    char cargs[4][256];
                    int cnum[4] = {0, 0, 0, 0};
                    int carr[4] = {0, 0, 0, 0};
                    char el[256];
                    js_arr_get(enc, i, el, sizeof(el));
                    copy_bounded(cargs[0], 256, acc);
                    copy_bounded(cargs[1], 256, el);
                    js_fmt_num((double)i, cargs[2], 256);
                    double dv;
                    cnum[0] = acc_num;
                    carr[0] = acc_arr;
                    cnum[1] = js_parse_num(el, &dv);
                    cnum[2] = 1;
                    char res[512];
                    int rn = 0, ra = 0;
                    if (!js_call(cb, cargs, cnum, carr, 3,
                                 res, sizeof(res), &rn, &ra,
                                 base_url))
                        break;
                    copy_bounded(acc, sizeof(acc), res);
                    acc_num = rn;
                    acc_arr = ra;
                }
                copy_bounded(out, cap, acc);
                *is_num = acc_num;
                *is_arr = acc_arr;
                return 1;
            }
            out[0] = 0;
            int made = 0;
            for (int i = 0; i < count; i++) {
                char el[256];
                js_arr_get(enc, i, el, sizeof(el));
                char cargs[4][256];
                int cnum[4] = {0, 0, 0, 0};
                int carr[4] = {0, 0, 0, 0};
                copy_bounded(cargs[0], 256, el);
                js_fmt_num((double)i, cargs[1], 256);
                copy_bounded(cargs[2], 256, enc);
                double dv;
                cnum[0] = js_parse_num(el, &dv);
                cnum[1] = 1;
                carr[2] = 1;
                char res[512];
                int rn = 0, ra = 0;
                if (!js_call(cb, cargs, cnum, carr, 3,
                             res, sizeof(res), &rn, &ra, base_url))
                    break;
                int truthy = ra || js_truthy(res);
                if (seq(m, "map")) {
                    if (ra) {
                        char disp[512];
                        js_arr_display(res, disp, sizeof(disp));
                        copy_bounded(res, sizeof(res), disp);
                    }
                    if (made) {
                        char sep[2] = { JS_ARR_SEP, 0 };
                        append_bounded(out, cap, sep);
                    }
                    append_bounded(out, cap, res);
                    made++;
                } else if (seq(m, "filter")) {
                    if (truthy) {
                        if (made) {
                            char sep[2] = { JS_ARR_SEP, 0 };
                            append_bounded(out, cap, sep);
                        }
                        append_bounded(out, cap, el);
                        made++;
                    }
                } else if (seq(m, "find") && truthy) {
                    copy_bounded(out, cap, el);
                    *is_num = cnum[0];
                    return 1;
                } else if (seq(m, "findIndex") && truthy) {
                    js_fmt_num((double)i, out, cap);
                    *is_num = 1;
                    return 1;
                } else if (seq(m, "some") && truthy) {
                    copy_bounded(out, cap, "true");
                    return 1;
                } else if (seq(m, "every") && !truthy) {
                    copy_bounded(out, cap, "false");
                    return 1;
                }
            }
            if (seq(m, "map") || seq(m, "filter")) {
                *is_arr = 1;
            } else if (seq(m, "find")) {
                copy_bounded(out, cap, "undefined");
            } else if (seq(m, "findIndex")) {
                copy_bounded(out, cap, "-1");
                *is_num = 1;
            } else if (seq(m, "some")) {
                copy_bounded(out, cap, "false");
            } else if (seq(m, "every")) {
                copy_bounded(out, cap, "true");
            } else {                    /* forEach */
                copy_bounded(out, cap, "undefined");
            }
        } else if (seq(m, "slice")) {
            int from = js_arg_int(args, argc, 0, 0);
            int to = js_arg_int(args, argc, 1, count);
            if (from < 0) from += count;
            if (to < 0) to += count;
            if (from < 0) from = 0;
            if (to > count) to = count;
            out[0] = 0;
            for (int i = from; i < to; i++) {
                char el[256];
                js_arr_get(base, i, el, sizeof(el));
                if (i > from) {
                    char sep[2] = { JS_ARR_SEP, 0 };
                    append_bounded(out, cap, sep);
                }
                append_bounded(out, cap, el);
            }
            *is_arr = 1;
        } else if (seq(m, "concat")) {
            copy_bounded(out, cap, base);
            for (int i = 0; i < argc && i < 4; i++) {
                if (out[0]) {
                    char sep[2] = { JS_ARR_SEP, 0 };
                    append_bounded(out, cap, sep);
                }
                append_bounded(out, cap, args[i]);
            }
            *is_arr = 1;
        } else if (seq(m, "reverse")) {
            out[0] = 0;
            for (int i = count - 1; i >= 0; i--) {
                char el[256];
                js_arr_get(base, i, el, sizeof(el));
                if (i < count - 1) {
                    char sep[2] = { JS_ARR_SEP, 0 };
                    append_bounded(out, cap, sep);
                }
                append_bounded(out, cap, el);
            }
            *is_arr = 1;
        } else {
            return 0;
        }
        return 1;
    }
    if (seq(m, "split")) {
        if (argc == 0) {
            copy_bounded(out, cap, base);
            *is_arr = 1;
            return 1;
        }
        const char *sep = args[0];
        int sn = slen(sep);
        int limit = js_arg_int(args, argc, 1, 1000000);
        out[0] = 0;
        int made = 0;
        char one_sep[2] = { JS_ARR_SEP, 0 };
        if (sn == 0) {                  /* split into characters */
            for (int i = 0; i < n && made < limit;) {
                int len = js_utf8_len((unsigned char)base[i]);
                if (i + len > n) len = n - i;
                char el[8];
                js_copy_range(base, i, i + len, el, sizeof(el));
                if (made) append_bounded(out, cap, one_sep);
                append_bounded(out, cap, el);
                made++;
                i += len;
            }
        } else {
            int start = 0;
            for (int i = 0; i + sn <= n && made < limit; i++) {
                int ok = 1;
                for (int j = 0; j < sn; j++)
                    if (base[i + j] != sep[j]) { ok = 0; break; }
                if (ok) {
                    char el[512];
                    js_copy_range(base, start, i, el, sizeof(el));
                    if (made) append_bounded(out, cap, one_sep);
                    append_bounded(out, cap, el);
                    made++;
                    i += sn - 1;
                    start = i + 1;
                }
            }
            if (made < limit) {
                if (made) append_bounded(out, cap, one_sep);
                append_bounded(out, cap, base + start);
            }
        }
        *is_arr = 1;
        return 1;
    }
    if (seq(m, "toUpperCase") || seq(m, "toLowerCase")) {
        int up = seq(m, "toUpperCase");
        int oi = 0;
        for (int i = 0; base[i] && oi < cap - 1; i++) {
            char c = base[i];
            if (up && c >= 'a' && c <= 'z') c = (char)(c - 32);
            if (!up && c >= 'A' && c <= 'Z') c = (char)(c + 32);
            out[oi++] = c;
        }
        out[oi] = 0;
    } else if (seq(m, "trim") || seq(m, "trimStart") ||
               seq(m, "trimEnd")) {
        int from = 0, to = n;
        if (!seq(m, "trimEnd"))
            while (from < to && js_is_space(base[from])) from++;
        if (!seq(m, "trimStart"))
            while (to > from && js_is_space(base[to - 1])) to--;
        js_copy_range(base, from, to, out, cap);
    } else if (seq(m, "indexOf") || seq(m, "lastIndexOf") ||
               seq(m, "includes") || seq(m, "startsWith") ||
               seq(m, "endsWith")) {
        const char *needle = argc > 0 ? args[0] : "";
        int nn = slen(needle);
        int found = -1;
        if (seq(m, "startsWith")) {
            found = starts(base, needle) ? 0 : -1;
        } else if (seq(m, "endsWith")) {
            found = nn <= n && seq(base + n - nn, needle) ? n - nn : -1;
        } else if (nn == 0) {
            found = seq(m, "lastIndexOf") ? n : 0;
        } else {
            int from = js_arg_int(args, argc, 1, 0);
            if (from < 0) from = 0;
            for (int i = from; i + nn <= n; i++) {
                int ok = 1;
                for (int j = 0; j < nn; j++)
                    if (base[i + j] != needle[j]) { ok = 0; break; }
                if (ok) {
                    found = i;
                    if (!seq(m, "lastIndexOf"))
                        break;
                }
            }
        }
        if (seq(m, "includes") || seq(m, "startsWith") ||
            seq(m, "endsWith"))
            copy_bounded(out, cap, found >= 0 ? "true" : "false");
        else {
            js_fmt_num((double)found, out, cap);
            *is_num = 1;
        }
    } else if (seq(m, "slice") || seq(m, "substring") ||
               seq(m, "substr")) {
        int from = js_arg_int(args, argc, 0, 0);
        int to;
        if (seq(m, "substr")) {
            if (from < 0) from += n;
            int len = js_arg_int(args, argc, 1, n);
            if (len < 0) len = 0;
            to = from + len;
        } else {
            to = js_arg_int(args, argc, 1, n);
            if (seq(m, "slice")) {
                if (from < 0) from += n;
                if (to < 0) to += n;
            } else {            /* substring: clamp + swap */
                if (from < 0) from = 0;
                if (to < 0) to = 0;
                if (from > to) { int t = from; from = to; to = t; }
            }
        }
        js_copy_range(base, from, to, out, cap);
    } else if (seq(m, "charAt")) {
        int i = js_arg_int(args, argc, 0, 0);
        if (i < 0 || i >= n) { out[0] = 0; return 1; }
        int len = js_utf8_len((unsigned char)base[i]);
        if (i + len > n) len = n - i;
        js_copy_range(base, i, i + len, out, cap);
    } else if (seq(m, "charCodeAt")) {
        int i = js_arg_int(args, argc, 0, 0);
        if (i < 0 || i >= n) {
            copy_bounded(out, cap, "NaN");
        } else {
            /* decode one UTF-8 code point */
            unsigned char c = (unsigned char)base[i];
            int len = js_utf8_len(c);
            long cp = len == 1 ? c : c & (0x7F >> len);
            for (int j = 1; j < len && i + j < n; j++)
                cp = (cp << 6) | (base[i + j] & 0x3F);
            js_fmt_num((double)cp, out, cap);
        }
        *is_num = 1;
    } else if (seq(m, "replace")) {
        const char *needle = argc > 0 ? args[0] : "";
        const char *repl = argc > 1 ? args[1] : "";
        int nn = slen(needle), at = -1;
        if (nn == 0) {
            at = 0;
        } else {
            for (int i = 0; i + nn <= n; i++) {
                int ok = 1;
                for (int j = 0; j < nn; j++)
                    if (base[i + j] != needle[j]) { ok = 0; break; }
                if (ok) { at = i; break; }
            }
        }
        if (at < 0) {
            copy_bounded(out, cap, base);
        } else {
            char tmp[512];
            js_copy_range(base, 0, at, tmp, sizeof(tmp));
            append_bounded(tmp, sizeof(tmp), repl);
            append_bounded(tmp, sizeof(tmp), base + at + nn);
            copy_bounded(out, cap, tmp);
        }
    } else if (seq(m, "repeat")) {
        int count = js_arg_int(args, argc, 0, 0);
        if (count < 0) count = 0;
        if (count > 100) count = 100;
        out[0] = 0;
        for (int i = 0; i < count; i++)
            append_bounded(out, cap, base);
    } else if (seq(m, "padStart") || seq(m, "padEnd")) {
        int target = js_arg_int(args, argc, 0, 0);
        const char *pad = argc > 1 && args[1][0] ? args[1] : " ";
        if (target <= n || target > cap - 1) {
            copy_bounded(out, cap, base);
            return 1;
        }
        char tmp[512];
        tmp[0] = 0;
        int need = target - n;
        while (need > 0) {
            for (int i = 0; pad[i] && need > 0; i++, need--) {
                char one[2] = { pad[i], 0 };
                append_bounded(tmp, sizeof(tmp), one);
            }
        }
        if (seq(m, "padStart")) {
            append_bounded(tmp, sizeof(tmp), base);
            copy_bounded(out, cap, tmp);
        } else {
            copy_bounded(out, cap, base);
            append_bounded(out, cap, tmp);
        }
    } else if (seq(m, "concat")) {
        copy_bounded(out, cap, base);
        for (int i = 0; i < argc && i < 4; i++)
            append_bounded(out, cap, args[i]);
    } else if (seq(m, "toString") || seq(m, "valueOf")) {
        copy_bounded(out, cap, base);
    } else {
        return 0;
    }
    return 1;
}
static void js_parse_primary(js_parser *ps, char *out, int cap)
{
    js_skip_ws(ps);
    out[0] = 0;
    ps->is_num = 0;
    ps->is_arr = 0;
    char c = *ps->p;
    if (c == '\'' || c == '"' || c == '`') {
        char quote = c;
        ps->p++;
        int oi = 0;
        while (*ps->p && *ps->p != quote) {
            char ch = *ps->p;
            if (ch == '\\' && ps->p[1]) {
                ps->p++;
                ch = *ps->p;
                if (ch == 'n') ch = '\n';
                else if (ch == 't') ch = ' ';
                else if (ch == 'r') ch = '\r';
                if (oi < cap - 1)
                    out[oi++] = ch;
                ps->p++;
            } else if (quote == '`' && ch == '$' && ps->p[1] == '{') {
                ps->p += 2;
                char inner[512];
                js_parse_expr(ps, inner, sizeof(inner));
                js_eat(ps, "}");
                if (ps->is_arr) {
                    char disp[512];
                    js_arr_display(inner, disp, sizeof(disp));
                    copy_bounded(inner, sizeof(inner), disp);
                }
                for (int i = 0; inner[i] && oi < cap - 1; i++)
                    out[oi++] = inner[i];
            } else {
                if (oi < cap - 1)
                    out[oi++] = ch;
                ps->p++;
            }
        }
        if (*ps->p == quote)
            ps->p++;
        out[oi] = 0;
        return;
    }
    if (c == '(') {
        /* (a, b) => body : look ahead for the matching ')' then => */
        const char *scan = ps->p;
        int depth = 0;
        char quote = 0;
        const char *close = NULL;
        for (; *scan; scan++) {
            char ch = *scan;
            if (quote) {
                if (ch == quote && scan[-1] != '\\')
                    quote = 0;
                continue;
            }
            if (ch == '\'' || ch == '"' || ch == '`')
                quote = ch;
            else if (ch == '(')
                depth++;
            else if (ch == ')' && --depth == 0) {
                close = scan;
                break;
            }
        }
        if (close) {
            const char *after = close + 1;
            while (js_is_space(*after))
                after++;
            if (after[0] == '=' && after[1] == '>') {
                char params[256];
                int pn = (int)(close - ps->p - 1);
                if (pn > 255) pn = 255;
                for (int i = 0; i < pn; i++)
                    params[i] = ps->p[1 + i];
                params[pn] = 0;
                ps->p = after + 2;
                char body[2048];
                js_capture_fn_body(ps, body, sizeof(body));
                js_register_fn(NULL, params, body, out, cap);
                ps->is_num = 0;
                ps->is_arr = out[0] ? 3 : 0;
                return;
            }
        }
        ps->p++;
        js_parse_expr(ps, out, cap);
        js_eat(ps, ")");
        return;
    }
    if (c == '[') {                     /* array literal */
        ps->p++;
        out[0] = 0;
        int made = 0;
        js_skip_ws(ps);
        if (*ps->p != ']') {
            for (;;) {
                char el[512];
                js_skip_ws(ps);
                int spread = ps->p[0] == '.' && ps->p[1] == '.' &&
                             ps->p[2] == '.';
                if (spread)
                    ps->p += 3;
                js_parse_expr(ps, el, sizeof(el));
                if (spread && ps->is_arr == 1) {
                    int count = js_arr_count(el);
                    for (int i = 0; i < count; i++) {
                        char one[256];
                        js_arr_get(el, i, one, sizeof(one));
                        if (made) {
                            char sep[2] = { JS_ARR_SEP, 0 };
                            append_bounded(out, cap, sep);
                        }
                        append_bounded(out, cap, one);
                        made++;
                    }
                } else {
                    if (ps->is_arr) {
                        char disp[512];
                        js_arr_display(el, disp, sizeof(disp));
                        copy_bounded(el, sizeof(el), disp);
                    }
                    if (made) {
                        char sep[2] = { JS_ARR_SEP, 0 };
                        append_bounded(out, cap, sep);
                    }
                    append_bounded(out, cap, el);
                    made++;
                }
                if (!js_eat(ps, ","))
                    break;
                js_skip_ws(ps);
                if (*ps->p == ']')      /* trailing comma */
                    break;
            }
        }
        js_eat(ps, "]");
        ps->is_num = 0;
        ps->is_arr = 1;
        return;
    }
    if (c == '{') {                     /* object literal */
        ps->p++;
        out[0] = JS_OBJ_MARK;
        out[1] = 0;
        for (;;) {
            js_skip_ws(ps);
            if (*ps->p == '}') {
                ps->p++;
                break;
            }
            if (!*ps->p)
                break;
            if (ps->p[0] == '.' && ps->p[1] == '.' &&
                ps->p[2] == '.') {     /* spread {...o} */
                ps->p += 3;
                char src[512];
                js_parse_expr(ps, src, sizeof(src));
                if (ps->is_arr == 2)
                    js_obj_merge(out, cap, src);
            } else {
                char key[128];
                key[0] = 0;
                js_skip_ws(ps);
                if (*ps->p == '[') {    /* computed {[expr]: v} */
                    ps->p++;
                    js_parse_expr(ps, key, sizeof(key));
                    if (ps->is_arr) {
                        char disp[512];
                        js_arr_display(key, disp, sizeof(disp));
                        copy_bounded(key, sizeof(key), disp);
                    }
                    js_eat(ps, "]");
                } else if (*ps->p == '\'' || *ps->p == '"') {
                    char quote = *ps->p++;
                    int ki = 0;
                    while (*ps->p && *ps->p != quote) {
                        char ch = *ps->p;
                        if (ch == '\\' && ps->p[1]) {
                            ps->p++;
                            ch = *ps->p;
                        }
                        if (ki < 127)
                            key[ki++] = ch;
                        ps->p++;
                    }
                    if (*ps->p == quote)
                        ps->p++;
                    key[ki] = 0;
                } else {
                    int ki = 0;
                    while (js_is_ident(*ps->p) && ki < 127)
                        key[ki++] = *ps->p++;
                    key[ki] = 0;
                }
                js_skip_ws(ps);
                char val[512];
                val[0] = 0;
                if (*ps->p == ':') {
                    ps->p++;
                    js_parse_expr(ps, val, sizeof(val));
                    if (ps->is_arr) {
                        char disp[512];
                        js_arr_display(val, disp, sizeof(disp));
                        copy_bounded(val, sizeof(val), disp);
                    }
                } else if (*ps->p == '(') {
                    /* method shorthand: unsupported, skip it */
                    int depth = 0;
                    while (*ps->p) {
                        if (*ps->p == '(') depth++;
                        else if (*ps->p == ')' && --depth == 0) {
                            ps->p++;
                            break;
                        }
                        ps->p++;
                    }
                    js_skip_ws(ps);
                    if (*ps->p == '{') {
                        depth = 0;
                        char quote = 0;
                        while (*ps->p) {
                            char ch = *ps->p;
                            if (quote) {
                                if (ch == quote && ps->p[-1] != '\\')
                                    quote = 0;
                            } else if (ch == '\'' || ch == '"' ||
                                       ch == '`') {
                                quote = ch;
                            } else if (ch == '{') {
                                depth++;
                            } else if (ch == '}' && --depth == 0) {
                                ps->p++;
                                break;
                            }
                            ps->p++;
                        }
                    }
                } else {
                    /* shorthand {x}: value of variable x */
                    copy_bounded(val, sizeof(val), js_lookup(key));
                    if (js_var_is_arr(key)) {
                        char disp[512];
                        js_arr_display(val, disp, sizeof(disp));
                        copy_bounded(val, sizeof(val), disp);
                    }
                }
                if (key[0])
                    js_obj_set(out, cap, key, val);
            }
            js_skip_ws(ps);
            if (!js_eat(ps, ","))
                break;
        }
        js_eat(ps, "}");
        ps->is_num = 0;
        ps->is_arr = 2;
        return;
    }
    if ((c >= '0' && c <= '9') ||
        (c == '.' && ps->p[1] >= '0' && ps->p[1] <= '9')) {
        int oi = 0;
        while ((*ps->p >= '0' && *ps->p <= '9') || *ps->p == '.') {
            if (oi < cap - 1)
                out[oi++] = *ps->p;
            ps->p++;
        }
        if (*ps->p == 'e' || *ps->p == 'E') {
            const char *q = ps->p + 1;
            if (*q == '+' || *q == '-')
                q++;
            if (*q >= '0' && *q <= '9') {
                while (ps->p < q && oi < cap - 1)
                    out[oi++] = *ps->p++;
                while (*ps->p >= '0' && *ps->p <= '9') {
                    if (oi < cap - 1)
                        out[oi++] = *ps->p;
                    ps->p++;
                }
            }
        }
        out[oi] = 0;
        ps->is_num = 1;
        return;
    }
    if (js_is_ident(c) && !(c >= '0' && c <= '9')) {
        char name[96];
        int ni = 0;
        while (js_is_ident(*ps->p) && ni < 95)
            name[ni++] = *ps->p++;
        name[ni] = 0;
        if (seq(name, "function")) {
            /* function [name] (params) { body } as a value */
            js_skip_ws(ps);
            char fname[32];
            int fi = 0;
            while (js_is_ident(*ps->p) && fi < 31)
                fname[fi++] = *ps->p++;
            fname[fi] = 0;
            js_skip_ws(ps);
            char params[256];
            params[0] = 0;
            if (*ps->p == '(') {
                ps->p++;
                int pi = 0, depth = 1;
                while (*ps->p && depth > 0) {
                    char ch = *ps->p;
                    if (ch == '(') depth++;
                    else if (ch == ')' && --depth == 0) {
                        ps->p++;
                        break;
                    }
                    if (pi < 255)
                        params[pi++] = ch;
                    ps->p++;
                }
                params[pi] = 0;
            }
            char body[2048];
            js_capture_fn_body(ps, body, sizeof(body));
            js_register_fn(fname[0] ? fname : NULL, params, body,
                           out, cap);
            ps->is_num = 0;
            ps->is_arr = out[0] ? 3 : 0;
            return;
        }
        {
            /* x => body (single parameter, no parens) */
            const char *save = ps->p;
            js_skip_ws(ps);
            if (ps->p[0] == '=' && ps->p[1] == '>') {
                ps->p += 2;
                char body[2048];
                js_capture_fn_body(ps, body, sizeof(body));
                js_register_fn(NULL, name, body, out, cap);
                ps->is_num = 0;
                ps->is_arr = out[0] ? 3 : 0;
                return;
            }
            ps->p = save;
        }
        /* dotted path: document.title, Math.floor, x.length ... */
        while (*ps->p == '.' && js_is_ident(ps->p[1]) &&
               !(ps->p[1] >= '0' && ps->p[1] <= '9') && ni < 94) {
            name[ni++] = *ps->p++;
            while (js_is_ident(*ps->p) && ni < 95)
                name[ni++] = *ps->p++;
        }
        name[ni] = 0;
        js_skip_ws(ps);
        if (*ps->p == '(') {
            ps->p++;
            char args[8][256];
            int arg_is_num[8] = {0};
            int arg_is_arr[8] = {0};
            int argc = 0;
            js_skip_ws(ps);
            if (*ps->p != ')') {
                for (;;) {
                    char arg[512];
                    js_parse_expr(ps, arg, sizeof(arg));
                    if (argc < 8) {
                        copy_bounded(args[argc], 256, arg);
                        arg_is_num[argc] = ps->is_num;
                        arg_is_arr[argc] = ps->is_arr;
                    }
                    argc++;
                    if (!js_eat(ps, ","))
                        break;
                }
            }
            js_eat(ps, ")");
            double a = 0, b = 0;
            int na = argc > 0 && js_parse_num(args[0], &a);
            /* s.method(...) on a variable / document.title */
            {
                int dot = -1;
                for (int i = 0; name[i]; i++)
                    if (name[i] == '.') dot = i;
                if (dot > 0 && !starts(name, "Math.") &&
                    !starts(name, "document.write") &&
                    !starts(name, "console.")) {
                    char base_name[96];
                    copy_bounded(base_name, sizeof(base_name), name);
                    base_name[dot] = 0;
                    const char *base_val = NULL;
                    char prop_val[512];
                    prop_val[0] = 0;
                    int base_kind = 0;
                    /* o.prop.method(...): resolve the property */
                    {
                        int fd = -1;
                        for (int i = 0; base_name[i]; i++)
                            if (base_name[i] == '.') { fd = i; break; }
                        if (fd > 0) {
                            char head[96];
                            copy_bounded(head, sizeof(head),
                                         base_name);
                            head[fd] = 0;
                            if (js_var_is_arr(head) == 2 &&
                                js_obj_get(js_lookup(head),
                                           base_name + fd + 1,
                                           prop_val,
                                           sizeof(prop_val)))
                                base_val = prop_val;
                        }
                    }
                    if (!base_val && seq(base_name, "document.title"))
                        base_val = g_page_title;
                    else if (!base_val &&
                             (seq(base_name, "location.href") ||
                              seq(base_name, "location")))
                        base_val = ps->base;
                    else if (!base_val &&
                             !starts(base_name, "document") &&
                             !starts(base_name, "window") &&
                             !starts(base_name, "Object") &&
                             !starts(base_name, "JSON"))
                        base_val = js_lookup(base_name);
                    int handled = 0;
                    const char *method = name + dot + 1;
                    int plain_var = base_val &&
                        base_val != prop_val &&
                        !seq(base_name, "document.title") &&
                        !seq(base_name, "location.href") &&
                        !seq(base_name, "location");
                    if (plain_var)
                        base_kind = js_var_is_arr(base_name);
                    if (plain_var && js_var_is_arr(base_name) == 1 &&
                        (seq(method, "push") || seq(method, "pop"))) {
                        char enc[512];
                        copy_bounded(enc, sizeof(enc), base_val);
                        if (seq(method, "push")) {
                            for (int i = 0; i < argc && i < 4; i++) {
                                char el[256];
                                copy_bounded(el, sizeof(el), args[i]);
                                if (arg_is_arr[i]) {
                                    char disp[256];
                                    js_arr_display(el, disp,
                                                   sizeof(disp));
                                    copy_bounded(el, sizeof(el), disp);
                                }
                                if (enc[0]) {
                                    char sep[2] = { JS_ARR_SEP, 0 };
                                    append_bounded(enc, sizeof(enc),
                                                   sep);
                                }
                                append_bounded(enc, sizeof(enc), el);
                            }
                            js_set_full(base_name, enc, 0, 1);
                            js_fmt_num((double)js_arr_count(enc),
                                       out, cap);
                            ps->is_num = 1;
                        } else {
                            int count = js_arr_count(enc);
                            if (count == 0) {
                                out[0] = 0;
                            } else {
                                js_arr_get(enc, count - 1, out, cap);
                                int cut = slen(enc);
                                while (cut > 0 &&
                                       enc[cut - 1] != JS_ARR_SEP)
                                    cut--;
                                enc[cut > 0 ? cut - 1 : 0] = 0;
                                js_set_full(base_name, enc, 0, 1);
                                double v;
                                ps->is_num = js_parse_num(out, &v);
                            }
                        }
                        ps->is_arr = 0;
                        return;
                    }
                    if (base_val)
                        handled = js_str_method(
                            base_val, base_kind,
                            method, args, argc < 4 ? argc : 4,
                            arg_is_arr, ps->base,
                            out, cap, &ps->is_num, &ps->is_arr);
                    if (handled)
                        return;
                }
            }
            int nb = argc > 1 && js_parse_num(args[1], &b);
            if ((seq(name, "Object.keys") ||
                 seq(name, "Object.values")) && argc > 0) {
                if (arg_is_arr[0] == 2) {
                    js_obj_keys(args[0],
                                seq(name, "Object.values"),
                                out, cap);
                } else if (arg_is_arr[0] == 1 &&
                           seq(name, "Object.keys")) {
                    int count = js_arr_count(args[0]);
                    out[0] = 0;
                    for (int i = 0; i < count; i++) {
                        char num[16];
                        js_fmt_num((double)i, num, sizeof(num));
                        if (i) {
                            char sep[2] = { JS_ARR_SEP, 0 };
                            append_bounded(out, cap, sep);
                        }
                        append_bounded(out, cap, num);
                    }
                } else if (arg_is_arr[0] == 1) {
                    copy_bounded(out, cap, args[0]);
                } else {
                    out[0] = 0;
                }
                ps->is_num = 0;
                ps->is_arr = 1;
            } else if (seq(name, "Object.assign") && argc > 0) {
                /* returns the merged object; the target variable
                 * itself is not mutated (args arrive by value) */
                if (arg_is_arr[0] == 2)
                    copy_bounded(out, cap, args[0]);
                else {
                    out[0] = JS_OBJ_MARK;
                    out[1] = 0;
                }
                for (int i = 1; i < argc && i < 4; i++)
                    if (arg_is_arr[i] == 2)
                        js_obj_merge(out, cap, args[i]);
                ps->is_num = 0;
                ps->is_arr = 2;
            } else if (seq(name, "JSON.stringify") && argc > 0) {
                js_json_stringify(args[0], arg_is_arr[0], out, cap);
                ps->is_num = 0;
                ps->is_arr = 0;
            } else if (seq(name, "JSON.parse") && argc > 0) {
                const char *jp = args[0];
                g_js_json_depth = 0;
                ps->is_arr = js_json_parse_at(&jp, out, cap);
                double v;
                ps->is_num = ps->is_arr == 0 &&
                             js_parse_num(out, &v);
            } else if (seq(name, "parseInt") ||
                       seq(name, "parseFloat") ||
                seq(name, "Number")) {
                /* leading numeric prefix, like the real parseInt */
                char tmp[512];
                copy_bounded(tmp, sizeof(tmp), argc > 0 ? args[0] : "");
                int ti = 0;
                while (js_is_space(tmp[ti]))
                    ti++;
                int start = ti;
                if (tmp[ti] == '+' || tmp[ti] == '-')
                    ti++;
                int seen_digit = 0, seen_dot = 0;
                while ((tmp[ti] >= '0' && tmp[ti] <= '9') ||
                       (tmp[ti] == '.' && !seen_dot &&
                        !seq(name, "parseInt"))) {
                    if (tmp[ti] == '.')
                        seen_dot = 1;
                    else
                        seen_digit = 1;
                    ti++;
                }
                tmp[ti] = 0;
                double v;
                if (seen_digit && js_parse_num(tmp + start, &v))
                    js_fmt_num(seq(name, "parseInt")
                                   ? (double)(long long)v : v,
                               out, cap);
                else
                    copy_bounded(out, cap, "NaN");
            } else if (seq(name, "String.fromCharCode") && na) {
                long cp = (long)a;
                char enc[8];
                int ei = 0;
                if (cp < 0x80) {
                    enc[ei++] = (char)cp;
                } else if (cp < 0x800) {
                    enc[ei++] = (char)(0xC0 | (cp >> 6));
                    enc[ei++] = (char)(0x80 | (cp & 0x3F));
                } else if (cp < 0x10000) {
                    enc[ei++] = (char)(0xE0 | (cp >> 12));
                    enc[ei++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                    enc[ei++] = (char)(0x80 | (cp & 0x3F));
                } else {
                    enc[ei++] = (char)(0xF0 | (cp >> 18));
                    enc[ei++] = (char)(0x80 | ((cp >> 12) & 0x3F));
                    enc[ei++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                    enc[ei++] = (char)(0x80 | (cp & 0x3F));
                }
                enc[ei] = 0;
                copy_bounded(out, cap, enc);
            } else if (seq(name, "String")) {
                if (argc > 0 && arg_is_arr[0])
                    js_arr_display(args[0], out, cap);
                else
                    copy_bounded(out, cap, argc > 0 ? args[0] : "");
                ps->is_num = 0;
                ps->is_arr = 0;
            } else if (seq(name, "Math.floor") && na) {
                long long i = (long long)a;
                js_fmt_num(a < 0 && (double)i != a ? (double)i - 1
                                                   : (double)i,
                           out, cap);
            } else if (seq(name, "Math.ceil") && na) {
                long long i = (long long)a;
                js_fmt_num(a > 0 && (double)i != a ? (double)i + 1
                                                   : (double)i,
                           out, cap);
            } else if (seq(name, "Math.round") && na) {
                long long i = (long long)(a + (a >= 0 ? 0.5 : -0.5));
                js_fmt_num((double)i, out, cap);
            } else if (seq(name, "Math.abs") && na) {
                js_fmt_num(a < 0 ? -a : a, out, cap);
            } else if (seq(name, "Math.max") && na) {
                js_fmt_num(nb && b > a ? b : a, out, cap);
            } else if (seq(name, "Math.min") && na) {
                js_fmt_num(nb && b < a ? b : a, out, cap);
            } else if (js_var_is_arr(name) == 3 &&
                       js_lookup(name)[0] == JS_FN_MARK) {
                if (!js_call(js_lookup(name) + 1, args, arg_is_num,
                             arg_is_arr, argc < 8 ? argc : 8,
                             out, cap, &ps->is_num, &ps->is_arr,
                             ps->base))
                    out[0] = 0;
            } else if (!js_call(name, args, arg_is_num, arg_is_arr,
                                argc < 8 ? argc : 8,
                                out, cap, &ps->is_num, &ps->is_arr,
                                ps->base)) {
                out[0] = 0;             /* unknown call: empty */
            }
            if (seq(name, "parseInt") || seq(name, "parseFloat") ||
                seq(name, "Number") || starts(name, "Math."))
                ps->is_num = 1;
            return;
        }
        if (seq(name, "true") || seq(name, "false") ||
            seq(name, "null") || seq(name, "undefined")) {
            copy_bounded(out, cap, name);
        } else if (seq(name, "document.title")) {
            copy_bounded(out, cap, g_page_title);
        } else if (seq(name, "location.href") ||
                   seq(name, "location") ||
                   seq(name, "window.location.href") ||
                   seq(name, "window.location")) {
            copy_bounded(out, cap, ps->base);
        } else if (seq(name, "Math.PI")) {
            copy_bounded(out, cap, "3.141593");
            ps->is_num = 1;
        } else {
            /* o.prop on an object variable (o.prop.length too) */
            int fd = -1;
            for (int i = 0; name[i]; i++)
                if (name[i] == '.') { fd = i; break; }
            int done = 0;
            if (fd > 0) {
                char head[96];
                copy_bounded(head, sizeof(head), name);
                head[fd] = 0;
                if (js_var_is_arr(head) == 2) {
                    const char *rest = name + fd + 1;
                    int rlen = slen(rest);
                    if (rlen > 7 &&
                        seq(rest + rlen - 7, ".length")) {
                        char prop[96], val[512];
                        copy_bounded(prop, sizeof(prop), rest);
                        prop[rlen - 7] = 0;
                        if (!js_obj_get(js_lookup(head), prop, val,
                                        sizeof(val)))
                            val[0] = 0;
                        js_fmt_num((double)slen(val), out, cap);
                        ps->is_num = 1;
                    } else {
                        /* nested o.a.b flattens: read o.a */
                        char prop[96];
                        copy_bounded(prop, sizeof(prop), rest);
                        for (int i = 0; prop[i]; i++)
                            if (prop[i] == '.') prop[i] = 0;
                        if (!js_obj_get(js_lookup(head), prop, out,
                                        cap))
                            out[0] = 0;
                        double v;
                        ps->is_num = js_parse_num(out, &v);
                    }
                    ps->is_arr = 0;
                    done = 1;
                }
            }
            if (!done) {
                /* x.length on a variable; other props read empty */
                int len = slen(name);
                if (len > 7 && seq(name + len - 7, ".length")) {
                    name[len - 7] = 0;
                    js_fmt_num(
                        (double)(js_var_is_arr(name) == 1
                                     ? js_arr_count(js_lookup(name))
                                     : slen(js_lookup(name))),
                        out, cap);
                    ps->is_num = 1;
                } else if (!seq(name, "document") &&
                           !starts(name, "document.") &&
                           !starts(name, "window.")) {
                    copy_bounded(out, cap, js_lookup(name));
                    ps->is_num = js_var_is_num(name);
                    ps->is_arr = js_var_is_arr(name);
                    if (!out[0] && !ps->is_arr) {
                        /* a declared function used as a value */
                        for (int i = 0; i < g_js_func_count; i++)
                            if (seq(g_js_funcs[i].name, name)) {
                                out[0] = JS_FN_MARK;
                                out[1] = 0;
                                append_bounded(out, cap, name);
                                ps->is_arr = 3;
                            }
                    }
                }
            }
        }
        return;
    }
    if (c)
        ps->p++;                        /* skip junk, stay in sync */
}
static void js_parse_unary(js_parser *ps, char *out, int cap)
{
    js_skip_ws(ps);
    if (starts(ps->p, "typeof") && !js_is_ident(ps->p[6])) {
        ps->p += 6;
        char v[512];
        js_parse_unary(ps, v, sizeof(v));
        copy_bounded(out, cap,
                     ps->is_arr == 3 ? "function"
                     : ps->is_arr ? "object"
                     : ps->is_num ? "number"
                     : seq(v, "true") || seq(v, "false") ? "boolean"
                     : seq(v, "undefined") || !v[0] ? "undefined"
                                                     : "string");
        ps->is_num = 0;
        ps->is_arr = 0;
        return;
    }
    if (js_eat(ps, "!")) {
        char v[512];
        js_parse_unary(ps, v, sizeof(v));
        copy_bounded(out, cap,
                     (ps->is_arr || js_truthy(v)) ? "false" : "true");
        ps->is_num = 0;
        ps->is_arr = 0;
        return;
    }
    if (js_eat(ps, "-")) {
        char v[512];
        js_parse_unary(ps, v, sizeof(v));
        if (ps->is_arr) {
            char disp[512];
            js_arr_display(v, disp, sizeof(disp));
            copy_bounded(v, sizeof(v), disp);
        }
        double n;
        if (js_parse_num(v, &n))
            js_fmt_num(-n, out, cap);
        else
            copy_bounded(out, cap, "NaN");
        ps->is_num = 1;
        ps->is_arr = 0;
        return;
    }
    if (js_eat(ps, "+")) {
        js_parse_unary(ps, out, cap);
        return;
    }
    js_parse_primary(ps, out, cap);
    /* Postfix on literals / parenthesised values / call results:
     * 'abc'.toUpperCase(), (a+b).toString(), s[0], f().length.
     * (Bare s.method() is handled inside js_parse_primary.) */
    for (;;) {
        const char *save = ps->p;
        js_skip_ws(ps);
        if (*ps->p == '.' && js_is_ident(ps->p[1]) &&
            !(ps->p[1] >= '0' && ps->p[1] <= '9')) {
            ps->p++;
            char method[32];
            int mi = 0;
            while (js_is_ident(*ps->p) && mi < 31)
                method[mi++] = *ps->p++;
            method[mi] = 0;
            js_skip_ws(ps);
            if (*ps->p != '(' && ps->is_arr == 2) {
                /* ({a:1}).a / f().a; o.length reads the property */
                char base[512];
                copy_bounded(base, sizeof(base), out);
                if (!js_obj_get(base, method, out, cap))
                    out[0] = 0;
                double v;
                ps->is_num = js_parse_num(out, &v);
                ps->is_arr = 0;
                continue;
            }
            if (seq(method, "length") && *ps->p != '(') {
                js_fmt_num((double)(ps->is_arr == 1
                                        ? js_arr_count(out)
                                        : slen(out)),
                           out, cap);
                ps->is_num = 1;
                ps->is_arr = 0;
                continue;
            }
            if (*ps->p != '(') {
                ps->p = save;   /* unknown property: leave for caller */
                return;
            }
            ps->p++;
            int base_is_arr = ps->is_arr;
            char args[4][256];
            int arg_is_arr[4] = {0, 0, 0, 0};
            int argc = 0;
            js_skip_ws(ps);
            if (*ps->p != ')') {
                for (;;) {
                    char arg[512];
                    js_parse_expr(ps, arg, sizeof(arg));
                    if (argc < 4) {
                        copy_bounded(args[argc], 256, arg);
                        arg_is_arr[argc] = ps->is_arr;
                    }
                    argc++;
                    if (!js_eat(ps, ","))
                        break;
                }
            }
            js_eat(ps, ")");
            char base[512];
            copy_bounded(base, sizeof(base), out);
            if (!js_str_method(base, base_is_arr, method, args,
                               argc < 4 ? argc : 4,
                               arg_is_arr, ps->base,
                               out, cap, &ps->is_num, &ps->is_arr)) {
                out[0] = 0;     /* unknown method: empty */
                ps->is_arr = 0;
            }
            continue;
        }
        if (*ps->p == '(' && ps->is_arr == 3 &&
            out[0] == JS_FN_MARK) {
            char fname[32];
            copy_bounded(fname, sizeof(fname), out + 1);
            ps->p++;
            char args[8][256];
            int arg_is_num[8] = {0};
            int arg_is_arr[8] = {0};
            int argc = 0;
            js_skip_ws(ps);
            if (*ps->p != ')') {
                for (;;) {
                    char arg[512];
                    js_parse_expr(ps, arg, sizeof(arg));
                    if (argc < 8) {
                        copy_bounded(args[argc], 256, arg);
                        arg_is_num[argc] = ps->is_num;
                        arg_is_arr[argc] = ps->is_arr;
                    }
                    argc++;
                    if (!js_eat(ps, ","))
                        break;
                }
            }
            js_eat(ps, ")");
            if (!js_call(fname, args, arg_is_num, arg_is_arr,
                         argc < 8 ? argc : 8, out, cap,
                         &ps->is_num, &ps->is_arr, ps->base)) {
                out[0] = 0;
                ps->is_arr = 0;
            }
            continue;
        }
        if (*ps->p == '[') {
            ps->p++;
            int base_is_arr = ps->is_arr;
            char idx[512];
            js_parse_expr(ps, idx, sizeof(idx));
            js_eat(ps, "]");
            double v;
            char base[512];
            copy_bounded(base, sizeof(base), out);
            int i = js_parse_num(idx, &v) ? (int)v : -1;
            if (base_is_arr == 2) {
                if (!js_obj_get(base, idx, out, cap))
                    out[0] = 0;
                ps->is_num = js_parse_num(out, &v);
            } else if (base_is_arr == 1) {
                if (seq(idx, "length")) {
                    js_fmt_num((double)js_arr_count(base), out, cap);
                    ps->is_num = 1;
                } else {
                    if (!js_arr_get(base, i, out, cap))
                        out[0] = 0;
                    /* element type is not tracked; a numeric-
                     * looking element acts as a number */
                    ps->is_num = js_parse_num(out, &v);
                }
            } else {
                int n = slen(base);
                if (i < 0 || i >= n) {
                    out[0] = 0;
                } else {
                    int len = js_utf8_len((unsigned char)base[i]);
                    if (i + len > n) len = n - i;
                    js_copy_range(base, i, i + len, out, cap);
                }
                ps->is_num = 0;
            }
            ps->is_arr = 0;
            continue;
        }
        ps->p = save;
        return;
    }
    /* postfix ++/-- on a bare variable name is handled at statement
     * level; inside expressions it is rare enough to ignore. */
}
static void js_parse_mul(js_parser *ps, char *out, int cap)
{
    js_parse_unary(ps, out, cap);
    int left_is_arr = ps->is_arr;
    for (;;) {
        js_skip_ws(ps);
        char op = *ps->p;
        if (op != '*' && op != '/' && op != '%') {
            ps->is_arr = left_is_arr;
            return;
        }
        ps->p++;
        if (left_is_arr) {
            char disp[512];
            js_arr_display(out, disp, sizeof(disp));
            copy_bounded(out, cap, disp);
            left_is_arr = 0;
        }
        char rhs[512];
        js_parse_unary(ps, rhs, sizeof(rhs));
        if (ps->is_arr) {
            char disp[512];
            js_arr_display(rhs, disp, sizeof(disp));
            copy_bounded(rhs, sizeof(rhs), disp);
        }
        double a, b;
        if (!js_parse_num(out, &a) || !js_parse_num(rhs, &b)) {
            copy_bounded(out, cap, "NaN");
            ps->is_num = 1;
            continue;
        }
        if (op == '*')
            js_fmt_num(a * b, out, cap);
        else if (b == 0)
            copy_bounded(out, cap, op == '/' ? "Infinity" : "NaN");
        else if (op == '/')
            js_fmt_num(a / b, out, cap);
        else {
            long long q = (long long)(a / b);
            js_fmt_num(a - (double)q * b, out, cap);
        }
        ps->is_num = 1;
        ps->is_arr = 0;
    }
}
static void js_parse_add(js_parser *ps, char *out, int cap)
{
    js_parse_mul(ps, out, cap);
    int left_is_num = ps->is_num;
    int left_is_arr = ps->is_arr;
    for (;;) {
        js_skip_ws(ps);
        char op = *ps->p;
        if (op != '+' && op != '-') {
            ps->is_arr = left_is_arr;
            return;
        }
        if (ps->p[1] == op) {           /* ++/--: not an operator */
            ps->is_arr = left_is_arr;
            return;
        }
        ps->p++;
        if (left_is_arr) {
            char disp[512];
            js_arr_display(out, disp, sizeof(disp));
            copy_bounded(out, cap, disp);
            left_is_arr = 0;
            left_is_num = 0;
        }
        char rhs[512];
        js_parse_mul(ps, rhs, sizeof(rhs));
        int right_is_num = ps->is_num;
        if (ps->is_arr) {
            char disp[512];
            js_arr_display(rhs, disp, sizeof(disp));
            copy_bounded(rhs, sizeof(rhs), disp);
            right_is_num = 0;
        }
        double a, b;
        int na = js_parse_num(out, &a);
        int nb = js_parse_num(rhs, &b);
        if (op == '+') {
            if (left_is_num && right_is_num && na && nb) {
                js_fmt_num(a + b, out, cap);
                ps->is_num = 1;
            } else {
                append_bounded(out, cap, rhs);
                ps->is_num = 0;
            }
        } else if (na && nb) {
            js_fmt_num(a - b, out, cap);
            ps->is_num = 1;
        } else {
            copy_bounded(out, cap, "NaN");
            ps->is_num = 1;
        }
        ps->is_arr = 0;
        left_is_num = ps->is_num;
    }
}
static void js_parse_cmp(js_parser *ps, char *out, int cap)
{
    js_parse_add(ps, out, cap);
    int left_is_arr = ps->is_arr;
    for (;;) {
        js_skip_ws(ps);
        if (starts(ps->p, "in") && !js_is_ident(ps->p[2]) &&
            !left_is_arr) {
            /* 'key' in obj / index in arr */
            char key[512];
            copy_bounded(key, sizeof(key), out);
            ps->p += 2;
            char rhs[512];
            js_parse_add(ps, rhs, sizeof(rhs));
            int found = 0;
            if (ps->is_arr == 2) {
                char tmp[512];
                found = js_obj_get(rhs, key, tmp, sizeof(tmp));
            } else if (ps->is_arr == 1) {
                double dv;
                int idx = js_parse_num(key, &dv) ? (int)dv : -1;
                found = idx >= 0 && idx < js_arr_count(rhs);
            }
            copy_bounded(out, cap, found ? "true" : "false");
            ps->is_num = 0;
            ps->is_arr = 0;
            left_is_arr = 0;
            continue;
        }
        const char *ops[] = {"===", "!==", "==", "!=", "<=", ">=",
                             "<", ">"};
        const char *op = NULL;
        for (int i = 0; i < 8; i++) {
            int n = slen(ops[i]);
            int match = 1;
            for (int j = 0; j < n; j++)
                if (ps->p[j] != ops[i][j])
                    match = 0;
            if (match) {
                op = ops[i];
                ps->p += n;
                break;
            }
        }
        if (!op) {
            ps->is_arr = left_is_arr;
            return;
        }
        if (left_is_arr) {
            char disp[512];
            js_arr_display(out, disp, sizeof(disp));
            copy_bounded(out, cap, disp);
            left_is_arr = 0;
        }
        char rhs[512];
        js_parse_add(ps, rhs, sizeof(rhs));
        if (ps->is_arr) {
            char disp[512];
            js_arr_display(rhs, disp, sizeof(disp));
            copy_bounded(rhs, sizeof(rhs), disp);
        }
        double a, b;
        int numeric = js_parse_num(out, &a) && js_parse_num(rhs, &b);
        int cmp = numeric ? (a < b ? -1 : a > b ? 1 : 0)
                          : js_strcmp(out, rhs);
        int eq = numeric ? a == b : seq(out, rhs);
        int res;
        if (seq(op, "==") || seq(op, "==="))
            res = eq;
        else if (seq(op, "!=") || seq(op, "!=="))
            res = !eq;
        else if (seq(op, "<"))
            res = cmp < 0;
        else if (seq(op, ">"))
            res = cmp > 0;
        else if (seq(op, "<="))
            res = cmp <= 0;
        else
            res = cmp >= 0;
        copy_bounded(out, cap, res ? "true" : "false");
        ps->is_num = 0;
        ps->is_arr = 0;
    }
}
static void js_parse_and(js_parser *ps, char *out, int cap)
{
    js_parse_cmp(ps, out, cap);
    int left_is_num = ps->is_num;
    int left_is_arr = ps->is_arr;
    while (js_eat(ps, "&&")) {
        char rhs[512];
        js_parse_cmp(ps, rhs, sizeof(rhs));
        if (left_is_arr || js_truthy(out)) {
            copy_bounded(out, cap, rhs);
            left_is_num = ps->is_num;
            left_is_arr = ps->is_arr;
        }
        ps->is_num = left_is_num;
        ps->is_arr = left_is_arr;
    }
    ps->is_arr = left_is_arr;
}
static void js_parse_or(js_parser *ps, char *out, int cap)
{
    js_parse_and(ps, out, cap);
    int left_is_num = ps->is_num;
    int left_is_arr = ps->is_arr;
    while (js_eat(ps, "||")) {
        char rhs[512];
        js_parse_and(ps, rhs, sizeof(rhs));
        if (!left_is_arr && !js_truthy(out)) {
            copy_bounded(out, cap, rhs);
            left_is_num = ps->is_num;
            left_is_arr = ps->is_arr;
        }
        ps->is_num = left_is_num;
        ps->is_arr = left_is_arr;
    }
    ps->is_arr = left_is_arr;
}
static void js_parse_expr(js_parser *ps, char *out, int cap)
{
    js_parse_or(ps, out, cap);
    js_skip_ws(ps);
    if (*ps->p == '?' && ps->p[1] != '.') {
        ps->p++;
        int cond_is_arr = ps->is_arr;
        char yes[512], no[512];
        js_parse_expr(ps, yes, sizeof(yes));
        int yes_is_num = ps->is_num;
        int yes_is_arr = ps->is_arr;
        js_eat(ps, ":");
        js_parse_expr(ps, no, sizeof(no));
        int take_yes = cond_is_arr || js_truthy(out);
        copy_bounded(out, cap, take_yes ? yes : no);
        if (take_yes) {
            ps->is_num = yes_is_num;
            ps->is_arr = yes_is_arr;
        }
    }
}
static void js_eval_full(const char *expr, char *out, int cap,
                         const char *base_url, int *is_num,
                         int *is_arr)
{
    js_parser ps = {expr, base_url, 0, 0};
    js_parse_expr(&ps, out, cap);
    if (is_num)
        *is_num = ps.is_num;
    if (is_arr)
        *is_arr = ps.is_arr;
}
/* Display form: an array result becomes "a,b,c" like JS toString,
 * which is what write/conditions/redirects want. */
static void js_eval(const char *expr, char *out, int cap,
                    const char *base_url)
{
    int is_arr = 0;
    js_eval_full(expr, out, cap, base_url, NULL, &is_arr);
    if (is_arr) {
        char disp[512];
        js_arr_display(out, disp, sizeof(disp));
        copy_bounded(out, cap, disp);
    }
}
/* --- statement execution ---------------------------------------------- */
/* Find the '}' matching the '{' at p (p points at '{'), quote-aware.
 * Returns pointer to the matching '}' or to end. */
static const char *js_match_brace(const char *p, const char *end)
{
    int depth = 0;
    char quote = 0;
    for (; p < end; p++) {
        char c = *p;
        if (quote) {
            if (c == quote && p[-1] != '\\')
                quote = 0;
            continue;
        }
        if (c == '\'' || c == '"' || c == '`')
            quote = c;
        else if (c == '{')
            depth++;
        else if (c == '}' && --depth == 0)
            return p;
    }
    return end;
}
static const char *js_skip_ws_range(const char *p, const char *end)
{
    for (;;) {
        while (p < end && js_is_space(*p))
            p++;
        if (p + 1 < end && p[0] == '/' && p[1] == '/') {
            while (p < end && *p != '\n')
                p++;
            continue;
        }
        if (p + 1 < end && p[0] == '/' && p[1] == '*') {
            p += 2;
            while (p + 1 < end && !(p[0] == '*' && p[1] == '/'))
                p++;
            if (p + 1 < end)
                p += 2;
            continue;
        }
        return p;
    }
}
static int js_word_at(const char *p, const char *end, const char *word)
{
    int n = slen(word);
    if (p + n > end)
        return 0;
    for (int i = 0; i < n; i++)
        if (p[i] != word[i])
            return 0;
    return p + n >= end || !js_is_ident(p[n]);
}
/* Execute one simple statement (no if/for/while/function header). */
static void js_exec_stmt(char *st, const char *base_url)
{
    while (js_is_space(*st))
        st++;
    int len = slen(st);
    while (len > 0 && (js_is_space(st[len - 1]) || st[len - 1] == ';'))
        st[--len] = 0;
    if (!st[0] || starts(st, "//"))
        return;
    if (--g_js_budget < 0)
        return;
    char val[512];
    if (starts(st, "return") &&
        !js_is_ident(st[6])) {
        const char *p = st + 6;
        while (js_is_space(*p))
            p++;
        if (*p)
            js_eval_full(p, g_js_return_val,
                         sizeof(g_js_return_val), base_url,
                         &g_js_return_is_num, &g_js_return_is_arr);
        else {
            g_js_return_val[0] = 0;
            g_js_return_is_num = 0;
            g_js_return_is_arr = 0;
        }
        g_js_returning = 1;
        return;
    }
    if (starts(st, "document.write(") ||
        starts(st, "document.writeln(")) {
        const char *open = st;
        while (*open != '(')
            open++;
        /* split top-level commas: write(a, b) concatenates */
        const char *p = open + 1;
        for (;;) {
            int depth = 0;
            char quote = 0;
            const char *q = p;
            for (; *q; q++) {
                char c = *q;
                if (quote) {
                    if (c == quote && q[-1] != '\\')
                        quote = 0;
                    continue;
                }
                if (c == '\'' || c == '"' || c == '`')
                    quote = c;
                else if (c == '(' || c == '[' || c == '{')
                    depth++;
                else if (c == ')' || c == ']' || c == '}') {
                    if (depth == 0)
                        break;
                    depth--;
                } else if (c == ',' && depth == 0)
                    break;
            }
            char expr[512];
            int n = (int)(q - p) < 511 ? (int)(q - p) : 511;
            for (int i = 0; i < n; i++)
                expr[i] = p[i];
            expr[n] = 0;
            js_eval(expr, val, sizeof(val), base_url);
            if (g_js_write_len + slen(val) < 8190) {
                copy_bounded(g_js_write + g_js_write_len,
                             8192 - g_js_write_len, val);
                g_js_write_len += slen(val);
                g_js_write[g_js_write_len] = 0;
            }
            if (*q != ',')
                break;
            p = q + 1;
        }
        if (starts(st, "document.writeln(") &&
            g_js_write_len < 8190) {
            g_js_write[g_js_write_len++] = '\n';
            g_js_write[g_js_write_len] = 0;
        }
        return;
    }
    if (starts(st, "var ") || starts(st, "let ") ||
        starts(st, "const ")) {
        /* var a = 1, b = 2, c; */
        const char *p = st;
        while (*p && *p != ' ')
            p++;
        for (;;) {
            while (js_is_space(*p) || *p == ',')
                p++;
            char name[32];
            int ni = 0;
            while (js_is_ident(*p) && ni < 31)
                name[ni++] = *p++;
            name[ni] = 0;
            if (!name[0])
                return;
            while (js_is_space(*p))
                p++;
            if (*p == '=' && p[1] != '=') {
                p++;
                int depth = 0;
                char quote = 0;
                const char *q = p;
                for (; *q; q++) {
                    char c = *q;
                    if (quote) {
                        if (c == quote && q[-1] != '\\')
                            quote = 0;
                        continue;
                    }
                    if (c == '\'' || c == '"' || c == '`')
                        quote = c;
                    else if (c == '(' || c == '[' || c == '{')
                        depth++;
                    else if (c == ')' || c == ']' || c == '}')
                        depth--;
                    else if (c == ',' && depth == 0)
                        break;
                }
                char expr[512];
                int n = (int)(q - p) < 511 ? (int)(q - p) : 511;
                for (int i = 0; i < n; i++)
                    expr[i] = p[i];
                expr[n] = 0;
                int is_num, is_arr;
                js_eval_full(expr, val, sizeof(val), base_url,
                             &is_num, &is_arr);
                js_set_full(name, val, is_num, is_arr);
                p = q;
            } else {
                js_set(name, "");
            }
            if (*p != ',')
                return;
        }
    }
    if (starts(st, "location.href") || starts(st, "window.location") ||
        starts(st, "location =") || starts(st, "location=")) {
        const char *eq = st;
        while (*eq && *eq != '=')
            eq++;
        if (*eq == '=' && eq[1] != '=') {
            js_eval(eq + 1, val, sizeof(val), base_url);
            if (val[0])
                resolve_href(base_url, val, g_js_redirect,
                             sizeof(g_js_redirect));
        }
        return;
    }
    if (starts(st, "document.getElementById") ||
        starts(st, "document.querySelector")) {
        const char *eq = st;
        int q = 0;
        while (*eq) {
            if (*eq == '\'' || *eq == '"')
                q = !q;
            else if (*eq == '=' && !q && eq[1] != '=')
                break;
            eq++;
        }
        if (*eq == '=' && ci_starts(st, "document.getElementById")) {
            js_eval(eq + 1, val, sizeof(val), base_url);
            if (val[0])
                page_add_wrapped(val, 0, "");
        }
        return;
    }
    if (starts(st, "console.") || starts(st, "alert("))
        return;
    /* name++/name-- and ++name/--name */
    {
        const char *p = st;
        int delta = 0;
        if ((p[0] == '+' && p[1] == '+') ||
            (p[0] == '-' && p[1] == '-')) {
            delta = p[0] == '+' ? 1 : -1;
            p += 2;
            while (js_is_space(*p))
                p++;
        }
        char name[32];
        int ni = 0;
        const char *q = p;
        while (js_is_ident(*q) && ni < 31)
            name[ni++] = *q++;
        name[ni] = 0;
        const char *r = q;
        while (js_is_space(*r))
            r++;
        if (!delta && name[0] &&
            ((r[0] == '+' && r[1] == '+') ||
             (r[0] == '-' && r[1] == '-')) && !r[2])
            delta = r[0] == '+' ? 1 : -1;
        if (delta && name[0]) {
            double v;
            if (!js_parse_num(js_lookup(name), &v))
                v = 0;
            js_fmt_num(v + delta, val, sizeof(val));
            js_set_typed(name, val, 1);
            return;
        }
    }
    /* a[i] = expr (array element assignment) */
    {
        char name[32];
        int ni = 0;
        const char *p = st;
        while (js_is_ident(*p) && ni < 31)
            name[ni++] = *p++;
        name[ni] = 0;
        while (js_is_space(*p))
            p++;
        if (name[0] && *p == '[') {
            const char *close = p;
            int depth = 0;
            char quote = 0;
            for (; *close; close++) {
                char c = *close;
                if (quote) {
                    if (c == quote && close[-1] != '\\')
                        quote = 0;
                    continue;
                }
                if (c == '\'' || c == '"' || c == '`')
                    quote = c;
                else if (c == '[')
                    depth++;
                else if (c == ']' && --depth == 0)
                    break;
            }
            const char *eq = close + 1;
            while (js_is_space(*eq))
                eq++;
            if (*close == ']' && *eq == '=' && eq[1] != '=' &&
                js_var_is_arr(name)) {
                char idx_expr[256];
                int n = (int)(close - p - 1);
                if (n > 255) n = 255;
                for (int i = 0; i < n; i++)
                    idx_expr[i] = p[1 + i];
                idx_expr[n] = 0;
                char idx_val[512];
                js_eval(idx_expr, idx_val, sizeof(idx_val), base_url);
                double dv;
                int idx = js_parse_num(idx_val, &dv) ? (int)dv : -1;
                int is_num, is_arr;
                js_eval_full(eq + 1, val, sizeof(val), base_url,
                             &is_num, &is_arr);
                if (is_arr) {
                    char disp[512];
                    js_arr_display(val, disp, sizeof(disp));
                    copy_bounded(val, sizeof(val), disp);
                }
                if (js_var_is_arr(name) == 2) {
                    char enc[512];
                    copy_bounded(enc, sizeof(enc), js_lookup(name));
                    js_obj_set(enc, sizeof(enc), idx_val, val);
                    js_set_full(name, enc, 0, 2);
                } else if (idx >= 0 && idx < 64) {
                    char enc[512], rebuilt[512];
                    copy_bounded(enc, sizeof(enc), js_lookup(name));
                    int count = js_arr_count(enc);
                    rebuilt[0] = 0;
                    int total = count > idx + 1 ? count : idx + 1;
                    for (int i = 0; i < total; i++) {
                        char el[256];
                        if (i == idx)
                            copy_bounded(el, sizeof(el), val);
                        else if (!js_arr_get(enc, i, el, sizeof(el)))
                            el[0] = 0;
                        if (i) {
                            char sep[2] = { JS_ARR_SEP, 0 };
                            append_bounded(rebuilt, sizeof(rebuilt),
                                           sep);
                        }
                        append_bounded(rebuilt, sizeof(rebuilt), el);
                    }
                    js_set_full(name, rebuilt, 0, 1);
                }
                return;
            }
        }
    }
    /* delete o.prop / delete o['prop'] */
    if (starts(st, "delete ") || starts(st, "delete\t")) {
        const char *p = st + 6;
        while (js_is_space(*p))
            p++;
        char name[32];
        int ni = 0;
        while (js_is_ident(*p) && ni < 31)
            name[ni++] = *p++;
        name[ni] = 0;
        char key[128];
        key[0] = 0;
        if (*p == '.') {
            p++;
            int ki = 0;
            while (js_is_ident(*p) && ki < 127)
                key[ki++] = *p++;
            key[ki] = 0;
        } else if (*p == '[') {
            const char *close = p;
            while (*close && *close != ']')
                close++;
            char expr[256];
            int n = (int)(close - p - 1);
            if (n > 255) n = 255;
            for (int i = 0; i < n; i++)
                expr[i] = p[1 + i];
            expr[n] = 0;
            js_eval(expr, key, sizeof(key), base_url);
        }
        if (name[0] && key[0] && js_var_is_arr(name) == 2) {
            char enc[512];
            copy_bounded(enc, sizeof(enc), js_lookup(name));
            js_obj_delete(enc, sizeof(enc), key);
            js_set_full(name, enc, 0, 2);
        }
        return;
    }
    /* o.prop = expr / o.prop += expr / o.prop++ (object vars) */
    {
        char name[32];
        int ni = 0;
        const char *p = st;
        while (js_is_ident(*p) && ni < 31)
            name[ni++] = *p++;
        name[ni] = 0;
        if (name[0] && *p == '.' && js_var_is_arr(name) == 2) {
            p++;
            char prop[64];
            int pi = 0;
            while (js_is_ident(*p) && pi < 63)
                prop[pi++] = *p++;
            prop[pi] = 0;
            while (js_is_space(*p))
                p++;
            char enc[512], cur[512];
            copy_bounded(enc, sizeof(enc), js_lookup(name));
            if (!js_obj_get(enc, prop, cur, sizeof(cur)))
                cur[0] = 0;
            if ((p[0] == '+' && p[1] == '+') ||
                (p[0] == '-' && p[1] == '-')) {
                double v;
                if (!js_parse_num(cur, &v))
                    v = 0;
                js_fmt_num(v + (p[0] == '+' ? 1 : -1),
                           val, sizeof(val));
                js_obj_set(enc, sizeof(enc), prop, val);
                js_set_full(name, enc, 0, 2);
                return;
            }
            char op = 0;
            const char *expr = NULL;
            if (*p == '=' && p[1] != '=') {
                op = '=';
                expr = p + 1;
            } else if (p[1] == '=' &&
                       (p[0] == '+' || p[0] == '-' || p[0] == '*' ||
                        p[0] == '/' || p[0] == '%')) {
                op = p[0];
                expr = p + 2;
            }
            if (op && prop[0]) {
                int val_is_num, val_is_arr;
                js_eval_full(expr, val, sizeof(val), base_url,
                             &val_is_num, &val_is_arr);
                if (val_is_arr) {
                    char disp[512];
                    js_arr_display(val, disp, sizeof(disp));
                    copy_bounded(val, sizeof(val), disp);
                    val_is_num = 0;
                }
                if (op != '=') {
                    double a, b;
                    int cur_is_num = js_parse_num(cur, &a);
                    int nb = js_parse_num(val, &b);
                    char result[512];
                    if (op == '+' &&
                        !(cur_is_num && val_is_num && nb)) {
                        copy_bounded(result, sizeof(result), cur);
                        append_bounded(result, sizeof(result), val);
                    } else if (cur_is_num && nb) {
                        double r = op == '+' ? a + b
                                   : op == '-' ? a - b
                                   : op == '*' ? a * b
                                   : op == '/' ? (b ? a / b : 0)
                                               : (b ? a - (double)(long long)(a / b) * b : 0);
                        js_fmt_num(r, result, sizeof(result));
                    } else {
                        copy_bounded(result, sizeof(result), "NaN");
                    }
                    copy_bounded(val, sizeof(val), result);
                }
                js_obj_set(enc, sizeof(enc), prop, val);
                js_set_full(name, enc, 0, 2);
                return;
            }
        }
    }
    /* name = expr / name += expr / -= *= /= %= */
    {
        char name[32];
        int ni = 0;
        const char *p = st;
        while (js_is_ident(*p) && ni < 31)
            name[ni++] = *p++;
        name[ni] = 0;
        while (js_is_space(*p))
            p++;
        char op = 0;
        const char *expr = NULL;
        if (name[0] && *p == '=' && p[1] != '=') {
            op = '=';
            expr = p + 1;
        } else if (name[0] && p[1] == '=' &&
                   (p[0] == '+' || p[0] == '-' || p[0] == '*' ||
                    p[0] == '/' || p[0] == '%')) {
            op = p[0];
            expr = p + 2;
        }
        if (op) {
            int val_is_num, val_is_arr;
            js_eval_full(expr, val, sizeof(val), base_url,
                         &val_is_num, &val_is_arr);
            if (op == '=') {
                js_set_full(name, val, val_is_num, val_is_arr);
            } else {
                char cur[512], result[512];
                copy_bounded(cur, sizeof(cur), js_lookup(name));
                int cur_is_num = js_var_is_num(name);
                if (js_var_is_arr(name)) {
                    char disp[512];
                    js_arr_display(cur, disp, sizeof(disp));
                    copy_bounded(cur, sizeof(cur), disp);
                    cur_is_num = 0;
                }
                if (val_is_arr) {
                    char disp[512];
                    js_arr_display(val, disp, sizeof(disp));
                    copy_bounded(val, sizeof(val), disp);
                    val_is_num = 0;
                }
                double a, b;
                int na = js_parse_num(cur, &a);
                int nb = js_parse_num(val, &b);
                int result_is_num = 1;
                if (op == '+' && !(cur_is_num && val_is_num &&
                                   na && nb)) {
                    copy_bounded(result, sizeof(result), cur);
                    append_bounded(result, sizeof(result), val);
                    result_is_num = 0;
                } else if (na && nb) {
                    double r = op == '+' ? a + b
                               : op == '-' ? a - b
                               : op == '*' ? a * b
                               : op == '/' ? (b ? a / b : 0)
                                           : (b ? a - (double)(long long)(a / b) * b : 0);
                    js_fmt_num(r, result, sizeof(result));
                } else {
                    copy_bounded(result, sizeof(result), "NaN");
                }
                js_set_typed(name, result, result_is_num);
            }
            return;
        }
    }
    /* bare expression statement: function call side effects */
    js_eval(st, val, sizeof(val), base_url);
}
/* Read a parenthesized group at p (p at '('); returns past ')' and
 * copies the inside into buf. */
static const char *js_read_parens(const char *p, const char *end,
                                  char *buf, int cap)
{
    int depth = 0;
    char quote = 0;
    const char *start = p + 1;
    for (; p < end; p++) {
        char c = *p;
        if (quote) {
            if (c == quote && p[-1] != '\\')
                quote = 0;
            continue;
        }
        if (c == '\'' || c == '"' || c == '`')
            quote = c;
        else if (c == '(')
            depth++;
        else if (c == ')' && --depth == 0) {
            int n = (int)(p - start) < cap - 1 ? (int)(p - start)
                                               : cap - 1;
            for (int i = 0; i < n; i++)
                buf[i] = start[i];
            buf[n] = 0;
            return p + 1;
        }
    }
    int n = (int)(end - start) < cap - 1 ? (int)(end - start)
                                         : cap - 1;
    for (int i = 0; i < n; i++)
        buf[i] = start[i];
    buf[n] = 0;
    return end;
}
/* Execute a block { ... } or a single statement at p; returns the
 * pointer just past it. */
static const char *js_exec_body(const char *p, const char *end,
                                const char *base_url)
{
    p = js_skip_ws_range(p, end);
    if (p < end && *p == '{') {
        const char *close = js_match_brace(p, end);
        js_exec_range(p + 1, close, base_url);
        return close < end ? close + 1 : end;
    }
    /* single statement: to ';' or newline at depth 0, but an if/for/
     * while header owns its body, so hand those to js_exec_range by
     * scanning for the end of the nested construct is complex; the
     * common case is one simple statement. */
    if (js_word_at(p, end, "if") || js_word_at(p, end, "for") ||
        js_word_at(p, end, "while")) {
        /* find a conservative end: matching brace block if present */
        const char *q = p;
        int depth = 0;
        char quote = 0;
        for (; q < end; q++) {
            char c = *q;
            if (quote) {
                if (c == quote && q[-1] != '\\')
                    quote = 0;
                continue;
            }
            if (c == '\'' || c == '"' || c == '`')
                quote = c;
            else if (c == '(')
                depth++;
            else if (c == ')')
                depth--;
            else if (c == '{' && depth == 0) {
                const char *close = js_match_brace(q, end);
                js_exec_range(p, close < end ? close + 1 : end,
                              base_url);
                return close < end ? close + 1 : end;
            } else if (c == ';' && depth == 0) {
                js_exec_range(p, q + 1, base_url);
                return q + 1;
            }
        }
        js_exec_range(p, end, base_url);
        return end;
    }
    const char *q = p;
    int depth = 0;
    char quote = 0;
    for (; q < end; q++) {
        char c = *q;
        if (quote) {
            if (c == quote && q[-1] != '\\')
                quote = 0;
            continue;
        }
        if (c == '\'' || c == '"' || c == '`')
            quote = c;
        else if (c == '(' || c == '[' || c == '{')
            depth++;
        else if (c == ')' || c == ']' || c == '}')
            depth--;
        else if ((c == ';' || c == '\n') && depth == 0)
            break;
    }
    char stmt[1024];
    int n = (int)(q - p) < 1023 ? (int)(q - p) : 1023;
    for (int i = 0; i < n; i++)
        stmt[i] = p[i];
    stmt[n] = 0;
    js_exec_stmt(stmt, base_url);
    return q < end ? q + 1 : end;
}
static void js_exec_range(const char *p, const char *end,
                          const char *base_url)
{
    while (p < end && !g_js_returning && g_js_budget > 0) {
        p = js_skip_ws_range(p, end);
        while (p < end && (*p == ';' || *p == '\n'))
            p = js_skip_ws_range(p + 1, end);
        if (p >= end)
            return;
        if (js_word_at(p, end, "function")) {
            p += 8;
            p = js_skip_ws_range(p, end);
            char name[32];
            int ni = 0;
            while (p < end && js_is_ident(*p) && ni < 31)
                name[ni++] = *p++;
            name[ni] = 0;
            p = js_skip_ws_range(p, end);
            char params[256];
            params[0] = 0;
            if (p < end && *p == '(')
                p = js_read_parens(p, end, params, sizeof(params));
            p = js_skip_ws_range(p, end);
            const char *body_start = p, *body_end = p;
            if (p < end && *p == '{') {
                body_start = p + 1;
                body_end = js_match_brace(p, end);
                p = body_end < end ? body_end + 1 : end;
            }
            if (name[0]) {
                js_func *fn = NULL;
                for (int i = 0; i < g_js_func_count; i++)
                    if (seq(g_js_funcs[i].name, name))
                        fn = &g_js_funcs[i];
                if (!fn && g_js_func_count < 32)
                    fn = &g_js_funcs[g_js_func_count++];
                if (fn) {
                    copy_bounded(fn->name, 32, name);
                    js_parse_params(fn, params);
                    int n = (int)(body_end - body_start);
                    if (n > 2047)
                        n = 2047;
                    for (int i = 0; i < n; i++)
                        fn->body[i] = body_start[i];
                    fn->body[n] = 0;
                }
            }
            continue;
        }
        if (js_word_at(p, end, "if")) {
            p = js_skip_ws_range(p + 2, end);
            char cond[512];
            cond[0] = 0;
            if (p < end && *p == '(')
                p = js_read_parens(p, end, cond, sizeof(cond));
            char val[512];
            int cond_is_arr = 0;
            js_eval_full(cond, val, sizeof(val), base_url, NULL,
                         &cond_is_arr);
            if (cond_is_arr || js_truthy(val)) {
                p = js_exec_body(p, end, base_url);
                /* skip an else branch when present */
                const char *q = js_skip_ws_range(p, end);
                if (js_word_at(q, end, "else")) {
                    q = js_skip_ws_range(q + 4, end);
                    if (js_word_at(q, end, "if")) {
                        /* else-if chain: skip to its body end by
                         * reusing body skip on a dummy pass is not
                         * safe; scan the construct instead */
                        const char *r = q;
                        int depth = 0;
                        char quote = 0;
                        int done = 0;
                        for (; r < end && !done; r++) {
                            char c = *r;
                            if (quote) {
                                if (c == quote && r[-1] != '\\')
                                    quote = 0;
                                continue;
                            }
                            if (c == '\'' || c == '"' || c == '`')
                                quote = c;
                            else if (c == '(')
                                depth++;
                            else if (c == ')')
                                depth--;
                            else if (c == '{' && depth == 0) {
                                r = js_match_brace(r, end);
                                done = 1;
                            } else if (c == ';' && depth == 0)
                                done = 1;
                        }
                        p = r < end ? r + 1 : end;
                        /* a trailing else after the chain */
                        q = js_skip_ws_range(p, end);
                        if (js_word_at(q, end, "else")) {
                            q = js_skip_ws_range(q + 4, end);
                            if (q < end && *q == '{') {
                                const char *close =
                                    js_match_brace(q, end);
                                p = close < end ? close + 1 : end;
                            } else {
                                const char *r2 = q;
                                while (r2 < end && *r2 != ';' &&
                                       *r2 != '\n')
                                    r2++;
                                p = r2 < end ? r2 + 1 : end;
                            }
                        }
                    } else if (q < end && *q == '{') {
                        const char *close = js_match_brace(q, end);
                        p = close < end ? close + 1 : end;
                    } else {
                        while (q < end && *q != ';' && *q != '\n')
                            q++;
                        p = q < end ? q + 1 : end;
                    }
                }
            } else {
                /* skip then-branch, run else when present */
                const char *q = js_skip_ws_range(p, end);
                if (q < end && *q == '{') {
                    const char *close = js_match_brace(q, end);
                    p = close < end ? close + 1 : end;
                } else if (js_word_at(q, end, "if") ||
                           js_word_at(q, end, "for") ||
                           js_word_at(q, end, "while")) {
                    /* nested construct as then-branch: skip it via
                     * a zero-budget guard is unsafe; scan braces */
                    const char *r = q;
                    int depth = 0;
                    char quote = 0;
                    int done = 0;
                    for (; r < end && !done; r++) {
                        char c = *r;
                        if (quote) {
                            if (c == quote && r[-1] != '\\')
                                quote = 0;
                            continue;
                        }
                        if (c == '\'' || c == '"' || c == '`')
                            quote = c;
                        else if (c == '(')
                            depth++;
                        else if (c == ')')
                            depth--;
                        else if (c == '{' && depth == 0) {
                            r = js_match_brace(r, end);
                            done = 1;
                        } else if (c == ';' && depth == 0)
                            done = 1;
                    }
                    p = r < end ? r + 1 : end;
                } else {
                    while (q < end && *q != ';' && *q != '\n')
                        q++;
                    p = q < end ? q + 1 : end;
                }
                q = js_skip_ws_range(p, end);
                if (js_word_at(q, end, "else")) {
                    q = js_skip_ws_range(q + 4, end);
                    if (js_word_at(q, end, "if")) {
                        /* else-if: execute the inner if as a range
                         * ending where its construct ends; simplest
                         * correct-enough: run to end of this range
                         * is wrong, so bound it by brace scan */
                        const char *r = q;
                        int depth = 0;
                        char quote = 0;
                        const char *construct_end = end;
                        for (; r < end; r++) {
                            char c = *r;
                            if (quote) {
                                if (c == quote && r[-1] != '\\')
                                    quote = 0;
                                continue;
                            }
                            if (c == '\'' || c == '"' || c == '`')
                                quote = c;
                            else if (c == '(')
                                depth++;
                            else if (c == ')')
                                depth--;
                            else if (c == '{' && depth == 0) {
                                const char *close =
                                    js_match_brace(r, end);
                                construct_end =
                                    close < end ? close + 1 : end;
                                break;
                            } else if (c == ';' && depth == 0) {
                                construct_end = r + 1;
                                break;
                            }
                        }
                        /* include a trailing else of the chain */
                        const char *t =
                            js_skip_ws_range(construct_end, end);
                        if (js_word_at(t, end, "else")) {
                            t = js_skip_ws_range(t + 4, end);
                            if (t < end && *t == '{') {
                                const char *close =
                                    js_match_brace(t, end);
                                construct_end =
                                    close < end ? close + 1 : end;
                            } else if (js_word_at(t, end, "if")) {
                                construct_end = end;
                            } else {
                                while (t < end && *t != ';' &&
                                       *t != '\n')
                                    t++;
                                construct_end = t < end ? t + 1 : end;
                            }
                        }
                        js_exec_range(q, construct_end, base_url);
                        p = construct_end;
                    } else {
                        p = js_exec_body(q, end, base_url);
                    }
                }
            }
            continue;
        }
        if (js_word_at(p, end, "for") || js_word_at(p, end, "while")) {
            int is_for = js_word_at(p, end, "for");
            p = js_skip_ws_range(p + (is_for ? 3 : 5), end);
            char header[512];
            header[0] = 0;
            if (p < end && *p == '(')
                p = js_read_parens(p, end, header, sizeof(header));
            /* split header on top-level ';' (for) */
            char init[256], cond[256], step[256];
            init[0] = cond[0] = step[0] = 0;
            char of_stmt[128];
            of_stmt[0] = 0;
            int of_active = 0;
            if (is_for) {
                /* for (var x of expr) / for (x of expr): rewrite to
                 * an index loop over a hidden array variable */
                const char *of_at = NULL;
                int in_mode = 0;
                {
                    int depth = 0;
                    char quote = 0;
                    for (int i = 0; header[i]; i++) {
                        char c = header[i];
                        if (quote) {
                            if (c == quote && header[i - 1] != '\\')
                                quote = 0;
                            continue;
                        }
                        if (c == '\'' || c == '"' || c == '`')
                            quote = c;
                        else if (c == '(' || c == '[' || c == '{')
                            depth++;
                        else if (c == ')' || c == ']' || c == '}')
                            depth--;
                        else if (depth == 0 && i > 0 &&
                                 js_is_space(header[i - 1]) &&
                                 js_is_space(header[i + 2]) &&
                                 ((c == 'o' && header[i + 1] == 'f') ||
                                  (c == 'i' &&
                                   header[i + 1] == 'n'))) {
                            of_at = header + i;
                            in_mode = c == 'i';
                            break;
                        }
                    }
                }
                if (of_at) {
                    char var_name[32];
                    int vi = 0;
                    const char *q = header;
                    while (js_is_space(*q))
                        q++;
                    if (starts(q, "var ") || starts(q, "let ") ||
                        starts(q, "const ")) {
                        while (*q && !js_is_space(*q))
                            q++;
                        while (js_is_space(*q))
                            q++;
                    }
                    while (js_is_ident(*q) && vi < 31)
                        var_name[vi++] = *q++;
                    var_name[vi] = 0;
                    char iter_expr[256];
                    copy_bounded(iter_expr, sizeof(iter_expr),
                                 of_at + 3);
                    char enc[512];
                    int iter_is_num, iter_is_arr;
                    js_eval_full(iter_expr, enc, sizeof(enc),
                                 base_url, &iter_is_num, &iter_is_arr);
                    if (in_mode) {
                        /* for-in: object keys / array indices */
                        char built[512];
                        built[0] = 0;
                        if (iter_is_arr == 2) {
                            js_obj_keys(enc, 0, built,
                                        sizeof(built));
                        } else if (iter_is_arr == 1) {
                            int count = js_arr_count(enc);
                            for (int i = 0; i < count; i++) {
                                char num[16];
                                js_fmt_num((double)i, num,
                                           sizeof(num));
                                if (i) {
                                    char sep[2] = { JS_ARR_SEP, 0 };
                                    append_bounded(built,
                                                   sizeof(built),
                                                   sep);
                                }
                                append_bounded(built, sizeof(built),
                                               num);
                            }
                        }
                        copy_bounded(enc, sizeof(enc), built);
                    } else if (iter_is_arr != 1) {
                        /* string: iterate characters; objects and
                         * other values iterate nothing */
                        char built[512];
                        built[0] = 0;
                        if (!iter_is_num && iter_is_arr == 0) {
                            int made = 0;
                            for (int i = 0; enc[i];) {
                                int len = js_utf8_len(
                                    (unsigned char)enc[i]);
                                char el[8];
                                int n = slen(enc);
                                if (i + len > n) len = n - i;
                                for (int j = 0; j < len; j++)
                                    el[j] = enc[i + j];
                                el[len] = 0;
                                if (made) {
                                    char sep[2] = { JS_ARR_SEP, 0 };
                                    append_bounded(built,
                                                   sizeof(built), sep);
                                }
                                append_bounded(built, sizeof(built),
                                               el);
                                made++;
                                i += len;
                            }
                        }
                        copy_bounded(enc, sizeof(enc), built);
                    }
                    char arr_name[32], idx_name[32];
                    {
                        char num[8];
                        js_fmt_num((double)g_js_of_depth, num,
                                   sizeof(num));
                        copy_bounded(arr_name, sizeof(arr_name),
                                     "__of_arr");
                        append_bounded(arr_name, sizeof(arr_name), num);
                        copy_bounded(idx_name, sizeof(idx_name),
                                     "__of_i");
                        append_bounded(idx_name, sizeof(idx_name), num);
                    }
                    js_set_full(arr_name, enc, 0, 1);
                    copy_bounded(init, sizeof(init), "var ");
                    append_bounded(init, sizeof(init), idx_name);
                    append_bounded(init, sizeof(init), "=0");
                    copy_bounded(cond, sizeof(cond), idx_name);
                    append_bounded(cond, sizeof(cond), "<");
                    append_bounded(cond, sizeof(cond), arr_name);
                    append_bounded(cond, sizeof(cond), ".length");
                    copy_bounded(step, sizeof(step), idx_name);
                    append_bounded(step, sizeof(step), "++");
                    copy_bounded(of_stmt, sizeof(of_stmt), var_name);
                    append_bounded(of_stmt, sizeof(of_stmt), "=");
                    append_bounded(of_stmt, sizeof(of_stmt), arr_name);
                    append_bounded(of_stmt, sizeof(of_stmt), "[");
                    append_bounded(of_stmt, sizeof(of_stmt), idx_name);
                    append_bounded(of_stmt, sizeof(of_stmt), "]");
                    of_active = var_name[0] != 0;
                    g_js_of_depth++;
                }
            }
            if (is_for && !of_active) {
                char *parts[3] = {init, cond, step};
                int part = 0, oi = 0, depth = 0;
                char quote = 0;
                for (int i = 0; header[i]; i++) {
                    char c = header[i];
                    if (quote) {
                        if (c == quote && header[i - 1] != '\\')
                            quote = 0;
                    } else if (c == '\'' || c == '"' || c == '`') {
                        quote = c;
                    } else if (c == '(') {
                        depth++;
                    } else if (c == ')') {
                        depth--;
                    } else if (c == ';' && depth == 0 && part < 2) {
                        parts[part][oi] = 0;
                        part++;
                        oi = 0;
                        continue;
                    }
                    if (oi < 255)
                        parts[part][oi++] = c;
                }
                parts[part][oi] = 0;
            }
            if (is_for) {
                if (init[0]) {
                    char tmp[256];
                    copy_bounded(tmp, sizeof(tmp), init);
                    js_exec_stmt(tmp, base_url);
                }
            } else {
                copy_bounded(cond, sizeof(cond), header);
            }
            const char *body = js_skip_ws_range(p, end);
            const char *after;
            if (body < end && *body == '{') {
                const char *close = js_match_brace(body, end);
                after = close < end ? close + 1 : end;
                for (int iter = 0; iter < 10000 && !g_js_returning &&
                                   g_js_budget > 0; iter++) {
                    if (cond[0]) {
                        char val[512];
                        int cond_is_arr = 0;
                        js_eval_full(cond, val, sizeof(val),
                                     base_url, NULL, &cond_is_arr);
                        if (!cond_is_arr && !js_truthy(val))
                            break;
                    }
                    if (of_stmt[0]) {
                        char tmp[128];
                        copy_bounded(tmp, sizeof(tmp), of_stmt);
                        js_exec_stmt(tmp, base_url);
                    }
                    js_exec_range(body + 1, close, base_url);
                    if (step[0] && !g_js_returning) {
                        char tmp[256];
                        copy_bounded(tmp, sizeof(tmp), step);
                        js_exec_stmt(tmp, base_url);
                    }
                }
            } else {
                /* single-statement body: capture its range once */
                const char *q = body;
                int depth = 0;
                char quote = 0;
                for (; q < end; q++) {
                    char c = *q;
                    if (quote) {
                        if (c == quote && q[-1] != '\\')
                            quote = 0;
                        continue;
                    }
                    if (c == '\'' || c == '"' || c == '`')
                        quote = c;
                    else if (c == '(')
                        depth++;
                    else if (c == ')')
                        depth--;
                    else if ((c == ';' || c == '\n') && depth == 0)
                        break;
                }
                after = q < end ? q + 1 : end;
                for (int iter = 0; iter < 10000 && !g_js_returning &&
                                   g_js_budget > 0; iter++) {
                    if (cond[0]) {
                        char val[512];
                        int cond_is_arr = 0;
                        js_eval_full(cond, val, sizeof(val),
                                     base_url, NULL, &cond_is_arr);
                        if (!cond_is_arr && !js_truthy(val))
                            break;
                    }
                    if (of_stmt[0]) {
                        char tmp[128];
                        copy_bounded(tmp, sizeof(tmp), of_stmt);
                        js_exec_stmt(tmp, base_url);
                    }
                    js_exec_range(body, q, base_url);
                    if (step[0] && !g_js_returning) {
                        char tmp[256];
                        copy_bounded(tmp, sizeof(tmp), step);
                        js_exec_stmt(tmp, base_url);
                    }
                }
            }
            if (of_active)
                g_js_of_depth--;
            p = after;
            continue;
        }
        if (js_word_at(p, end, "do") || js_word_at(p, end, "switch") ||
            js_word_at(p, end, "try") || js_word_at(p, end, "class")) {
            /* unsupported construct: skip its block if it has one */
            const char *q = p;
            int depth = 0;
            char quote = 0;
            int done = 0;
            for (; q < end && !done; q++) {
                char c = *q;
                if (quote) {
                    if (c == quote && q[-1] != '\\')
                        quote = 0;
                    continue;
                }
                if (c == '\'' || c == '"' || c == '`')
                    quote = c;
                else if (c == '(')
                    depth++;
                else if (c == ')')
                    depth--;
                else if (c == '{' && depth == 0) {
                    q = js_match_brace(q, end);
                    done = 1;
                } else if (c == ';' && depth == 0)
                    done = 1;
            }
            p = q < end ? q + 1 : end;
            continue;
        }
        /* simple statement */
        {
            const char *q = p;
            int depth = 0;
            char quote = 0;
            for (; q < end; q++) {
                char c = *q;
                if (quote) {
                    if (c == quote && q[-1] != '\\')
                        quote = 0;
                    continue;
                }
                if (c == '\'' || c == '"' || c == '`')
                    quote = c;
                else if (c == '(' || c == '[' || c == '{')
                    depth++;
                else if (c == ')' || c == ']' || c == '}') {
                    if (depth == 0)
                        break;
                    depth--;
                } else if ((c == ';' || c == '\n') && depth == 0)
                    break;
            }
            char stmt[1024];
            int n = (int)(q - p) < 1023 ? (int)(q - p) : 1023;
            for (int i = 0; i < n; i++)
                stmt[i] = p[i];
            stmt[n] = 0;
            js_exec_stmt(stmt, base_url);
            p = q < end ? q + 1 : end;
        }
    }
}
static void js_run(const char *script, const char *base_url)
{
    if (g_js_budget <= 0)
        g_js_budget = 20000;
    g_js_returning = 0;
    js_exec_range(script, script + slen(script), base_url);
    g_js_returning = 0;
}

/* --- HTML parser: block/inline layout with CSS/JS subset -------------- */
typedef struct {
    char tag[24];
    css_style st;
    int kind;
    int ol_counter;
} elem_frame;
static int g_css_fetch_count;
static int g_iframe_count;
static int utf8_encode(int cp, char *out)
{
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xc0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3f));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xe0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3f));
        out[2] = (char)(0x80 | (cp & 0x3f));
        return 3;
    }
    out[0] = (char)(0xf0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3f));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3f));
    out[3] = (char)(0x80 | (cp & 0x3f));
    return 4;
}
/* Unwrap search-engine redirect links (Google /url?q=, DuckDuckGo
 * uddg=, Bing /ck/a?u=a1<base64>) to the real destination. */
static void unwrap_redirect(const char *href, char *out, int cap)
{
    copy_bounded(out, cap, href);
    const char *q = NULL;
    if (starts(href, "/url?q=") || starts(href, "/url?url="))
        q = href + 7;
    else {
        for (const char *p = href; *p; p++)
            if (starts(p, "uddg=")) {
                q = p + 5;
                break;
            }
    }
    if (q) {
        int oi = 0;
        while (*q && *q != '&' && oi < cap - 1) {
            if (*q == '%' && hex_val(q[1]) >= 0 && hex_val(q[2]) >= 0) {
                out[oi++] = (char)(hex_val(q[1]) * 16 + hex_val(q[2]));
                q += 3;
            } else {
                out[oi++] = *q++;
            }
        }
        out[oi] = 0;
        return;
    }
    for (const char *p = href; *p; p++) {
        if (starts(p, "u=a1") && (p == href || p[-1] == '?' ||
                                  p[-1] == '&')) {
            const char *b = p + 4;
            int oi = 0, acc = 0, nbits = 0;
            while (*b && *b != '&' && oi < cap - 1) {
                int v;
                char c = *b++;
                if (c >= 'A' && c <= 'Z') v = c - 'A';
                else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
                else if (c >= '0' && c <= '9') v = c - '0' + 52;
                else if (c == '-' || c == '+') v = 62;
                else if (c == '_' || c == '/') v = 63;
                else break;
                acc = (acc << 6) | v;
                nbits += 6;
                if (nbits >= 8) {
                    nbits -= 8;
                    out[oi++] = (char)((acc >> nbits) & 0xff);
                }
            }
            out[oi] = 0;
            if (!starts(out, "http"))
                copy_bounded(out, cap, href);
            return;
        }
    }
}
/* Decode the entities that appear in attribute values (&amp; in
 * URLs above all) in place. */
static void decode_attr_entities(char *s)
{
    int r = 0, w = 0;
    while (s[r]) {
        if (s[r] == '&') {
            static const struct { const char *name; char ch; } ents[] = {
                {"amp;", '&'}, {"lt;", '<'}, {"gt;", '>'},
                {"quot;", '"'}, {"apos;", '\''}, {"nbsp;", ' '},
                {NULL, 0}
            };
            int done = 0;
            for (int e = 0; ents[e].name; e++) {
                int len = slen(ents[e].name);
                int match = 1;
                for (int k = 0; k < len; k++)
                    if (s[r + 1 + k] != ents[e].name[k])
                        match = 0;
                if (match) {
                    s[w++] = ents[e].ch;
                    r += 1 + len;
                    done = 1;
                    break;
                }
            }
            if (done)
                continue;
            if (s[r + 1] == '#') {
                int k = r + 2, cp = 0, any = 0;
                if (s[k] == 'x' || s[k] == 'X') {
                    k++;
                    while (hex_val(s[k]) >= 0) {
                        cp = cp * 16 + hex_val(s[k++]);
                        any = 1;
                    }
                } else {
                    while (s[k] >= '0' && s[k] <= '9') {
                        cp = cp * 10 + (s[k++] - '0');
                        any = 1;
                    }
                }
                if (any && s[k] == ';' && cp > 0 && cp < 128) {
                    s[w++] = (char)cp;
                    r = k + 1;
                    continue;
                }
            }
        }
        s[w++] = s[r++];
    }
    s[w] = 0;
}
static int contains_ci(const char *hay, const char *needle)
{
    for (int i = 0; hay[i]; i++)
        if (ci_starts(hay + i, needle))
            return 1;
    return 0;
}
static int g_main_only;
static int g_form_seen;
static int tag_is_block(const char *tag)
{
    static const char *blocks[] = {
        "p", "div", "li", "h1", "h2", "h3", "h4", "h5", "h6", "ul",
        "ol", "tr", "table", "section", "article", "main", "header",
        "footer", "nav", "aside", "blockquote", "pre", "form", "button",
        "summary", "details", "figure", "figcaption", "title", "head",
        "body", "html", "dl", "dt", "dd", "fieldset", "address", NULL
    };
    for (int i = 0; blocks[i]; i++)
        if (seq(tag, blocks[i]))
            return 1;
    return 0;
}
static void parse_html_page(const char *html, const char *base_url_in,
                            int depth, int append)
{
    if (!append) {
        g_page_count = 0;
        g_page_title[0] = 0;
        g_page_bg_color = 0;
        g_css_count = 0;
        g_css_var_count = 0;
        g_css_fetch_count = 0;
        g_iframe_count = 0;
        g_js_var_count = 0;
        g_js_func_count = 0;
        g_js_budget = 20000;
        g_js_redirect[0] = 0;
        g_meta_refresh[0] = 0;
        g_form_action[0] = 0;
        g_form_name[0] = 0;
        g_form_extra[0] = 0;
        g_form_query[0] = 0;
        g_form_placeholder[0] = 0;
        g_form_method_post = 0;
        g_form_field_count = 0;
        g_form_focus = -1;
        g_form_button_count = 0;
        g_form_submit_idx = -1;
        g_form_seen = 0;
        /* Reader mode: when a page has a substantial <main> or
         * <article>, sidebars/nav/footer outside it are noise.
         * Suppress them so the article starts at the top. */
        g_main_only = 0;
        if (depth == 0) {
            const char *tags[2] = {"<main", "<article"};
            for (int t = 0; t < 2 && !g_main_only; t++) {
                for (int i = 0; html[i]; i++) {
                    if ((i & 0x3fff) == 0) ui_pump();
                    if (!ci_starts(html + i, tags[t]))
                        continue;
                    char after = html[i + slen(tags[t])];
                    if (after != ' ' && after != '>' && after != '\t' &&
                        after != '\n')
                        continue;
                    const char *close_tag =
                        t == 0 ? "</main" : "</article";
                    int span = 0;
                    for (int k = i; html[k]; k++, span++)
                        if (ci_starts(html + k, close_tag))
                            break;
                    if (span > 6000)
                        g_main_only = 1;
                    break;
                }
            }
        }
    }
    char base_buf[256];
    copy_bounded(base_buf, sizeof(base_buf), base_url_in);
    const char *base_url = base_buf;
    int di = depth < 4 ? depth : 3;
    static char texts[4][4096];
    char *text = texts[di];
    int tlen = 0;
    text[0] = 0;
    char link_href[384];
    link_href[0] = 0;
    int in_link = 0;
    static elem_frame stacks[4][64];
    elem_frame *stack = stacks[di];
    int sp = 1;
    stack[0].tag[0] = 0;
    stack[0].st.color = 0; stack[0].st.bg = 0; stack[0].st.size = 0;
    stack[0].st.align = 0; stack[0].st.hidden = 0; stack[0].st.bold = 0;
    stack[0].st.indent = 0;
    stack[0].st.space_top = 0; stack[0].st.space_bottom = -1;
    stack[0].st.line_height = 0;
    stack[0].kind = 0;
    stack[0].ol_counter = 0;
    /* pending paragraph: inline segments waiting for a block boundary */
    static page_seg pend_all[4][48];
    page_seg *pend = pend_all[di];
    int pend_count = 0, pend_kind = 0, pend_align = 0, pend_size = 0;
    int in_main = 0;
    int pend_indent = 0, pend_line_height = 0;
    /* <select>/<textarea> capture: their content is hidden from the
     * page text, but options / initial value must be collected.
     * sel_field/ta_field: field index, -2 = past editable cap
     * (submit initial choice via extra), -1 = not inside one. */
    int sel_field = -1, ta_field = -1;
    int sel_multiple = 0;       /* current <select multiple> */
    char group_label[96];       /* current <optgroup label> */
    int group_disabled = 0;
    char sel_ovf_pairs[512];    /* overflow multiple: encoded pairs */
    group_label[0] = 0;
    sel_ovf_pairs[0] = 0;
    int btn_pending = -1; /* submitter idx, -2 = not a submitter,
                           * -3 = submitter past cap, -1 = no button */
    char sel_ovf_name[64], sel_ovf_value[256];
    char ta_ovf_name[64];
    int sel_ovf_has = 0;
    int opt_open = 0, opt_has_value = 0, opt_selected = 0;
    int opt_disabled = 0;
    char opt_value[256];
    char opt_label_attr[96];
    opt_label_attr[0] = 0;
    sel_ovf_name[0] = sel_ovf_value[0] = ta_ovf_name[0] = 0;
    opt_value[0] = 0;
    #define FINALIZE_OPTION() do { \
        if (opt_open) { \
            char _label[160]; \
            text[tlen] = 0; \
            form_trim_copy(_label, sizeof(_label), text); \
            if (opt_label_attr[0]) \
                copy_bounded(_label, sizeof(_label), \
                             opt_label_attr); \
            if (!opt_disabled && !group_disabled) { \
                const char *_v = opt_has_value ? opt_value : NULL; \
                if (sel_field >= 0) \
                    form_select_add(sel_field, _v, _label, \
                                    opt_selected, group_label); \
                else if (sel_field == -2 && sel_multiple && \
                         opt_selected && sel_ovf_name[0]) { \
                    char _enc[320]; \
                    if (sel_ovf_pairs[0]) \
                        append_bounded(sel_ovf_pairs, \
                                       sizeof(sel_ovf_pairs), "&"); \
                    url_encode(sel_ovf_name, _enc, sizeof(_enc)); \
                    append_bounded(sel_ovf_pairs, \
                                   sizeof(sel_ovf_pairs), _enc); \
                    append_bounded(sel_ovf_pairs, \
                                   sizeof(sel_ovf_pairs), "="); \
                    url_encode(_v ? _v : _label, _enc, \
                               sizeof(_enc)); \
                    append_bounded(sel_ovf_pairs, \
                                   sizeof(sel_ovf_pairs), _enc); \
                } else if (sel_field == -2 && !sel_multiple && \
                         (!sel_ovf_has || opt_selected)) { \
                    copy_bounded(sel_ovf_value, \
                                 sizeof(sel_ovf_value), \
                                 _v ? _v : _label); \
                    sel_ovf_has = 1; \
                } \
            } \
            opt_open = 0; \
        } \
    } while (0)
    #define CLOSE_SELECT() do { \
        FINALIZE_OPTION(); \
        if (sel_field == -2 && sel_ovf_pairs[0]) { \
            if (g_form_extra[0]) \
                append_bounded(g_form_extra, sizeof(g_form_extra), \
                               "&"); \
            append_bounded(g_form_extra, sizeof(g_form_extra), \
                           sel_ovf_pairs); \
        } else if (sel_field == -2 && sel_ovf_name[0] && \
                   sel_ovf_has) { \
            char _enc[320]; \
            if (g_form_extra[0]) \
                append_bounded(g_form_extra, sizeof(g_form_extra), \
                               "&"); \
            url_encode(sel_ovf_name, _enc, sizeof(_enc)); \
            append_bounded(g_form_extra, sizeof(g_form_extra), _enc); \
            append_bounded(g_form_extra, sizeof(g_form_extra), "="); \
            url_encode(sel_ovf_value, _enc, sizeof(_enc)); \
            append_bounded(g_form_extra, sizeof(g_form_extra), _enc); \
        } \
        sel_field = -1; \
        sel_ovf_has = 0; \
        sel_multiple = 0; \
        sel_ovf_pairs[0] = 0; \
        group_label[0] = 0; \
        group_disabled = 0; \
    } while (0)
    #define CLOSE_TEXTAREA() do { \
        if (ta_field != -1) { \
            char _val[256]; \
            text[tlen] = 0; \
            form_trim_copy(_val, sizeof(_val), text); \
            if (ta_field >= 0) { \
                copy_bounded(g_form_fields[ta_field].value, 256, \
                             _val); \
                if (ta_field == 0) \
                    copy_bounded(g_form_query, \
                                 sizeof(g_form_query), _val); \
            } else if (ta_ovf_name[0]) { \
                char _enc[320]; \
                if (g_form_extra[0]) \
                    append_bounded(g_form_extra, \
                                   sizeof(g_form_extra), "&"); \
                url_encode(ta_ovf_name, _enc, sizeof(_enc)); \
                append_bounded(g_form_extra, sizeof(g_form_extra), \
                               _enc); \
                append_bounded(g_form_extra, sizeof(g_form_extra), \
                               "="); \
                url_encode(_val, _enc, sizeof(_enc)); \
                append_bounded(g_form_extra, sizeof(g_form_extra), \
                               _enc); \
            } \
            ta_field = -1; \
        } \
    } while (0)
    u32 pend_bg = 0;
    #define CUR (stack[sp - 1])
    #define IN_TAG(t) ({ int _f = 0; \
        for (int _d = 0; _d < sp; _d++) \
            if (seq(stack[_d].tag, t)) _f = 1; \
        _f; })
    #define FLUSH_PARA(spacer) do { \
                if (pend_count == 1 && !(spacer) && \
            (seq(pend[0].text, "• ") || \
             (pend[0].text[0] >= '0' && pend[0].text[0] <= '9' && \
              pend[0].text[slen(pend[0].text) - 1] == ' '))) { \
            /* lone list marker: keep it for the next block */ \
        } else if (pend_count > 0) { \
            g_cur_color = 0; \
            g_cur_bg = pend_bg; \
            g_cur_size = pend_size; \
            g_cur_align = pend_align; \
            g_cur_indent = pend_indent; \
            g_cur_line_height = pend_line_height; \
            page_add_segments(pend, pend_count, pend_kind); \
            pend_count = 0; \
            if (spacer) \
                page_add_spacer(); \
        } \
    } while (0)
    #define COMMIT_TEXT() do { \
        if (tlen > 0) { \
            text[tlen] = 0; \
            if (CUR.kind == 4) { \
                copy_bounded(g_page_title, sizeof(g_page_title), text); \
            } else if (!CUR.st.hidden) { \
                if (pend_count == 0) { \
                    pend_kind = CUR.kind; \
                    pend_align = CUR.st.align; \
                    pend_size = CUR.kind == 1 ? 1 : CUR.st.size; \
                    pend_indent = CUR.st.indent; \
                    pend_line_height = CUR.st.line_height; \
                    for (int d = 0; d < sp; d++) \
                        if (seq(stack[d].tag, "ul") || \
                            seq(stack[d].tag, "ol") || \
                            seq(stack[d].tag, "blockquote") || \
                            seq(stack[d].tag, "dd")) \
                            pend_indent += 2; \
                    if (pend_indent > 28) \
                        pend_indent = 28; \
                    pend_bg = (CUR.st.bg && \
                               CUR.st.bg != g_page_bg_color) \
                                  ? CUR.st.bg : 0; \
                } \
                const char *_tp = text; \
                while (*_tp) { \
                int _tn = 0; \
                while (_tp[_tn] && _tn < 96) { \
                    int _cp; \
                    int _step = utf8_decode(_tp + _tn, &_cp); \
                    if (_tn + _step > 100) \
                        break; \
                    _tn += _step; \
                } \
                char _chunk[112]; \
                for (int _i = 0; _i < _tn; _i++) \
                    _chunk[_i] = _tp[_i]; \
                _chunk[_tn] = 0; \
                _tp += _tn; \
                page_seg *sg = &pend[pend_count]; \
                copy_bounded(sg->text, sizeof(sg->text), _chunk); \
                sg->href[0] = 0; \
                sg->link = 0; \
                if (in_link && link_href[0]) { \
                    char unwrapped[384]; \
                    unwrap_redirect(link_href, unwrapped, \
                                    sizeof(unwrapped)); \
                    resolve_href(base_url, unwrapped, sg->href, \
                                 sizeof(sg->href)); \
                    sg->link = 1; \
                } \
                sg->color = in_link ? 0 : CUR.st.color; \
                if (!sg->color && !in_link && \
                    (IN_TAG("nav") || IN_TAG("header") || \
                     IN_TAG("footer") || IN_TAG("aside"))) \
                    sg->color = 0x68707c; \
                sg->bg = 0; \
                if (seq(CUR.tag, "code") || seq(CUR.tag, "kbd") || \
                    seq(CUR.tag, "mark")) { \
                    sg->bg = CUR.st.bg ? CUR.st.bg \
                             : seq(CUR.tag, "mark") ? 0xfff3a3 \
                                                    : 0xe8edf2; \
                    if (!sg->color) \
                        sg->color = 0x24292f; \
                } \
                sg->bold = CUR.st.bold || CUR.kind == 1 || \
                           CUR.kind == 2 || CUR.kind == 12 || \
                           seq(CUR.tag, "th") || seq(CUR.tag, "summary"); \
                if (pend_count > 0) { \
                    page_seg *last = &pend[pend_count - 1]; \
                    if (last->link == sg->link && \
                        last->bold == sg->bold && \
                        last->color == sg->color && \
                        last->bg == sg->bg && \
                        seq(last->href, sg->href) && \
                        slen(last->text) + slen(sg->text) < 108) { \
                        append_bounded(last->text, \
                                       sizeof(last->text), sg->text); \
                        pend_count--; \
                    } \
                } \
                pend_count++; \
                if (pend_count >= 48) \
                    FLUSH_PARA(0); \
                } \
            } \
        } \
        tlen = 0; text[0] = 0; \
    } while (0)
    for (int i = 0; html[i]; i++) {
        char c = html[i];
        if (c == '<') {
            int j = i + 1;
            int closing = 0;
            if (html[j] == '/') { closing = 1; j++; }
            if (html[j] == '!' || html[j] == '?') {
                /* comment or doctype */
                if (html[j] == '!' && html[j + 1] == '-' &&
                    html[j + 2] == '-') {
                    j += 3;
                    while (html[j] &&
                           !(html[j] == '-' && html[j + 1] == '-' &&
                             html[j + 2] == '>'))
                        j++;
                    i = html[j] ? j + 2 : j;
                } else {
                    while (html[j] && html[j] != '>')
                        j++;
                    i = j;
                }
                continue;
            }
            char tag[24];
            int ti = 0;
            while (html[j] && ti < 23 &&
                   ((html[j] >= 'a' && html[j] <= 'z') ||
                    (html[j] >= 'A' && html[j] <= 'Z') ||
                    (html[j] >= '0' && html[j] <= '9')))
                tag[ti++] = html[j++];
            tag[ti] = 0;
            for (int k = 0; tag[k]; k++)
                if (tag[k] >= 'A' && tag[k] <= 'Z')
                    tag[k] = (char)(tag[k] + 32);
            char href[512], src[512], cls[160], id[96], style_attr[256];
            char alt[160], rel[64], placeholder[96];
            char action[512], name_attr[64], type_attr[32], value_attr[256];
            char method_attr[16], enctype_attr[48];
            char formaction_attr[256], formmethod_attr[16];
            char width_attr[16], height_attr[16], color_attr[32];
            char equiv_attr[32], content_attr[192], aria_hidden[8];
            char align_attr[16];
            char label_attr[96];
            href[0] = src[0] = cls[0] = id[0] = style_attr[0] = 0;
            alt[0] = rel[0] = placeholder[0] = 0;
            action[0] = name_attr[0] = type_attr[0] = value_attr[0] = 0;
            method_attr[0] = enctype_attr[0] = 0;
            formaction_attr[0] = formmethod_attr[0] = 0;
            width_attr[0] = height_attr[0] = color_attr[0] = 0;
            equiv_attr[0] = content_attr[0] = aria_hidden[0] = 0;
            align_attr[0] = 0;
            label_attr[0] = 0;
            int self_closing = 0, hidden_attr = 0, checked_attr = 0;
            int selected_attr = 0, disabled_attr = 0;
            int multiple_attr = 0;
            int has_value_attr = 0;
            while (html[j] && html[j] != '>') {
                if (html[j] == '/' && html[j + 1] == '>')
                    self_closing = 1;
                const char *names[24] = {
                    "href", "src", "class", "id", "style", "alt", "rel",
                    "placeholder", "action", "name", "type", "value",
                    "width", "height", "color", "http-equiv", "content",
                    "aria-hidden", "method", "enctype", "formaction",
                    "formmethod", "align", "label"
                };
                char *outs[24] = {
                    href, src, cls, id, style_attr, alt, rel,
                    placeholder, action, name_attr, type_attr, value_attr,
                    width_attr, height_attr, color_attr, equiv_attr,
                    content_attr, aria_hidden, method_attr, enctype_attr,
                    formaction_attr, formmethod_attr, align_attr,
                    label_attr
                };
                int caps[24] = {512, 512, 160, 96, 256, 160, 64, 96,
                                512, 64, 32, 256, 16, 16, 32, 32, 192, 8,
                                16, 48, 256, 16, 16, 96};
                if ((html[j] >= 'a' && html[j] <= 'z') ||
                    (html[j] >= 'A' && html[j] <= 'Z')) {
                    if (ci_starts(html + j, "hidden") &&
                        (html[j + 6] == ' ' || html[j + 6] == '>' ||
                         html[j + 6] == '=' || html[j + 6] == '/'))
                        hidden_attr = 1;
                    if (ci_starts(html + j, "checked") &&
                        (html[j + 7] == ' ' || html[j + 7] == '>' ||
                         html[j + 7] == '=' || html[j + 7] == '/'))
                        checked_attr = 1;
                    if (ci_starts(html + j, "selected") &&
                        (html[j + 8] == ' ' || html[j + 8] == '>' ||
                         html[j + 8] == '=' || html[j + 8] == '/'))
                        selected_attr = 1;
                    if (ci_starts(html + j, "disabled") &&
                        (html[j + 8] == ' ' || html[j + 8] == '>' ||
                         html[j + 8] == '=' || html[j + 8] == '/'))
                        disabled_attr = 1;
                    if (ci_starts(html + j, "multiple") &&
                        (html[j + 8] == ' ' || html[j + 8] == '>' ||
                         html[j + 8] == '=' || html[j + 8] == '/'))
                        multiple_attr = 1;
                    for (int a = 0; a < 24; a++) {
                        if (!ci_starts(html + j, names[a]))
                            continue;
                        int k = j + slen(names[a]);
                        while (html[k] == ' ')
                            k++;
                        if (html[k] != '=')
                            continue;
                        if (a == 11)
                            has_value_attr = 1;
                        k++;
                        while (html[k] == ' ')
                            k++;
                        char quote = html[k];
                        int oi = 0;
                        if (quote == '"' || quote == '\'') {
                            k++;
                            while (html[k] && html[k] != quote &&
                                   oi < caps[a] - 1)
                                outs[a][oi++] = html[k++];
                            if (html[k] == quote)
                                k++;
                        } else {
                            while (html[k] && html[k] != ' ' &&
                                   html[k] != '>' && oi < caps[a] - 1)
                                outs[a][oi++] = html[k++];
                        }
                        outs[a][oi] = 0;
                        j = k - 1;
                        break;
                    }
                }
                j++;
            }
            i = j;
            if (!tag[0])
                continue;
            decode_attr_entities(href);
            decode_attr_entities(src);
            decode_attr_entities(action);
            decode_attr_entities(alt);
            decode_attr_entities(placeholder);
            decode_attr_entities(value_attr);
            decode_attr_entities(formaction_attr);
            decode_attr_entities(content_attr);
            decode_attr_entities(label_attr);
            /* option/textarea content lives in the text buffer;
             * collect it before COMMIT_TEXT drops hidden text. */
            if (opt_open &&
                ((closing && (seq(tag, "option") ||
                              seq(tag, "optgroup") ||
                              seq(tag, "select"))) ||
                 (!closing && (seq(tag, "option") ||
                               seq(tag, "optgroup")))))
                FINALIZE_OPTION();
            if (seq(tag, "optgroup") && sel_field != -1) {
                if (closing) {
                    group_label[0] = 0;
                    group_disabled = 0;
                } else {
                    copy_bounded(group_label, sizeof(group_label),
                                 label_attr);
                    group_disabled = disabled_attr;
                }
            }
            if (closing && seq(tag, "select") && sel_field != -1)
                CLOSE_SELECT();
            if (closing && seq(tag, "textarea"))
                CLOSE_TEXTAREA();
            /* raw-text elements */
            if (!closing && (seq(tag, "script") || seq(tag, "style"))) {
                COMMIT_TEXT();
                FLUSH_PARA(0);
                const char *close_tag = seq(tag, "script") ? "</script"
                                                           : "</style";
                int start = i + 1;
                int end = start;
                while (html[end] && !ci_starts(html + end, close_tag))
                    end++;
                static char raws[4][524288];
                char *raw = raws[di];
                int n = end - start < 524280 ? end - start : 524280;
                for (int k = 0; k < n; k++)
                    raw[k] = html[start + k];
                raw[n] = 0;
                i = end;
                while (html[i] && html[i] != '>')
                    i++;
                if (!IN_TAG("noscript")) {
                    if (seq(tag, "style")) {
                        parse_css(raw);
                    } else if (depth < 3 && !src[0]) {
                        /* Inline JS only: fetching external frameworks
                         * to run a subset interpreter on them costs
                         * seconds and almost never helps. */
                        g_js_write_len = 0;
                        g_js_write[0] = 0;
                        js_run(raw, base_url);
                        if (g_js_write_len > 0) {
                            static char written[8192];
                            copy_bounded(written, sizeof(written),
                                         g_js_write);
                            parse_html_page(written, base_url,
                                            depth + 1, 1);
                        }
                    }
                }
                continue;
            }
            int is_void = seq(tag, "br") || seq(tag, "img") ||
                          seq(tag, "link") || seq(tag, "meta") ||
                          seq(tag, "input") || seq(tag, "hr") ||
                          seq(tag, "source") || seq(tag, "base") ||
                          seq(tag, "wbr") || seq(tag, "col");
            if (closing) {
                COMMIT_TEXT();
                if (seq(tag, "button") && btn_pending != -1) {
                    int before = g_page_count;
                    FLUSH_PARA(0);
                    if (g_page_count == before) {
                        g_cur_color = 0; g_cur_bg = 0; g_cur_size = 0;
                        g_cur_align = 0; g_cur_indent = 0;
                        g_cur_line_height = 0;
                        page_add_line("Submit", 7, "");
                    }
                    if (g_page_count > before)
                        g_page_button[g_page_count - 1] =
                            (signed char)btn_pending;
                    btn_pending = -1;
                }
                if (seq(tag, "a")) {
                    in_link = 0;
                    link_href[0] = 0;
                }
                if (tag_is_block(tag)) {
                    int spacer = seq(tag, "p") || seq(tag, "h1") ||
                                 seq(tag, "h2") || seq(tag, "h3") ||
                                 seq(tag, "h4") || seq(tag, "ul") ||
                                 seq(tag, "ol") || seq(tag, "table") ||
                                 seq(tag, "blockquote") ||
                                 seq(tag, "pre") || seq(tag, "figure") ||
                                 seq(tag, "form");
                    /* author margin/padding-bottom (even 0)
                     * replaces the default paragraph spacer */
                    int bottom = -1, bottom_hidden = 0;
                    for (int d = sp - 1; d >= 1; d--)
                        if (seq(stack[d].tag, tag)) {
                            bottom = stack[d].st.space_bottom;
                            bottom_hidden = stack[d].st.hidden;
                            break;
                        }
                    FLUSH_PARA(spacer && bottom < 0);
                    if (bottom > 0 && !bottom_hidden)
                        page_add_spacers(bottom);
                }
                for (int d = sp - 1; d >= 1; d--) {
                    if (seq(stack[d].tag, tag)) {
                        for (int e = d; e < sp; e++)
                            if (seq(stack[e].tag, "main") ||
                                seq(stack[e].tag, "article"))
                                in_main--;
                        sp = d;
                        break;
                    }
                }
                continue;
            }
            /* opening tag: compute style */
            css_style st = CUR.st;
            int kind = CUR.kind;
            if (seq(tag, "title")) kind = 4;
            else if (seq(tag, "h1")) kind = 1;
            else if (seq(tag, "h2")) kind = 2;
            else if (seq(tag, "h3") || seq(tag, "h4") ||
                     seq(tag, "h5") || seq(tag, "h6")) kind = 12;
            else if (seq(tag, "blockquote")) kind = 8;
            else if (seq(tag, "pre")) kind = 9;
            else if (seq(tag, "button")) kind = 7;
            else if (tag_is_block(tag)) kind = 0;
            /* indent accumulates down the tree: a block inside an
             * indented block stays indented; own margin/padding
             * (last matching rule, or inline) adds on top. */
            int rule_indent = -1;
            st.space_top = 0;   /* vertical space is not inherited */
            st.space_bottom = -1;
            for (int r = 0; r < g_css_count; r++) {
                if (!css_selector_matches(g_css[r].sel, tag, cls, id))
                    continue;
                if (g_css[r].has_color) st.color = g_css[r].st.color;
                if (g_css[r].has_bg) st.bg = g_css[r].st.bg;
                if (g_css[r].has_size) st.size = g_css[r].st.size;
                if (g_css[r].has_align) st.align = g_css[r].st.align;
                if (g_css[r].has_hidden) st.hidden = g_css[r].st.hidden;
                if (g_css[r].has_indent) rule_indent = g_css[r].st.indent;
                if (g_css[r].has_space_top)
                    st.space_top = g_css[r].st.space_top;
                if (g_css[r].has_space_bottom)
                    st.space_bottom = g_css[r].st.space_bottom;
                if (g_css[r].has_line_height)
                    st.line_height = g_css[r].st.line_height;
                if (g_css[r].st.bold) st.bold = 1;
            }
            if (rule_indent >= 0)
                st.indent = CUR.st.indent + rule_indent;
            if (style_attr[0]) {
                int inline_indent = 0;
                css_apply_decls(style_attr, &st, NULL, NULL, NULL, NULL,
                                NULL, &inline_indent, NULL, NULL,
                                NULL);
                if (inline_indent)
                    st.indent += CUR.st.indent;
            }
            if (st.indent > 28)
                st.indent = 28;
            if (ci_starts(align_attr, "center"))
                st.align = 1;
            else if (ci_starts(align_attr, "right"))
                st.align = 2;
            else if (ci_starts(align_attr, "left"))
                st.align = 0;
            if (seq(tag, "center"))
                st.align = 1;
            if (seq(tag, "b") || seq(tag, "strong"))
                st.bold = 1;
            if (seq(tag, "small") || seq(tag, "sub") || seq(tag, "sup"))
                st.size = 2;
            if (seq(tag, "big"))
                st.size = 1;
            if (seq(tag, "font") && color_attr[0]) {
                u32 fc = css_color_value(color_attr);
                if (fc)
                    st.color = fc;
            }
            if (seq(tag, "figcaption")) {
                st.size = 2;
                st.align = 1;
            }
            if (seq(tag, "nav") || seq(tag, "header") ||
                seq(tag, "footer") || seq(tag, "aside"))
                st.size = 2;
            if (hidden_attr || seq(aria_hidden, "true"))
                st.hidden = 1;
            if (seq(tag, "head") || seq(tag, "svg") ||
                seq(tag, "canvas") || seq(tag, "video") ||
                seq(tag, "audio") || seq(tag, "object") ||
                seq(tag, "select") || seq(tag, "textarea") ||
                seq(tag, "template"))
                st.hidden = 1;
            if (g_main_only && in_main == 0 &&
                !seq(tag, "main") && !seq(tag, "article") &&
                !seq(tag, "html") && !seq(tag, "body") &&
                !seq(tag, "title"))
                st.hidden = 1;
            if (contains_ci(cls, "skip") || contains_ci(id, "skip") ||
                contains_ci(cls, "sr-only") ||
                contains_ci(cls, "visually-hidden") ||
                contains_ci(cls, "screen-reader") ||
                contains_ci(cls, "vector-toc") ||
                contains_ci(cls, "table-of-contents") ||
                contains_ci(cls, "mw-sidebar") ||
                contains_ci(cls, "mw-portlet") ||
                contains_ci(cls, "vector-sidebar") ||
                seq(id, "toc") || seq(id, "mw-panel"))
                st.hidden = 1;
            if (seq(tag, "main") || seq(tag, "article"))
                st.hidden = 0;
            if (seq(tag, "title"))
                st.hidden = 0;
            if ((seq(tag, "body") || seq(tag, "html")) && st.bg)
                g_page_bg_color = st.bg;
            /* SPA root div (e.g. Tailwind min-h-screen bg-paper)
             * paints the whole page when body has no background */
            if (!g_page_bg_color && st.bg && sp <= 4 &&
                (contains_ci(cls, "min-h-screen") ||
                 contains_ci(cls, "min-h-full")))
                g_page_bg_color = st.bg;
            if (seq(tag, "base") && href[0])
                resolve_href(base_buf, href, base_buf, sizeof(base_buf));

            if (tag_is_block(tag)) {
                COMMIT_TEXT();
                FLUSH_PARA(0);
            } else {
                COMMIT_TEXT();
            }
            if (!st.hidden && st.space_top > 0 &&
                (tag_is_block(tag) || seq(tag, "img") ||
                 seq(tag, "input") || seq(tag, "button") ||
                 seq(tag, "select") || seq(tag, "textarea")))
                page_add_spacers(st.space_top);
            if (seq(tag, "br")) {
                FLUSH_PARA(0);
                continue;
            }
            if (seq(tag, "hr")) {
                FLUSH_PARA(0);
                g_cur_color = 0; g_cur_bg = 0; g_cur_size = 0;
                g_cur_align = 0; g_cur_indent = 0;
                g_cur_line_height = 0;
                page_add_line("", 6, "");
                page_add_spacer();
                continue;
            }
            if (seq(tag, "meta") && ci_starts(equiv_attr, "refresh") &&
                content_attr[0] && !IN_TAG("noscript")) {
                for (const char *p = content_attr; *p; p++) {
                    if (ci_starts(p, "url=")) {
                        char target[192];
                        copy_bounded(target, sizeof(target), p + 4);
                        int len = slen(target);
                        while (len > 0 && (target[len - 1] == ' ' ||
                                           target[len - 1] == '"' ||
                                           target[len - 1] == '\''))
                            target[--len] = 0;
                        if (!starts(target, "/httpservice/retry"))
                            resolve_href(base_url, target,
                                         g_meta_refresh,
                                         sizeof(g_meta_refresh));
                        break;
                    }
                }
            }
            if (seq(tag, "a")) {
                if (href[0] && href[0] != '#' &&
                    !ci_starts(href, "javascript:") &&
                    !ci_starts(href, "mailto:") &&
                    !ci_starts(href, "tel:")) {
                    in_link = 1;
                    copy_bounded(link_href, sizeof(link_href), href);
                } else {
                    in_link = 0;
                    link_href[0] = 0;
                }
            }
            if (seq(tag, "form") && !g_form_seen) {
                g_form_seen = 1;
                resolve_href(base_url, action[0] ? action : base_url,
                             g_form_action, sizeof(g_form_action));
                g_form_extra[0] = 0;
                /* multipart/text-plain enctypes are not built yet;
                 * urlencoded is sent regardless (noted in README). */
                (void)enctype_attr;
                g_form_method_post = form_method_is_post(method_attr);
            }
            if (seq(tag, "link") && ci_starts(rel, "stylesheet") &&
                href[0] && depth < 2 && g_css_fetch_count < 3) {
                g_css_fetch_count++;
                char resolved[256];
                resolve_href(base_url, href, resolved, sizeof(resolved));
                static char css_texts[4][262144];
                char *css_text = css_texts[di];
                if (fetch_url_raw(resolved, css_text, 262144) > 0)
                    parse_css(css_text);
            }
            if ((seq(tag, "iframe") || seq(tag, "frame")) && src[0] &&
                depth < 2 && g_iframe_count < 1 &&
                !seq(width_attr, "0") && !seq(height_attr, "0")) {
                g_iframe_count++;
                FLUSH_PARA(0);
                char resolved[256];
                resolve_href(base_url, src, resolved, sizeof(resolved));
                if (!seq(resolved, base_url)) {
                    static char frame_htmls[4][32768];
                    char *frame_html = frame_htmls[di];
                    if (fetch_url_raw(resolved, frame_html, 32768) > 0)
                        parse_html_page(frame_html, resolved,
                                        depth + 1, 1);
                }
            }
            if (seq(tag, "img") && !st.hidden &&
                (alt[0] || src[0]) &&
                !seq(width_attr, "1") && !seq(height_attr, "1")) {
                FLUSH_PARA(0);
                g_cur_color = 0; g_cur_bg = 0; g_cur_size = 2;
                g_cur_align = st.align; g_cur_indent = st.indent;
                g_cur_line_height = st.line_height;
                char resolved[320];
                resolved[0] = 0;
                if (src[0] && !ci_starts(src, "data:"))
                    resolve_href(base_url, src, resolved,
                                 sizeof(resolved));
                page_add_line(alt[0] ? alt : "image", 11, resolved);
                page_add_spacer();
            }
            if (seq(tag, "option") && sel_field != -1 && !closing) {
                opt_open = 1;
                opt_has_value = has_value_attr;
                opt_selected = selected_attr;
                opt_disabled = disabled_attr;
                copy_bounded(opt_value, sizeof(opt_value),
                             value_attr);
                copy_bounded(opt_label_attr, sizeof(opt_label_attr),
                             label_attr);
            }
            if ((seq(tag, "input") || seq(tag, "select") ||
                 seq(tag, "textarea")) && !CUR.st.hidden &&
                !disabled_attr) {
                int is_hidden = ci_starts(type_attr, "hidden");
                int is_check = ci_starts(type_attr, "checkbox") ||
                               ci_starts(type_attr, "radio");
                if ((is_hidden || (is_check && checked_attr)) &&
                    name_attr[0]) {
                    /* hidden + checked checkbox/radio ride along in
                     * extra, already urlencoded (name too). */
                    char enc[320];
                    if (g_form_extra[0])
                        append_bounded(g_form_extra,
                                       sizeof(g_form_extra), "&");
                    url_encode(name_attr, enc, sizeof(enc));
                    append_bounded(g_form_extra, sizeof(g_form_extra),
                                   enc);
                    append_bounded(g_form_extra, sizeof(g_form_extra),
                                   "=");
                    url_encode(value_attr[0] ? value_attr : "on",
                               enc, sizeof(enc));
                    append_bounded(g_form_extra, sizeof(g_form_extra),
                                   enc);
                } else if (!is_hidden && !is_check &&
                           !ci_starts(type_attr, "submit") &&
                           !ci_starts(type_attr, "button") &&
                           !ci_starts(type_attr, "image") &&
                           !ci_starts(type_attr, "file")) {
                    FLUSH_PARA(0);
                    int fidx = -1;
                    if (g_form_field_count < FORM_MAX_FIELDS) {
                        fidx = g_form_field_count++;
                        form_field *f = &g_form_fields[fidx];
                        copy_bounded(f->name, sizeof(f->name),
                                     name_attr);
                        copy_bounded(f->value, sizeof(f->value),
                                     value_attr);
                        copy_bounded(f->placeholder,
                                     sizeof(f->placeholder),
                                     placeholder);
                        f->password =
                            ci_starts(type_attr, "password");
                        f->is_select = seq(tag, "select");
                        f->is_multiple = f->is_select && multiple_attr;
                        f->opt_count = 0;
                        f->opt_sel = -1;
                        f->opt_mask = 0;
                        if (f->is_select) {
                            sel_field = fidx;
                            sel_multiple = f->is_multiple;
                            group_label[0] = 0;
                            group_disabled = 0;
                        }
                        if (seq(tag, "textarea"))
                            ta_field = fidx;
                        if (fidx == 0) {
                            copy_bounded(g_form_name,
                                         sizeof(g_form_name),
                                         name_attr);
                            copy_bounded(g_form_placeholder,
                                         sizeof(g_form_placeholder),
                                         placeholder);
                            copy_bounded(g_form_query,
                                         sizeof(g_form_query),
                                         value_attr);
                        }
                    } else if (seq(tag, "select")) {
                        /* Past the cap: collect options, submit the
                         * initial choice(s) at </select>. */
                        sel_field = -2;
                        sel_multiple = multiple_attr;
                        sel_ovf_has = 0;
                        sel_ovf_pairs[0] = 0;
                        group_label[0] = 0;
                        group_disabled = 0;
                        copy_bounded(sel_ovf_name,
                                     sizeof(sel_ovf_name), name_attr);
                    } else if (seq(tag, "textarea")) {
                        ta_field = -2;
                        copy_bounded(ta_ovf_name,
                                     sizeof(ta_ovf_name), name_attr);
                    } else if (name_attr[0]) {
                        /* Past the editable cap: submit the initial
                         * value rather than dropping the field. */
                        char enc[320];
                        if (g_form_extra[0])
                            append_bounded(g_form_extra,
                                           sizeof(g_form_extra),
                                           "&");
                        url_encode(name_attr, enc, sizeof(enc));
                        append_bounded(g_form_extra,
                                       sizeof(g_form_extra), enc);
                        append_bounded(g_form_extra,
                                       sizeof(g_form_extra), "=");
                        url_encode(value_attr, enc, sizeof(enc));
                        append_bounded(g_form_extra,
                                       sizeof(g_form_extra), enc);
                    }
                    g_cur_color = 0; g_cur_bg = 0; g_cur_size = 0;
                    g_cur_align = st.align; g_cur_indent = st.indent;
                    g_cur_line_height = st.line_height;
                    page_add_line(placeholder[0] ? placeholder
                                  : (name_attr[0] ? name_attr
                                                  : "Search"),
                                  5, "");
                    if (fidx >= 0 && g_page_count > 0)
                        g_page_field[g_page_count - 1] =
                            (signed char)fidx;
                }
            }
            if (seq(tag, "input") &&
                (form_input_is_submit(type_attr) ||
                 form_input_is_image(type_attr)) &&
                !st.hidden && !disabled_attr) {
                char fa[256];
                fa[0] = 0;
                if (formaction_attr[0])
                    resolve_href(base_url, formaction_attr, fa,
                                 sizeof(fa));
                int bidx = form_button_add(
                    name_attr, value_attr, fa,
                    formmethod_attr[0]
                        ? form_method_is_post(formmethod_attr) : -1,
                    form_input_is_image(type_attr));
                FLUSH_PARA(0);
                g_cur_color = 0; g_cur_bg = 0; g_cur_size = 0;
                g_cur_align = st.align; g_cur_indent = st.indent;
                g_cur_line_height = st.line_height;
                page_add_line(value_attr[0] ? value_attr
                              : alt[0] ? alt : "Submit",
                              7, "");
                if (g_page_count > 0)
                    g_page_button[g_page_count - 1] =
                        (signed char)(bidx >= 0 ? bidx : -3);
            }
            if (seq(tag, "button") && btn_pending == -1 &&
                !st.hidden) {
                if (disabled_attr ||
                    !form_button_is_submit(type_attr)) {
                    btn_pending = -2;
                } else {
                    char fa[256];
                    fa[0] = 0;
                    if (formaction_attr[0])
                        resolve_href(base_url, formaction_attr, fa,
                                     sizeof(fa));
                    int bidx = form_button_add(
                        name_attr, value_attr, fa,
                        formmethod_attr[0]
                            ? form_method_is_post(formmethod_attr)
                            : -1, 0);
                    btn_pending = bidx >= 0 ? bidx : -3;
                }
            }
            if ((seq(tag, "td") || seq(tag, "th")) && pend_count > 0) {
                page_seg *sg = &pend[pend_count];
                copy_bounded(sg->text, sizeof(sg->text), "  |  ");
                sg->href[0] = 0;
                sg->color = 0x9aa0a6;
                sg->bg = 0;
                sg->bold = 0;
                sg->link = 0;
                pend_count++;
            }
            if (!is_void && !self_closing && sp < 64) {
                if (seq(tag, "main") || seq(tag, "article"))
                    in_main++;
                copy_bounded(stack[sp].tag, 24, tag);
                stack[sp].st = st;
                stack[sp].kind = kind;
                stack[sp].ol_counter = 0;
                sp++;
                if (seq(tag, "li") && !st.hidden) {
                    /* bullet / number as the first segment */
                    pend_kind = 0;
                    pend_align = st.align;
                    pend_size = st.size;
                    pend_indent = st.indent;
                    pend_line_height = st.line_height;
                    for (int d = 0; d < sp; d++)
                        if (seq(stack[d].tag, "ul") ||
                            seq(stack[d].tag, "ol") ||
                            seq(stack[d].tag, "blockquote"))
                            pend_indent += 2;
                    if (pend_indent > 28)
                        pend_indent = 28;
                    pend_bg = 0;
                    page_seg *sg = &pend[pend_count];
                    sg->href[0] = 0;
                    sg->color = 0x80868b;
                    sg->bg = 0;
                    sg->bold = 0;
                    sg->link = 0;
                    int in_ol = 0;
                    for (int d = sp - 1; d >= 1; d--)
                        if (seq(stack[d].tag, "ol")) {
                            stack[d].ol_counter++;
                            char num[16];
                            num[0] = 0;
                            fmt_num(num, sizeof(num),
                                    stack[d].ol_counter);
                            append_bounded(num, sizeof(num), ". ");
                            copy_bounded(sg->text, sizeof(sg->text),
                                         num);
                            in_ol = 1;
                            break;
                        }
                    if (!in_ol)
                        copy_bounded(sg->text, sizeof(sg->text),
                                     "• ");
                    pend_count++;
                }
            }
            continue;
        }
        if (CUR.st.hidden && CUR.kind != 4 && !opt_open &&
            ta_field == -1)
            continue;
        int in_pre = IN_TAG("pre");
        if (c == '&') {
            static const struct { const char *name; int cp; } ents[] = {
                {"amp;", '&'}, {"lt;", '<'}, {"gt;", '>'},
                {"quot;", '"'}, {"apos;", '\''}, {"nbsp;", ' '},
                {"copy;", 0xa9}, {"reg;", 0xae}, {"trade;", 0x2122},
                {"hellip;", 0x2026}, {"mdash;", 0x2014},
                {"ndash;", 0x2013}, {"laquo;", 0xab}, {"raquo;", 0xbb},
                {"middot;", 0xb7}, {"bull;", 0x2022}, {"deg;", 0xb0},
                {"yen;", 0xa5}, {"times;", 0xd7}, {"divide;", 0xf7},
                {"plusmn;", 0xb1}, {"ne;", 0x2260}, {"le;", 0x2264},
                {"ge;", 0x2265}, {"infin;", 0x221e}, {"larr;", 0x2190},
                {"uarr;", 0x2191}, {"rarr;", 0x2192}, {"darr;", 0x2193},
                {"starf;", 0x2605}, {"check;", 0x2713},
                {"lsquo;", 0x2018}, {"rsquo;", 0x2019},
                {"ldquo;", 0x201c}, {"rdquo;", 0x201d},
                {NULL, 0}
            };
            int handled = 0;
            if (html[i + 1] == '#') {
                int k = i + 2, cp = 0, any = 0;
                if (html[k] == 'x' || html[k] == 'X') {
                    k++;
                    while (hex_val(html[k]) >= 0) {
                        cp = cp * 16 + hex_val(html[k++]);
                        any = 1;
                    }
                } else {
                    while (html[k] >= '0' && html[k] <= '9') {
                        cp = cp * 10 + (html[k++] - '0');
                        any = 1;
                    }
                }
                if (any && html[k] == ';' && cp > 0 && cp < 0x110000) {
                    char enc[4];
                    int n = utf8_encode(cp, enc);
                    for (int b = 0; b < n && tlen < 4090; b++)
                        text[tlen++] = enc[b];
                    text[tlen] = 0;
                    i = k;
                    handled = 1;
                }
            } else {
                for (int e = 0; ents[e].name; e++) {
                    if (starts(html + i + 1, ents[e].name)) {
                        char enc[4];
                        int n = utf8_encode(ents[e].cp, enc);
                        for (int b = 0; b < n && tlen < 4090; b++)
                            text[tlen++] = enc[b];
                        text[tlen] = 0;
                        i += slen(ents[e].name);
                        handled = 1;
                        break;
                    }
                }
            }
            if (handled)
                continue;
        }
        if (c == '\r')
            continue;
        if (c == '\n' && in_pre) {
            COMMIT_TEXT();
            FLUSH_PARA(0);
            continue;
        }
        if (c == '\t' || c == '\n')
            c = ' ';
        if ((unsigned char)c >= 128) {
            /* pass UTF-8 through; drop invalid bytes */
            int cp;
            int n = utf8_decode(html + i, &cp);
            int valid = n > 1;
            for (int b = 1; b < n; b++)
                if (((unsigned char)html[i + b] & 0xc0) != 0x80)
                    valid = 0;
            if (!valid)
                continue;
            if (tlen + n >= 4090) {
                COMMIT_TEXT();
                if (pend_count >= 47)
                    FLUSH_PARA(0);
            }
            for (int b = 0; b < n; b++)
                text[tlen++] = html[i + b];
            text[tlen] = 0;
            i += n - 1;
            continue;
        }
        if (c < 32 || c > 126)
            continue;
        if (c == ' ' && !in_pre &&
            ((tlen == 0 && pend_count == 0) ||
             (tlen > 0 && text[tlen - 1] == ' ')))
            continue;
        if (tlen < 4090) {
            text[tlen++] = c;
            text[tlen] = 0;
        } else {
            COMMIT_TEXT();
            if (pend_count >= 47)
                FLUSH_PARA(0);
            text[tlen++] = c;
            text[tlen] = 0;
        }
    }
    if (sel_field != -1)
        CLOSE_SELECT();
    CLOSE_TEXTAREA();
    COMMIT_TEXT();
    if (btn_pending != -1) {
        int before = g_page_count;
        FLUSH_PARA(0);
        if (g_page_count == before) {
            g_cur_color = 0; g_cur_bg = 0; g_cur_size = 0;
            g_cur_align = 0; g_cur_indent = 0;
            g_cur_line_height = 0;
            page_add_line("Submit", 7, "");
        }
        if (g_page_count > before)
            g_page_button[g_page_count - 1] =
                (signed char)btn_pending;
        btn_pending = -1;
    } else {
        FLUSH_PARA(0);
    }
    #undef FINALIZE_OPTION
    #undef CLOSE_SELECT
    #undef CLOSE_TEXTAREA
    #undef COMMIT_TEXT
    #undef FLUSH_PARA
    #undef IN_TAG
    #undef CUR
}
static int hex_val(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
/* --- charset conversion: Shift_JIS / EUC-JP / ISO-2022-JP -> UTF-8 --- */
static int jis_lookup(const unsigned short *codes,
                      const unsigned short *unicode, int count, int code)
{
    int lo = 0, hi = count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (codes[mid] == code)
            return unicode[mid];
        if (codes[mid] < code)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return 0xfffd;
}
/* kind: 1 Shift_JIS, 2 EUC-JP, 3 ISO-2022-JP */
static void convert_to_utf8(const char *in, int kind, char *out, int cap)
{
    int oi = 0;
    const unsigned char *p = (const unsigned char *)in;
    int jis_mode = 0;                   /* ISO-2022-JP state */
    while (*p && oi < cap - 8) {
        unsigned char c = *p;
        int cp = -1;
        if (kind == 3 && c == 0x1b) {
            if (p[1] == '$' && (p[2] == 'B' || p[2] == '@')) {
                jis_mode = 1;
                p += 3;
            } else if (p[1] == '(' && (p[2] == 'B' || p[2] == 'J')) {
                jis_mode = 0;
                p += 3;
            } else if (p[1] == '(' && p[2] == 'I') {
                jis_mode = 2;
                p += 3;
            } else {
                p++;
            }
            continue;
        }
        if (c < 0x80 && !(kind == 3 && jis_mode == 1)) {
            if (kind == 3 && jis_mode == 2 && c >= 0x21 && c <= 0x5f)
                cp = 0xff61 + (c - 0x21);
            else
                cp = c;
            p++;
        } else if (kind == 1 && c >= 0xa1 && c <= 0xdf) {
            cp = 0xff61 + (c - 0xa1);
            p++;
        } else if (kind == 2 && c == 0x8e && p[1] >= 0xa1 &&
                   p[1] <= 0xdf) {
            cp = 0xff61 + (p[1] - 0xa1);
            p += 2;
        } else if (kind == 2 && c == 0x8f) {
            cp = 0xfffd;                /* JIS X 0212: not in font */
            p += p[1] && p[2] ? 3 : 1;
        } else if (p[1]) {
            int code;
            if (kind == 3)
                code = ((c + 0x80) << 8) | (p[1] + 0x80);
            else
                code = (c << 8) | p[1];
            cp = kind == 1
                     ? jis_lookup(sjis_codes, sjis_unicode, SJIS_COUNT,
                                  code)
                     : jis_lookup(euc_codes, euc_unicode, EUC_COUNT,
                                  code);
            p += 2;
        } else {
            p++;
            continue;
        }
        if (cp >= 0)
            oi += utf8_encode(cp, out + oi);
    }
    out[oi] = 0;
}
static int charset_kind(const char *name)
{
    if (!name || !name[0])
        return 0;
    for (const char *p = name; *p; p++) {
        if (ci_starts(p, "shift") || ci_starts(p, "sjis") ||
            ci_starts(p, "s_jis") || ci_starts(p, "windows-31j") ||
            ci_starts(p, "cp932"))
            return 1;
        if (ci_starts(p, "euc"))
            return 2;
        if (ci_starts(p, "iso-2022"))
            return 3;
    }
    return 0;
}
static int detect_charset(const char *headers, const char *body)
{
    for (const char *p = headers; *p && p < body; p++)
        if (ci_starts(p, "charset="))
            return charset_kind(p + 8);
    for (int i = 0; body[i] && i < 2048; i++)
        if (ci_starts(body + i, "charset")) {
            const char *p = body + i + 7;
            while (*p == ' ' || *p == '=' || *p == '"' || *p == '\'')
                p++;
            int k = charset_kind(p);
            if (k)
                return k;
        }
    /* Undeclared: many invalid UTF-8 sequences but plausible SJIS
     * pairs means an old Japanese page. */
    int invalid = 0, sjis_pairs = 0;
    const unsigned char *p = (const unsigned char *)body;
    for (int i = 0; p[i] && i < 8192; i++) {
        if (p[i] < 0x80)
            continue;
        int cp;
        int n = utf8_decode((const char *)p + i, &cp);
        int valid = n > 1;
        for (int b = 1; b < n; b++)
            if ((p[i + b] & 0xc0) != 0x80)
                valid = 0;
        if (valid) {
            i += n - 1;
        } else {
            invalid++;
            if (p[i] >= 0x81 && p[i] <= 0xfc && p[i + 1] >= 0x40 &&
                p[i + 1] <= 0xfc)
                sjis_pairs++;
        }
    }
    if (invalid > 8 && sjis_pairs > invalid / 2)
        return 1;
    return 0;
}
static void browser_message_page(const char *title, const char *heading,
                                 const char *body_text, const char *url)
{
    g_page_count = 0;
    g_page_bg_color = 0;
    g_cur_color = 0; g_cur_bg = 0; g_cur_size = 0;
    g_cur_align = 0; g_cur_indent = 0;
    g_cur_line_height = 0;
    copy_bounded(g_page_title, sizeof(g_page_title), title);
    page_add_spacer();
    page_add_wrapped(heading, 1, "");
    page_add_spacer();
    page_add_wrapped(body_text, 0, "");
    page_add_spacer();
    if (url && url[0])
        page_add_line("再読み込"
                      "み (Retry)", 3, url);
    page_add_line("ホーム (Home)", 3,
                  "massango://home");
    if (g_browser_log_count > 0) {
        page_add_spacer();
        g_cur_size = 2;
        for (int i = 0; i < g_browser_log_count; i++)
            page_add_wrapped(g_browser_log[i], 9, "");
        g_cur_size = 0;
    }
}
/* Fetch a URL into g_http_buf, following redirects, decoding chunked.
 * Returns body length or -1; status/log describe what happened. */
static int browser_fetch(const char *url_in, const char *post_body_in,
                         const char *referer)
{
    g_browser_log_count = 0;
    static char post_body[1024];
    int have_post = post_body_in != NULL;
    if (have_post)
        copy_bounded(post_body, sizeof(post_body), post_body_in);
    char url[256];
    copy_bounded(url, sizeof(url), url_in);
    if (!ci_starts(url, "http://") && !ci_starts(url, "https://")) {
        char tmp[256];
        copy_bounded(tmp, sizeof(tmp), "https://");
        append_bounded(tmp, sizeof(tmp), url);
        copy_bounded(url, sizeof(url), tmp);
    }
    if (!g_have_ip) {
        copy_bounded(g_browser_status, sizeof(g_browser_status),
                     "No IP address - connect LAN and run dhcp");
        browser_log_line("browser: no IP yet - run 'dhcp' or 'ip set <ip>[/24]'");
        return -1;
    }
    for (int redirect = 0; redirect < 4; redirect++) {
        copy_bounded(g_browser_url, sizeof(g_browser_url), url);
        const char *p = url;
        int use_https = 1;
        if (ci_starts(p, "http://")) { p += 7; use_https = 0; }
        else if (ci_starts(p, "https://")) p += 8;
        char host[80];
        char path[512];
        int hi = 0;
        while (*p && *p != '/' && *p != ':' && hi < 79)
            host[hi++] = *p++;
        host[hi] = 0;
        int port = use_https ? 443 : 80;
        if (*p == ':') {
            p++;
            port = 0;
            while (*p >= '0' && *p <= '9')
                port = port * 10 + (*p++ - '0');
        }
        copy_bounded(path, sizeof(path), *p ? p : "/");
        if (!host[0]) {
            copy_bounded(g_browser_status, sizeof(g_browser_status),
                         "Bad URL");
            return -1;
        }
        u8 ip[4];
        if (!parse_ip(host, ip)) {
            char line[160];
            scopy(line, "dns: resolving ");
            sappend(line, host);
            sappend(line, " ...");
            browser_log_line(line);
            if (!dns_resolve(host, ip)) {
                copy_bounded(g_browser_status, sizeof(g_browser_status),
                             "DNS lookup failed");
                browser_log_line("browser: DNS lookup failed");
                return -1;
            }
            scopy(line, "dns: ");
            sappend(line, host);
            sappend(line, " -> ");
            fmt_ip(line, sizeof(line), ip);
            browser_log_line(line);
        }
        char line[160];
        scopy(line, have_post ? (use_https ? "POST https://"
                                           : "POST http://")
                              : (use_https ? "GET https://"
                                           : "GET http://"));
        sappend(line, host);
        sappend(line, path);
        browser_log_line(line);
        int n = use_https
                    ? https_request(ip, (u16)port, host, path,
                                    have_post ? post_body : NULL, referer)
                    : http_request(ip, (u16)port, host, path,
                                   have_post ? post_body : NULL, referer);
        if (n <= 0) {
            copy_bounded(g_browser_status, sizeof(g_browser_status),
                         use_https
                             ? "No data (TLS/TCP failed - see log, "
                               "try http:// for plain HTTP)"
                             : "No data (TCP failed - see log)");
            browser_log_line("browser: no data");
            return -1;
        }
        /* status + headers */
        int status_code = 0;
        if (starts(g_http_buf, "HTTP/")) {
            const char *sp = g_http_buf;
            while (*sp && *sp != ' ')
                sp++;
            while (*sp == ' ')
                sp++;
            while (*sp >= '0' && *sp <= '9')
                status_code = status_code * 10 + (*sp++ - '0');
        }
        char *body = g_http_buf;
        char location[256];
        location[0] = 0;
        int chunked = 0;
        for (int i = 0; g_http_buf[i]; i++) {
            if (ci_starts(g_http_buf + i, "\nLocation:")) {
                const char *lp = g_http_buf + i + 10;
                while (*lp == ' ')
                    lp++;
                int li = 0;
                while (*lp && *lp != '\r' && *lp != '\n' && li < 254)
                    location[li++] = *lp++;
                location[li] = 0;
            }
            if (ci_starts(g_http_buf + i, "\nTransfer-Encoding:") &&
                ci_starts(g_http_buf + i + 19, " chunked"))
                chunked = 1;
            if (g_http_buf[i] == '\r' && g_http_buf[i + 1] == '\n' &&
                g_http_buf[i + 2] == '\r' && g_http_buf[i + 3] == '\n') {
                body = g_http_buf + i + 4;
                break;
            }
            if (g_http_buf[i] == '\n' && g_http_buf[i + 1] == '\n') {
                body = g_http_buf + i + 2;
                break;
            }
        }
        scopy(line, "http: status ");
        fmt_num(line, sizeof(line), status_code);
        sappend(line, ", ");
        fmt_num(line, sizeof(line), n);
        sappend(line, " bytes");
        browser_log_line(line);
        if ((status_code == 301 || status_code == 302 ||
             status_code == 303 || status_code == 307 ||
             status_code == 308) && location[0]) {
            char next[256];
            resolve_href(url, location, next, sizeof(next));
            scopy(line, "http: redirect -> ");
            sappend(line, next);
            browser_log_line(line);
            copy_bounded(url, sizeof(url), next);
            if (!redirect_keeps_post(status_code))
                have_post = 0;  /* 301/302/303: POST becomes GET */
            continue;
        }
        if (chunked)
            decode_chunked_inplace(body);
        /* content type from headers */
        char content_type[64];
        content_type[0] = 0;
        for (int i = 0; g_http_buf + i < body; i++) {
            if (ci_starts(g_http_buf + i, "\nContent-Type:")) {
                const char *lp = g_http_buf + i + 14;
                while (*lp == ' ')
                    lp++;
                int li = 0;
                while (*lp && *lp != '\r' && *lp != '\n' && li < 62)
                    content_type[li++] = *lp++;
                content_type[li] = 0;
            }
        }
        static char html_copy[2097152];
        int kind = detect_charset(g_http_buf, body);
        if (kind) {
            convert_to_utf8(body, kind, html_copy, sizeof(html_copy));
        } else {
            copy_bounded(html_copy, sizeof(html_copy), body);
        }
        int is_html = !content_type[0] ||
                      ci_starts(content_type, "text/html") ||
                      ci_starts(content_type, "application/xhtml");
        int is_text = ci_starts(content_type, "text/plain");
        if (!is_html && !is_text) {
            char msg[256];
            copy_bounded(msg, sizeof(msg),
                         "この形式"
                         " (");
            append_bounded(msg, sizeof(msg), content_type);
            append_bounded(msg, sizeof(msg),
                           ") はまだ"
                           "表示でき"
                           "ません。"
                           "HTMLページ"
                           "を開いて"
                           "ください"
                           "。");
            browser_message_page(
                "表示でき"
                "ない形式",
                "表示でき"
                "ない形式",
                msg, url);
            copy_bounded(g_browser_status, sizeof(g_browser_status),
                         content_type);
            return n;
        }
        if (is_text) {
            g_page_count = 0;
            g_page_bg_color = 0;
            copy_bounded(g_page_title, sizeof(g_page_title), url);
            g_cur_color = 0; g_cur_bg = 0; g_cur_size = 0;
            g_cur_align = 0; g_cur_indent = 0;
            g_cur_line_height = 0;
            char *p = html_copy;
            while (*p && g_page_count < PAGE_MAX_LINES - 1) {
                char *eol = p;
                while (*eol && *eol != '\n')
                    eol++;
                char save = *eol;
                *eol = 0;
                if (p[0])
                    page_add_wrapped(p, 9, "");
                else
                    page_add_spacer();
                *eol = save;
                p = save ? eol + 1 : eol;
            }
        } else {
            parse_html_page(html_copy, url, 0, 0);
            browser_load_images();
        }
        {
            char dline[160];
            scopy(dline, "page: ");
            fmt_num(dline, sizeof(dline), g_page_count);
            sappend(dline, " lines parsed");
            browser_log_line(dline);
        }
        const char *follow = g_js_redirect[0] ? g_js_redirect
                             : g_meta_refresh[0] ? g_meta_refresh
                                                 : NULL;
        if (follow && !seq(follow, url) && redirect < 3) {
            have_post = 0;      /* JS/meta navigation is a GET */
            copy_bounded(url, sizeof(url), follow);
            g_js_redirect[0] = 0;
            g_meta_refresh[0] = 0;
            continue;
        }
        if (g_page_count <= 1) {
            /* JS-only app shell etc. Say so plainly instead of
             * dumping raw markup on the user. */
            browser_message_page(
                g_page_title[0] ? g_page_title : "No readable content",
                "\xe8\xaa\xad\xe3\x82\x81\xe3\x82\x8b\xe5\x86\x85\xe5\xae"
                "\xb9\xe3\x81\x8c\xe3\x81\x82\xe3\x82\x8a\xe3\x81\xbe"
                "せんでし"
                "た",
                "\xe3\x81\x93\xe3\x81\xae\xe3\x83\x9a\xe3\x83\xbc\xe3\x82"
                "\xb8\xe3\x81\xafJavaScriptで生"
                "成される"
                "タイプで"
                "、MASSANGO\xe3\x83\x96\xe3\x83\xa9\xe3\x82"
                "\xa6\xe3\x82\xb6\xe3\x81\xa7\xe3\x81\xaf\xe3\x81\xbe"
                "だ表示で"
                "きません"
                "。別のペ"
                "ージを試"
                "してみて"
                "ください"
                "。",
                url);
        }
        scopy(g_browser_status, "Loaded ");
        sappend(g_browser_status, url);
        return n;
    }
    copy_bounded(g_browser_status, sizeof(g_browser_status),
                 "Too many redirects");
    return -1;
}
static void browser_home_page(void)
{
    g_page_count = 0;
    g_page_bg_color = 0xffffff;
    g_cur_color = 0; g_cur_bg = 0; g_cur_size = 0;
    g_cur_align = 1; g_cur_indent = 0; g_cur_line_height = 0;
    copy_bounded(g_page_title, sizeof(g_page_title),
                 "新しいタブ");
    copy_bounded(g_browser_url, sizeof(g_browser_url), "massango://home");
    copy_bounded(g_form_action, sizeof(g_form_action),
                 "https://www.bing.com/search");
    copy_bounded(g_form_name, sizeof(g_form_name), "q");
    copy_bounded(g_form_extra, sizeof(g_form_extra), "setlang=ja&cc=JP");
    g_form_method_post = 0;
    g_form_button_count = 0;
    g_form_submit_idx = -1;
    g_form_field_count = 1;
    g_form_focus = 0;
    copy_bounded(g_form_fields[0].name, 64, "q");
    g_form_fields[0].value[0] = 0;
    g_form_fields[0].password = 0;
    g_form_fields[0].is_select = 0;
    g_form_fields[0].is_multiple = 0;
    g_form_fields[0].opt_count = 0;
    g_form_fields[0].opt_sel = -1;
    g_form_fields[0].opt_mask = 0;
    g_form_query[0] = 0;
    copy_bounded(g_form_placeholder, sizeof(g_form_placeholder),
                 "検索ワード"
                 "を入力");
    page_add_spacer();
    page_add_spacer();
    page_add_line("MASSANGO", 1, "");
    page_add_line("ウェブを"
                  "検索", 0, "");
    page_add_spacer();
    copy_bounded(g_form_fields[0].placeholder, 96,
                 g_form_placeholder);
    page_add_line(g_form_placeholder, 5, "");
    if (g_page_count > 0)
        g_page_field[g_page_count - 1] = 0;
    page_add_spacer();
    page_add_line("Wikipedia (日本語)", 3,
                  "https://ja.wikipedia.org/wiki/"
                  "メインペ"
                  "ージ");
    page_add_line("example.com (HTTPS)", 3, "https://example.com/");
    page_add_line("example.com (HTTP)", 3, "http://example.com/");
    page_add_line("info.cern.ch", 3, "http://info.cern.ch/");
    page_add_line("CSS/JS テスト", 3,
                  "massango://test");
    page_add_spacer();
    g_cur_size = 2;
    page_add_wrapped(
        "検索はBingを"
        "使います。"
        "GoogleはJavaScript必須"
        "のページ"
        "になった"
        "ため、結果"
        "を取得で"
        "きません。",
        0, "");
    g_cur_size = 0;
    g_cur_align = 0;
    copy_bounded(g_browser_status, sizeof(g_browser_status),
                 "Home - Ctrl+L to type a URL");
}
static void do_browser(const char *url)
{
    launch_app(2, url); /* APP_BROWSER */
}

int hda_beep(int freq, int ms);
/* --- Python subset interpreter ("pylite") -------------------------------
 * Embedded Python for MASSANGO: variables, arithmetic, strings,
 * lists, if/while/for, functions, print, file I/O, sys.argv.
 * Not CPython - no classes/imports of external modules yet - but
 * enough to write real scripts and mpacman packages. */
#define PY_MAX_LINES 512
#define PY_LINE_LEN 256
typedef struct {
    int kind;                   /* 0 none 1 int 2 float 3 str 4 list 5 bool */
    long long i;
    double f;
    char s[192];
    int list_id;
} py_val;
typedef struct {
    py_val items[128];
    int count;
} py_list;
static py_list g_py_lists[32];
static int g_py_list_count;
typedef struct { char name[32]; py_val val; } py_var;
static py_var g_py_vars[160];
static int g_py_var_count;
typedef struct {
    char name[32];
    char params[8][32];
    int param_count;
    int body_start, body_end, body_indent;
} py_func;
static py_func g_py_funcs[64];
static int g_py_func_count;
static char g_py_lines[PY_MAX_LINES][PY_LINE_LEN];
static int g_py_indent[PY_MAX_LINES];
static int g_py_line_count;
static int g_py_error;
static int g_py_suppress_error;
static char g_py_argv[8][96];
static int g_py_argc;
static py_val g_py_return;
static int g_py_flow;           /* 0 normal 1 break 2 continue 3 return */

static py_val py_none(void) { py_val v; v.kind = 0; v.i = 0; v.f = 0; v.s[0] = 0; v.list_id = -1; return v; }
static py_val py_int(long long i) { py_val v = py_none(); v.kind = 1; v.i = i; return v; }
static py_val py_float(double f) { py_val v = py_none(); v.kind = 2; v.f = f; return v; }
static py_val py_str(const char *s) { py_val v = py_none(); v.kind = 3; copy_bounded(v.s, sizeof(v.s), s); return v; }
static py_val py_bool(int b) { py_val v = py_none(); v.kind = 5; v.i = b; return v; }
static double py_num(py_val v)
{
    if (v.kind == 2) return v.f;
    if (v.kind == 1 || v.kind == 5) return (double)v.i;
    return 0;
}
static int py_truthy(py_val v)
{
    if (v.kind == 0) return 0;
    if (v.kind == 3) return v.s[0] != 0;
    if (v.kind == 4) return g_py_lists[v.list_id].count > 0;
    return py_num(v) != 0;
}
static void py_format_float(double f, char *out, int cap)
{
    int neg = f < 0;
    if (neg) f = -f;
    long long whole = (long long)f;
    int frac = (int)((f - (double)whole) * 1000000.0 + 0.5);
    if (frac >= 1000000) { whole++; frac = 0; }
    char tmp[64];
    tmp[0] = 0;
    if (neg) append_bounded(tmp, sizeof(tmp), "-");
    char num[32];
    num[0] = 0;
    /* fmt_num appends */
    {
        char rev[24];
        int ri = 0;
        long long w = whole;
        if (w == 0) rev[ri++] = '0';
        while (w > 0) { rev[ri++] = (char)('0' + w % 10); w /= 10; }
        int ni = 0;
        while (ri > 0) num[ni++] = rev[--ri];
        num[ni] = 0;
    }
    append_bounded(tmp, sizeof(tmp), num);
    append_bounded(tmp, sizeof(tmp), ".");
    char fr[8];
    for (int i = 5; i >= 0; i--) {
        fr[i] = (char)('0' + frac % 10);
        frac /= 10;
    }
    fr[6] = 0;
    int fl = 6;
    while (fl > 1 && fr[fl - 1] == '0')
        fr[--fl] = 0;
    append_bounded(tmp, sizeof(tmp), fr);
    copy_bounded(out, cap, tmp);
}
static void py_to_str(py_val v, char *out, int cap)
{
    if (v.kind == 0) copy_bounded(out, cap, "None");
    else if (v.kind == 5) copy_bounded(out, cap, v.i ? "True" : "False");
    else if (v.kind == 3) copy_bounded(out, cap, v.s);
    else if (v.kind == 2) py_format_float(v.f, out, cap);
    else if (v.kind == 4) {
        copy_bounded(out, cap, "[");
        py_list *l = &g_py_lists[v.list_id];
        for (int i = 0; i < l->count; i++) {
            if (i) append_bounded(out, cap, ", ");
            char item[192];
            py_to_str(l->items[i], item, sizeof(item));
            if (l->items[i].kind == 3) {
                append_bounded(out, cap, "'");
                append_bounded(out, cap, item);
                append_bounded(out, cap, "'");
            } else {
                append_bounded(out, cap, item);
            }
        }
        append_bounded(out, cap, "]");
    } else {
        out[0] = 0;
        char rev[24];
        int ri = 0;
        long long n = v.i;
        if (n < 0) { append_bounded(out, cap, "-"); n = -n; }
        if (n == 0) rev[ri++] = '0';
        while (n > 0) { rev[ri++] = (char)('0' + n % 10); n /= 10; }
        int oi = slen(out);
        while (ri > 0 && oi < cap - 1)
            out[oi++] = rev[--ri];
        out[oi] = 0;
    }
}
static py_val *py_lookup(const char *name)
{
    for (int i = 0; i < g_py_var_count; i++)
        if (seq(g_py_vars[i].name, name))
            return &g_py_vars[i].val;
    return NULL;
}
static void py_set(const char *name, py_val val)
{
    py_val *existing = py_lookup(name);
    if (existing) {
        *existing = val;
        return;
    }
    if (g_py_var_count < 160) {
        copy_bounded(g_py_vars[g_py_var_count].name, 32, name);
        g_py_vars[g_py_var_count].val = val;
        g_py_var_count++;
    }
}
static int py_new_list(void)
{
    if (g_py_list_count >= 128)
        return 0;
    int id = g_py_list_count++;
    g_py_lists[id].count = 0;
    return id;
}
static void py_error_line(int line, const char *msg)
{
    if (g_py_error || g_py_suppress_error)
        return;
    g_py_error = 1;
    char out[LINE_LEN];
    scopy(out, "python: line ");
    fmt_num(out, LINE_LEN, line + 1);
    sappend(out, ": ");
    sappend(out, msg);
    print_line(out);
}

/* Expression parser */
typedef struct { const char *p; int line; } py_parser;
static py_val py_parse_expr(py_parser *ps);
static py_val py_eval_str(const char *expr, int line);
static void py_skip_ws(py_parser *ps)
{
    while (*ps->p == ' ' || *ps->p == '\t')
        ps->p++;
}
static int py_match(py_parser *ps, const char *tok)
{
    py_skip_ws(ps);
    int n = slen(tok);
    for (int i = 0; i < n; i++)
        if (ps->p[i] != tok[i])
            return 0;
    /* word tokens need a boundary */
    char last = tok[n - 1];
    if (((last >= 'a' && last <= 'z') || last == '_') &&
        ((ps->p[n] >= 'a' && ps->p[n] <= 'z') ||
         (ps->p[n] >= '0' && ps->p[n] <= '9') || ps->p[n] == '_'))
        return 0;
    ps->p += n;
    return 1;
}
static py_val py_call_builtin(const char *name, py_val *args, int argc,
                              py_parser *ps);
static py_val py_call_function(py_func *fn, py_val *args, int argc);
static int py_exec_block(int start, int end, int indent);

static py_val py_parse_atom(py_parser *ps)
{
    py_skip_ws(ps);
    char c = *ps->p;
    if (c == '(') {
        ps->p++;
        py_val v = py_parse_expr(ps);
        py_match(ps, ")");
        return v;
    }
    if (c == '[') {
        ps->p++;
        int id = py_new_list();
        py_skip_ws(ps);
        if (!py_match(ps, "]")) {
            const char *expr_start = ps->p;
            int saved_error = g_py_error;
            g_py_suppress_error = 1;
            py_val first = py_parse_expr(ps);
            (void)first;
            g_py_suppress_error = 0;
            g_py_error = saved_error;
            const char *after_first = ps->p;
            if (py_match(ps, "for")) {
                /* list comprehension: [EXPR for VAR in ITER] */
                char expr_text[160];
                int n = (int)(after_first - expr_start);
                if (n > 159) n = 159;
                for (int i = 0; i < n; i++)
                    expr_text[i] = expr_start[i];
                expr_text[n] = 0;
                py_skip_ws(ps);
                char var_name[32];
                int vi = 0;
                while ((*ps->p >= 'a' && *ps->p <= 'z') || *ps->p == '_') {
                    if (vi < 31)
                        var_name[vi++] = *ps->p;
                    ps->p++;
                }
                var_name[vi] = 0;
                py_match(ps, "in");
                py_val iterable = py_parse_expr(ps);
                py_match(ps, "]");
                if (iterable.kind == 4) {
                    py_list items = g_py_lists[iterable.list_id];
                    for (int k = 0; k < items.count; k++) {
                        py_set(var_name, items.items[k]);
                        py_val item = py_eval_str(expr_text, ps->line);
                        if (g_py_lists[id].count < 128)
                            g_py_lists[id].items[g_py_lists[id].count++] =
                                item;
                    }
                }
                py_val v = py_none();
                v.kind = 4;
                v.list_id = id;
                return v;
            }
            ps->p = expr_start;
            for (;;) {
                py_val item = py_parse_expr(ps);
                if (g_py_lists[id].count < 128)
                    g_py_lists[id].items[g_py_lists[id].count++] = item;
                if (py_match(ps, ","))
                    continue;
                py_match(ps, "]");
                break;
            }
        }
        py_val v = py_none();
        v.kind = 4;
        v.list_id = id;
        return v;
    }
    if (c == '\'' || c == '"' || (c == 'f' &&
        (ps->p[1] == '\'' || ps->p[1] == '"'))) {
        int is_f = c == 'f';
        if (is_f)
            ps->p++;
        char quote = *ps->p++;
        char buf[192];
        int bi = 0;
        while (*ps->p && *ps->p != quote && bi < 190) {
            if (*ps->p == '\\' && ps->p[1]) {
                ps->p++;
                char e = *ps->p++;
                buf[bi++] = e == 'n' ? '\n' : e == 't' ? '\t' : e;
            } else if (is_f && *ps->p == '{') {
                ps->p++;
                py_val v = py_parse_expr(ps);
                py_match(ps, "}");
                char vs[192];
                py_to_str(v, vs, sizeof(vs));
                for (int i = 0; vs[i] && bi < 190; i++)
                    buf[bi++] = vs[i];
            } else {
                buf[bi++] = *ps->p++;
            }
        }
        if (*ps->p == quote)
            ps->p++;
        buf[bi] = 0;
        return py_str(buf);
    }
    if ((c >= '0' && c <= '9') || (c == '.' && ps->p[1] >= '0' &&
                                   ps->p[1] <= '9')) {
        double val = 0;
        int is_float = 0;
        while (*ps->p >= '0' && *ps->p <= '9')
            val = val * 10 + (*ps->p++ - '0');
        if (*ps->p == '.') {
            is_float = 1;
            ps->p++;
            double scale = 0.1;
            while (*ps->p >= '0' && *ps->p <= '9') {
                val += (*ps->p++ - '0') * scale;
                scale /= 10;
            }
        }
        return is_float ? py_float(val) : py_int((long long)val);
    }
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_') {
        char name[64];
        int ni = 0;
        while ((*ps->p >= 'a' && *ps->p <= 'z') ||
               (*ps->p >= 'A' && *ps->p <= 'Z') ||
               (*ps->p >= '0' && *ps->p <= '9') || *ps->p == '_') {
            if (ni < 63)
                name[ni++] = *ps->p;
            ps->p++;
        }
        name[ni] = 0;
        if ((seq(name, "sys") || seq(name, "massango")) &&
            *ps->p == '.') {
            if (ni < 63)
                name[ni++] = *ps->p;
            ps->p++;
            while ((*ps->p >= 'a' && *ps->p <= 'z') || *ps->p == '_') {
                if (ni < 63)
                    name[ni++] = *ps->p;
                ps->p++;
            }
            name[ni] = 0;
        }
        if (seq(name, "True")) return py_bool(1);
        if (seq(name, "False")) return py_bool(0);
        if (seq(name, "None")) return py_none();
        py_skip_ws(ps);
        if (*ps->p == '(') {
            ps->p++;
            py_val args[8];
            int argc = 0;
            py_skip_ws(ps);
            if (!py_match(ps, ")")) {
                for (;;) {
                    /* keyword args: skip name= */
                    const char *save = ps->p;
                    py_skip_ws(ps);
                    const char *q = ps->p;
                    while ((*q >= 'a' && *q <= 'z') || *q == '_')
                        q++;
                    if (*q == '=' && q[1] != '=')
                        ps->p = q + 1;
                    else
                        ps->p = save;
                    py_val a = py_parse_expr(ps);
                    if (argc < 8)
                        args[argc++] = a;
                    if (py_match(ps, ","))
                        continue;
                    py_match(ps, ")");
                    break;
                }
            }
            /* user function? */
            for (int i = 0; i < g_py_func_count; i++)
                if (seq(g_py_funcs[i].name, name))
                    return py_call_function(&g_py_funcs[i], args, argc);
            return py_call_builtin(name, args, argc, ps);
        }
        py_val *v = py_lookup(name);
        if (v)
            return *v;
        if (seq(name, "sys.argv")) {
            int id = py_new_list();
            for (int i = 0; i < g_py_argc && i < 32; i++)
                g_py_lists[id].items[g_py_lists[id].count++] =
                    py_str(g_py_argv[i]);
            py_val r = py_none();
            r.kind = 4;
            r.list_id = id;
            return r;
        }
        py_error_line(ps->line, "undefined name");
        return py_none();
    }
    if (c)
        ps->p++;
    return py_none();
}
static py_val py_parse_postfix(py_parser *ps)
{
    py_val v = py_parse_atom(ps);
    for (;;) {
        py_skip_ws(ps);
        if (*ps->p == '[') {
            ps->p++;
            int is_slice = 0;
            long long start = 0, stop = -1;
            py_skip_ws(ps);
            if (*ps->p != ':') {
                py_val idx = py_parse_expr(ps);
                start = (long long)py_num(idx);
            }
            if (py_match(ps, ":")) {
                is_slice = 1;
                py_skip_ws(ps);
                if (*ps->p != ']') {
                    py_val idx = py_parse_expr(ps);
                    stop = (long long)py_num(idx);
                }
            }
            py_match(ps, "]");
            if (v.kind == 4) {
                py_list *l = &g_py_lists[v.list_id];
                if (is_slice) {
                    int id = py_new_list();
                    long long end = stop < 0 ? l->count : stop;
                    for (long long i = start; i < end && i < l->count; i++)
                        if (i >= 0 && g_py_lists[id].count < 128)
                            g_py_lists[id].items[g_py_lists[id].count++] =
                                l->items[i];
                    v = py_none();
                    v.kind = 4;
                    v.list_id = id;
                } else {
                    long long idx = start < 0 ? l->count + start : start;
                    v = (idx >= 0 && idx < l->count) ? l->items[idx]
                                                     : py_none();
                }
            } else if (v.kind == 3) {
                int len = slen(v.s);
                if (is_slice) {
                    char buf[192];
                    int bi = 0;
                    long long end = stop < 0 ? len : stop;
                    for (long long i = start; i < end && i < len; i++)
                        if (i >= 0 && bi < 190)
                            buf[bi++] = v.s[i];
                    buf[bi] = 0;
                    v = py_str(buf);
                } else {
                    long long idx = start < 0 ? len + start : start;
                    char buf[2] = {0, 0};
                    if (idx >= 0 && idx < len)
                        buf[0] = v.s[idx];
                    v = py_str(buf);
                }
            }
            continue;
        }
        if (*ps->p == '.') {
            /* method call on value: store as builtin with receiver */
            ps->p++;
            char method[32];
            int mi = 0;
            while ((*ps->p >= 'a' && *ps->p <= 'z') || *ps->p == '_') {
                if (mi < 31)
                    method[mi++] = *ps->p;
                ps->p++;
            }
            method[mi] = 0;
            py_val args[8];
            int argc = 0;
            args[argc++] = v;
            if (py_match(ps, "(")) {
                py_skip_ws(ps);
                if (!py_match(ps, ")")) {
                    for (;;) {
                        py_val a = py_parse_expr(ps);
                        if (argc < 8)
                            args[argc++] = a;
                        if (py_match(ps, ","))
                            continue;
                        py_match(ps, ")");
                        break;
                    }
                }
            }
            char full[48];
            copy_bounded(full, sizeof(full), "method.");
            append_bounded(full, sizeof(full), method);
            v = py_call_builtin(full, args, argc, ps);
            continue;
        }
        break;
    }
    return v;
}
static py_val py_parse_factor(py_parser *ps)
{
    if (py_match(ps, "-")) {
        py_val v = py_parse_factor(ps);
        return v.kind == 2 ? py_float(-v.f) : py_int(-(long long)py_num(v));
    }
    if (py_match(ps, "+"))
        return py_parse_factor(ps);
    if (py_match(ps, "not"))
        return py_bool(!py_truthy(py_parse_factor(ps)));
    py_val v = py_parse_postfix(ps);
    if (py_match(ps, "**")) {
        py_val e = py_parse_factor(ps);
        double base = py_num(v), exp = py_num(e), r = 1;
        int n = (int)exp;
        if (n >= 0) {
            for (int i = 0; i < n; i++) r *= base;
        } else {
            for (int i = 0; i < -n; i++) r *= base;
            r = 1 / r;
        }
        return (v.kind == 2 || e.kind == 2 || n < 0) ? py_float(r)
                                                     : py_int((long long)r);
    }
    return v;
}
static py_val py_arith(py_val a, py_val b, char op, py_parser *ps)
{
    if (op == '+' && (a.kind == 3 || b.kind == 3)) {
        char buf[192], bs[192];
        py_to_str(a, buf, sizeof(buf));
        py_to_str(b, bs, sizeof(bs));
        append_bounded(buf, sizeof(buf), bs);
        return py_str(buf);
    }
    if (op == '+' && a.kind == 4 && b.kind == 4) {
        int id = py_new_list();
        for (int i = 0; i < g_py_lists[a.list_id].count; i++)
            if (g_py_lists[id].count < 128)
                g_py_lists[id].items[g_py_lists[id].count++] =
                    g_py_lists[a.list_id].items[i];
        for (int i = 0; i < g_py_lists[b.list_id].count; i++)
            if (g_py_lists[id].count < 128)
                g_py_lists[id].items[g_py_lists[id].count++] =
                    g_py_lists[b.list_id].items[i];
        py_val v = py_none();
        v.kind = 4;
        v.list_id = id;
        return v;
    }
    if (op == '*' && a.kind == 3 && b.kind != 3) {
        char buf[192];
        buf[0] = 0;
        int n = (int)py_num(b);
        for (int i = 0; i < n; i++)
            append_bounded(buf, sizeof(buf), a.s);
        return py_str(buf);
    }
    double x = py_num(a), y = py_num(b);
    int both_int = a.kind != 2 && b.kind != 2;
    switch (op) {
    case '+': return both_int ? py_int((long long)(x + y)) : py_float(x + y);
    case '-': return both_int ? py_int((long long)(x - y)) : py_float(x - y);
    case '*': return both_int ? py_int((long long)(x * y)) : py_float(x * y);
    case '/':
        if (y == 0) { py_error_line(ps->line, "division by zero"); return py_none(); }
        return py_float(x / y);
    case 'f':                   /* // */
        if (y == 0) { py_error_line(ps->line, "division by zero"); return py_none(); }
        return py_int((long long)(x / y));
    case '%': {
        long long xi = (long long)x, yi = (long long)y;
        if (yi == 0) { py_error_line(ps->line, "modulo by zero"); return py_none(); }
        long long r = xi % yi;
        if (r != 0 && ((r < 0) != (yi < 0)))
            r += yi;
        return py_int(r);
    }
    }
    return py_none();
}
static py_val py_parse_term(py_parser *ps)
{
    py_val v = py_parse_factor(ps);
    for (;;) {
        if (py_match(ps, "//"))
            v = py_arith(v, py_parse_factor(ps), 'f', ps);
        else if (py_match(ps, "*"))
            v = py_arith(v, py_parse_factor(ps), '*', ps);
        else if (py_match(ps, "/"))
            v = py_arith(v, py_parse_factor(ps), '/', ps);
        else if (py_match(ps, "%"))
            v = py_arith(v, py_parse_factor(ps), '%', ps);
        else
            break;
    }
    return v;
}
static py_val py_parse_arith(py_parser *ps)
{
    py_val v = py_parse_term(ps);
    for (;;) {
        if (py_match(ps, "+"))
            v = py_arith(v, py_parse_term(ps), '+', ps);
        else if (py_match(ps, "-"))
            v = py_arith(v, py_parse_term(ps), '-', ps);
        else
            break;
    }
    return v;
}
static py_val py_parse_compare(py_parser *ps)
{
    py_val v = py_parse_arith(ps);
    for (;;) {
        const char *ops[] = {"==", "!=", "<=", ">=", "<", ">", NULL};
        int matched = -1;
        for (int i = 0; ops[i]; i++) {
            const char *save = ps->p;
            if (py_match(ps, ops[i])) {
                matched = i;
                break;
            }
            ps->p = save;
        }
        if (matched < 0 && py_match(ps, "in")) {
            py_val rhs = py_parse_arith(ps);
            int found = 0;
            if (rhs.kind == 4) {
                for (int i = 0; i < g_py_lists[rhs.list_id].count; i++) {
                    py_val item = g_py_lists[rhs.list_id].items[i];
                    if (item.kind == 3 && v.kind == 3 &&
                        seq(item.s, v.s))
                        found = 1;
                    else if (py_num(item) == py_num(v) &&
                             item.kind != 3 && v.kind != 3)
                        found = 1;
                }
            } else if (rhs.kind == 3 && v.kind == 3) {
                /* substring */
                int nl = slen(v.s), hl = slen(rhs.s);
                for (int i = 0; i + nl <= hl && !found; i++) {
                    int same = 1;
                    for (int j = 0; j < nl; j++)
                        if (rhs.s[i + j] != v.s[j])
                            same = 0;
                    if (same)
                        found = 1;
                }
            }
            v = py_bool(found);
            continue;
        }
        if (matched < 0)
            break;
        py_val rhs = py_parse_arith(ps);
        int cmp;
        if (v.kind == 3 && rhs.kind == 3) {
            int i = 0;
            while (v.s[i] && rhs.s[i] && v.s[i] == rhs.s[i])
                i++;
            cmp = v.s[i] < rhs.s[i] ? -1 : v.s[i] > rhs.s[i] ? 1 : 0;
        } else {
            double x = py_num(v), y = py_num(rhs);
            cmp = x < y ? -1 : x > y ? 1 : 0;
        }
        int result = matched == 0 ? cmp == 0 : matched == 1 ? cmp != 0
                     : matched == 2 ? cmp <= 0 : matched == 3 ? cmp >= 0
                     : matched == 4 ? cmp < 0 : cmp > 0;
        v = py_bool(result);
    }
    return v;
}
static py_val py_parse_expr(py_parser *ps)
{
    py_val v = py_parse_compare(ps);
    {
        const char *save = ps->p;
        if (py_match(ps, "if")) {
            py_val cond = py_parse_compare(ps);
            if (py_match(ps, "else")) {
                py_val other = py_parse_expr(ps);
                return py_truthy(cond) ? v : other;
            }
            ps->p = save;
        }
    }
    for (;;) {
        if (py_match(ps, "and")) {
            py_val rhs = py_parse_compare(ps);
            v = py_truthy(v) ? rhs : v;
        } else if (py_match(ps, "or")) {
            py_val rhs = py_parse_compare(ps);
            v = py_truthy(v) ? v : rhs;
        } else
            break;
    }
    return v;
}
static py_val py_eval_str(const char *expr, int line)
{
    py_parser ps = {expr, line};
    return py_parse_expr(&ps);
}
static py_val py_call_builtin(const char *name, py_val *args, int argc,
                              py_parser *ps)
{
    if (seq(name, "print")) {
        char out[512];
        out[0] = 0;
        for (int i = 0; i < argc; i++) {
            if (i)
                append_bounded(out, sizeof(out), " ");
            char s[256];
            py_to_str(args[i], s, sizeof(s));
            append_bounded(out, sizeof(out), s);
        }
        /* print_line caps at LINE_LEN; split long output */
        char *p = out;
        while (slen(p) >= LINE_LEN) {
            char chunk[LINE_LEN];
            for (int i = 0; i < LINE_LEN - 1; i++)
                chunk[i] = p[i];
            chunk[LINE_LEN - 1] = 0;
            print_line(chunk);
            p += LINE_LEN - 1;
        }
        print_line(p);
        return py_none();
    }
    if (seq(name, "len")) {
        if (argc && args[0].kind == 4)
            return py_int(g_py_lists[args[0].list_id].count);
        if (argc && args[0].kind == 3)
            return py_int(slen(args[0].s));
        return py_int(0);
    }
    if (seq(name, "str")) {
        char s[192];
        py_to_str(argc ? args[0] : py_none(), s, sizeof(s));
        return py_str(s);
    }
    if (seq(name, "int")) {
        if (argc && args[0].kind == 3) {
            long long n = 0;
            int neg = 0;
            const char *p = args[0].s;
            while (*p == ' ') p++;
            if (*p == '-') { neg = 1; p++; }
            while (*p >= '0' && *p <= '9')
                n = n * 10 + (*p++ - '0');
            return py_int(neg ? -n : n);
        }
        return py_int(argc ? (long long)py_num(args[0]) : 0);
    }
    if (seq(name, "float")) {
        if (argc && args[0].kind == 3) {
            py_parser sub = {args[0].s, ps->line};
            return py_float(py_num(py_parse_atom(&sub)));
        }
        return py_float(argc ? py_num(args[0]) : 0);
    }
    if (seq(name, "abs"))
        return argc && args[0].kind == 2
                   ? py_float(args[0].f < 0 ? -args[0].f : args[0].f)
                   : py_int(argc && py_num(args[0]) < 0
                                ? -(long long)py_num(args[0])
                                : (long long)py_num(args[0]));
    if (seq(name, "min") || seq(name, "max")) {
        int want_min = seq(name, "min");
        py_val best = argc ? args[0] : py_none();
        if (argc == 1 && args[0].kind == 4) {
            py_list *l = &g_py_lists[args[0].list_id];
            best = l->count ? l->items[0] : py_none();
            for (int i = 1; i < l->count; i++)
                if (want_min ? py_num(l->items[i]) < py_num(best)
                             : py_num(l->items[i]) > py_num(best))
                    best = l->items[i];
            return best;
        }
        for (int i = 1; i < argc; i++)
            if (want_min ? py_num(args[i]) < py_num(best)
                         : py_num(args[i]) > py_num(best))
                best = args[i];
        return best;
    }
    if (seq(name, "sum")) {
        double total = 0;
        int is_float = 0;
        if (argc && args[0].kind == 4) {
            py_list *l = &g_py_lists[args[0].list_id];
            for (int i = 0; i < l->count; i++) {
                total += py_num(l->items[i]);
                if (l->items[i].kind == 2)
                    is_float = 1;
            }
        }
        return is_float ? py_float(total) : py_int((long long)total);
    }
    if (seq(name, "range")) {
        long long start = 0, stop = 0, step = 1;
        if (argc == 1) stop = (long long)py_num(args[0]);
        else if (argc >= 2) {
            start = (long long)py_num(args[0]);
            stop = (long long)py_num(args[1]);
            if (argc >= 3)
                step = (long long)py_num(args[2]);
        }
        int id = py_new_list();
        if (step == 0) step = 1;
        for (long long i = start;
             step > 0 ? i < stop : i > stop; i += step) {
            if (g_py_lists[id].count >= 128)
                break;
            g_py_lists[id].items[g_py_lists[id].count++] = py_int(i);
        }
        py_val v = py_none();
        v.kind = 4;
        v.list_id = id;
        return v;
    }
    if (seq(name, "sorted") || seq(name, "reversed")) {
        if (!argc || args[0].kind != 4)
            return py_none();
        int id = py_new_list();
        py_list *src = &g_py_lists[args[0].list_id];
        for (int i = 0; i < src->count; i++)
            g_py_lists[id].items[g_py_lists[id].count++] = src->items[i];
        if (seq(name, "reversed")) {
            for (int i = 0, j = g_py_lists[id].count - 1; i < j; i++, j--) {
                py_val tmp = g_py_lists[id].items[i];
                g_py_lists[id].items[i] = g_py_lists[id].items[j];
                g_py_lists[id].items[j] = tmp;
            }
        } else {
            for (int i = 0; i < g_py_lists[id].count; i++)
                for (int j = i + 1; j < g_py_lists[id].count; j++)
                    if (py_num(g_py_lists[id].items[j]) <
                        py_num(g_py_lists[id].items[i])) {
                        py_val tmp = g_py_lists[id].items[i];
                        g_py_lists[id].items[i] = g_py_lists[id].items[j];
                        g_py_lists[id].items[j] = tmp;
                    }
        }
        py_val v = py_none();
        v.kind = 4;
        v.list_id = id;
        return v;
    }
    if (seq(name, "list")) {
        if (argc && args[0].kind == 4)
            return args[0];
        int id = py_new_list();
        py_val v = py_none();
        v.kind = 4;
        v.list_id = id;
        return v;
    }
    if (seq(name, "round")) {
        double x = argc ? py_num(args[0]) : 0;
        return py_int((long long)(x >= 0 ? x + 0.5 : x - 0.5));
    }
    if (seq(name, "open")) {
        /* open(path).read() handled via method.read on path string */
        return argc ? args[0] : py_str("");
    }
    if (starts(name, "method.")) {
        const char *m = name + 7;
        py_val recv = args[0];
        if (seq(m, "append")) {
            if (recv.kind == 4 && argc >= 2 &&
                g_py_lists[recv.list_id].count < 128)
                g_py_lists[recv.list_id]
                    .items[g_py_lists[recv.list_id].count++] = args[1];
            return py_none();
        }
        if (seq(m, "upper") || seq(m, "lower") || seq(m, "strip")) {
            char buf[192];
            copy_bounded(buf, sizeof(buf), recv.s);
            if (seq(m, "strip")) {
                int start = 0;
                while (buf[start] == ' ' || buf[start] == '\n' ||
                       buf[start] == '\t')
                    start++;
                int end = slen(buf);
                while (end > start && (buf[end - 1] == ' ' ||
                                       buf[end - 1] == '\n'))
                    buf[--end] = 0;
                return py_str(buf + start);
            }
            for (int i = 0; buf[i]; i++) {
                if (seq(m, "upper") && buf[i] >= 'a' && buf[i] <= 'z')
                    buf[i] = (char)(buf[i] - 32);
                if (seq(m, "lower") && buf[i] >= 'A' && buf[i] <= 'Z')
                    buf[i] = (char)(buf[i] + 32);
            }
            return py_str(buf);
        }
        if (seq(m, "split")) {
            int id = py_new_list();
            char sep = argc >= 2 && args[1].s[0] ? args[1].s[0] : ' ';
            const char *p = recv.s;
            while (*p) {
                while (*p == sep)
                    p++;
                if (!*p)
                    break;
                char word[96];
                int wi = 0;
                while (*p && *p != sep && wi < 95)
                    word[wi++] = *p++;
                word[wi] = 0;
                if (g_py_lists[id].count < 128)
                    g_py_lists[id].items[g_py_lists[id].count++] =
                        py_str(word);
            }
            py_val v = py_none();
            v.kind = 4;
            v.list_id = id;
            return v;
        }
        if (seq(m, "join")) {
            char buf[192];
            buf[0] = 0;
            if (argc >= 2 && args[1].kind == 4) {
                py_list *l = &g_py_lists[args[1].list_id];
                for (int i = 0; i < l->count; i++) {
                    if (i)
                        append_bounded(buf, sizeof(buf), recv.s);
                    char s[192];
                    py_to_str(l->items[i], s, sizeof(s));
                    append_bounded(buf, sizeof(buf), s);
                }
            }
            return py_str(buf);
        }
        if (seq(m, "replace")) {
            char buf[192];
            buf[0] = 0;
            if (argc >= 3) {
                const char *from = args[1].s;
                int fl = slen(from);
                const char *p = recv.s;
                while (*p) {
                    int match = fl > 0;
                    for (int i = 0; i < fl; i++)
                        if (p[i] != from[i])
                            match = 0;
                    if (match) {
                        append_bounded(buf, sizeof(buf), args[2].s);
                        p += fl;
                    } else {
                        char ch[2] = {*p++, 0};
                        append_bounded(buf, sizeof(buf), ch);
                    }
                }
            }
            return py_str(buf);
        }
        if (seq(m, "startswith"))
            return py_bool(argc >= 2 && starts(recv.s, args[1].s));
        if (seq(m, "endswith")) {
            if (argc < 2)
                return py_bool(0);
            int rl = slen(recv.s), sl = slen(args[1].s);
            return py_bool(rl >= sl && seq(recv.s + rl - sl, args[1].s));
        }
        if (seq(m, "read")) {
            int node = fs_resolve(recv.s);
            if (node < 0 || g_nodes[node].is_dir)
                return py_str("");
            return py_str(g_nodes[node].content);
        }
        if (seq(m, "write")) {
            return py_none();
        }
        py_error_line(ps->line, "unknown method");
        return py_none();
    }
    if (seq(name, "massango.version"))
        return py_str("MASSANGO OS");
    if (seq(name, "massango.beep")) {
        int freq = argc >= 1 ? (int)py_num(args[0]) : 880;
        int ms = argc >= 2 ? (int)py_num(args[1]) : 300;
        return py_bool(hda_beep(freq, ms));
    }
    py_error_line(ps->line, "unknown function");
    return py_none();
}
static py_val py_call_function(py_func *fn, py_val *args, int argc)
{
    /* save shadowed vars */
    py_var saved[8];
    int saved_exists[8];
    for (int i = 0; i < fn->param_count && i < 8; i++) {
        py_val *v = py_lookup(fn->params[i]);
        saved_exists[i] = v != NULL;
        if (v) {
            copy_bounded(saved[i].name, 32, fn->params[i]);
            saved[i].val = *v;
        }
        py_set(fn->params[i], i < argc ? args[i] : py_none());
    }
    int saved_flow = g_py_flow;
    g_py_flow = 0;
    py_exec_block(fn->body_start, fn->body_end, fn->body_indent);
    py_val result = g_py_flow == 3 ? g_py_return : py_none();
    g_py_flow = saved_flow;
    for (int i = 0; i < fn->param_count && i < 8; i++)
        if (saved_exists[i])
            py_set(saved[i].name, saved[i].val);
    return result;
}
static int py_block_end(int start, int end, int indent)
{
    int i = start;
    while (i < end) {
        if (g_py_lines[i][0] && g_py_indent[i] < indent)
            break;
        i++;
    }
    return i;
}
static int py_exec_block(int start, int end, int indent)
{
    int i = start;
    while (i < end && !g_py_error) {
        char *line = g_py_lines[i];
        if (!line[0] || g_py_indent[i] < indent) {
            i++;
            continue;
        }
        if (g_py_indent[i] > indent) {
            i++;                /* stray indent: skip */
            continue;
        }
        if (starts(line, "def ")) {
            /* register function, skip body */
            if (g_py_func_count < 64) {
                py_func *fn = &g_py_funcs[g_py_func_count];
                const char *p = line + 4;
                int ni = 0;
                while (*p && *p != '(' && *p != ' ' && ni < 31)
                    fn->name[ni++] = *p++;
                fn->name[ni] = 0;
                fn->param_count = 0;
                while (*p && *p != '(')
                    p++;
                if (*p == '(')
                    p++;
                while (*p && *p != ')') {
                    while (*p == ' ' || *p == ',')
                        p++;
                    if (*p == ')')
                        break;
                    int pi = 0;
                    while (*p && *p != ',' && *p != ')' && *p != '=' &&
                           *p != ' ' && pi < 31)
                        fn->params[fn->param_count][pi++] = *p++;
                    fn->params[fn->param_count][pi] = 0;
                    if (pi > 0 && fn->param_count < 8)
                        fn->param_count++;
                    while (*p && *p != ',' && *p != ')')
                        p++;
                }
                int body_indent = indent + 1;
                if (i + 1 < end && g_py_lines[i + 1][0])
                    body_indent = g_py_indent[i + 1];
                fn->body_start = i + 1;
                fn->body_indent = body_indent;
                fn->body_end = py_block_end(i + 1, end, body_indent);
                g_py_func_count++;
                i = fn->body_end;
                continue;
            }
            i++;
            continue;
        }
        if (starts(line, "if ") || starts(line, "if(")) {
            int body_indent = i + 1 < end ? g_py_indent[i + 1] : indent + 1;
            int body_end = py_block_end(i + 1, end, body_indent);
            char cond[PY_LINE_LEN];
            copy_bounded(cond, sizeof(cond), line + 3);
            int cl = slen(cond);
            while (cl > 0 && (cond[cl - 1] == ':' || cond[cl - 1] == ' '))
                cond[--cl] = 0;
            int taken = py_truthy(py_eval_str(cond, i));
            if (taken)
                py_exec_block(i + 1, body_end, body_indent);
            i = body_end;
            /* elif/else chain */
            while (i < end && g_py_indent[i] == indent &&
                   (starts(g_py_lines[i], "elif ") ||
                    starts(g_py_lines[i], "else"))) {
                int is_else = starts(g_py_lines[i], "else");
                int b_indent = i + 1 < end ? g_py_indent[i + 1]
                                           : indent + 1;
                int b_end = py_block_end(i + 1, end, b_indent);
                if (!taken) {
                    if (is_else) {
                        py_exec_block(i + 1, b_end, b_indent);
                        taken = 1;
                    } else {
                        char c2[PY_LINE_LEN];
                        copy_bounded(c2, sizeof(c2),
                                     g_py_lines[i] + 5);
                        int l2 = slen(c2);
                        while (l2 > 0 && (c2[l2 - 1] == ':' ||
                                          c2[l2 - 1] == ' '))
                            c2[--l2] = 0;
                        if (py_truthy(py_eval_str(c2, i))) {
                            py_exec_block(i + 1, b_end, b_indent);
                            taken = 1;
                        }
                    }
                }
                i = b_end;
            }
            if (g_py_flow)
                return i;
            continue;
        }
        if (starts(line, "while ")) {
            int body_indent = i + 1 < end ? g_py_indent[i + 1] : indent + 1;
            int body_end = py_block_end(i + 1, end, body_indent);
            char cond[PY_LINE_LEN];
            copy_bounded(cond, sizeof(cond), line + 6);
            int cl = slen(cond);
            while (cl > 0 && (cond[cl - 1] == ':' || cond[cl - 1] == ' '))
                cond[--cl] = 0;
            int guard = 0;
            while (py_truthy(py_eval_str(cond, i)) && !g_py_error &&
                   guard++ < 100000) {
                py_exec_block(i + 1, body_end, body_indent);
                if (g_py_flow == 1) { g_py_flow = 0; break; }
                if (g_py_flow == 2) { g_py_flow = 0; continue; }
                if (g_py_flow == 3)
                    return body_end;
            }
            i = body_end;
            continue;
        }
        if (starts(line, "for ")) {
            int body_indent = i + 1 < end ? g_py_indent[i + 1] : indent + 1;
            int body_end = py_block_end(i + 1, end, body_indent);
            /* for NAME in EXPR: */
            const char *p = line + 4;
            char var_name[32];
            int vi = 0;
            while (*p && *p != ' ' && vi < 31)
                var_name[vi++] = *p++;
            var_name[vi] = 0;
            while (*p == ' ')
                p++;
            if (starts(p, "in "))
                p += 3;
            char expr[PY_LINE_LEN];
            copy_bounded(expr, sizeof(expr), p);
            int el = slen(expr);
            while (el > 0 && (expr[el - 1] == ':' || expr[el - 1] == ' '))
                expr[--el] = 0;
            py_val iterable = py_eval_str(expr, i);
            if (iterable.kind == 4) {
                py_list items = g_py_lists[iterable.list_id];
                for (int k = 0; k < items.count && !g_py_error; k++) {
                    py_set(var_name, items.items[k]);
                    py_exec_block(i + 1, body_end, body_indent);
                    if (g_py_flow == 1) { g_py_flow = 0; break; }
                    if (g_py_flow == 2) { g_py_flow = 0; continue; }
                    if (g_py_flow == 3)
                        return body_end;
                }
            } else if (iterable.kind == 3) {
                for (int k = 0; iterable.s[k] && !g_py_error; k++) {
                    char ch[2] = {iterable.s[k], 0};
                    py_set(var_name, py_str(ch));
                    py_exec_block(i + 1, body_end, body_indent);
                    if (g_py_flow == 1) { g_py_flow = 0; break; }
                    if (g_py_flow == 2) { g_py_flow = 0; continue; }
                    if (g_py_flow == 3)
                        return body_end;
                }
            }
            i = body_end;
            continue;
        }
        if (seq(line, "break")) { g_py_flow = 1; return i + 1; }
        if (seq(line, "continue")) { g_py_flow = 2; return i + 1; }
        if (seq(line, "pass") || starts(line, "import ") ||
            starts(line, "from ")) {
            i++;
            continue;
        }
        if (starts(line, "return")) {
            const char *expr = line + 6;
            while (*expr == ' ')
                expr++;
            g_py_return = *expr ? py_eval_str(expr, i) : py_none();
            g_py_flow = 3;
            return i + 1;
        }
        /* assignment? NAME = / += / -= / *= / index assign */
        {
            const char *p = line;
            char name[32];
            int ni = 0;
            while ((*p >= 'a' && *p <= 'z') ||
                   (*p >= 'A' && *p <= 'Z') || *p == '_') {
                if (ni < 31)
                    name[ni++] = *p;
                p++;
            }
            name[ni] = 0;
            const char *q = p;
            while (*q == ' ')
                q++;
            if (name[0] && *q == '[') {
                /* list index assignment */
                py_val *target = py_lookup(name);
                const char *close = q;
                while (*close && *close != ']')
                    close++;
                if (target && target->kind == 4 && *close == ']') {
                    char idx_expr[64];
                    int n = (int)(close - q - 1);
                    if (n > 63) n = 63;
                    for (int k = 0; k < n; k++)
                        idx_expr[k] = q[1 + k];
                    idx_expr[n] = 0;
                    long long idx =
                        (long long)py_num(py_eval_str(idx_expr, i));
                    const char *eq = close + 1;
                    while (*eq == ' ')
                        eq++;
                    if (*eq == '=' && eq[1] != '=') {
                        py_val val = py_eval_str(eq + 1, i);
                        py_list *l = &g_py_lists[target->list_id];
                        if (idx >= 0 && idx < l->count)
                            l->items[idx] = val;
                        i++;
                        continue;
                    }
                }
            }
            if (name[0] && (*q == '=' || *q == '+' || *q == '-' ||
                            *q == '*') &&
                !(q[0] == '=' && q[1] == '=')) {
                char op = *q;
                const char *expr = q + 1;
                if (op != '=') {
                    if (expr[0] != '=') {
                        /* not an assignment */
                        goto expression;
                    }
                    expr++;
                }
                py_val val = py_eval_str(expr, i);
                if (op != '=') {
                    py_val *cur = py_lookup(name);
                    py_parser dummy = {"", i};
                    val = py_arith(cur ? *cur : py_int(0), val, op,
                                   &dummy);
                }
                py_set(name, val);
                i++;
                continue;
            }
        }
    expression:
        py_eval_str(line, i);
        i++;
    }
    return i;
}
static int py_run_source(const char *source)
{
    g_py_var_count = 0;
    g_py_func_count = 0;
    g_py_list_count = 0;
    g_py_error = 0;
    g_py_flow = 0;
    g_py_line_count = 0;
    const char *p = source;
    while (*p && g_py_line_count < PY_MAX_LINES) {
        int indent = 0;
        while (*p == ' ') {
            indent++;
            p++;
        }
        while (*p == '\t') {
            indent += 4;
            p++;
        }
        char *line = g_py_lines[g_py_line_count];
        int li = 0;
        int in_str = 0;
        char quote = 0;
        while (*p && *p != '\n' && li < PY_LINE_LEN - 1) {
            if (in_str) {
                if (*p == quote)
                    in_str = 0;
            } else if (*p == '\'' || *p == '"') {
                in_str = 1;
                quote = *p;
            } else if (*p == '#') {
                while (*p && *p != '\n')
                    p++;
                break;
            }
            line[li++] = *p++;
        }
        while (*p && *p != '\n')
            p++;
        if (*p == '\n')
            p++;
        while (li > 0 && (line[li - 1] == ' ' || line[li - 1] == '\r' ||
                          line[li - 1] == ';'))
            li--;
        line[li] = 0;
        g_py_indent[g_py_line_count] = indent;
        g_py_line_count++;
    }
    py_exec_block(0, g_py_line_count, 0);
    return !g_py_error;
}
static void do_python(const char *arg)
{
    g_py_argc = 0;
    if (!arg[0]) {
        print_line("Python (MASSANGO pylite subset)");
        print_line("usage: python file.py [args] | python -c \"code\"");
        print_line("try:   python -c \"print(sum(range(1, 101)))\"");
        return;
    }
    if (starts(arg, "-c ")) {
        const char *code = arg + 3;
        char buf[512];
        copy_bounded(buf, sizeof(buf), code);
        int len = slen(buf);
        if (len >= 2 && (buf[0] == '"' || buf[0] == '\'') &&
            buf[len - 1] == buf[0]) {
            buf[len - 1] = 0;
            py_run_source(buf + 1);
        } else {
            py_run_source(buf);
        }
        return;
    }
    /* file + args */
    char path[96];
    int pi = 0;
    const char *p = arg;
    while (*p && *p != ' ' && pi < 95)
        path[pi++] = *p++;
    path[pi] = 0;
    copy_bounded(g_py_argv[g_py_argc++], 96, path);
    while (*p && g_py_argc < 8) {
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        int ai = 0;
        while (*p && *p != ' ' && ai < 95)
            g_py_argv[g_py_argc][ai++] = *p++;
        g_py_argv[g_py_argc][ai] = 0;
        g_py_argc++;
    }
    int node = fs_resolve(path);
    if (node < 0 || g_nodes[node].is_dir) {
        print_error("python", path, "No such file");
        return;
    }
    static char source[NODE_CONTENT_LEN];
    copy_bounded(source, sizeof(source), g_nodes[node].content);
    py_run_source(source);
}

/* --- mpacman: MASSANGO package manager ---------------------------------
 * pacman-style commands over a plain static HTTP(S) repository.
 * The repo is just files on any web server the user controls:
 *   <repo>/index.txt        lines: name version file description...
 *   <repo>/<file>           a Python script (installed to /usr/bin)
 * Built-in packages work with no server at all. Repo URL lives in
 * /etc/mpacman.conf (first non-comment line). */
static const char *g_builtin_pkgs[][4] = {
    {"hello", "1.0",
     "# hello - first MASSANGO package\n"
     "print('hello from MASSANGO OS')\n"
     "for i in range(1, 6):\n"
     "    print(i, i * i)\n",
     "greeting + squares demo"},
    {"atx-boundary", "1.0",
     "# atx-boundary: episode boundary calculator\n"
     "# usage: atx-boundary <total_minutes> <episodes>\n"
     "import sys\n"
     "total = float(sys.argv[1]) if len(sys.argv) > 1 else 288.0\n"
     "eps = int(sys.argv[2]) if len(sys.argv) > 2 else 12\n"
     "per = total / eps\n"
     "print('total', total, 'min /', eps, 'episodes =', per, 'min each')\n"
     "for ep in range(1, eps + 1):\n"
     "    start = (ep - 1) * per\n"
     "    h = int(start // 60)\n"
     "    m = start - h * 60\n"
     "    print('E' + str(ep), 'start', h, 'h', round(m * 10) / 10, 'min')\n",
     "AT-X episode boundary times"},
    {"sysinfo", "1.0",
     "# sysinfo\n"
     "print('MASSANGO OS')\n"
     "print('python: pylite subset, embedded')\n"
     "print('packages: mpacman (pacman -Ss)')\n",
     "system information"},
    {"fizzbuzz", "1.0",
     "for i in range(1, 31):\n"
     "    s = ''\n"
     "    if i % 3 == 0:\n"
     "        s = s + 'Fizz'\n"
     "    if i % 5 == 0:\n"
     "        s = s + 'Buzz'\n"
     "    print(s if s else i)\n",
     "classic demo"},
};
#define BUILTIN_PKG_COUNT 4

static int fs_ensure_dir(const char *path)
{
    int node = fs_resolve(path);
    if (node >= 0)
        return node;
    char name[NODE_NAME_LEN];
    int parent = fs_resolve_parent(path, name, sizeof(name));
    if (parent < 0)
        return -1;
    /* parent may itself need creating (one level of recursion) */
    if (!g_nodes[parent].is_dir)
        return -1;
    return fs_add(parent, name, 1, NULL);
}
static int fs_write_file(const char *path, const char *content)
{
    int node = fs_resolve(path);
    if (node < 0) {
        char name[NODE_NAME_LEN];
        int parent = fs_resolve_parent(path, name, sizeof(name));
        if (parent < 0)
            return 0;
        node = fs_add(parent, name, 0, content);
        return node >= 0;
    }
    if (g_nodes[node].is_dir)
        return 0;
    copy_bounded(g_nodes[node].content, NODE_CONTENT_LEN, content);
    return 1;
}
static void mpacman_ensure_dirs(void)
{
    fs_ensure_dir("/usr");
    fs_ensure_dir("/usr/bin");
    fs_ensure_dir("/etc");
    fs_ensure_dir("/var");
    fs_ensure_dir("/var/lib");
    fs_ensure_dir("/var/lib/mpacman");
    if (fs_resolve("/etc/mpacman.conf") < 0)
        fs_write_file("/etc/mpacman.conf",
                      "# mpacman repository (static HTTP/HTTPS server)\n"
                      "# Put your server URL here, e.g.:\n"
                      "# https://example.com/massango-repo\n"
                      "builtin\n");
}
static void mpacman_repo_url(char *out, int cap)
{
    copy_bounded(out, cap, "builtin");
    int node = fs_resolve("/etc/mpacman.conf");
    if (node < 0 || g_nodes[node].is_dir)
        return;
    const char *p = g_nodes[node].content;
    while (*p) {
        while (*p == ' ' || *p == '\n' || *p == '\r')
            p++;
        if (*p == '#') {
            while (*p && *p != '\n')
                p++;
            continue;
        }
        int i = 0;
        while (*p && *p != '\n' && *p != ' ' && i < cap - 1)
            out[i++] = *p++;
        out[i] = 0;
        if (i > 0) {
            while (i > 0 && out[i - 1] == '/')
                out[--i] = 0;
            return;
        }
        break;
    }
}
static void mpacman_db_record(const char *name, const char *version)
{
    static char db[4096];
    db[0] = 0;
    int node = fs_resolve("/var/lib/mpacman/local");
    if (node >= 0 && !g_nodes[node].is_dir) {
        /* keep other lines */
        const char *p = g_nodes[node].content;
        while (*p) {
            const char *line_start = p;
            while (*p && *p != '\n')
                p++;
            int len = (int)(p - line_start);
            char line[128];
            if (len > 127) len = 127;
            for (int i = 0; i < len; i++)
                line[i] = line_start[i];
            line[len] = 0;
            if (*p == '\n')
                p++;
            /* skip same package */
            int same = 1;
            int nl = slen(name);
            for (int i = 0; i < nl; i++)
                if (line[i] != name[i])
                    same = 0;
            if (same && line[nl] == ' ')
                continue;
            if (line[0]) {
                append_bounded(db, sizeof(db), line);
                append_bounded(db, sizeof(db), "\n");
            }
        }
    }
    append_bounded(db, sizeof(db), name);
    append_bounded(db, sizeof(db), " ");
    append_bounded(db, sizeof(db), version);
    append_bounded(db, sizeof(db), "\n");
    fs_write_file("/var/lib/mpacman/local", db);
}
static void do_pacman(const char *arg)
{
    mpacman_ensure_dirs();
    char repo[160];
    mpacman_repo_url(repo, sizeof(repo));
    int is_builtin = seq(repo, "builtin");
    if (starts(arg, "-Syu") || starts(arg, "-Syyu") || seq(arg, "-Sy")) {
        print_line(":: Synchronizing package databases...");
        if (is_builtin) {
            print_line(" builtin is up to date (no server configured)");
            print_line(" edit /etc/mpacman.conf to add your repo server");
        } else {
            char url[224];
            copy_bounded(url, sizeof(url), repo);
            append_bounded(url, sizeof(url), "/index.txt");
            char line[LINE_LEN];
            scopy(line, " downloading ");
            sappend(line, url);
            print_line(line);
            static char index_copy[8192];
            int len = fetch_url_raw(url, index_copy, sizeof(index_copy));
            if (len > 0) {
                fs_write_file("/var/lib/mpacman/sync", index_copy);
                print_line(" massango repo synced");
            } else {
                print_line("error: failed to sync (check network/repo)");
                return;
            }
        }
        print_line(":: Starting full system upgrade...");
        print_line(" there is nothing to do");
        return;
    }
    if (starts(arg, "-Ss")) {
        const char *query = arg + 3;
        while (*query == ' ')
            query++;
        for (int i = 0; i < BUILTIN_PKG_COUNT; i++) {
            if (query[0] && !starts(g_builtin_pkgs[i][0], query))
                continue;
            char line[LINE_LEN];
            scopy(line, "builtin/");
            sappend(line, g_builtin_pkgs[i][0]);
            sappend(line, " ");
            sappend(line, g_builtin_pkgs[i][1]);
            print_line(line);
            scopy(line, "    ");
            sappend(line, g_builtin_pkgs[i][3]);
            print_line(line);
        }
        int sync_node = fs_resolve("/var/lib/mpacman/sync");
        if (sync_node >= 0 && !g_nodes[sync_node].is_dir) {
            const char *p = g_nodes[sync_node].content;
            while (*p) {
                char line[LINE_LEN];
                int li = 0;
                while (*p && *p != '\n' && li < LINE_LEN - 1)
                    line[li++] = *p++;
                line[li] = 0;
                if (*p == '\n')
                    p++;
                if (line[0]) {
                    char out[LINE_LEN];
                    scopy(out, "massango/");
                    sappend(out, line);
                    print_line(out);
                }
            }
        }
        return;
    }
    if (starts(arg, "-S ")) {
        const char *name = arg + 3;
        while (*name == ' ')
            name++;
        char pkg[64];
        int pi = 0;
        while (name[pi] && name[pi] != ' ' && pi < 63) {
            pkg[pi] = name[pi];
            pi++;
        }
        pkg[pi] = 0;
        /* builtin first */
        for (int i = 0; i < BUILTIN_PKG_COUNT; i++) {
            if (!seq(g_builtin_pkgs[i][0], pkg))
                continue;
            char line[LINE_LEN];
            scopy(line, ":: Installing ");
            sappend(line, pkg);
            sappend(line, " ");
            sappend(line, g_builtin_pkgs[i][1]);
            sappend(line, " (builtin)...");
            print_line(line);
            char path[96];
            copy_bounded(path, sizeof(path), "/usr/bin/");
            append_bounded(path, sizeof(path), pkg);
            if (!fs_write_file(path, g_builtin_pkgs[i][2])) {
                print_line("error: filesystem full");
                return;
            }
            mpacman_db_record(pkg, g_builtin_pkgs[i][1]);
            fs_save_if_changed();
            scopy(line, "installed. run it: ");
            sappend(line, pkg);
            print_line(line);
            return;
        }
        /* repo package: look in sync index */
        int sync_node = fs_resolve("/var/lib/mpacman/sync");
        if (!is_builtin && sync_node >= 0 &&
            !g_nodes[sync_node].is_dir) {
            const char *p = g_nodes[sync_node].content;
            while (*p) {
                char line[256];
                int li = 0;
                while (*p && *p != '\n' && li < 255)
                    line[li++] = *p++;
                line[li] = 0;
                if (*p == '\n')
                    p++;
                /* name version file description */
                char fields[3][96];
                int fi = 0;
                const char *q = line;
                for (int f = 0; f < 3; f++) {
                    while (*q == ' ')
                        q++;
                    int n = 0;
                    while (*q && *q != ' ' && n < 95)
                        fields[f][n++] = *q++;
                    fields[f][n] = 0;
                    fi = f;
                }
                (void)fi;
                if (!seq(fields[0], pkg))
                    continue;
                char url[256];
                copy_bounded(url, sizeof(url), repo);
                append_bounded(url, sizeof(url), "/");
                append_bounded(url, sizeof(url), fields[2]);
                char msg[LINE_LEN];
                scopy(msg, ":: Downloading ");
                sappend(msg, pkg);
                sappend(msg, " ");
                sappend(msg, fields[1]);
                sappend(msg, "...");
                print_line(msg);
                static char script[NODE_CONTENT_LEN];
                int len = fetch_url_raw(url, script, sizeof(script));
                if (len <= 0) {
                    print_line("error: download failed");
                    return;
                }
                char path[96];
                copy_bounded(path, sizeof(path), "/usr/bin/");
                append_bounded(path, sizeof(path), pkg);
                if (!fs_write_file(path, script)) {
                    print_line("error: filesystem full");
                    return;
                }
                mpacman_db_record(pkg, fields[1]);
                fs_save_if_changed();
                scopy(msg, "installed. run it: ");
                sappend(msg, pkg);
                print_line(msg);
                return;
            }
        }
        char line[LINE_LEN];
        scopy(line, "error: target not found: ");
        sappend(line, pkg);
        print_line(line);
        print_line("hint: pacman -Ss lists packages; -Syu syncs repo");
        return;
    }
    if (seq(arg, "-Q") || starts(arg, "-Q ")) {
        int node = fs_resolve("/var/lib/mpacman/local");
        if (node < 0 || g_nodes[node].is_dir ||
            !g_nodes[node].content[0]) {
            print_line("no packages installed yet (pacman -S hello)");
            return;
        }
        const char *p = g_nodes[node].content;
        while (*p) {
            char line[LINE_LEN];
            int li = 0;
            while (*p && *p != '\n' && li < LINE_LEN - 1)
                line[li++] = *p++;
            line[li] = 0;
            if (*p == '\n')
                p++;
            if (line[0])
                print_line(line);
        }
        return;
    }
    if (starts(arg, "-R ")) {
        const char *name = arg + 3;
        while (*name == ' ')
            name++;
        char path[96];
        copy_bounded(path, sizeof(path), "/usr/bin/");
        append_bounded(path, sizeof(path), name);
        int node = fs_resolve(path);
        if (node < 0) {
            print_line("error: package not installed");
            return;
        }
        g_nodes[node].used = 0;
        g_nodes[node].name[0] = 0;
        g_nodes[node].content[0] = 0;
        fs_save_if_changed();
        char line[LINE_LEN];
        scopy(line, "removed ");
        sappend(line, name);
        print_line(line);
        return;
    }
    print_line("mpacman - MASSANGO package manager");
    print_line("usage: pacman -Syu | -Ss [query] | -S <pkg> | -Q | -R <pkg>");
    print_line("repo: edit /etc/mpacman.conf (your static web server)");
}

/* Run an installed /usr/bin script by name. Returns 1 if found. */
static int run_installed_script(const char *cmd, const char *arg)
{
    char path[96];
    copy_bounded(path, sizeof(path), "/usr/bin/");
    append_bounded(path, sizeof(path), cmd);
    int node = fs_resolve(path);
    if (node < 0 || g_nodes[node].is_dir)
        return 0;
    g_py_argc = 0;
    copy_bounded(g_py_argv[g_py_argc++], 96, cmd);
    const char *p = arg;
    while (*p && g_py_argc < 8) {
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        int ai = 0;
        while (*p && *p != ' ' && ai < 95)
            g_py_argv[g_py_argc][ai++] = *p++;
        g_py_argv[g_py_argc][ai] = 0;
        g_py_argc++;
    }
    static char source[NODE_CONTENT_LEN];
    copy_bounded(source, sizeof(source), g_nodes[node].content);
    py_run_source(source);
    return 1;
}

/* --- device drivers: xHCI USB, Intel HDA audio ---------------------------
 * Staged drivers: xHCI port/hotplug layer and HDA controller/codec layer
 * are real register-level code. Full USB device enumeration (slots,
 * endpoints, HID/mass-storage classes) and HDA stream playback are the
 * next stages; the firmware still owns input devices, so we deliberately
 * do not reset the xHCI controller out from under it. */
static volatile u32 *g_xhci_op;
static int g_xhci_ports;
static u32 g_usb_port_state[32];
static int g_usb_ready;

static int xhci_init(void)
{
    if (g_usb_ready)
        return 1;
    for (int bus = 0; bus < 256; bus++)
        for (int dev = 0; dev < 32; dev++)
            for (int fn = 0; fn < 8; fn++) {
                u32 class_rev = pci_read32(bus, dev, fn, 8);
                if ((class_rev >> 8) != 0x0c0330)
                    continue;
                u32 bar_lo = pci_read32(bus, dev, fn, 0x10);
                u32 bar_hi = pci_read32(bus, dev, fn, 0x14);
                u64 bar = ((u64)bar_hi << 32) | (bar_lo & ~0xfu);
                if (!bar)
                    return 0;
                u32 command = pci_read32(bus, dev, fn, 4);
                pci_write32(bus, dev, fn, 4, command | 0x06);
                volatile u32 *cap = (volatile u32 *)(u64)bar;
                int cap_len = cap[0] & 0xff;
                u32 hcs1 = cap[1];
                g_xhci_ports = (hcs1 >> 24) & 0xff;
                if (g_xhci_ports > 32)
                    g_xhci_ports = 32;
                g_xhci_op = (volatile u32 *)((u8 *)(u64)bar + cap_len);
                for (int i = 0; i < g_xhci_ports; i++)
                    g_usb_port_state[i] =
                        g_xhci_op[(0x400 + i * 16) / 4] & 0x01;
                g_usb_ready = 1;
                return 1;
            }
    return 0;
}

static const char *usb_speed_name(int speed)
{
    switch (speed) {
    case 1: return "full-speed 12M";
    case 2: return "low-speed 1.5M";
    case 3: return "high-speed 480M";
    case 4: return "super-speed 5G";
    case 5: return "super-speed+ 10G";
    default: return "unknown speed";
    }
}

static void do_usb(void)
{
    if (!xhci_init()) {
        print_line("usb: no xHCI controller found");
        return;
    }
    char line[LINE_LEN];
    scopy(line, "usb: xHCI ports ");
    fmt_num(line, LINE_LEN, g_xhci_ports);
    sappend(line, "  hotplug polling on");
    print_line(line);
    for (int i = 0; i < g_xhci_ports; i++) {
        u32 portsc = g_xhci_op[(0x400 + i * 16) / 4];
        if (!(portsc & 0x01))
            continue;
        scopy(line, "  port ");
        fmt_num(line, LINE_LEN, i + 1);
        sappend(line, ": connected ");
        sappend(line, usb_speed_name((portsc >> 10) & 0x0f));
        sappend(line, (portsc & 0x02) ? " enabled" : " not enabled");
        print_line(line);
    }
}

static int usb_mouse_init(void);
static int g_usb_mouse_ready_fwd;
#define g_usb_mouse_ready g_usb_mouse_ready_fwd
/* Called from the shell loop: plug-and-play / hotplug events. */
static void usb_hotplug_poll(void)
{
    if (!g_usb_ready)
        return;
    for (int i = 0; i < g_xhci_ports; i++) {
        u32 portsc = g_xhci_op[(0x400 + i * 16) / 4];
        u32 connected = portsc & 0x01;
        if (connected != g_usb_port_state[i]) {
            g_usb_port_state[i] = connected;
            char line[LINE_LEN];
            scopy(line, "usb: port ");
            fmt_num(line, LINE_LEN, i + 1);
            sappend(line, connected ? " device connected " :
                                      " device disconnected");
            if (connected)
                sappend(line, usb_speed_name((portsc >> 10) & 0x0f));
            print_line(line);
            if (g_graphics)
                render_shell_content(g_input);
            /* A device plugged in after boot is most likely the
             * wireless receiver: take over xHCI and enumerate it
             * without making the user run `usbmouse`. */
            if (connected && !g_usb_mouse_ready)
                usb_mouse_init();
        }
    }
}

static void mouse_queue_move(int dx, int dy);
/* --- xHCI host controller + USB HID boot mouse -------------------------
 * Takes over the xHCI controller (firmware USB input stops; PS/2
 * keyboard/mouse keep working), enumerates connected ports, and
 * drives a HID boot-protocol mouse - including wireless USB
 * receivers, which present as composite HID devices. */
static volatile u32 *g_xhci_cap;
static volatile u32 *g_xhci_rt;
static volatile u32 *g_xhci_db;
static int g_xhci_ctx_size;
static int g_xhci_max_slots;
typedef struct {
    u8 *base;
    int count;
    int enqueue;
    int cycle;
} xhci_ring;
static xhci_ring g_xhci_cmd_ring;
static u8 *g_xhci_event_ring;
static int g_xhci_event_dequeue;
static int g_xhci_event_cycle;
static u64 *g_xhci_dcbaa;
static int g_xhci_running;
static int g_usb_mouse_slot;
static int g_usb_mouse_ep;              /* endpoint index (DCI) */
static xhci_ring g_usb_mouse_ring;
static u8 *g_usb_mouse_buf;
static int g_usb_left, g_usb_right;
static int g_usb_frac_x, g_usb_frac_y;
static char g_xhci_log[128];

static u32 xhci_op_read(int reg) { return g_xhci_op[reg / 4]; }
static void xhci_op_write(int reg, u32 v) { g_xhci_op[reg / 4] = v; }
static void xhci_log(const char *msg)
{
    copy_bounded(g_xhci_log, sizeof(g_xhci_log), msg);
    print_line(msg);
    /* print_line only buffers; render+present NOW so that if the
     * next xHCI step freezes the machine, the last stage reached
     * is actually on screen for a photo. */
    if (g_graphics) {
        render_shell_content(g_input);
        present();
    }
}
static void trb_write(u8 *ring, int idx, u64 param, u32 status, u32 control)
{
    u64 *t = (u64 *)(ring + idx * 16);
    t[0] = param;
    t[1] = ((u64)control << 32) | status;
}
static void ring_push(xhci_ring *r, u64 param, u32 status, u32 control)
{
    control = (control & ~1u) | (u32)r->cycle;
    trb_write(r->base, r->enqueue, param, status, control);
    r->enqueue++;
    if (r->enqueue >= r->count - 1) {
        /* Link TRB back to start, toggle cycle */
        trb_write(r->base, r->count - 1, (u64)r->base, 0,
                  (6u << 10) | (1u << 1) | (u32)r->cycle);
        r->enqueue = 0;
        r->cycle ^= 1;
    }
}
static int ring_init(xhci_ring *r, int count)
{
    r->base = alloc_dma(count * 16);
    if (!r->base)
        return 0;
    r->count = count;
    r->enqueue = 0;
    r->cycle = 1;
    return 1;
}
/* Poll one event. Returns type or 0. */
static int xhci_poll_event(u64 *param, u32 *status, u32 *control)
{
    u64 *t = (u64 *)(g_xhci_event_ring + g_xhci_event_dequeue * 16);
    u32 ctrl = (u32)(t[1] >> 32);
    if ((ctrl & 1) != (u32)g_xhci_event_cycle)
        return 0;
    *param = t[0];
    *status = (u32)t[1];
    *control = ctrl;
    g_xhci_event_dequeue++;
    if (g_xhci_event_dequeue >= 256) {
        g_xhci_event_dequeue = 0;
        g_xhci_event_cycle ^= 1;
    }
    /* ERDP with event handler busy clear */
    volatile u32 *iman = g_xhci_rt + 0x20 / 4;
    (void)iman;
    u64 erdp = (u64)(g_xhci_event_ring + g_xhci_event_dequeue * 16);
    g_xhci_rt[(0x20 + 0x18) / 4] = (u32)erdp | (1u << 3);
    g_xhci_rt[(0x20 + 0x1c) / 4] = (u32)(erdp >> 32);
    return (ctrl >> 10) & 0x3f;
}
static int xhci_wait_event(int want_type, int slot, int ep,
                           u32 *status_out, int timeout_ms)
{
    for (int waited = 0; waited < timeout_ms; waited++) {
        u64 param;
        u32 status, control;
        int type = xhci_poll_event(&param, &status, &control);
        if (!type) {
            stall_ms(1);
            continue;
        }
        int ev_slot = (control >> 24) & 0xff;
        int ev_ep = (control >> 16) & 0x1f;
        if (type == want_type && (slot < 0 || ev_slot == slot) &&
            (ep < 0 || ev_ep == ep)) {
            if (status_out)
                *status_out = status;
            return ev_slot;
        }
        /* port status change etc: ignore */
    }
    return -1;
}
static int xhci_command(u32 type, u64 param, int slot, u32 extra,
                        u32 *status_out)
{
    ring_push(&g_xhci_cmd_ring, param, 0,
              (type << 10) | extra | ((u32)slot << 24));
    g_xhci_db[0] = 0;
    u32 status = 0;
    int ev_slot = xhci_wait_event(33, -1, -1, &status, 1000);
    if (ev_slot < 0)
        return -1;
    if (status_out)
        *status_out = status;
    int code = (status >> 24) & 0xff;
    if (code != 1)
        return -code;
    return ev_slot;
}
static int xhci_control_transfer(int slot, xhci_ring *ep0,
                                 u8 bm_request, u8 b_request,
                                 u16 w_value, u16 w_index,
                                 u8 *buf, int len, int dir_in)
{
    u64 setup = (u64)bm_request | ((u64)b_request << 8) |
                ((u64)w_value << 16) | ((u64)w_index << 32) |
                ((u64)(u16)len << 48);
    int trt = len == 0 ? 0 : dir_in ? 3 : 2;
    ring_push(ep0, setup, 8,
              (2u << 10) | (1u << 6) | ((u32)trt << 16));
    if (len > 0)
        /* ISP+IOC on the data stage: without it only the status event
         * arrives (residual 0) and short reads look like full reads. */
        ring_push(ep0, (u64)buf, (u32)len,
                  (3u << 10) | (1u << 5) | (1u << 2) |
                  (dir_in ? (1u << 16) : 0));
    /* Status stage DIR: IN when there is no data stage or data was OUT */
    ring_push(ep0, 0, 0,
              (4u << 10) | (1u << 5) |
              ((len == 0 || !dir_in) ? (1u << 16) : 0));
    g_xhci_db[slot] = 1;
    /* Collect data-stage and status-stage events; the data event's
     * residual gives the real byte count. */
    int data_residual = 0, data_code = 1, status_code = -1;
    for (int ev = 0; ev < 2; ev++) {
        u32 status = 0;
        if (xhci_wait_event(32, slot, 1, &status, 1000) < 0)
            return -1;
        int code = (status >> 24) & 0xff;
        if (len > 0 && ev == 0 && (code == 1 || code == 13)) {
            data_code = code;
            data_residual = (int)(status & 0xffffff);
            continue;
        }
        status_code = code;
        break;
    }
    if (status_code != 1 && status_code != 13)
        return -status_code;
    if (data_code != 1 && data_code != 13)
        return -data_code;
    return len - data_residual;
}
static u32 *ctx_at(u8 *base, int index)
{
    return (u32 *)(base + index * g_xhci_ctx_size);
}
static int xhci_enumerate_port(int port)
{
    u32 portsc = xhci_op_read(0x400 + port * 16);
    if (!(portsc & 0x01))
        return 0;
    {
        char line[128];
        scopy(line, "usb: port ");
        fmt_num(line, sizeof(line), port + 1);
        sappend(line, " connected, resetting...");
        xhci_log(line);
    }
    /* Reset port */
    u32 write = (portsc & ~0x00fe01ffu) | (1u << 4) | (1u << 9);
    xhci_op_write(0x400 + port * 16, write);
    int enabled = 0;
    for (int i = 0; i < 500; i++) {
        portsc = xhci_op_read(0x400 + port * 16);
        if (portsc & 0x02) {
            enabled = 1;
            break;
        }
        stall_ms(1);
    }
    if (!enabled) {
        char line[128];
        scopy(line, "usb: port ");
        fmt_num(line, sizeof(line), port + 1);
        sappend(line, " reset failed");
        xhci_log(line);
        return 0;
    }
    /* clear change bits */
    xhci_op_write(0x400 + port * 16,
                  (portsc & ~0x00fe01ffu) | 0x00fe0000u | (1u << 9));
    int speed = (portsc >> 10) & 0x0f;
    {
        char line[128];
        scopy(line, "usb: port ");
        fmt_num(line, sizeof(line), port + 1);
        sappend(line, " enabled ");
        sappend(line, usb_speed_name(speed));
        sappend(line, ", enable slot...");
        xhci_log(line);
    }
    int slot = xhci_command(9, 0, 0, 0, NULL);   /* Enable Slot */
    if (slot <= 0) {
        xhci_log("usb: enable slot failed");
        return 0;
    }
    int ctx = g_xhci_ctx_size;
    u8 *input = alloc_dma(ctx * 34);
    u8 *device = alloc_dma(ctx * 33);
    xhci_ring ep0;
    if (!input || !device || !ring_init(&ep0, 64))
        return 0;
    g_xhci_dcbaa[slot] = (u64)device;
    int max_packet = speed == 2 ? 8 : speed == 4 ? 512 : 64;
    /* Input context: add slot + EP0 */
    u32 *icc = ctx_at(input, 0);
    icc[1] = (1u << 0) | (1u << 1);
    u32 *slot_ctx = ctx_at(input, 1);
    slot_ctx[0] = ((u32)speed << 20) | (1u << 27);
    slot_ctx[1] = ((u32)(port + 1) << 16);
    u32 *ep0_ctx = ctx_at(input, 2);
    ep0_ctx[1] = (3u << 1) | (4u << 3) | ((u32)max_packet << 16);
    *(u64 *)(ep0_ctx + 2) = (u64)ep0.base | 1;
    ep0_ctx[4] = 8;
    int rc = xhci_command(11, (u64)input, slot, 0, NULL);
    if (rc < 0) {
        char line[128];
        scopy(line, "usb: address device failed code ");
        fmt_num(line, sizeof(line), -rc);
        xhci_log(line);
        return 0;
    }
    static u8 desc[512];
    int n = xhci_control_transfer(slot, &ep0, 0x80, 6, 0x0100, 0,
                                  desc, 18, 1);
    if (n < 18) {
        xhci_log("usb: device descriptor failed");
        return 0;
    }
    /* Full-speed devices may have EP0 MPS 8/16/32, not the guessed 64:
     * correct the context or every later descriptor truncates. */
    if (speed == 1 && desc[7] != 0 && desc[7] != max_packet) {
        for (int i = 0; i < ctx * 34; i++)
            input[i] = 0;
        icc = ctx_at(input, 0);
        icc[1] = (1u << 1);             /* evaluate EP0 only */
        ep0_ctx = ctx_at(input, 2);
        ep0_ctx[1] = (3u << 1) | (4u << 3) | ((u32)desc[7] << 16);
        *(u64 *)(ep0_ctx + 2) = (u64)ep0.base | 1;
        ep0_ctx[4] = 8;
        xhci_command(13, (u64)input, slot, 0, NULL);  /* Evaluate Context */
    }
    int vid = desc[8] | (desc[9] << 8);
    int pid = desc[10] | (desc[11] << 8);
    n = xhci_control_transfer(slot, &ep0, 0x80, 6, 0x0200, 0,
                              desc, 9, 1);
    if (n < 9)
        return 0;
    int total_len = desc[2] | (desc[3] << 8);
    if (total_len > (int)sizeof(desc))
        total_len = sizeof(desc);
    n = xhci_control_transfer(slot, &ep0, 0x80, 6, 0x0200, 0,
                              desc, total_len, 1);
    if (n < 9)
        return 0;
    int config_value = desc[5];
    /* Parse interfaces/endpoints for a HID boot mouse */
    int mouse_iface = -1, mouse_ep_addr = 0, mouse_ep_mps = 0;
    int mouse_interval = 10;
    int hid_ifaces[8], hid_eps[8], hid_mps[8], hid_int[8], hid_count = 0;
    int cur_iface = -1, cur_class = 0, cur_sub = 0, cur_proto = 0;
    int first_class = -1;
    for (int i = 0; i + 2 <= n;) {
        int dlen = desc[i];
        int dtype = desc[i + 1];
        if (dlen < 2 || i + dlen > n)
            break;
        if (dtype == 4 && dlen >= 9) {
            cur_iface = desc[i + 2];
            cur_class = desc[i + 5];
            if (first_class < 0)
                first_class = cur_class;
            cur_sub = desc[i + 6];
            cur_proto = desc[i + 7];
        } else if (dtype == 5 && dlen >= 7) {
            int addr = desc[i + 2];
            int attr = desc[i + 3];
            int mps = desc[i + 4] | (desc[i + 5] << 8);
            int interval = desc[i + 6];
            if ((addr & 0x80) && (attr & 3) == 3 && cur_class == 3) {
                if (cur_sub == 1 && cur_proto == 2 &&
                    mouse_iface < 0) {
                    mouse_iface = cur_iface;
                    mouse_ep_addr = addr;
                    mouse_ep_mps = mps;
                    mouse_interval = interval;
                } else if (hid_count < 8) {
                    hid_ifaces[hid_count] = cur_iface;
                    hid_eps[hid_count] = addr;
                    hid_mps[hid_count] = mps;
                    hid_int[hid_count] = interval;
                    hid_count++;
                }
            }
        }
        i += dlen;
    }
    if (mouse_iface < 0 && hid_count == 0) {
        /* No HID interface at all (e.g. the boot USB stick, mass
         * storage class 8): do not SET_CONFIGURATION or probe it -
         * just skip this port cleanly. */
        char line[128];
        scopy(line, "usb: port ");
        fmt_num(line, sizeof(line), port + 1);
        sappend(line, " device ");
        fmt_hex(line, sizeof(line), vid, 4);
        sappend(line, ":");
        fmt_hex(line, sizeof(line), pid, 4);
        sappend(line, " class ");
        fmt_num(line, sizeof(line), first_class);
        sappend(line, " not HID - skipped");
        xhci_log(line);
        return 0;
    }
    if (mouse_iface < 0) {
        /* A composite receiver's HID interfaces include keyboard,
         * consumer control, etc. Check each report descriptor for
         * a mouse usage (page 1, usage 2) until one matches. The
         * config must be set before report descriptors read on
         * some receivers, so set it first. */
        xhci_control_transfer(slot, &ep0, 0x00, 9,
                              (u16)config_value, 0, NULL, 0, 0);
        for (int h = 0; h < hid_count && mouse_iface < 0; h++) {
            static u8 report[512];
            int rn = xhci_control_transfer(
                slot, &ep0, 0x81, 6, 0x2200, (u16)hid_ifaces[h],
                report, (int)sizeof(report), 1);
            if (rn < 0) {
                xhci_command(14, 0, slot, (1u << 16), NULL);
                continue;
            }
            for (int i = 0; i + 3 < rn; i++) {
                int usage_page = report[i] == 0x05 &&
                                 report[i + 1] == 0x01;
                int usage = (report[i + 2] == 0x09 &&
                             report[i + 3] == 0x02) ||
                            (report[i + 2] == 0x0a &&
                             report[i + 3] == 0x02 &&
                             report[i + 4] == 0x00);
                if (usage_page && usage) {
                    mouse_iface = hid_ifaces[h];
                    mouse_ep_addr = hid_eps[h];
                    mouse_ep_mps = hid_mps[h];
                    mouse_interval = hid_int[h];
                    break;
                }
            }
        }
    }
    char line[128];
    scopy(line, "usb: port ");
    fmt_num(line, sizeof(line), port + 1);
    sappend(line, " device ");
    fmt_hex(line, sizeof(line), vid, 4);
    sappend(line, ":");
    fmt_hex(line, sizeof(line), pid, 4);
    sappend(line, mouse_iface >= 0 ? " HID mouse" : " (not a mouse)");
    xhci_log(line);
    if (mouse_iface < 0)
        return 0;
    xhci_control_transfer(slot, &ep0, 0x00, 9, (u16)config_value, 0,
                          NULL, 0, 0);
    /* SET_PROTOCOL boot, SET_IDLE 0 (may stall on report-only mice) */
    if (xhci_control_transfer(slot, &ep0, 0x21, 0x0b, 0,
                              (u16)mouse_iface, NULL, 0, 0) < 0)
        /* Stalled EP0 stays halted in the xHC until Reset Endpoint;
         * without this every later control transfer times out. */
        xhci_command(14, 0, slot, (1u << 16), NULL);
    if (xhci_control_transfer(slot, &ep0, 0x21, 0x0a, 0,
                              (u16)mouse_iface, NULL, 0, 0) < 0)
        xhci_command(14, 0, slot, (1u << 16), NULL);
    int ep_num = mouse_ep_addr & 0x0f;
    int dci = ep_num * 2 + 1;           /* IN endpoint */
    if (!ring_init(&g_usb_mouse_ring, 64))
        return 0;
    g_usb_mouse_buf = alloc_dma(64);
    if (!g_usb_mouse_buf)
        return 0;
    for (int i = 0; i < ctx * 34; i++)
        input[i] = 0;
    icc = ctx_at(input, 0);
    icc[1] = (1u << 0) | (1u << dci);
    slot_ctx = ctx_at(input, 1);
    slot_ctx[0] = ((u32)speed << 20) | ((u32)dci << 27);
    slot_ctx[1] = ((u32)(port + 1) << 16);
    u32 *ep_ctx = ctx_at(input, 1 + dci);
    int interval;
    if (speed == 3 || speed == 4) {
        interval = mouse_interval > 0 ? mouse_interval - 1 : 3;
        if (interval > 15) interval = 15;
    } else {
        /* FS/LS interval is in ms; xHCI wants 2^n * 125us */
        interval = 3;
        int ms = mouse_interval > 0 ? mouse_interval : 10;
        while ((1 << interval) * 125 < ms * 1000 && interval < 10)
            interval++;
    }
    ep_ctx[0] = ((u32)interval << 16);
    ep_ctx[1] = (3u << 1) | (7u << 3) |
                ((u32)(mouse_ep_mps & 0x7ff) << 16);
    *(u64 *)(ep_ctx + 2) = (u64)g_usb_mouse_ring.base | 1;
    ep_ctx[4] = 8 | ((u32)(mouse_ep_mps & 0x7ff) << 16);  /* avg TRB + max ESIT */
    rc = xhci_command(12, (u64)input, slot, 0, NULL);
    if (rc < 0) {
        scopy(line, "usb: configure endpoint failed code ");
        fmt_num(line, sizeof(line), -rc);
        xhci_log(line);
        return 0;
    }
    g_usb_mouse_slot = slot;
    g_usb_mouse_ep = dci;
    g_usb_mouse_ready = 1;
    /* Queue first interrupt transfer */
    ring_push(&g_usb_mouse_ring, (u64)g_usb_mouse_buf, 8,
              (1u << 10) | (1u << 5));
    g_xhci_db[slot] = (u32)dci;
    xhci_log("usb: HID mouse ready (receiver supported)");
    return 1;
}
static int usb_mouse_init(void)
{
    if (g_usb_mouse_ready)
        return 1;
    if (g_xhci_running) {
        for (int port = 0; port < g_xhci_ports; port++)
            if (xhci_enumerate_port(port))
                return 1;
        return 0;
    }
    /* Find controller */
    u64 bar = 0;
    for (int bus = 0; bus < 256 && !bar; bus++)
        for (int dev = 0; dev < 32 && !bar; dev++)
            for (int fn = 0; fn < 8; fn++) {
                u32 class_rev = pci_read32(bus, dev, fn, 8);
                if ((class_rev >> 8) != 0x0c0330)
                    continue;
                u32 bar_lo = pci_read32(bus, dev, fn, 0x10);
                u32 bar_hi = pci_read32(bus, dev, fn, 0x14);
                bar = ((u64)bar_hi << 32) | (bar_lo & ~0xfu);
                u32 command = pci_read32(bus, dev, fn, 4);
                pci_write32(bus, dev, fn, 4, command | 0x06);
                break;
            }
    if (!bar) {
        xhci_log("usb: no xHCI controller");
        return 0;
    }
    xhci_log("usb: xHCI found, claiming ownership...");
    g_xhci_cap = (volatile u32 *)(u64)bar;
    int cap_len = g_xhci_cap[0] & 0xff;
    g_xhci_op = (volatile u32 *)((u8 *)(u64)bar + cap_len);
    u32 hcs1 = g_xhci_cap[1];
    u32 hcs2 = g_xhci_cap[2];
    u32 hcc1 = g_xhci_cap[4];
    g_xhci_ports = (hcs1 >> 24) & 0xff;
    if (g_xhci_ports > 32)
        g_xhci_ports = 32;
    g_xhci_max_slots = hcs1 & 0xff;
    g_xhci_ctx_size = (hcc1 & (1u << 2)) ? 64 : 32;
    g_xhci_db = (volatile u32 *)((u8 *)(u64)bar + (g_xhci_cap[5] & ~3u));
    g_xhci_rt = (volatile u32 *)((u8 *)(u64)bar + (g_xhci_cap[6] & ~0x1fu));
    /* Legacy support semaphore: claim OS ownership. Bounded walk:
     * a malformed/cyclic capability list must not hang here. */
    int ecp = (hcc1 >> 16) & 0xffff;
    for (int ecp_steps = 0; ecp && ecp_steps < 64; ecp_steps++) {
        volatile u32 *ext = (volatile u32 *)((u8 *)(u64)bar + ecp * 4);
        if ((ext[0] & 0xff) == 1) {
            ext[0] |= (1u << 24);
            for (int i = 0; i < 500 && (ext[0] & (1u << 16)); i++)
                stall_ms(1);
            break;
        }
        int next = (ext[0] >> 8) & 0xff;
        if (!next)
            break;
        ecp += next;
    }
    /* Taking over the controller kills firmware access to the boot
     * USB stick (FS.DAT auto-save) and any firmware USB keyboard.
     * Flush pending filesystem changes first, then mark storage
     * RAM-only for this boot so later saves do not hang. */
    xhci_log("usb: ownership claimed, halting controller...");
    fs_save_if_changed();
    g_usb_takeover = 1;
    g_storage_persistent = 0;
    /* Stop + reset; bail out (firmware input still alive) on timeout */
    xhci_op_write(0x00, xhci_op_read(0x00) & ~1u);
    int halted = 0;
    for (int i = 0; i < 500; i++) {
        if (xhci_op_read(0x04) & 1) { halted = 1; break; }
        stall_ms(1);
    }
    if (!halted) {
        xhci_log("usb: xHCI halt timeout");
        return 0;
    }
    xhci_log("usb: halted, resetting controller...");
    xhci_op_write(0x00, xhci_op_read(0x00) | (1u << 1));
    for (int i = 0; i < 500 && (xhci_op_read(0x00) & (1u << 1)); i++)
        stall_ms(1);
    for (int i = 0; i < 500 && (xhci_op_read(0x04) & (1u << 11)); i++)
        stall_ms(1);
    if ((xhci_op_read(0x00) & (1u << 1)) ||
        (xhci_op_read(0x04) & (1u << 11))) {
        xhci_log("usb: xHCI reset timeout");
        return 0;
    }
    xhci_log("usb: reset done, setting up rings...");
    /* DCBAA + scratchpad */
    int slots = g_xhci_max_slots > 64 ? 64 : g_xhci_max_slots;
    g_xhci_dcbaa = (u64 *)alloc_dma(4096);
    if (!g_xhci_dcbaa)
        return 0;
    int scratch = ((hcs2 >> 21) & 0x1f) | (((hcs2 >> 27) & 0x1f) << 5);
    if (scratch > 0) {
        u64 *scratch_array = (u64 *)alloc_dma(4096);
        if (scratch_array) {
            for (int i = 0; i < scratch && i < 512; i++) {
                u8 *page = alloc_dma(4096);
                scratch_array[i] = (u64)page;
            }
            g_xhci_dcbaa[0] = (u64)scratch_array;
        }
    }
    if (!ring_init(&g_xhci_cmd_ring, 256))
        return 0;
    g_xhci_event_ring = alloc_dma(256 * 16);
    u64 *erst = (u64 *)alloc_dma(4096);
    if (!g_xhci_event_ring || !erst)
        return 0;
    erst[0] = (u64)g_xhci_event_ring;
    erst[1] = 256;
    g_xhci_event_dequeue = 0;
    g_xhci_event_cycle = 1;
    xhci_op_write(0x38, (u32)slots);            /* CONFIG */
    xhci_op_write(0x14, 0);                     /* DNCTRL: no device notifications (event ring is polled) */
    xhci_op_write(0x30, (u32)(u64)g_xhci_dcbaa);
    xhci_op_write(0x34, (u32)((u64)g_xhci_dcbaa >> 32));
    xhci_op_write(0x18, (u32)(u64)g_xhci_cmd_ring.base | 1);
    xhci_op_write(0x1c, (u32)((u64)g_xhci_cmd_ring.base >> 32));
    /* Interrupter 0 (polled, no IRQ) */
    g_xhci_rt[(0x20 + 0x08) / 4] = 1;           /* ERSTSZ */
    g_xhci_rt[(0x20 + 0x10) / 4] = (u32)(u64)erst;
    g_xhci_rt[(0x20 + 0x14) / 4] = (u32)((u64)erst >> 32);
    g_xhci_rt[(0x20 + 0x18) / 4] =
        (u32)(u64)g_xhci_event_ring | (1u << 3);
    g_xhci_rt[(0x20 + 0x1c) / 4] =
        (u32)((u64)g_xhci_event_ring >> 32);
    g_xhci_rt[0x20 / 4] = 0;                    /* IMAN: no interrupt */
    xhci_log("usb: starting controller...");
    /* Run */
    xhci_op_write(0x00, xhci_op_read(0x00) | 1u);
    for (int i = 0; i < 500 && (xhci_op_read(0x04) & 1); i++)
        stall_ms(1);
    g_xhci_running = 1;
    g_usb_ready = 1;
    for (int i = 0; i < g_xhci_ports; i++)
        g_usb_port_state[i] =
            xhci_op_read(0x400 + i * 16) & 0x01;
    stall_ms(100);
    xhci_log("usb: controller running, enumerating ports...");
    for (int port = 0; port < g_xhci_ports; port++)
        if (xhci_enumerate_port(port))
            return 1;
    xhci_log("usb: no HID mouse found on xHCI ports");
    return 0;
}
static void usb_mouse_poll(int *wheel)
{
    if (!g_usb_mouse_ready)
        return;
    u64 param;
    u32 status, control;
    int type;
    while ((type = xhci_poll_event(&param, &status, &control)) != 0) {
        int ev_slot = (control >> 24) & 0xff;
        int ev_ep = (control >> 16) & 0x1f;
        if (type == 32 && ev_slot == g_usb_mouse_slot &&
            ev_ep == g_usb_mouse_ep) {
            int code = (status >> 24) & 0xff;
            int remaining = (int)(status & 0xffffff);
            int got = 8 - remaining;
            if ((code == 1 || code == 13) && got >= 3) {
                u8 *r = g_usb_mouse_buf;
                int off = 0;
                /* Some receivers prefix a report ID in report mode */
                if (got >= 5 && (r[0] == 1 || r[0] == 2) &&
                    (r[1] & 0xf8) == 0)
                    off = 1;
                g_usb_left = r[off] & 0x01;
                g_usb_right = (r[off] >> 1) & 0x01;
                int dx = (signed char)r[off + 1];
                int dy = (signed char)r[off + 2];
                if (got >= off + 4)
                    *wheel += (signed char)r[off + 3];
                if (dx || dy) {
                    g_usb_frac_x += dx;
                    g_usb_frac_y += dy;
                    int move_x = g_usb_frac_x / g_mouse_sens;
                    int move_y = g_usb_frac_y / g_mouse_sens;
                    g_usb_frac_x %= g_mouse_sens;
                    g_usb_frac_y %= g_mouse_sens;
                    if (move_x || move_y)
                        mouse_queue_move(move_x, move_y);
                }
            }
            if (code != 1 && code != 13) {
                /* Halted endpoint never runs a re-armed TRB: reset it
                 * (and clear the device halt) before re-arming. */
                xhci_command(14, 0, g_usb_mouse_slot,
                             ((u32)g_usb_mouse_ep << 16), NULL);
            }
            ring_push(&g_usb_mouse_ring, (u64)g_usb_mouse_buf, 8,
                      (1u << 10) | (1u << 5));
            g_xhci_db[g_usb_mouse_slot] = (u32)g_usb_mouse_ep;
        }
    }
}

/* Intel High Definition Audio */
static volatile u32 *g_hda_mmio;
static u32 *g_hda_corb, *g_hda_rirb;
static int g_hda_ready, g_hda_codecs;
static u16 g_hda_corb_wp, g_hda_rirb_rp;
static int g_hda_corb_mask = 0xff, g_hda_rirb_mask = 0xff;

static int hda_init(void)
{
    if (g_hda_ready)
        return 1;
    for (int bus = 0; bus < 256; bus++)
        for (int dev = 0; dev < 32; dev++)
            for (int fn = 0; fn < 8; fn++) {
                u32 class_rev = pci_read32(bus, dev, fn, 8);
                if ((class_rev >> 8) != 0x040300)
                    continue;
                u32 bar_lo = pci_read32(bus, dev, fn, 0x10);
                u32 bar_hi = pci_read32(bus, dev, fn, 0x14);
                u64 bar = ((u64)bar_hi << 32) | (bar_lo & ~0xfu);
                if (!bar)
                    return 0;
                u32 command = pci_read32(bus, dev, fn, 4);
                pci_write32(bus, dev, fn, 4, command | 0x07);
                g_hda_mmio = (volatile u32 *)(u64)bar;
                /* Controller reset via GCTL.CRST */
                g_hda_mmio[0x08 / 4] &= ~0x01u;
                stall_ms(2);
                g_hda_mmio[0x08 / 4] |= 0x01u;
                for (int t = 0; t < 100; t++) {
                    if (g_hda_mmio[0x08 / 4] & 0x01)
                        break;
                    stall_ms(1);
                }
                /* STATESTS (0x0e, 16-bit): codecs report presence here
                 * shortly after CRST. Reading it as a u32 index would
                 * land on WAKEEN (0x0c) and always see zero codecs. */
                /* Accumulate for 50ms: an HDMI codec can report before
                 * the analog codec, and breaking on the first non-zero
                 * value would lose the speaker codec for good. */
                g_hda_codecs = 0;
                for (int t = 0; t < 50; t++) {
                    g_hda_codecs |=
                        *(volatile u16 *)((u8 *)g_hda_mmio + 0x0e);
                    stall_ms(1);
                }
                *(volatile u16 *)((u8 *)g_hda_mmio + 0x0e) =
                    (u16)g_hda_codecs;  /* clear STATESTS bits */
                /* CORB/RIRB rings, 256 entries */
                g_hda_corb = (u32 *)alloc_dma(256 * 4);
                g_hda_rirb = (u32 *)alloc_dma(256 * 8);
                if (!g_hda_corb || !g_hda_rirb)
                    return 0;
                g_hda_mmio[0x40 / 4] = (u32)(u64)g_hda_corb;
                g_hda_mmio[0x44 / 4] = (u32)((u64)g_hda_corb >> 32);
                g_hda_mmio[0x50 / 4] = (u32)(u64)g_hda_rirb;
                g_hda_mmio[0x54 / 4] = (u32)((u64)g_hda_rirb >> 32);
                /* Ring sizes from capability bits (not every controller
                 * supports 256): cap bit6=256, bit5=16, bit4=2. */
                {
                    volatile u8 *cs =
                        (volatile u8 *)g_hda_mmio + 0x4e;
                    volatile u8 *rs =
                        (volatile u8 *)g_hda_mmio + 0x5e;
                    int ccap = (*cs >> 4) & 0xf;
                    int rcap = (*rs >> 4) & 0xf;
                    int ccode = (ccap & 4) ? 2 : (ccap & 2) ? 1 : 0;
                    int rcode = (rcap & 4) ? 2 : (rcap & 2) ? 1 : 0;
                    g_hda_corb_mask = ccode == 2 ? 0xff :
                                      ccode == 1 ? 0x0f : 0x01;
                    g_hda_rirb_mask = rcode == 2 ? 0xff :
                                      rcode == 1 ? 0x0f : 0x01;
                    *cs = (u8)((*cs & 0xf0) | ccode);
                    *rs = (u8)((*rs & 0xf0) | rcode);
                }
                *(volatile u16 *)((u8 *)g_hda_mmio + 0x4a) = 0x8000; /* CORBRP reset */
                stall_ms(1);
                *(volatile u16 *)((u8 *)g_hda_mmio + 0x4a) = 0;
                *(volatile u16 *)((u8 *)g_hda_mmio + 0x58) = 0x8000; /* RIRBWP reset (0x58, not RINTCNT 0x5a) */
                g_hda_corb_wp = 0;
                g_hda_rirb_rp = 0;
                *(volatile u8 *)((u8 *)g_hda_mmio + 0x4c) = 0x02; /* CORB run */
                *(volatile u8 *)((u8 *)g_hda_mmio + 0x5c) = 0x02; /* RIRB run */
                g_hda_ready = 1;
                return 1;
            }
    return 0;
}

static int hda_verb(int codec, int node, int verb, int payload, u32 *response)
{
    if (!hda_init())
        return 0;
    u32 cmd;
    if (verb < 0x10)
        cmd = ((u32)codec << 28) | ((u32)node << 20) |
              ((u32)verb << 16) | (u32)(payload & 0xffff);
    else
        cmd = ((u32)codec << 28) | ((u32)node << 20) |
              ((u32)verb << 8) | (u32)(payload & 0xff);
    g_hda_corb_wp = (g_hda_corb_wp + 1) & g_hda_corb_mask;
    g_hda_corb[g_hda_corb_wp] = cmd;
    __asm__ volatile("mfence" ::: "memory");
    *(volatile u16 *)((u8 *)g_hda_mmio + 0x48) = g_hda_corb_wp;
    for (int t = 0; t < 200; t++) {
        u16 wp = *(volatile u16 *)((u8 *)g_hda_mmio + 0x58);
        while (wp != g_hda_rirb_rp) {
            g_hda_rirb_rp = (g_hda_rirb_rp + 1) & g_hda_rirb_mask;
            u32 tag = g_hda_rirb[g_hda_rirb_rp * 2 + 1];
            /* tag: bits3:0 codec, bit4 unsolicited. Only accept the
             * solicited response from the codec we addressed. */
            if ((tag & 0x10) || (int)(tag & 0xf) != codec)
                continue;
            if (response)
                *response = g_hda_rirb[g_hda_rirb_rp * 2];
            return 1;
        }
        stall_ms(1);
    }
    return 0;
}

/* --- generic HDA playback ---------------------------------------------
 * Works with any HD Audio controller/codec (Intel, Realtek, Conexant,
 * HDMI audio, ...): the output path pin -> mixer/selector -> DAC is
 * discovered from the codec widget graph instead of hardcoding node
 * numbers, which is what makes HDA generic. */
static int g_hda_codec = -1, g_hda_dac = -1, g_hda_pin = -1;
static int g_hda_path[8];       /* pin .. dac, for amp unmute */
static int g_hda_path_in[8];    /* chosen input index per path node */
static int g_hda_path_len;
static char g_hda_log[LINE_LEN];

static u32 hda_param(int codec, int node, int param)
{
    u32 resp = 0;
    if (!hda_verb(codec, node, 0xf00, param, &resp))
        return 0;
    return resp;
}
static int hda_widget_type(int codec, int node)
{
    return (int)((hda_param(codec, node, 0x09) >> 20) & 0xf);
}
/* Depth-first search from a pin back to a DAC through connection lists. */
static int hda_find_dac(int codec, int node, int depth, int *path,
                        int *path_in, int *path_len)
{
    if (depth > 6)
        return 0;
    int type = hda_widget_type(codec, node);
    if (type == 0) {            /* audio output converter (DAC) */
        path[depth] = node;
        path_in[depth] = 0;
        *path_len = depth + 1;
        return node;
    }
    if (type != 2 && type != 3 && type != 4)
        return 0;               /* only mixer/selector/pin pass audio */
    u32 conn = hda_param(codec, node, 0x0e);
    int count = (int)(conn & 0x7f);
    int long_form = (conn >> 7) & 1;
    int entries = long_form ? 2 : 4;
    /* The verb payload is the starting entry index, and one response
     * holds `entries` node ids: step by entries, not by 1. */
    for (int i = 0; i < count; i += entries) {
        u32 resp = 0;
        if (!hda_verb(codec, node, 0xf02, i, &resp))
            continue;
        for (int e = 0; e < entries && i + e < count; e++) {
            int src = long_form ? (int)((resp >> (e * 16)) & 0xffff)
                                : (int)((resp >> (e * 8)) & 0xff);
            if (src == 0 || src == node)
                continue;
            /* avoid cycles */
            int seen = 0;
            for (int k = 0; k < depth; k++)
                if (path[k] == src)
                    seen = 1;
            if (seen)
                continue;
            path[depth] = node;
            path_in[depth] = i + e;
            int dac = hda_find_dac(codec, src, depth + 1, path,
                                   path_in, path_len);
            if (dac) {
                /* selector: choose this input */
                if (type == 3)
                    hda_verb(codec, node, 0x701, i + e, NULL);
                return dac;
            }
        }
    }
    return 0;
}
/* Amp gain within the codec's own step range: gain values above the
 * number of steps are undefined, so scale volume by num_steps from the
 * amp caps (input 0x0d / output 0x12), never a fixed 0..127. */
static int hda_amp_gain(int codec, int node, int is_out)
{
    /* Unmute every path amp at its 0dB offset; volume is applied to
     * the PCM amplitude only. Scaling every amp by volume stacks
     * dB attenuation per amp and can make the beep inaudible. */
    u32 caps = hda_param(codec, node, is_out ? 0x12 : 0x0d);
    int steps = (int)((caps >> 8) & 0x7f);
    int offset = (int)(caps & 0x7f);
    if (offset > steps)
        offset = steps;
    return offset;
}
static int hda_setup_output(void)
{
    if (g_hda_dac >= 0)
        return 1;
    if (!hda_init())
        return 0;
    /* Best pin across ALL codecs/function groups, not first found:
     * an HDMI codec enumerated before the analog codec must not win
     * over the built-in speaker. */
    int best_codec = -1, best_pin = -1, best_score = -1, best_fg = -1;
    int best_path[8], best_in[8], best_len = 0, best_dac = -1;
    for (int codec = 0; codec < 15; codec++) {
        if (!(g_hda_codecs & (1 << codec)))
            continue;
        u32 sub = hda_param(codec, 0, 0x04);
        int fg_start = (int)((sub >> 16) & 0xff);
        int fg_count = (int)(sub & 0xff);
        for (int fg = fg_start; fg < fg_start + fg_count; fg++) {
            u32 fg_type = hda_param(codec, fg, 0x05);
            if ((fg_type & 0x7f) != 0x01)
                continue;       /* not an audio function group */
            hda_verb(codec, fg, 0x705, 0x00, NULL);   /* power D0 */
            u32 widgets = hda_param(codec, fg, 0x04);
            int w_start = (int)((widgets >> 16) & 0xff);
            int w_count = (int)(widgets & 0xff);
            for (int w = w_start; w < w_start + w_count; w++) {
                u32 wcaps = hda_param(codec, w, 0x09);
                if (((wcaps >> 20) & 0xf) != 4)
                    continue;   /* pin complex only */
                u32 pin_caps = hda_param(codec, w, 0x0c);
                if (!(pin_caps & (1u << 4)))
                    continue;   /* not output capable */
                u32 config = 0;
                hda_verb(codec, w, 0xf1c, 0, &config);
                int connectivity = (int)((config >> 30) & 3);
                int device = (int)((config >> 20) & 0xf);
                if (connectivity == 1)
                    continue;   /* no physical connection */
                /* Prefer speaker, then headphone, then line-out.
                 * Digital (HDMI/DP/SPDIF) pins rank below analog. */
                int score = device == 1 ? 30        /* speaker */
                            : device == 2 ? 20      /* headphone */
                            : device == 0 ? 10      /* line out */
                            : device == 3 ? 5       /* CD */
                                          : 1;
                if (wcaps & (1u << 9))              /* digital widget */
                    score = score > 2 ? 2 : score;
                if (score <= best_score)
                    continue;
                int path[8], path_in[8], path_len = 0;
                int dac = hda_find_dac(codec, w, 0, path, path_in,
                                       &path_len);
                if (!dac)
                    continue;
                best_codec = codec;
                best_fg = fg;
                best_pin = w;
                best_score = score;
                best_dac = dac;
                best_len = path_len;
                for (int k = 0; k < path_len; k++) {
                    best_path[k] = path[k];
                    best_in[k] = path_in[k];
                }
            }
        }
    }
    if (best_pin < 0) {
        scopy(g_hda_log,
              "audio: no output pin/DAC path found in codec graph");
        return 0;
    }
    int codec = best_codec;
    g_hda_codec = codec;
    g_hda_pin = best_pin;
    g_hda_dac = best_dac;
    g_hda_path_len = best_len;
    for (int k = 0; k < best_len; k++) {
        g_hda_path[k] = best_path[k];
        g_hda_path_in[k] = best_in[k];
    }
    /* Power + unmute the whole path. Input amps are per-input on
     * mixers, so use the connection index chosen during search. */
    for (int k = 0; k < best_len; k++) {
        int node = best_path[k];
        hda_verb(codec, node, 0x705, 0x00, NULL);   /* D0 first */
        /* Re-send selector choice after power-up: the choice made
         * during graph search can be dropped if the widget was in D3. */
        if (hda_widget_type(codec, node) == 3)
            hda_verb(codec, node, 0x701, best_in[k], NULL);
        u32 caps = hda_param(codec, node, 0x09);
        if (caps & (1u << 2))   /* out amp present */
            hda_verb(codec, node, 0x3,
                     0xb000 | hda_amp_gain(codec, node, 1), NULL);
        if (caps & (1u << 1))   /* in amp present */
            hda_verb(codec, node, 0x3,
                     0x7000 | ((best_in[k] & 0xf) << 8) |
                     hda_amp_gain(codec, node, 0), NULL);
    }
    /* Pin: output enable (+ headphone amp), EAPD if present. */
    u32 pin_caps = hda_param(codec, best_pin, 0x0c);
    /* OUT enable; HP drive bit only when the pin supports it */
    hda_verb(codec, best_pin, 0x707,
             0x40 | ((pin_caps & (1u << 3)) ? 0x80 : 0), NULL);
    if (pin_caps & (1u << 16))
        hda_verb(codec, best_pin, 0x70c, 0x02, NULL);
    /* Enable every output pin in this codec, not just the chosen
     * one: if pin-config scoring picked the (empty) headphone jack
     * over the speaker, the beep would be silent. Also drive the
     * AFG GPIOs high - many Realtek codecs gate the speaker amp
     * behind GPIO0. */
    if (best_fg >= 0) {
        hda_verb(codec, best_fg, 0x717, 0xff, NULL);  /* GPIO dir out */
        hda_verb(codec, best_fg, 0x718, 0xff, NULL);  /* GPIO enable */
        hda_verb(codec, best_fg, 0x715, 0xff, NULL);  /* GPIO data 1 */
        u32 widgets = hda_param(codec, best_fg, 0x04);
        int w_start = (int)((widgets >> 16) & 0xff);
        int w_count = (int)(widgets & 0xff);
        for (int w = w_start; w < w_start + w_count; w++) {
            u32 wcaps = hda_param(codec, w, 0x09);
            if (((wcaps >> 20) & 0xf) != 4)
                continue;
            u32 pcaps = hda_param(codec, w, 0x0c);
            if (!(pcaps & (1u << 4)))
                continue;       /* not output capable */
            hda_verb(codec, w, 0x705, 0x00, NULL);
            hda_verb(codec, w, 0x707,
                     0x40 | ((pcaps & (1u << 3)) ? 0x80 : 0), NULL);
            if (pcaps & (1u << 16))
                hda_verb(codec, w, 0x70c, 0x02, NULL);  /* EAPD */
            if (wcaps & (1u << 2))
                hda_verb(codec, w, 0x3,
                         0xb000 | hda_amp_gain(codec, w, 1), NULL);
        }
    }
    /* Digital path (HDMI/SPDIF fallback): enable the converter,
     * it is off by default after reset. */
    if (hda_param(codec, best_dac, 0x09) & (1u << 9))
        hda_verb(codec, best_dac, 0x70d, 0x01, NULL);   /* DIGEN */
    /* DAC: 48kHz 16-bit stereo, stream 1 channel 0. */
    hda_verb(codec, best_dac, 0x2, 0x0011, NULL);
    hda_verb(codec, best_dac, 0x706, 0x10, NULL);
    scopy(g_hda_log, "audio: codec ");
    fmt_num(g_hda_log, LINE_LEN, codec);
    sappend(g_hda_log, " pin ");
    fmt_num(g_hda_log, LINE_LEN, best_pin);
    sappend(g_hda_log, " -> dac ");
    fmt_num(g_hda_log, LINE_LEN, best_dac);
    sappend(g_hda_log, " (generic HDA path)");
    return 1;
}
/* Apply volume to the DAC output amp (scaled by its step range) in
 * addition to PCM amplitude; mute silences both. */
static void hda_apply_volume(void)
{
    if (g_hda_dac < 0 || g_hda_codec < 0)
        return;
    u32 caps = hda_param(g_hda_codec, g_hda_dac, 0x09);
    if (!(caps & (1u << 2)))
        return;
    u32 amp_caps = hda_param(g_hda_codec, g_hda_dac, 0x12);
    int steps = (int)((amp_caps >> 8) & 0x7f);
    int offset = (int)(amp_caps & 0x7f);
    if (offset > steps)
        offset = steps;
    int vol = g_muted ? 0 : g_hda_volume;
    /* Map 0..100 onto [0..offset]: 100 = 0dB, lower = attenuation. */
    int gain = offset * vol / 100;
    hda_verb(g_hda_codec, g_hda_dac, 0x3,
             (vol == 0 ? 0x8000 : 0xb000) | gain, NULL);
}
static void set_volume(int vol, int save)
{
    if (vol < 0) vol = 0;
    if (vol > 100) vol = 100;
    g_hda_volume = vol;
    if (vol > 0)
        g_muted = 0;
    hda_apply_volume();
    if (save)
        fs_save_if_changed();
}
static void set_muted(int muted, int save)
{
    g_muted = muted ? 1 : 0;
    hda_apply_volume();
    if (save)
        fs_save_if_changed();
}
/* Play a sine tone. Generic HDA stream descriptor + BDL DMA. */
int hda_beep(int freq, int ms)
{
    if (!hda_setup_output())
        return 0;
    if (freq < 50) freq = 50;
    if (freq > 8000) freq = 8000;
    if (ms < 30) ms = 30;
    if (ms > 5000) ms = 5000;
    int frames = 48000 * ms / 1000;
    int bytes = frames * 4;     /* stereo 16-bit */
    static u8 *pcm;
    static int pcm_cap;
    if (!pcm || pcm_cap < bytes) {
        pcm = alloc_dma(bytes);
        if (!pcm)
            return 0;
        pcm_cap = bytes;
    }
    int amp = 14000 * (g_muted ? 0 : g_hda_volume) / 100;
    for (int i = 0; i < frames; i++) {
        /* fade in/out 5ms to avoid clicks */
        int env = amp;
        int fade = 240;
        if (i < fade)
            env = amp * i / fade;
        else if (i > frames - fade)
            env = amp * (frames - i) / fade;
        int phase = (int)(((long long)i * freq * 1000 / 48000) % 1000);
        int sample = env * wall_sin1000(phase) / 1000;
        i16 *out = (i16 *)(pcm + i * 4);
        out[0] = (i16)sample;
        out[1] = (i16)sample;
    }
    static u8 *bdl;
    if (!bdl) {
        bdl = alloc_dma(4096);
        if (!bdl)
            return 0;
    }
    /* 4 BDL entries over the buffer */
    int chunk = bytes / 4;
    if (chunk == 0)
        chunk = bytes;
    int entries = 0;
    for (int off = 0; off < bytes && entries < 4; off += chunk) {
        /* Last entry takes the remainder so BDL total == CBL */
        int len = entries == 3 ? bytes - off
                  : bytes - off < chunk ? bytes - off : chunk;
        u64 addr = (u64)(pcm + off);
        u32 *e = (u32 *)(bdl + entries * 16);
        e[0] = (u32)addr;
        e[1] = (u32)(addr >> 32);
        e[2] = (u32)len;
        e[3] = entries == 3 || off + len >= bytes ? 1 : 0;  /* IOC */
        entries++;
    }
    u32 gcap = g_hda_mmio[0];
    int iss = (int)((gcap >> 8) & 0xf);
    volatile u8 *sd = (volatile u8 *)g_hda_mmio + 0x80 + iss * 0x20;
    /* reset stream */
    *(volatile u32 *)(sd + 0x00) = 0x01;
    for (int t = 0; t < 100; t++) {
        if (*(volatile u32 *)(sd + 0x00) & 0x01)
            break;
        stall_ms(1);
    }
    *(volatile u32 *)(sd + 0x00) = 0;
    for (int t = 0; t < 100; t++) {
        if (!(*(volatile u32 *)(sd + 0x00) & 0x01))
            break;
        stall_ms(1);
    }
    *(volatile u8 *)(sd + 0x03) = 0x1c;         /* clear status */
    *(volatile u32 *)(sd + 0x08) = (u32)bytes;  /* CBL */
    *(volatile u16 *)(sd + 0x0c) = (u16)(entries - 1);  /* LVI */
    *(volatile u16 *)(sd + 0x12) = 0x0011;      /* FMT 48k/16/stereo */
    u64 bdl_addr = (u64)bdl;
    *(volatile u32 *)(sd + 0x18) = (u32)bdl_addr;
    *(volatile u32 *)(sd + 0x1c) = (u32)(bdl_addr >> 32);
    /* stream number 1, run */
    *(volatile u32 *)(sd + 0x00) = (1u << 20) | 0x02;
    /* Wait for the IOC interrupt-status bit (BCIS) from the last BDL
     * entry; fall back to LPIB wrapping or timeout. Polling only for
     * LPIB near CBL misses that window and the stream would loop. */
    int waited = 0;
    u32 prev_lpib = 0;
    int dma_moved = 0;
    while (waited < ms + 500) {
        if (*(volatile u8 *)(sd + 0x03) & 0x04) {  /* BCIS */
            dma_moved = 1;
            break;
        }
        u32 lpib = *(volatile u32 *)(sd + 0x04);
        if (lpib > 0)
            dma_moved = 1;
        if (prev_lpib > 0 && lpib < prev_lpib)
            break;              /* wrapped: buffer finished */
        prev_lpib = lpib;
        stall_ms(2);
        waited += 2;
    }
    u32 final_lpib = *(volatile u32 *)(sd + 0x04);
    u32 final_sts = *(volatile u8 *)(sd + 0x03);
    *(volatile u32 *)(sd + 0x00) = 0;           /* stop */
    *(volatile u8 *)(sd + 0x03) = 0x1c;         /* clear status */
    if (!dma_moved) {
        /* Honest failure: DMA never moved, so silence is a stream/
         * controller problem, not a codec-path problem. */
        scopy(g_hda_log, "audio: beep DMA did not move (LPIB ");
        fmt_num(g_hda_log, LINE_LEN, (int)final_lpib);
        sappend(g_hda_log, " SDSTS ");
        fmt_hex(g_hda_log, LINE_LEN, final_sts, 2);
        sappend(g_hda_log, ")");
        return 0;
    }
    return 1;
}
/* --- software update + hot reload --------------------------------------
 * `update` fetches a manifest (version/url/size/sha256) from the
 * update server, downloads BOOTX64.EFI, verifies SHA-256, writes it
 * to the ESP (keeping BOOTX64.BAK), then chainloads it with
 * LoadImage/StartImage: the new version starts immediately, no PC
 * reboot and no USB reflash. `reload` chainloads the ESP copy as-is.
 * Settings/files persist through FS.DAT, saved before chainload. */
#define MASSANGO_VERSION "1.15.18"
#define UPDATE_EFI_CAP 4194304
static u8 g_update_buf[UPDATE_EFI_CAP];
static char g_update_status[160] = "not checked yet";

static int version_newer(const char *a, const char *b)
{
    /* 1 if a > b, dotted numeric compare */
    for (;;) {
        int na = 0, nb = 0;
        while (*a >= '0' && *a <= '9')
            na = na * 10 + (*a++ - '0');
        while (*b >= '0' && *b <= '9')
            nb = nb * 10 + (*b++ - '0');
        if (na != nb)
            return na > nb;
        if (*a != '.' && *b != '.')
            return 0;
        if (*a == '.') a++;
        if (*b == '.') b++;
    }
}

static void sha256_hex(const u8 *data, int len, char out[65])
{
    sha256_ctx c;
    u8 digest[32];
    sha256_init(&c);
    sha256_update(&c, data, len);
    sha256_final(&c, digest);
    static const char hexd[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out[i * 2] = hexd[digest[i] >> 4];
        out[i * 2 + 1] = hexd[digest[i] & 0xf];
    }
    out[64] = 0;
}

/* Open \EFI\BOOT\<name> on the boot volume. */
static void *esp_open_boot_file(const efi_char16 *name, int create)
{
    void *root = fs_open_boot_volume();
    if (!root)
        return NULL;
    u64 mode = create ? (EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE |
                         EFI_FILE_MODE_CREATE)
                      : EFI_FILE_MODE_READ;
    void *dir = NULL, *dir2 = NULL, *file = NULL;
    if (stor_open_dir(root, (const efi_char16 *)L"EFI", create, &dir) != 0 ||
        !dir)
        goto fail;
    if (stor_open_dir(dir, (const efi_char16 *)L"BOOT", create, &dir2) != 0 ||
        !dir2)
        goto fail;
    if (stor_open(dir2, name, mode, 0, &file) != 0)
        file = NULL;
fail:
    if (dir2) file_close(dir2);
    if (dir) file_close(dir);
    file_close(root);
    return file;
}

static int esp_write_boot_file(const efi_char16 *name,
                               const u8 *data, int len)
{
    void *file = esp_open_boot_file(name, 1);
    if (!file)
        return 0;
    /* truncate via SetInfo file size 0 */
    static efi_guid file_info_guid = {
        0x09576e92, 0x6d3f, 0x11d2,
        {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
    };
    u8 info[128];
    for (int i = 0; i < 128; i++)
        info[i] = 0;
    file_set_info_fn set_info =
        *(file_set_info_fn *)((char *)file + 72);
    set_info(file, &file_info_guid, 80, info);
    u64 size = (u64)len;
    file_write_fn write = *(file_write_fn *)((char *)file + 40);
    efi_status st = write(file, &size, (void *)data);
    file_flush_fn flush = *(file_flush_fn *)((char *)file + 80);
    flush(file);
    file_close(file);
    return st == 0 && size == (u64)len;
}

static int esp_read_boot_file(const efi_char16 *name, u8 *out, int cap)
{
    void *file = esp_open_boot_file(name, 0);
    if (!file)
        return -1;
    typedef efi_status (EFIAPI *file_read_fn)(void *, u64 *, void *);
    file_read_fn read = *(file_read_fn *)((char *)file + 32);
    int total = 0;
    while (total < cap) {
        u64 size = (u64)(cap - total);
        if (read(file, &size, out + total) != 0 || size == 0)
            break;
        total += (int)size;
    }
    file_close(file);
    return total;
}

/* Chainload an EFI image from memory: new version starts now,
 * without rebooting the PC. Returns only if it exits/fails. */
static int chainload_image(const u8 *data, int len)
{
    typedef efi_status (EFIAPI *load_image_fn)(
        int, efi_handle, void *, void *, u64, efi_handle *);
    typedef efi_status (EFIAPI *start_image_fn)(
        efi_handle, u64 *, efi_char16 **);
    load_image_fn load_image = BS_FN(g_st, 200, load_image_fn);
    start_image_fn start_image = BS_FN(g_st, 208, start_image_fn);
    efi_handle new_image = NULL;
    fs_save_if_changed();
    mouse_hide();
    efi_status st = load_image(0, g_image_handle, NULL,
                               (void *)data, (u64)len, &new_image);
    if (st != 0 || !new_image) {
        print_line("update: LoadImage failed");
        return 0;
    }
    print_line("update: starting new version (no reboot)...");
    present();
    st = start_image(new_image, NULL, NULL);
    /* The new version exited (or failed): we are back. */
    print_line("update: new version exited, back to previous");
    if (g_graphics)
        redraw_shell_full();
    return st == 0;
}

/* A bare https://host update URL means https://host/manifest.txt. */
static void update_url_normalize(char *url, int cap)
{
    const char *p = url;
    while (*p && !(p[0] == ':' && p[1] == '/' && p[2] == '/'))
        p++;
    if (!*p)
        return;
    p += 3;
    while (*p && *p != '/')
        p++;
    if (!*p)
        append_bounded(url, cap, "/manifest.txt");
    else if (p[1] == 0)
        append_bounded(url, cap, "manifest.txt");
}

static int update_fetch_manifest(char *version, int vcap,
                                 char *url, int ucap,
                                 int *size, char *sha, int scap)
{
    static char manifest[2048];
    update_url_normalize(g_update_url, sizeof(g_update_url));
    int n = fetch_url_raw(g_update_url, manifest, sizeof(manifest));
    if (n <= 0)
        return 0;
    version[0] = url[0] = sha[0] = 0;
    *size = 0;
    const char *p = manifest;
    while (*p) {
        char key[24], val[512];
        int ki = 0, vi = 0;
        while (*p && *p != '=' && *p != '\n' && ki < 23)
            key[ki++] = *p++;
        key[ki] = 0;
        if (*p != '=') {
            while (*p && *p != '\n')
                p++;
            if (*p)
                p++;
            continue;
        }
        p++;
        while (*p && *p != '\n' && *p != '\r' && vi < 511)
            val[vi++] = *p++;
        val[vi] = 0;
        while (*p && *p != '\n')
            p++;
        if (*p)
            p++;
        if (seq(key, "version"))
            copy_bounded(version, vcap, val);
        else if (seq(key, "url"))
            copy_bounded(url, ucap, val);
        else if (seq(key, "sha256"))
            copy_bounded(sha, scap, val);
        else if (seq(key, "size")) {
            int v = 0;
            for (int i = 0; val[i] >= '0' && val[i] <= '9'; i++)
                v = v * 10 + (val[i] - '0');
            *size = v;
        }
    }
    return version[0] && url[0];
}

static void do_update(const char *arg)
{
    if (arg && ci_starts(arg, "url")) {
        const char *u = arg + 3;
        while (*u == ' ')
            u++;
        if (*u) {
            if (seq(u, "default"))
                copy_bounded(g_update_url, sizeof(g_update_url),
                             UPDATE_URL_DEFAULT);
            else
                copy_bounded(g_update_url, sizeof(g_update_url), u);
            if (fs_save_if_changed())
                print_line("update: server URL saved to FS.DAT");
            else
                print_line("update: WARNING could not save to FS.DAT "
                           "(RAM only this boot)");
        }
        char line[320];
        copy_bounded(line, sizeof(line), "update server: ");
        append_bounded(line, sizeof(line), g_update_url);
        print_line(line);
        return;
    }
    if (!g_have_ip) {
        print_line("update: no network (run dhcp first)");
        copy_bounded(g_update_status, sizeof(g_update_status),
                     "no network");
        return;
    }
    char version[32], url[512], sha[80];
    int size = 0;
    g_ui_pump = 1;
    int ok = update_fetch_manifest(version, sizeof(version),
                                   url, sizeof(url), &size,
                                   sha, sizeof(sha));
    if (!ok) {
        g_ui_pump = 0;
        print_line("update: cannot fetch manifest");
        print_line(g_update_url);
        copy_bounded(g_update_status, sizeof(g_update_status),
                     "manifest fetch failed");
        return;
    }
    char line[192];
    copy_bounded(line, sizeof(line), "update: current ");
    append_bounded(line, sizeof(line), MASSANGO_VERSION);
    append_bounded(line, sizeof(line), ", server ");
    append_bounded(line, sizeof(line), version);
    print_line(line);
    if (!version_newer(version, MASSANGO_VERSION)) {
        g_ui_pump = 0;
        print_line("update: already up to date");
        copy_bounded(g_update_status, sizeof(g_update_status),
                     "up to date (");
        append_bounded(g_update_status, sizeof(g_update_status),
                       version);
        append_bounded(g_update_status, sizeof(g_update_status), ")");
        return;
    }
    if (arg && seq(arg, "check")) {
        g_ui_pump = 0;
        print_line("update: run `update` to install + reload");
        copy_bounded(g_update_status, sizeof(g_update_status),
                     "update available: ");
        append_bounded(g_update_status, sizeof(g_update_status),
                       version);
        return;
    }
    print_line("update: downloading...");
    int n = fetch_url_binary(url, g_update_buf, UPDATE_EFI_CAP);
    g_ui_pump = 0;
    if (n <= 0) {
        print_line("update: download failed");
        copy_bounded(g_update_status, sizeof(g_update_status),
                     "download failed");
        return;
    }
    if (size > 0 && n != size) {
        print_line("update: size mismatch, aborted");
        copy_bounded(g_update_status, sizeof(g_update_status),
                     "size mismatch");
        return;
    }
    if (g_update_buf[0] != 'M' || g_update_buf[1] != 'Z') {
        print_line("update: not an EFI image, aborted");
        return;
    }
    if (sha[0]) {
        char digest[65];
        sha256_hex(g_update_buf, n, digest);
        if (!seq(digest, sha)) {
            print_line("update: sha256 mismatch, aborted");
            copy_bounded(g_update_status, sizeof(g_update_status),
                         "sha256 mismatch");
            return;
        }
        print_line("update: sha256 verified");
    }
    /* keep previous image as BOOTX64.BAK, then install */
    int old_len = esp_read_boot_file(
        (const efi_char16 *)L"BOOTX64.EFI", g_img_file,
        (int)sizeof(g_img_file));
    if (old_len > 0)
        esp_write_boot_file((const efi_char16 *)L"BOOTX64.BAK",
                            g_img_file, old_len);
    if (esp_write_boot_file((const efi_char16 *)L"BOOTX64.EFI",
                            g_update_buf, n))
        print_line("update: installed to ESP (next boot too)");
    else
        print_line("update: ESP write failed, reloading from RAM");
    copy_bounded(g_update_status, sizeof(g_update_status),
                 "installing ");
    append_bounded(g_update_status, sizeof(g_update_status), version);
    chainload_image(g_update_buf, n);
}

static void do_reload(void)
{
    int n = esp_read_boot_file((const efi_char16 *)L"BOOTX64.EFI",
                               g_update_buf, UPDATE_EFI_CAP);
    if (n <= 0) {
        print_line("reload: cannot read ESP BOOTX64.EFI");
        return;
    }
    print_line("reload: chainloading ESP image (no reboot)...");
    chainload_image(g_update_buf, n);
}

static void do_audio(const char *arg)
{
    if (seq(arg, "mute")) {
        set_muted(!g_muted, 1);
        print_line(g_muted ? "audio: muted" : "audio: unmuted");
        return;
    }
    if (starts(arg, "vol")) {
        const char *p = arg + 3;
        while (*p == ' ')
            p++;
        if (*p >= '0' && *p <= '9') {
            int v = 0;
            while (*p >= '0' && *p <= '9')
                v = v * 10 + (*p++ - '0');
            set_volume(v, 1);
        }
        char line[LINE_LEN];
        scopy(line, "audio: volume ");
        fmt_num(line, LINE_LEN, g_hda_volume);
        sappend(line, g_muted ? "% muted" : "%");
        sappend(line, "  (audio vol 0..100 / audio mute)");
        print_line(line);
        return;
    }
    if (!hda_init()) {
        print_line("audio: no HD Audio controller found (class 04:03)");
        return;
    }
    char line[LINE_LEN];
    scopy(line, "audio: HDA controller, codecs mask ");
    fmt_hex(line, LINE_LEN, g_hda_codecs, 4);
    print_line(line);
    for (int codec = 0; codec < 15; codec++) {
        if (!(g_hda_codecs & (1 << codec)))
            continue;
        u32 vendor = hda_param(codec, 0, 0x00);
        scopy(line, "  codec ");
        fmt_num(line, LINE_LEN, codec);
        sappend(line, " vendor/device ");
        fmt_hex(line, LINE_LEN, (int)vendor, 8);
        print_line(line);
    }
    if (hda_setup_output()) {
        (void)g_hda_codec; (void)g_hda_pin; (void)g_hda_path_len;
        print_line(g_hda_log);
        print_line("audio: generic HDA playback ready - try: beep");
    } else {
        print_line(g_hda_log);
    }
}
static void do_beep(const char *arg)
{
    int freq = 880, ms = 300;
    const char *p = arg;
    int vals[2] = {0, 0};
    int vi = 0;
    while (*p && vi < 2) {
        while (*p == ' ')
            p++;
        if (*p < '0' || *p > '9')
            break;
        int v = 0;
        while (*p >= '0' && *p <= '9')
            v = v * 10 + (*p++ - '0');
        vals[vi++] = v;
    }
    if (vi >= 1) freq = vals[0];
    if (vi >= 2) ms = vals[1];
    if (hda_beep(freq, ms)) {
        char line[LINE_LEN];
        scopy(line, "beep: ");
        fmt_num(line, LINE_LEN, freq);
        sappend(line, "Hz ");
        fmt_num(line, LINE_LEN, ms);
        sappend(line, "ms");
        print_line(line);
    } else {
        print_line(g_hda_log[0] ? g_hda_log
                                : "beep: no audio output available");
    }
}

static void run_explorer(void);
static void switch_workspace(int target);
static void open_terminal(void);
static void close_terminal(void);
static void run_launcher(void);
static void run_settings(void);
static void run_lock_screen(void);
static void input_reset_buttons(void);

static const char *theme_name(int theme)
{
    return theme == 1 ? "sunset" : theme == 2 ? "graphite" : "bloom";
}
static int g_suppress_shell_redraw;
static void apply_theme(int theme)
{
    g_theme = theme >= 0 && theme < 3 ? theme : 0;
    if (g_wallpaper)
        g_wallpaper[0] = 0;     /* invalidate cached wallpaper */
    if (g_graphics && !g_suppress_shell_redraw) {
        redraw_shell_full();
    }
}

/* calc: integer expression evaluator (+ - * / % parentheses, unary -) */
static const char *g_calc_p;
static int g_calc_error;
static i64 calc_expr(void);
static i64 calc_factor(void)
{
    while (*g_calc_p == ' ') g_calc_p++;
    if (*g_calc_p == '-') { g_calc_p++; return -calc_factor(); }
    if (*g_calc_p == '+') { g_calc_p++; return calc_factor(); }
    if (*g_calc_p == '(') {
        g_calc_p++;
        i64 v = calc_expr();
        while (*g_calc_p == ' ') g_calc_p++;
        if (*g_calc_p == ')') g_calc_p++;
        else g_calc_error = 1;
        return v;
    }
    if (*g_calc_p < '0' || *g_calc_p > '9') {
        g_calc_error = 1;
        return 0;
    }
    i64 v = 0;
    while (*g_calc_p >= '0' && *g_calc_p <= '9')
        v = v * 10 + (*g_calc_p++ - '0');
    return v;
}
static i64 calc_term(void)
{
    i64 v = calc_factor();
    for (;;) {
        while (*g_calc_p == ' ') g_calc_p++;
        char op = *g_calc_p;
        if (op != '*' && op != '/' && op != '%')
            return v;
        g_calc_p++;
        i64 rhs = calc_factor();
        if (op == '*') v *= rhs;
        else if (rhs == 0) { g_calc_error = 1; return 0; }
        else if (op == '/') v /= rhs;
        else v %= rhs;
    }
}
static i64 calc_expr(void)
{
    i64 v = calc_term();
    for (;;) {
        while (*g_calc_p == ' ') g_calc_p++;
        char op = *g_calc_p;
        if (op != '+' && op != '-')
            return v;
        g_calc_p++;
        i64 rhs = calc_term();
        v = op == '+' ? v + rhs : v - rhs;
    }
}
static void do_calc(const char *arg)
{
    if (!arg[0]) {
        print_line("usage: calc 1+2*3  (integer math, parentheses ok)");
        return;
    }
    g_calc_p = arg;
    g_calc_error = 0;
    i64 v = calc_expr();
    while (*g_calc_p == ' ') g_calc_p++;
    if (g_calc_error || *g_calc_p) {
        print_line("calc: bad expression");
        return;
    }
    char line[LINE_LEN];
    scopy(line, arg);
    sappend(line, " = ");
    if (v < 0) {
        sappend(line, "-");
        v = -v;
    }
    char tmp[24];
    int n = 0;
    if (v == 0) tmp[n++] = '0';
    while (v > 0) {
        tmp[n++] = (char)('0' + (int)(v % 10));
        v /= 10;
    }
    int pos = slen(line);
    for (int i = n - 1; i >= 0 && pos < LINE_LEN - 1; i--)
        line[pos++] = tmp[i];
    line[pos] = 0;
    print_line(line);
}
static void execute(const char *cmdline)
{
    fs_init();
    char buf[LINE_LEN];
    scopy(buf, cmdline);
    int blen = slen(buf);
    while (blen > 0 && buf[blen - 1] == ' ')
        buf[--blen] = 0;
    char *p = buf;
    while (*p == ' ') p++;
    if (!*p)
        return;
    char *cmd = p;
    while (*p && *p != ' ') p++;
    char *arg = p;
    if (*p) {
        *p++ = 0;
        while (*p == ' ') p++;
        arg = p;
    } else {
        arg = p;
    }

    if (seq(cmd, "help")) {
        print_line("files: ls cd pwd mkdir touch cat rm rmdir mv cp grep head tail wc find tree");
        print_line("edit:  nano [file]  notepad [file]  echo text > file");
        print_line("net:   lspci ip [set <ip>[/24] [gw] [dns]|dhcp|static] dhcp ping dns wifi");
        print_line("       browser chrome mouse");
        print_line("misc:  neofetch pacman df free ps dmesg man which sudo date history reboot poweroff");
        print_line("apps:  terminal explorer launcher settings lock battery theme calc uptime sync version");
        print_line("audio: audio / audio vol 0..100 / beep [freq] [ms]");
        print_line("files and settings auto-save to the boot USB (sync forces it).");
        print_line("Tab completes commands and file names. Up/Down: history.");
    } else if (seq(cmd, "about")) {
        print_line("MASSANGO OS - built from scratch for one PC.");
        print_line("Powered by MASSANGO");
    } else if (seq(cmd, "uname")) {
        print_line("MASSANGO 1.15.18 x86_64 uefi");
    } else if (seq(cmd, "whoami")) {
        print_line("mass");
    } else if (seq(cmd, "hostname")) {
        print_line("massango");
    } else if (seq(cmd, "date")) {
        do_date();
    } else if (seq(cmd, "ls") && starts(arg, "-l")) {
        for (int i = 0; i < g_node_count; i++) {
            if (!g_nodes[i].used || g_nodes[i].parent != g_cwd) continue;
            char line[LINE_LEN];
            scopy(line, g_nodes[i].is_dir ? "drwxr-xr-x mass mass " : "-rw-r--r-- mass mass ");
            fmt_num(line, LINE_LEN, g_nodes[i].is_dir ? 4096 : slen(g_nodes[i].content));
            sappend(line, " ");
            sappend(line, g_nodes[i].name);
            if (g_nodes[i].is_dir) sappend(line, "/");
            print_line(line);
        }
    } else if (seq(cmd, "ls")) {
        do_ls(arg);
    } else if (seq(cmd, "pwd")) {
        char path[80];
        fs_node_path(g_cwd, path, sizeof(path));
        print_line(path);
    } else if (seq(cmd, "cd")) {
        do_cd(arg);
    } else if (seq(cmd, "mkdir")) {
        if (arg[0]) fs_create("mkdir", arg, 1);
        else print_line("mkdir: missing operand");
    } else if (seq(cmd, "touch")) {
        if (arg[0]) fs_create("touch", arg, 0);
        else print_line("touch: missing operand");
    } else if (seq(cmd, "cat")) {
        if (arg[0]) do_cat(arg);
        else print_line("cat: missing operand");
    } else if (seq(cmd, "rm") || seq(cmd, "rmdir")) {
        int want_dir = seq(cmd, "rmdir");
        int node = arg[0] ? fs_resolve(arg) : -1;
        if (node <= 0) {
            print_error(cmd, arg, "No such file or directory");
        } else if (want_dir && !g_nodes[node].is_dir) {
            print_error(cmd, arg, "Not a directory");
        } else if (!want_dir && g_nodes[node].is_dir) {
            print_error(cmd, arg, "Is a directory (use rmdir)");
        } else {
            int has_child = 0;
            for (int i = 0; i < g_node_count; i++)
                if (g_nodes[i].used && g_nodes[i].parent == node)
                    has_child = 1;
            if (has_child)
                print_error(cmd, arg, "Directory not empty");
            else if (node == g_cwd)
                print_error(cmd, arg, "Cannot remove current directory");
            else
                g_nodes[node].used = 0;
        }
    } else if (seq(cmd, "mv") || seq(cmd, "cp")) {
        int is_cp = seq(cmd, "cp");
        char *src = arg;
        char *dst = arg;
        while (*dst && *dst != ' ') dst++;
        if (*dst) {
            *dst++ = 0;
            while (*dst == ' ') dst++;
        }
        int node = src[0] ? fs_resolve(src) : -1;
        if (node <= 0 || !dst[0]) {
            print_line(is_cp ? "cp: usage: cp SRC DST" : "mv: usage: mv SRC DST");
        } else if (is_cp && g_nodes[node].is_dir) {
            print_error("cp", src, "Is a directory");
        } else {
            int dst_node = fs_resolve(dst);
            char name[NODE_NAME_LEN];
            int parent;
            if (dst_node >= 0 && g_nodes[dst_node].is_dir) {
                parent = dst_node;
                copy_bounded(name, sizeof(name), g_nodes[node].name);
            } else {
                parent = fs_resolve_parent(dst, name, sizeof(name));
            }
            if (parent < 0 || !g_nodes[parent].is_dir ||
                fs_find_child(parent, name, slen(name)) >= 0) {
                print_error(cmd, dst, "Cannot create destination");
            } else if (is_cp) {
                fs_add(parent, name, 0, g_nodes[node].content);
            } else {
                g_nodes[node].parent = parent;
                copy_bounded(g_nodes[node].name, NODE_NAME_LEN, name);
            }
        }
    } else if (seq(cmd, "echo")) {
        do_echo(arg);
    } else if (seq(cmd, "notepad") || seq(cmd, "nano")) {
        g_editor_nano = seq(cmd, "nano");
        notepad_editor(arg[0] ? arg : "notes.txt");
        g_editor_nano = 0;
    } else if (seq(cmd, "history")) {
        for (int i = 0; i < g_history_count; i++) {
            char line[LINE_LEN];
            line[0] = (char)('0' + ((i + 1) / 10) % 10);
            line[1] = (char)('0' + (i + 1) % 10);
            line[2] = ' ';
            line[3] = 0;
            sappend(line, g_history[i]);
            print_line(line);
        }
    } else if (seq(cmd, "clear")) {
        g_line_count = 0;
        if (!g_graphics) {
            efi_clear_screen clear = *(efi_clear_screen *)((char *)g_st->con_out + 48);
            clear(g_st->con_out);
        }
    } else if (seq(cmd, "reboot")) {
        fs_save_if_changed();
        print_line("rebooting...");
        if (g_graphics) render_shell_content("");
        stall_ms(400);
        RT_FN(g_st, 104, efi_reset_system)(0 /* cold */, 0, 0, NULL);
    } else if (seq(cmd, "sudo")) {
        if (arg[0]) execute(arg);
        else print_line("usage: sudo command");
    } else if (seq(cmd, "grep") || seq(cmd, "head") || seq(cmd, "tail") || seq(cmd, "wc")) {
        char *file = arg;
        char *pattern = arg;
        if (seq(cmd, "grep")) {
            while (*file && *file != ' ') file++;
            if (*file) { *file++ = 0; while (*file == ' ') file++; }
        }
        int node = file[0] ? fs_resolve(file) : -1;
        if (node < 0 || g_nodes[node].is_dir) {
            print_error(cmd, file, "No such file");
        } else if (seq(cmd, "wc")) {
            int lines = 0, words = 0, in_word = 0;
            for (const char *q = g_nodes[node].content; *q; q++) {
                if (*q == '\n') lines++;
                if (*q == ' ' || *q == '\n' || *q == '\t') in_word = 0;
                else if (!in_word) { words++; in_word = 1; }
            }
            char line[LINE_LEN]; line[0] = 0;
            fmt_num(line, LINE_LEN, lines); sappend(line, " ");
            fmt_num(line, LINE_LEN, words); sappend(line, " ");
            fmt_num(line, LINE_LEN, slen(g_nodes[node].content));
            sappend(line, " "); sappend(line, file);
            print_line(line);
        } else {
            /* collect lines, then print matching / first 10 / last 10 */
            static char lines_buf[32][LINE_LEN];
            int count = 0;
            const char *q = g_nodes[node].content;
            while (*q && count < 128) {
                int n = 0;
                while (*q && *q != '\n' && n < LINE_LEN - 1) lines_buf[count][n++] = *q++;
                lines_buf[count][n] = 0;
                count++;
                if (*q == '\n') q++;
            }
            int from = 0, to = count;
            if (seq(cmd, "head") && to > 10) to = 10;
            if (seq(cmd, "tail") && count > 10) from = count - 10;
            for (int i = from; i < to; i++) {
                if (seq(cmd, "grep")) {
                    int found = 0;
                    for (int j = 0; lines_buf[i][j] && !found; j++)
                        if (starts(lines_buf[i] + j, pattern)) found = 1;
                    if (!found) continue;
                }
                print_line(lines_buf[i]);
            }
        }
    } else if (seq(cmd, "find") || seq(cmd, "tree")) {
        int root = arg[0] ? fs_resolve(arg) : g_cwd;
        if (root < 0) {
            print_error(cmd, arg, "No such directory");
        } else {
            for (int i = 0; i < g_node_count; i++) {
                if (!g_nodes[i].used) continue;
                int cur = i, under = 0;
                while (cur >= 0) {
                    if (cur == root) { under = 1; break; }
                    cur = g_nodes[cur].parent;
                }
                if (!under) continue;
                char path[80];
                fs_node_path(i, path, sizeof(path));
                char line[LINE_LEN];
                scopy(line, path);
                if (g_nodes[i].is_dir && i != root) sappend(line, "/");
                print_line(line);
            }
        }
    } else if (seq(cmd, "df")) {
        int used_nodes = 0, used_bytes = 0;
        for (int i = 0; i < g_node_count; i++) {
            if (!g_nodes[i].used) continue;
            used_nodes++;
            used_bytes += slen(g_nodes[i].name) + slen(g_nodes[i].content);
        }
        char line[LINE_LEN];
        scopy(line, g_storage_persistent
                        ? "massango-esp  FS.DAT on boot volume (see storage)"
                        : "massango-ram  RAM only (boot volume not writable)");
        print_line(line);
        scopy(line, "nodes ");
        fmt_num(line, LINE_LEN, used_nodes);
        sappend(line, "/");
        fmt_num(line, LINE_LEN, MAX_NODES);
        sappend(line, "  content ");
        fmt_num(line, LINE_LEN, used_bytes);
        sappend(line, " bytes  mounted on /");
        print_line(line);
    } else if (seq(cmd, "free")) {
        print_line("               total        used        free");
        print_line("Mem:         1048576       65536      983040");
    } else if (seq(cmd, "ps")) {
        print_line("  PID TTY          TIME CMD");
        print_line("    1 ?        00:00:00 massango-init");
        print_line("    2 tty1     00:00:00 fish (MASSANGO shell)");
    } else if (seq(cmd, "neofetch") || seq(cmd, "fastfetch")) {
        print_line("        /\\        mass@massango");
        print_line("       /  \\       -------------");
        print_line("      / /\\ \\      OS: MASSANGO OS x86_64");
        print_line("     / ____ \\     Host: one PC, built from scratch");
        print_line("    /_/    \\_\\    Shell: fish (MASSANGO shell)");
        print_line("                   DE: Hyprland-style / Win11 dock");
        print_line(g_storage_persistent
                       ? "                   Storage: persistent (boot volume)"
                       : "                   Storage: RAM only");
        print_line("                   Powered by MASSANGO");
    } else if (seq(cmd, "pacman")) {
        do_pacman(arg);
    } else if (seq(cmd, "python") || seq(cmd, "python3")) {
        do_python(arg);
    } else if (seq(cmd, "dmesg")) {
        print_line("[    0.000000] MASSANGO OS booting, Powered by MASSANGO");
        print_line("[    0.010000] GOP framebuffer 16:9 online");
        print_line("[    0.020000] PS/2 mouse fallback ready");
        print_line(g_storage_persistent
                       ? "[    0.030000] filesystem loaded from FS.DAT"
                       : "[    0.030000] in-memory filesystem mounted on /");
    } else if (seq(cmd, "env")) {
        print_line("HOME=/home/mass");
        print_line("USER=mass");
        print_line("SHELL=/usr/bin/fish");
        print_line("TERM=kitty");
    } else if (seq(cmd, "id")) {
        print_line("uid=1000(mass) gid=1000(mass) groups=1000(mass),998(wheel)");
    } else if (seq(cmd, "which") || seq(cmd, "man")) {
        int found = 0;
        for (int i = 0; g_commands[i]; i++)
            if (seq(g_commands[i], arg)) found = 1;
        if (!found) {
            print_error(cmd, arg, "not found");
        } else if (seq(cmd, "which")) {
            char line[LINE_LEN];
            scopy(line, "/usr/bin/");
            sappend(line, arg);
            print_line(line);
        } else {
            char line[LINE_LEN];
            scopy(line, arg);
            sappend(line, " - MASSANGO OS command. Try 'help'.");
            print_line(line);
        }
    } else if (seq(cmd, "lspci")) {
        do_lspci();
    } else if (seq(cmd, "ip")) {
        do_ip_cmd(arg);
    } else if (seq(cmd, "dhcp")) {
        do_dhcp();
    } else if (seq(cmd, "ping")) {
        do_ping(arg);
    } else if (seq(cmd, "terminal")) {
        if (g_graphics)
            open_terminal();
        else
            g_shell_open = 1;
    } else if (seq(cmd, "lock")) {
        run_lock_screen();
    } else if (seq(cmd, "battery")) {
        battery_detect();
        aml_bridge_tables();
        battery_poll(1);
        char line[LINE_LEN];
        copy_bounded(line, sizeof(line),
                     battery_status_text(line, sizeof(line)));
        print_line(line);
        scopy(line, "detect: acpi PNP0C0A=");
        fmt_num(line, LINE_LEN, g_battery_acpi);
        sappend(line, " smbios type22=");
        fmt_num(line, LINE_LEN, g_battery_smbios);
        sappend(line, " aml tables=");
        fmt_num(line, LINE_LEN, g_aml_table_count);
        sappend(line, " objects=");
        fmt_num(line, LINE_LEN, g_aml_obj_count);
        print_line(line);
        if (g_battery_path[0]) {
            scopy(line, "device: \\");
            sappend(line, g_battery_path);
            print_line(line);
            scopy(line, "_BST state=");
            fmt_num(line, LINE_LEN, g_battery_state);
            sappend(line, " rate=");
            fmt_num(line, LINE_LEN, g_battery_rate);
            sappend(line, " remaining=");
            fmt_num(line, LINE_LEN, g_battery_remaining);
            sappend(line, " full=");
            fmt_num(line, LINE_LEN, g_battery_full);
            sappend(line, " voltage=");
            fmt_num(line, LINE_LEN, g_battery_voltage);
            print_line(line);
            scopy(line, "AC adapter: ");
            sappend(line, g_ac_online == 1 ? "online"
                          : g_ac_online == 0 ? "offline" : "unknown");
            if (g_ac_path[0]) {
                sappend(line, " (\\");
                sappend(line, g_ac_path);
                sappend(line, ")");
            }
            print_line(line);
        } else if (g_battery_present == 1) {
            print_line("AML: PNP0C0A device not found in DSDT/SSDT");
            if (g_aml_error) {
                scopy(line, "aml error opcode ");
                fmt_hex(line, LINE_LEN, g_aml_error, 3);
                sappend(line, " at ");
                sappend(line, g_aml_error_path);
                print_line(line);
            }
        }
        scopy(line, "backlight _BCM: ");
        sappend(line, backlight_available() ? g_backlight_path
                                            : "not found");
        print_line(line);
    } else if (seq(cmd, "explorer") || seq(cmd, "files")) {
        if (g_graphics)
            launch_app(APP_EXPLORER, "");
        else
            run_explorer();
    } else if (seq(cmd, "launcher") || seq(cmd, "start")) {
        run_launcher();
    } else if (seq(cmd, "mouse")) {
        if (arg[0] >= '1' && arg[0] <= '5' && arg[1] == 0) {
            g_mouse_sens = 6 - (arg[0] - '0'); /* 5 = fastest */
        }
        char line[LINE_LEN];
        scopy(line, "mouse: sensitivity ");
        fmt_num(line, LINE_LEN, 6 - g_mouse_sens);
        sappend(line, "/5  dropped packets ");
        fmt_num(line, LINE_LEN, g_ps2_dropped);
        sappend(line, "  wheel=");
        fmt_num(line, LINE_LEN, g_ps2_wheel);
        print_line(line);
        print_line("usage: mouse 1..5 (5 = fastest)");
    } else if (seq(cmd, "wifi")) {
        do_wifi_probe();
    } else if (seq(cmd, "browser") || seq(cmd, "chrome") ||
               seq(cmd, "google-chrome") || seq(cmd, "curl")) {
        g_dock_active = 4;
        if (seq(cmd, "chrome") || seq(cmd, "google-chrome"))
            print_line("google-chrome: not available, launching MASSANGO Browser");
        do_browser(arg);
    } else if (seq(cmd, "dns")) {
        if (arg[0]) do_dns(arg);
        else print_line("usage: dns example.com");
    } else if (seq(cmd, "poweroff") || seq(cmd, "shutdown")) {
        fs_save_if_changed();
        print_line("powering off...");
        if (g_graphics) render_shell_content("");
        stall_ms(400);
        RT_FN(g_st, 104, efi_reset_system)(2 /* shutdown */, 0, 0, NULL);
    } else if (seq(cmd, "settings")) {
        if (g_graphics)
            launch_app(APP_SETTINGS, "");
        else
            run_settings();
    } else if (seq(cmd, "storage")) {
        do_storage();
    } else if (seq(cmd, "sync")) {
        if (fs_save_if_changed())
            print_line("sync: saved to FS.DAT (storage shows the path)");
        else
            print_line("sync: no writable volume - RAM only (run storage)");
    } else if (seq(cmd, "theme")) {
        int next = (g_theme + 1) % 3;
        if (arg[0] >= '0' && arg[0] <= '2' && arg[1] == 0)
            next = arg[0] - '0';
        else if (seq(arg, "bloom")) next = 0;
        else if (seq(arg, "sunset")) next = 1;
        else if (seq(arg, "graphite")) next = 2;
        else if (arg[0]) {
            print_line("usage: theme [bloom|sunset|graphite]  (no arg cycles)");
            next = g_theme;
        }
        apply_theme(next);
        char line[LINE_LEN];
        scopy(line, "theme: ");
        sappend(line, theme_name(g_theme));
        print_line(line);
    } else if (seq(cmd, "calc")) {
        do_calc(arg);
    } else if (seq(cmd, "uptime")) {
        char line[LINE_LEN];
        scopy(line, "up ");
        if (g_tsc_per_ms && g_boot_tsc) {
            u64 sec = (read_tsc() - g_boot_tsc) / (g_tsc_per_ms * 1000);
            fmt_num(line, LINE_LEN, (int)(sec / 3600));
            sappend(line, "h ");
            fmt_num(line, LINE_LEN, (int)((sec / 60) % 60));
            sappend(line, "m ");
            fmt_num(line, LINE_LEN, (int)(sec % 60));
            sappend(line, "s");
        } else {
            sappend(line, "(timer unavailable)");
        }
        print_line(line);
    } else if (seq(cmd, "usbmouse")) {
        if (usb_mouse_init())
            print_line("usbmouse: HID mouse active");
        else
            print_line(g_xhci_log[0] ? g_xhci_log : "usbmouse: not found");
    } else if (seq(cmd, "usb")) {
        do_usb();
    } else if (seq(cmd, "update")) {
        do_update(arg);
    } else if (seq(cmd, "reload")) {
        do_reload();
    } else if (seq(cmd, "audio")) {
        do_audio(arg);
    } else if (seq(cmd, "beep")) {
        do_beep(arg);
    } else if (seq(cmd, "gpu")) {
        int found = 0;
        for (int bus = 0; bus < 256 && !found; bus++)
            for (int dev = 0; dev < 32 && !found; dev++)
                for (int fn = 0; fn < 8; fn++) {
                    u32 id = pci_read32(bus, dev, fn, 0);
                    if ((id & 0xffff) == 0x8086 &&
                        (pci_read32(bus, dev, fn, 8) >> 16) == 0x0300) {
                        char line[LINE_LEN];
                        scopy(line, "gpu: Intel ");
                        fmt_hex(line, LINE_LEN, id >> 16, 4);
                        sappend(line, " rev ");
                        fmt_hex(line, LINE_LEN,
                                pci_read32(bus, dev, fn, 8) & 0xff, 2);
                        sappend(line, " BAR0 ");
                        fmt_hex(line, LINE_LEN,
                                pci_read32(bus, dev, fn, 0x10), 8);
                        print_line(line);
                        scopy(line, "gpu: aperture BAR2 ");
                        fmt_hex(line, LINE_LEN,
                                pci_read32(bus, dev, fn, 0x18), 8);
                        sappend(line, " stolen BDSM ");
                        fmt_hex(line, LINE_LEN,
                                pci_read32(bus, dev, fn, 0x5c), 8);
                        print_line(line);
                        found = 1;
                        break;
                    }
                }
        if (!found)
            print_line("gpu: no Intel display device found");
        char line[LINE_LEN];
        scopy(line, "present: ");
        sappend(line, g_blt_active ? "GOP Blt (firmware/UHD blitter)"
                                   : "CPU copy to framebuffer");
        sappend(line, "  ");
        fmt_num(line, LINE_LEN, (int)g_fb_w);
        sappend(line, "x");
        fmt_num(line, LINE_LEN, (int)g_fb_h);
        print_line(line);
        print_line("note: full i915-style driver is a later stage; Blt uses the GPU path today");
    } else if (seq(cmd, "version")) {
        print_line("MASSANGO OS v1.15.18 - Powered by MASSANGO");
        print_line(g_storage_persistent
                       ? "storage: persistent (FS.DAT)"
                       : "storage: RAM only");
    } else {
        char msg[LINE_LEN];
        if (run_installed_script(cmd, arg))
            return;
        scopy(msg, "unknown command: ");
        sappend(msg, cmd);
        print_line(msg);
    }
    /* Persist any filesystem/settings change this command made. The
     * hash check inside makes this a no-op when nothing changed. */
    fs_save_if_changed();
}

static void submit_current_input(void)
{
    if (g_input[0]) {
        if (g_history_count >= MAX_HISTORY) {
            for (int i = 1; i < MAX_HISTORY; i++)
                copy_bounded(g_history[i - 1], 80, g_history[i]);
            g_history_count = MAX_HISTORY - 1;
        }
        copy_bounded(g_history[g_history_count++], 80, g_input);
    }
    g_history_pos = -1;
    print_prompt_echo(g_input);
    execute(g_input);
    /* Long blocking commands (dhcp/browser) starve mouse polling;
     * drop any half-read packet/button state they left behind. */
    input_reset_buttons();
    g_input_len = 0;
    g_input[0] = 0;
    if (g_graphics)
        render_shell_content(g_input);
}

static void run_command_from_mouse(const char *cmd)
{
    /* Explorer/settings/launcher are desktop apps; everything else
     * prints into the shell, so open it first or the click looks dead
     * (the old terminal icon ran "clear" into a closed shell). */
    int desktop_app = seq(cmd, "explorer") || seq(cmd, "settings") ||
                      seq(cmd, "launcher") || seq(cmd, "lock");
    char saved_input[80];
    copy_bounded(saved_input, sizeof(saved_input), g_input);
    if (!desktop_app && !g_shell_open) {
        g_shell_open = 1;
        g_dock_active = 2;
        if (g_graphics)
            draw_shell_static();
    }
    int i = 0;
    while (cmd[i] && i < 79) {
        g_input[i] = cmd[i];
        i++;
    }
    g_input[i] = 0;
    g_input_len = i;
    submit_current_input();
    copy_bounded(g_input, 80, saved_input);
    g_input_len = slen(g_input);
    if (g_graphics && g_shell_open)
        render_input_line(g_input);
}

/* --- mouse -------------------------------------------------------------- */
static void mouse_move_to(int x, int y)
{
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= (int)g_fb_w) x = (int)g_fb_w - 1;
    if (y >= (int)g_fb_h) y = (int)g_fb_h - 1;
    g_mouse_target_x = x;
    g_mouse_target_y = y;
    /* Direct tracking: the cursor is where the hand is, this poll.
     * The old 62%-per-frame interpolation felt rubbery and laggy. */
    if (x == g_mouse_x && y == g_mouse_y)
        return;
    mouse_hide();
    g_mouse_x = x;
    g_mouse_y = y;
    mouse_show();
}

/* PS/2 mouse fallback, used only when firmware exposes no pointer protocol.
 * This is our own tiny driver: enable the auxiliary port, set defaults,
 * enable data reporting, then poll 3-byte packets. Keyboard bytes are left
 * alone for the firmware console driver. */
static u8 inb(u16 port)
{
    u8 value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void outb(u16 port, u8 value)
{
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static int ps2_wait_write(void)
{
    for (int i = 0; i < 100000; i++) {
        if ((inb(0x64) & 0x02) == 0)
            return 1;
    }
    return 0;
}

static int ps2_read_byte(void)
{
    for (int i = 0; i < 100000; i++) {
        if (inb(0x64) & 0x01)
            return inb(0x60);
    }
    return -1;
}

static int ps2_mouse_command(u8 command)
{
    if (!ps2_wait_write())
        return 0;
    outb(0x64, 0xd4);
    if (!ps2_wait_write())
        return 0;
    outb(0x60, command);
    return ps2_read_byte() == 0xfa;
}

static void ps2_mouse_init(void)
{
    if (inb(0x64) == 0xff)
        return;

    if (!ps2_wait_write())
        return;
    outb(0x64, 0xa8);           /* enable auxiliary device */

    if (!ps2_wait_write())
        return;
    outb(0x64, 0x20);           /* read controller configuration */
    int config = ps2_read_byte();
    if (config < 0)
        return;
    config &= ~0x20;            /* enable auxiliary clock */
    config &= ~0x02;            /* poll instead of auxiliary IRQ */
    if (!ps2_wait_write())
        return;
    outb(0x64, 0x60);           /* write controller configuration */
    if (!ps2_wait_write())
        return;
    outb(0x60, (u8)config);

    if (!ps2_mouse_command(0xf6))       /* set defaults */
        return;

    /* IntelliMouse detection. Some firmware PS/2 emulation already sends
     * 4-byte wheel packets; parsing those as 3-byte packets desynchronises
     * the stream and the cursor flies off, especially to the right. */
    {
        static const u8 rates[3] = {200, 100, 80};
        int ok = 1;
        for (int i = 0; i < 3 && ok; i++) {
            ok = ps2_mouse_command(0xf3) && ps2_mouse_command(rates[i]);
        }
        if (ok && ps2_mouse_command(0xf2)) {    /* get device ID */
            int id = ps2_read_byte();
            if (id == 3 || id == 4)
                g_ps2_wheel = 1;
        }
    }

    /* Fast settings: 200 samples/s, 8 counts/mm. */
    ps2_mouse_command(0xf3);
    ps2_mouse_command(200);
    ps2_mouse_command(0xf8);
    ps2_mouse_command(3);

    if (!ps2_mouse_command(0xf4))       /* enable data reporting */
        return;
    g_ps2_mouse = 1;
}

static void mouse_setup(void)
{
    if (!g_graphics)
        return;
    g_mouse_x = (int)g_fb_w / 2;
    g_mouse_y = (int)g_fb_h / 2;
    g_mouse_target_x = g_mouse_x;
    g_mouse_target_y = g_mouse_y;
    g_cursor_scale = g_fb_h >= 1000 ? 2 : 1;

    efi_locate_handle_buffer locate_handles =
        BS_FN(g_st, 312, efi_locate_handle_buffer);
    efi_open_protocol open_protocol = BS_FN(g_st, 280, efi_open_protocol);
    efi_free_pool free_pool = BS_FN(g_st, 72, efi_free_pool);
    efi_locate_protocol locate_protocol = BS_FN(g_st, 320, efi_locate_protocol);
    efi_connect_controller connect_controller =
        BS_FN(g_st, 264, efi_connect_controller);

    /* Firmware often leaves mice unconnected until a setup UI needs them.
     * Connect every handle so USB/PS2 pointer drivers get a chance to bind. */
    {
        u64 count = 0;
        efi_handle *handles = NULL;
        if (locate_handles(0 /* AllHandles */, NULL, NULL, &count, &handles) == 0 && handles) {
            for (u64 i = 0; i < count; i++)
                connect_controller(handles[i], NULL, NULL, 1);
            free_pool(handles);
        }
    }

    /* Simple Pointer: ordinary relative mice. */
    {
        u64 count = 0;
        efi_handle *handles = NULL;
        if (locate_handles(2 /* ByProtocol */, &simple_pointer_guid, NULL,
                           &count, &handles) == 0 && handles) {
            for (u64 i = 0; i < count && g_simple_pointer_count < MAX_SIMPLE_POINTERS; i++) {
                void *pointer = NULL;
                if (open_protocol(handles[i], &simple_pointer_guid, &pointer,
                                  g_image_handle, NULL, 1) == 0 && pointer) {
                    simple_pointer_reset reset =
                        *(simple_pointer_reset *)((char *)pointer + 0);
                    reset(pointer, 0);
                    g_simple_pointers[g_simple_pointer_count++] = pointer;
                }
            }
            free_pool(handles);
        }
        if (g_simple_pointer_count == 0) {
            void *pointer = NULL;
            if (locate_protocol(&simple_pointer_guid, NULL, &pointer) == 0 && pointer) {
                simple_pointer_reset reset =
                    *(simple_pointer_reset *)((char *)pointer + 0);
                reset(pointer, 0);
                g_simple_pointers[g_simple_pointer_count++] = pointer;
            }
        }
    }

    /* Absolute Pointer: trackpads / touch-style devices on some firmware. */
    {
        u64 count = 0;
        efi_handle *handles = NULL;
        if (locate_handles(2 /* ByProtocol */, &absolute_pointer_guid, NULL,
                           &count, &handles) == 0 && handles) {
            for (u64 i = 0; i < count && g_absolute_pointer_count < MAX_ABSOLUTE_POINTERS; i++) {
                void *pointer = NULL;
                if (open_protocol(handles[i], &absolute_pointer_guid, &pointer,
                                  g_image_handle, NULL, 1) == 0 && pointer) {
                    absolute_pointer_reset reset =
                        *(absolute_pointer_reset *)((char *)pointer + 0);
                    reset(pointer, 0);
                    g_absolute_pointers[g_absolute_pointer_count++] = pointer;
                }
            }
            free_pool(handles);
        }
    }

    if (g_simple_pointer_count == 0 && g_absolute_pointer_count == 0)
        ps2_mouse_init();
}

extern int g_explorer_open;
extern int g_browser_open;
extern int g_ui_wheel;
extern int g_launcher_open;
extern int g_settings_open;
extern int g_ui_click_pending, g_ui_click_x, g_ui_click_y;
extern int g_ui_right_click_pending, g_ui_right_click_x, g_ui_right_click_y;
static void input_reset_buttons(void);
static void do_dhcp(void);

static void popup_rect(int *x, int *y, int *w, int *h)
{
    if (g_popup == 1) { *x = 904; *y = 342; *w = 360; *h = 316; }
    else if (g_popup == 2) { *x = 884; *y = 186; *w = 380; *h = 472; }
    else { *x = g_popup_x; *y = g_popup_y; *w = 270; *h = 256; }
}
/* Slider drag: draw sites register their rect + kind; mouse_poll
 * starts a drag on press and tracks while the button is held.
 * kind: 1 popup volume, 2 popup brightness, 3 settings volume,
 * 4 settings brightness. */
static void draw_settings(void);
static void draw_settings_fast(void);
static void draw_popup(void);
static struct { int x, y, w, kind; } g_slider_rects[4];
static int g_slider_drag;               /* kind being dragged, 0 none */
static void slider_register(int x, int y, int w, int kind)
{
    for (int i = 0; i < 4; i++)
        if (!g_slider_rects[i].kind || g_slider_rects[i].kind == kind) {
            g_slider_rects[i].x = x;
            g_slider_rects[i].y = y;
            g_slider_rects[i].w = w;
            g_slider_rects[i].kind = kind;
            return;
        }
}
static void slider_clear(void)
{
    for (int i = 0; i < 4; i++)
        g_slider_rects[i].kind = 0;
}
static void draw_slider(int x, int y, int w, int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    rounded_rect(x, y, w, 8, 4, 0x2a3648);
    if (percent > 0)
        rounded_rect(x, y, w * percent / 100, 8, 4, COL_ACCENT);
    int knob_x = x + w * percent / 100;
    circle_aa(knob_x, y + 4, 11, 0xffffff, 255);
    ring_aa(knob_x, y + 4, 11, 2, COL_ACCENT, 255);
    circle_aa(knob_x, y + 4, 4, COL_ACCENT, 255);
}
static void draw_slider_reg(int x, int y, int w, int percent, int kind)
{
    slider_register(x, y, w, kind);
    draw_slider(x, y, w, percent);
}
static int slider_value_at(int x, int w, int dx)
{
    int v = (dx - x) * 100 / w;
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    return v;
}
static void draw_popup(void)
{
    if (!g_popup)
        return;
    int x, y, w, h;
    popup_rect(&x, &y, &w, &h);
    slider_clear();
    mouse_hide();
    soft_shadow(x, y, w, h, 18);
    rounded_gradient(x, y, w, h, 18, 0x1f2a3c, 0x16202f);
    rounded_frame_alpha(x, y, w, h, 18, 0xffffff, 44);
    if (g_popup == 3) {
        const char *items[6] = {"Terminal        Win+Q", "Explorer        Win+E",
                                "Settings        Win+I", "Change wallpaper",
                                "Lock            Win+L", "About MASSANGO"};
        for (int i = 0; i < 6; i++) {
            int iy = y + 8 + i * 40;
            draw_text_clipped(x + 18, iy + 11, w - 36, COL_TEXT, items[i]);
            if (i == 3)
                rect(x + 18, iy + 38, w - 36, 1, COL_BORDER);
        }
    } else if (g_popup == 2) {
        draw_text(x + 22, y + 16, 1, 0, COL_TEXT, "Quick settings");
        {
            char batt[80];
            battery_status_text(batt, sizeof(batt));
            const char *batt_short = batt;
            if (starts(batt, "Battery: "))
                batt_short = batt + 9;
            draw_text(x + w - 22 - text_width(1, 0, batt_short), y + 16,
                      1, 0, COL_DIM, batt_short);
        }
        /* network row */
        int ry = y + 48;
        draw_text(x + 22, ry + 2, 1, 0, COL_DIM, "Network (LAN)");
        char ip[48];
        ip[0] = 0;
        if (g_have_ip) {
            copy_bounded(ip, sizeof(ip), "IP ");
            fmt_ip(ip, sizeof(ip), g_ip);
        } else {
            copy_bounded(ip, sizeof(ip), "not connected");
        }
        draw_text(x + 22, ry + 24, 1, 0, COL_TEXT, ip);
        rounded_rect_alpha(x + w - 112, ry + 6, 90, 36, 12, COL_ACCENT, 60);
        rounded_frame_alpha(x + w - 112, ry + 6, 90, 36, 12, COL_ACCENT, 160);
        draw_text(x + w - 88, ry + 17, 1, 0, COL_TEXT, "DHCP");
        /* volume row: slider + mute + test */
        ry += 64;
        {
            char vol[48];
            copy_bounded(vol, sizeof(vol), "Volume  ");
            fmt_num(vol, sizeof(vol), g_hda_volume);
            append_bounded(vol, sizeof(vol), g_muted ? "%  muted" : "%");
            draw_text(x + 22, ry + 2, 1, 0, COL_DIM, vol);
        }
        draw_slider_reg(x + 22, ry + 30, w - 168, g_muted ? 0 : g_hda_volume, 1);
        rounded_rect_alpha(x + w - 132, ry + 18, 52, 32, 11,
                           g_muted ? 0xe5484d : 0xffffff,
                           g_muted ? 170 : 30);
        rounded_frame_alpha(x + w - 132, ry + 18, 52, 32, 11,
                            0xffffff, 40);
        draw_text(x + w - 122, ry + 26, 1, 0, COL_TEXT, "Mute");
        rounded_rect_alpha(x + w - 72, ry + 18, 52, 32, 11, 0xffffff, 30);
        rounded_frame_alpha(x + w - 72, ry + 18, 52, 32, 11, 0xffffff, 40);
        draw_text(x + w - 62, ry + 26, 1, 0, COL_TEXT, "Test");
        /* brightness row */
        ry += 68;
        {
            char bri[64];
            copy_bounded(bri, sizeof(bri), "Brightness  ");
            if (backlight_available()) {
                fmt_num(bri, sizeof(bri), g_brightness);
                append_bounded(bri, sizeof(bri), "%");
            } else {
                append_bounded(bri, sizeof(bri), "(no _BCM in firmware)");
            }
            draw_text(x + 22, ry + 2, 1, 0, COL_DIM, bri);
        }
        draw_slider_reg(x + 34, ry + 30, w - 68, g_brightness, 2);
        /* wallpaper row */
        ry += 68;
        draw_text(x + 22, ry + 2, 1, 0, COL_DIM, "Wallpaper");
        draw_text(x + 22, ry + 24, 1, 0, COL_TEXT, theme_name(g_theme));
        rounded_rect_alpha(x + w - 112, ry + 6, 90, 36, 12, 0xffffff, 30);
        rounded_frame_alpha(x + w - 112, ry + 6, 90, 36, 12, 0xffffff, 40);
        draw_text(x + w - 94, ry + 17, 1, 0, COL_TEXT, "Change");
        /* mouse row */
        ry += 64;
        draw_text(x + 22, ry + 2, 1, 0, COL_DIM, "Mouse sensitivity");
        char sens[16];
        sens[0] = 0;
        fmt_num(sens, sizeof(sens), 6 - g_mouse_sens);
        append_bounded(sens, sizeof(sens), " / 5");
        draw_text(x + 22, ry + 24, 1, 0, COL_TEXT, sens);
        rounded_rect_alpha(x + w - 112, ry + 6, 42, 36, 12, 0xffffff, 30);
        rounded_frame_alpha(x + w - 112, ry + 6, 42, 36, 12, 0xffffff, 40);
        draw_text(x + w - 98, ry + 17, 1, 0, COL_TEXT, "-");
        rounded_rect_alpha(x + w - 62, ry + 6, 42, 36, 12, 0xffffff, 30);
        rounded_frame_alpha(x + w - 62, ry + 6, 42, 36, 12, 0xffffff, 40);
        draw_text(x + w - 48, ry + 17, 1, 0, COL_TEXT, "+");
        /* bottom buttons */
        ry += 64;
        rounded_rect_alpha(x + 22, ry, 160, 40, 13, 0xffffff, 30);
        rounded_frame_alpha(x + 22, ry, 160, 40, 13, 0xffffff, 40);
        draw_text(x + 78, ry + 12, 1, 0, COL_TEXT, "Lock");
        rounded_rect_alpha(x + w - 182, ry, 160, 40, 13, 0xffffff, 30);
        rounded_frame_alpha(x + w - 182, ry, 160, 40, 13, 0xffffff, 40);
        draw_text(x + w - 130, ry + 12, 1, 0, COL_TEXT, "Settings");
    } else {
        efi_time now;
        int have_time = get_time(&now) == 0;
        char title[32];
        title[0] = 0;
        if (have_time) {
            fmt_num(title, sizeof(title), now.year);
            append_bounded(title, sizeof(title), " / ");
            fmt_num(title, sizeof(title), now.month);
        } else {
            copy_bounded(title, sizeof(title), "Calendar");
        }
        draw_text(x + 24, y + 20, 2, 0, COL_TEXT, title);
        const char *wd[7] = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};
        for (int i = 0; i < 7; i++)
            draw_text(x + 32 + i * 44, y + 66, 1, 0,
                      i == 0 ? 0xff9a9a : COL_DIM, wd[i]);
        if (have_time) {
            static const int mdays[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
            int leap = (now.year % 4 == 0 && now.year % 100 != 0) ||
                       now.year % 400 == 0;
            int days = mdays[now.month - 1] + (now.month == 2 && leap ? 1 : 0);
            /* Zeller-ish weekday of the 1st via days since 2000-01-01 (Sat) */
            int total = 0;
            for (int yy = 2000; yy < now.year; yy++)
                total += ((yy % 4 == 0 && yy % 100 != 0) || yy % 400 == 0)
                             ? 366 : 365;
            for (int mm = 1; mm < now.month; mm++)
                total += mdays[mm - 1] + (mm == 2 && leap ? 1 : 0);
            int first_wd = (6 + total) % 7;   /* 2000-01-01 was Saturday */
            for (int d = 1; d <= days; d++) {
                int cell = first_wd + d - 1;
                int cx = x + 24 + (cell % 7) * 44;
                int cy = y + 92 + (cell / 7) * 34;
                if (d == now.day) {
                    rounded_rect(cx, cy, 38, 28, 10, COL_ACCENT);
                }
                char num[4];
                num[0] = 0;
                fmt_num(num, sizeof(num), d);
                draw_text(cx + (d < 10 ? 14 : 10), cy + 6, 1, 0,
                          d == now.day ? COL_BG_TOP : COL_TEXT, num);
            }
            char foot[48];
            foot[0] = 0;
            fmt_num(foot, sizeof(foot), now.year);
            append_bounded(foot, sizeof(foot), "/");
            fmt_num(foot, sizeof(foot), now.month);
            append_bounded(foot, sizeof(foot), "/");
            fmt_num(foot, sizeof(foot), now.day);
            append_bounded(foot, sizeof(foot), "  ");
            char hh[3] = {(char)('0' + (now.hour / 10) % 10),
                          (char)('0' + now.hour % 10), 0};
            char mn[3] = {(char)('0' + (now.minute / 10) % 10),
                          (char)('0' + now.minute % 10), 0};
            append_bounded(foot, sizeof(foot), hh);
            append_bounded(foot, sizeof(foot), ":");
            append_bounded(foot, sizeof(foot), mn);
            draw_text(x + 24, y + h - 30, 1, 0, COL_DIM, foot);
        }
    }
    mouse_show();
}
static void close_popup(void)
{
    if (!g_popup)
        return;
    g_popup = 0;
    redraw_shell_full();
}
static void open_popup(int type, int px, int py)
{
    g_tooltip_shown = 0;        /* popup covers it; close redraws all */
    g_tip_w = 0;
    g_popup = type;
    g_popup_x = px;
    g_popup_y = py;
    draw_popup();
}
static void mouse_click(int dx, int dy)
{
    if (g_lock_open) {
        g_ui_click_x = dx;
        g_ui_click_y = dy;
        g_ui_click_pending = 1;
        return;
    }
    if (g_editor_open)
        return;
    if (g_explorer_open || g_launcher_open || g_settings_open ||
        g_browser_open) {
        g_ui_click_x = dx;
        g_ui_click_y = dy;
        g_ui_click_pending = 1;
        return;
    }
    if (g_popup) {
        int x, y, w, h;
        popup_rect(&x, &y, &w, &h);
        int inside = dx >= x && dx < x + w && dy >= y && dy < y + h;
        int type = g_popup;
        if (!inside) {
            close_popup();
            return;
        }
        if (type == 1)
            return;             /* calendar: click inside does nothing */
        if (type == 3) {
            int item = (dy - y - 8) / 40;
            g_popup = 0;
            redraw_shell_full();
            if (item == 0) run_command_from_mouse("terminal");
            else if (item == 1) run_command_from_mouse("explorer");
            else if (item == 2) run_command_from_mouse("settings");
            else if (item == 3) {
                apply_theme((g_theme + 1) % 3);
                fs_save_if_changed();
            } else if (item == 4) run_command_from_mouse("lock");
            else if (item == 5) run_command_from_mouse("neofetch");
            return;
        }
        /* quick settings */
        int ry = y + 48;
        if (dx >= x + w - 112 && dx < x + w - 22 &&
            dy >= ry + 6 && dy < ry + 42) {
            mouse_hide();
            rect(x + w - 112, ry + 6, 90, 36, 0x22303f);
            draw_text(x + w - 100, ry + 17, 1, 0, COL_DIM, "...");
            mouse_show();
            do_dhcp();
            input_reset_buttons();
            draw_popup();
            return;
        }
        ry += 64;                       /* volume */
        if (dy >= ry + 14 && dy < ry + 54) {
            if (dx >= x + 12 && dx < x + 22 + (w - 168) + 10) {
                set_volume(slider_value_at(x + 22, w - 168, dx), 1);
            } else if (dx >= x + w - 132 && dx < x + w - 80) {
                set_muted(!g_muted, 1);
            } else if (dx >= x + w - 72 && dx < x + w - 20) {
                hda_beep(880, 250);
                input_reset_buttons();
            } else {
                return;
            }
            draw_popup();
            return;
        }
        ry += 68;                       /* brightness */
        if (dy >= ry + 14 && dy < ry + 54 && backlight_available()) {
            if (dx >= x + 12 && dx < x + 22 + (w - 44) + 10) {
                backlight_apply(slider_value_at(x + 34, w - 68, dx));
                fs_save_if_changed();
                draw_popup();
            }
            return;
        }
        ry += 68;                       /* wallpaper */
        if (dx >= x + w - 112 && dx < x + w - 22 &&
            dy >= ry + 6 && dy < ry + 42) {
            apply_theme((g_theme + 1) % 3);
            fs_save_if_changed();
            draw_popup();
            return;
        }
        ry += 64;                       /* mouse */
        if (dy >= ry + 6 && dy < ry + 42) {
            int level = 6 - g_mouse_sens;
            if (dx >= x + w - 112 && dx < x + w - 70 && level > 1)
                level--;
            else if (dx >= x + w - 62 && dx < x + w - 20 && level < 5)
                level++;
            else
                return;
            g_mouse_sens = 6 - level;
            fs_save_if_changed();
            draw_popup();
            return;
        }
        ry += 64;                       /* bottom buttons */
        if (dy >= ry && dy < ry + 40) {
            if (dx >= x + 22 && dx < x + 182) {
                g_popup = 0;
                redraw_shell_full();
                run_command_from_mouse("lock");
            } else if (dx >= x + w - 182 && dx < x + w - 22) {
                g_popup = 0;
                redraw_shell_full();
                run_command_from_mouse("settings");
            }
            return;
        }
        return;
    }
    /* Workspace buttons in the top bar. */
    if (dy >= 8 && dy < 30) {
        for (int i = 0; i < 5; i++) {
            int x = 24 + i * 44;
            if (dx >= x && dx < x + 34) {
                switch_workspace(i);
                if (g_pending_launch && !g_launching) {
                    int app = g_pending_launch;
                    g_pending_launch = 0;
                    launch_app(app, "");
                }
                return;
            }
        }
    }

    /* Windows 11-style taskbar. */
    if (dy >= TASKBAR_Y && dy < TASKBAR_Y + TASKBAR_H) {
        int x = TASKBAR_CENTER_X;
        if (dx >= x && dx < x + 40) {           /* Start */
            g_dock_active = 0;
            redraw_dock();
            run_command_from_mouse("launcher");
            return;
        }
        x += 48;
        if (dx >= x && dx < x + 120) {          /* Search */
            run_command_from_mouse("launcher");
            return;
        }
        x += 128;
        const char *commands[5] = {"launcher", "terminal", "explorer",
                                   "browser example.com", "settings"};
        for (int i = 0; i < 5; i++) {
            if (dx >= x && dx < x + 40) {
                g_dock_active = i + 1;
                redraw_dock();
                run_command_from_mouse(commands[i]);
                return;
            }
            x += 48;
        }
        if (dx >= 1280 - 90) {                  /* clock -> calendar */
            open_popup(1, 0, 0);
            return;
        }
        if (dx >= 1280 - 258) {                 /* tray -> quick settings */
            open_popup(2, 0, 0);
            return;
        }
        if (dx < 200) {                         /* widgets -> calendar */
            open_popup(1, 0, 0);
            return;
        }
        return;
    }

    /* Desktop icons: visible beside the shell window, clickable
     * unless the window itself covers that spot. */
    if (dx >= 28 && dx < 120 &&
        !(g_shell_open && dx >= g_win_x && dx < g_win_x + g_win_w &&
          dy >= g_win_y && dy < g_win_y + g_win_h)) {
        const char *commands[4] = {"explorer", "terminal",
                                   "browser example.com", "settings"};
        for (int i = 0; i < 4; i++) {
            int iy = 70 + i * 104;
            if (dy >= iy - 6 && dy < iy + 102) {
                run_command_from_mouse(commands[i]);
                return;
            }
        }
    }

    /* Terminal caption buttons. */
    if (g_shell_open && !g_editor_open) {
        int ctl = window_control_at(g_win_x, g_win_y, g_win_w, dx, dy);
        if (ctl == 0) {                         /* minimize: keep ws */
            g_shell_open = 0;
            g_dock_active = -1;
            draw_shell_static();
            return;
        }
        if (ctl == 2) {                         /* close */
            close_terminal();
            return;
        }
        if (ctl == 1) {                         /* maximize toggle */
            if (g_win_max) {
                g_win_max = 0;
                if (g_free_valid) {
                    g_win_x = g_free_x; g_win_y = g_free_y;
                    g_win_w = g_free_w; g_win_h = g_free_h;
                }
            } else {
                if (!g_tiling) {
                    g_free_x = g_win_x; g_free_y = g_win_y;
                    g_free_w = g_win_w; g_free_h = g_win_h;
                    g_free_valid = 1;
                }
                g_tiling = 0;
                g_win_max = 1;
                g_win_x = 16; g_win_y = 54;
                g_win_w = 1248; g_win_h = 600;
            }
            redraw_shell_full();
            return;
        }
    }
}

static int clamp_rel(int v)
{
    if (v > 10000) return 10000;
    if (v < -10000) return -10000;
    return v;
}

/* One poll must never teleport the cursor. Firmware pointer reports can
 * occasionally contain a huge delta (or several devices can report the
 * same motion), which looked like the cursor warping to the right. */
static void mouse_queue_move(int dx, int dy)
{
    g_mouse_pending_x += dx;
    g_mouse_pending_y += dy;
    if (g_mouse_pending_x > 720) g_mouse_pending_x = 720;
    if (g_mouse_pending_x < -720) g_mouse_pending_x = -720;
    if (g_mouse_pending_y > 720) g_mouse_pending_y = 720;
    if (g_mouse_pending_y < -720) g_mouse_pending_y = -720;
}

static void mouse_apply_pending(void)
{
    if (!g_mouse_pending_x && !g_mouse_pending_y)
        return;
    int dx = g_mouse_pending_x;
    int dy = g_mouse_pending_y;
    g_mouse_pending_x = 0;
    g_mouse_pending_y = 0;
    mouse_move_to(g_mouse_target_x + dx, g_mouse_target_y + dy);
}

/* --- region save/restore + taskbar tooltips ------------------------------ */
static u32 g_region_save[2100 * 1200];
static int g_region_x, g_region_y, g_region_w, g_region_h, g_region_valid;
static void region_save(int dx, int dy, int dw, int dh)
{
    if (!g_back)
        return;
    int x = sx(dx), y = sy(dy);
    int w = sx(dx + dw) - x, h = sy(dy + dh) - y;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)g_fb_w) w = (int)g_fb_w - x;
    if (y + h > (int)g_fb_h) h = (int)g_fb_h - y;
    if (w <= 0 || h <= 0 || w > 2100 || h > 1200)
        return;
    g_region_x = x; g_region_y = y; g_region_w = w; g_region_h = h;
    for (int row = 0; row < h; row++) {
        u32 *src = g_back + (u64)(y + row) * g_fb_pitch + x;
        u32 *dst = g_region_save + row * 2100;
        for (int col = 0; col < w; col++)
            dst[col] = src[col];
    }
    g_region_valid = 1;
}
static void region_restore(void)
{
    if (!g_back || !g_region_valid)
        return;
    mouse_hide();
    for (int row = 0; row < g_region_h; row++) {
        u32 *dst = g_back + (u64)(g_region_y + row) * g_fb_pitch + g_region_x;
        u32 *src = g_region_save + row * 2100;
        for (int col = 0; col < g_region_w; col++)
            dst[col] = src[col];
    }
    g_dirty_x0 = g_region_x; g_dirty_y0 = g_region_y;
    g_dirty_x1 = g_region_x + g_region_w;
    g_dirty_y1 = g_region_y + g_region_h;
    mouse_show();
}

static int g_tooltip_region = -1;
static int g_tooltip_shown;
static u64 g_tooltip_since;
static const char *tooltip_text(int region, char *buf, int cap)
{
    switch (region) {
    case 0: return "Start (Win key)";
    case 1: return "Search";
    case 2: return "Task view / launcher";
    case 3: return "Terminal";
    case 4: return "Explorer (Win+E)";
    case 5: return "Browser (Win+B)";
    case 6: return "Settings (Win+I)";
    case 7:
        if (g_have_ip) {
            copy_bounded(buf, cap, "Network: ");
            fmt_ip(buf, cap, g_ip);
            return buf;
        }
        return "Network: not connected (dhcp)";
    case 8:
        copy_bounded(buf, cap, "Volume: ");
        fmt_num(buf, cap, g_hda_volume);
        append_bounded(buf, cap, g_muted ? "% muted (wheel / click)"
                                          : "% (wheel / click)");
        return buf;
    case 9: return battery_status_text(buf, cap);
    case 10: {
        efi_time now;
        if (get_time(&now) == 0) {
            char tmp[32];
            int o = 0;
            tmp[o++] = (char)('0' + (now.year / 1000) % 10);
            tmp[o++] = (char)('0' + (now.year / 100) % 10);
            tmp[o++] = (char)('0' + (now.year / 10) % 10);
            tmp[o++] = (char)('0' + now.year % 10);
            tmp[o++] = '/';
            tmp[o++] = (char)('0' + (now.month / 10) % 10);
            tmp[o++] = (char)('0' + now.month % 10);
            tmp[o++] = '/';
            tmp[o++] = (char)('0' + (now.day / 10) % 10);
            tmp[o++] = (char)('0' + now.day % 10);
            tmp[o++] = ' ';
            tmp[o++] = (char)('0' + (now.hour / 10) % 10);
            tmp[o++] = (char)('0' + now.hour % 10);
            tmp[o++] = ':';
            tmp[o++] = (char)('0' + (now.minute / 10) % 10);
            tmp[o++] = (char)('0' + now.minute % 10);
            tmp[o] = 0;
            copy_bounded(buf, cap, tmp);
            return buf;
        }
        return "Clock";
    }
    case 11: return "MASSANGO widgets";
    default: return "";
    }
}
static int taskbar_region_at(int dx, int dy)
{
    if (dy < TASKBAR_Y || dy >= TASKBAR_Y + TASKBAR_H)
        return -1;
    if (dx < 200) return 11;
    int x = TASKBAR_CENTER_X;
    if (dx >= x && dx < x + 40) return 0;
    x += 48;
    if (dx >= x && dx < x + 120) return 1;
    x += 128;
    for (int i = 0; i < 5; i++) {
        if (dx >= x && dx < x + 40)
            return 2 + i;
        x += 48;
    }
    int tx = 1280 - 248;
    if (dx >= tx + 16 && dx < tx + 52) return 7;
    if (dx >= tx + 52 && dx < tx + 86) return 8;
    if (dx >= tx + 86 && dx < tx + 160) return 9;
    if (dx >= 1280 - 90) return 10;
    return -1;
}
static u32 g_tooltip_save[1024 * 192];
static int g_tip_x, g_tip_y, g_tip_w, g_tip_h;
static void tooltip_save(int dx, int dy, int dw, int dh)
{
    if (!g_back)
        return;
    int x = sx(dx), y = sy(dy);
    int w = sx(dx + dw) - x, h = sy(dy + dh) - y;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)g_fb_w) w = (int)g_fb_w - x;
    if (y + h > (int)g_fb_h) h = (int)g_fb_h - y;
    if (w <= 0 || h <= 0 || w > 1024 || h > 192)
        return;
    g_tip_x = x; g_tip_y = y; g_tip_w = w; g_tip_h = h;
    for (int row = 0; row < h; row++) {
        u32 *src = g_back + (u64)(y + row) * g_fb_pitch + x;
        u32 *dst = g_tooltip_save + row * 1024;
        for (int col = 0; col < w; col++)
            dst[col] = src[col];
    }
}
static void tooltip_restore(void)
{
    if (!g_back || g_tip_w <= 0)
        return;
    mouse_hide();
    for (int row = 0; row < g_tip_h; row++) {
        u32 *dst = g_back + (u64)(g_tip_y + row) * g_fb_pitch + g_tip_x;
        u32 *src = g_tooltip_save + row * 1024;
        for (int col = 0; col < g_tip_w; col++)
            dst[col] = src[col];
    }
    mark_dirty(g_tip_x, g_tip_y, g_tip_w, g_tip_h);
    g_tip_w = 0;
    mouse_show();
}
static void taskbar_tooltip_update(int dx, int dy)
{
    if (g_launcher_open || g_explorer_open || g_settings_open ||
        g_browser_open || g_editor_open || g_popup || g_lock_open) {
        if (g_tooltip_shown) {          /* never leave it behind */
            tooltip_restore();
            g_tooltip_shown = 0;
            g_tooltip_region = -1;
        }
        return;
    }
    int region = taskbar_region_at(dx, dy);
    if (region != g_tooltip_region) {
        if (g_tooltip_shown) {
            tooltip_restore();
            g_tooltip_shown = 0;
        }
        g_tooltip_region = region;
        g_tooltip_since = read_tsc();
        return;
    }
    if (region < 0 || g_tooltip_shown)
        return;
    if (g_tsc_per_ms && read_tsc() - g_tooltip_since < g_tsc_per_ms * 350)
        return;
    char buf[64];
    const char *text = tooltip_text(region, buf, sizeof(buf));
    int w = text_width(1, 0, text) + 28;
    int x = dx - w / 2;
    if (x < 8) x = 8;
    if (x + w > 1272) x = 1272 - w;
    int y = TASKBAR_Y - 54;
    mouse_hide();
    tooltip_save(x - 2, y - 2, w + 4, 48);
    rounded_rect(x, y, w, 44, 12, 0x1c2736);
    rounded_frame_alpha(x, y, w, 44, 12, 0xffffff, 52);
    draw_text(x + 14, y + 14, 1, 0, COL_TEXT, text);
    mouse_show();
    g_tooltip_shown = 1;
}

extern int g_ps2_super;
static u64 g_super_since;
extern int g_ps2_super_used;
static int g_drag_mode;          /* 1 move, 2 resize */
static int g_drag_off_x, g_drag_off_y;
static int g_drag_start_x, g_drag_start_y;
static int g_drag_start_w, g_drag_start_h, g_drag_start_split;
static u64 g_last_drag_draw;
static int g_drag_dirty;
static int drag_redraw_due(void)
{
    /* Full-screen redraw per mouse packet is what made tiling feel
     * broken: coalesce drag redraws to frame rate, final draw on
     * button release. */
    if (!g_tsc_per_ms)
        return 1;
    u64 now = read_tsc();
    if (now - g_last_drag_draw < g_tsc_per_ms * 100 / 6) {
        g_drag_dirty = 1;
        return 0;
    }
    g_last_drag_draw = now;
    g_drag_dirty = 0;
    return 1;
}
static int g_mouse_right, g_ps2_right;
static int g_mouse_poll_gen;
static int g_simple_left, g_simple_right;
static int g_abs_left, g_abs_right;
static int g_raw_left, g_raw_right;
static u64 g_raw_left_since, g_raw_right_since;
static int g_acc_left, g_acc_right;
static u64 g_ps2_packet_since;
static int g_press_left_active, g_press_left_x, g_press_left_y;
static int g_press_left_context;
static u64 g_press_left_tsc;
static int g_press_right_active, g_press_right_x, g_press_right_y;
static int g_press_right_context;
static u64 g_press_right_tsc;
static int input_context(void)
{
    if (g_lock_open) return 5;
    if (g_editor_open) return 4;
    if (g_explorer_open) return 1;
    if (g_launcher_open) return 2;
    if (g_settings_open) return 3;
    if (g_browser_open) return 7;
    if (g_popup) return 6;
    return 0;
}
/* A button change must persist ~18ms before it is believed. Desynced
 * PS/2 packets toggle button bits for a packet or two; real clicks
 * last far longer. */
static int button_filter(int raw, int *raw_state, u64 *since, int *acc)
{
    u64 now = read_tsc();
    if (raw != *raw_state) {
        *raw_state = raw;
        *since = now;
    }
    if (raw != *acc &&
        (!g_tsc_per_ms || now - *since >= g_tsc_per_ms * 18))
        *acc = raw;
    return *acc;
}
static void input_reset_buttons(void)
{
    g_ps2_packet_len = 0;
    g_ps2_left = 0;
    g_ps2_right = 0;
    g_simple_left = g_simple_right = 0;
    g_abs_left = g_abs_right = 0;
    g_raw_left = g_raw_right = 0;
    g_acc_left = g_acc_right = 0;
    g_mouse_left = 0;
    g_mouse_right = 0;
    g_press_left_active = 0;
    g_press_right_active = 0;
    g_drag_mode = 0;
}
static void mouse_poll(void)
{
    if (!g_graphics)
        return;
    int poll_gen = ++g_mouse_poll_gen;
    int raw_left = 0;
    int raw_right = 0;
    int wheel = 0;

    for (int i = 0; i < g_simple_pointer_count; i++) {
        void *pointer = g_simple_pointers[i];
        simple_pointer_get_state get_state =
            *(simple_pointer_get_state *)((char *)pointer + 8);
        simple_pointer_state state;
        if (get_state(pointer, &state) != 0)
            continue;
        /* Persistent: GetState may only report on change, so a held
         * button must not read as released on the next poll. */
        g_simple_left = state.left_button ? 1 : 0;
        g_simple_right = state.right_button ? 1 : 0;
        wheel += state.relative_movement_z;

        simple_pointer_mode *mode =
            *(simple_pointer_mode **)((char *)pointer + 24);
        int rel_x = clamp_rel(state.relative_movement_x);
        int rel_y = clamp_rel(state.relative_movement_y);
        if (mode && mode->resolution_x > 0)
            g_mouse_frac_x += rel_x * 2500 / (int)mode->resolution_x;
        else
            g_mouse_frac_x += rel_x * 1500;
        if (mode && mode->resolution_y > 0)
            g_mouse_frac_y += rel_y * 2500 / (int)mode->resolution_y;
        else
            g_mouse_frac_y += rel_y * 1500;

        int move_x = g_mouse_frac_x / 1000;
        int move_y = g_mouse_frac_y / 1000;
        g_mouse_frac_x %= 1000;
        g_mouse_frac_y %= 1000;
        if (move_x || move_y)
            mouse_queue_move(move_x, move_y);
    }

    for (int i = 0; i < g_absolute_pointer_count; i++) {
        void *pointer = g_absolute_pointers[i];
        absolute_pointer_get_state get_state =
            *(absolute_pointer_get_state *)((char *)pointer + 8);
        absolute_pointer_state state;
        if (get_state(pointer, &state) != 0)
            continue;
        g_abs_left = (state.active_buttons & 1) ? 1 : 0;
        g_abs_right = (state.active_buttons & 2) ? 1 : 0;
        absolute_pointer_mode *mode =
            *(absolute_pointer_mode **)((char *)pointer + 24);
        if (mode && mode->absolute_max_x > mode->absolute_min_x &&
            mode->absolute_max_y > mode->absolute_min_y) {
            /* Clamp before subtracting: a report below the minimum would
             * otherwise underflow to a huge coordinate and warp right. */
            u64 cur_x = state.current_x;
            u64 cur_y = state.current_y;
            if (cur_x < mode->absolute_min_x) cur_x = mode->absolute_min_x;
            if (cur_x > mode->absolute_max_x) cur_x = mode->absolute_max_x;
            if (cur_y < mode->absolute_min_y) cur_y = mode->absolute_min_y;
            if (cur_y > mode->absolute_max_y) cur_y = mode->absolute_max_y;
            u64 x = (cur_x - mode->absolute_min_x) *
                    (u64)(g_fb_w - 1) /
                    (mode->absolute_max_x - mode->absolute_min_x);
            u64 y = (cur_y - mode->absolute_min_y) *
                    (u64)(g_fb_h - 1) /
                    (mode->absolute_max_y - mode->absolute_min_y);
            int ix = (int)x, iy = (int)y;
            int adx = ix - g_last_abs_x;
            int ady = iy - g_last_abs_y;
            if (adx < 0) adx = -adx;
            if (ady < 0) ady = -ady;
            if (g_last_abs_x < 0) {
                g_last_abs_x = ix;
                g_last_abs_y = iy;
            } else if (adx > 1 || ady > 1) {
                g_last_abs_x = ix;
                g_last_abs_y = iy;
                g_mouse_pending_x = 0;
                g_mouse_pending_y = 0;
                mouse_move_to(ix, iy);
            }
        }
    }

    if (g_ps2_mouse) {
        for (;;) {
            u8 status = inb(0x64);
            if ((status & 0x01) == 0 || (status & 0x20) == 0)
                break;
            u8 byte = inb(0x60);
            /* A half-read packet older than 20ms lost a byte; resync
             * instead of assembling a garbage packet from two halves. */
            if (g_ps2_packet_len > 0 && g_tsc_per_ms &&
                read_tsc() - g_ps2_packet_since > g_tsc_per_ms * 20)
                g_ps2_packet_len = 0;
            if (g_ps2_packet_len == 0 && (byte & 0x08) == 0)
                continue;       /* resynchronise on packet bit 3 */
            if (g_ps2_packet_len == 0)
                g_ps2_packet_since = read_tsc();
            g_ps2_packet[g_ps2_packet_len++] = byte;
            int packet_size = g_ps2_wheel ? 4 : 3;
            if (g_ps2_packet_len == packet_size) {
                int dx = g_ps2_packet[1] - ((g_ps2_packet[0] << 4) & 0x100);
                int dy = g_ps2_packet[2] - ((g_ps2_packet[0] << 3) & 0x100);
                int overflow = g_ps2_packet[0] & 0xc0;
                int absurd = dx > 80 || dx < -80 || dy > 80 || dy < -80;
                g_ps2_packet_len = 0;
                if (overflow || absurd) {
                    /* Desynchronised garbage: do NOT update button
                     * state from it. This was a source of clicks
                     * nobody made. */
                    g_ps2_dropped++;
                    continue;
                }
                g_ps2_left = g_ps2_packet[0] & 0x01;
                g_ps2_right = (g_ps2_packet[0] >> 1) & 0x01;
                if (g_ps2_wheel) {
                    int z = g_ps2_packet[3] & 0x0f;
                    if (z & 0x08) z -= 16;
                    wheel += z;
                }
                if (dx || dy) {
                    g_ps2_frac_x += dx;
                    g_ps2_frac_y += dy;
                    int move_x = g_ps2_frac_x / g_mouse_sens;
                    int move_y = g_ps2_frac_y / g_mouse_sens;
                    g_ps2_frac_x %= g_mouse_sens;
                    g_ps2_frac_y %= g_mouse_sens;
                    if (move_x || move_y)
                        mouse_queue_move(move_x, -move_y);
                }
            }
        }
    }
    usb_mouse_poll(&wheel);
    raw_left = g_simple_left | g_abs_left | g_ps2_left | g_usb_left;
    raw_right = g_simple_right | g_abs_right | g_ps2_right | g_usb_right;
    int left = button_filter(raw_left, &g_raw_left, &g_raw_left_since,
                             &g_acc_left);
    int right_btn = button_filter(raw_right, &g_raw_right,
                                  &g_raw_right_since, &g_acc_right);

    mouse_apply_pending();
    if (g_mouse_target_x != g_mouse_x || g_mouse_target_y != g_mouse_y)
        mouse_move_to(g_mouse_target_x, g_mouse_target_y);
    if (g_mouse_pump_only) {
        /* Loading: cursor moves, but no click/wheel dispatch into
         * a half-loaded page (and no nested app loops). */
        g_mouse_left = left;
        g_mouse_right = right_btn;
        if (!g_mouse_visible && g_graphics)
            mouse_show();
        return;
    }

    {
        int wdx = (g_mouse_target_x - g_xoff) * 256 / g_scale256;
        int wdy = (g_mouse_target_y - g_yoff) * 256 / g_scale256;
        if (wheel != 0 && wdy >= TASKBAR_Y && wdx >= 1084 &&
            wdx < 1118 && !g_lock_open) {
            /* wheel over the tray: volume */
            set_volume(g_hda_volume + wheel * 5, 1);
            redraw_dock();
            wheel = 0;
        }
    }
    if (wheel != 0 && g_browser_open && !g_popup && !g_lock_open)
        g_ui_wheel += wheel;
    else if (wheel != 0 && g_shell_open && !g_editor_open && !g_popup && !g_lock_open &&
        !g_explorer_open && !g_launcher_open && !g_settings_open) {
        int total = shell_wrapped_rows(shell_cols());
        int max_scroll = total > shell_rows() ? total - shell_rows() : 0;
        g_scroll_up += wheel;
        if (g_scroll_up < 0) g_scroll_up = 0;
        if (g_scroll_up > max_scroll) g_scroll_up = max_scroll;
        render_shell_content(g_input);
    }

    {
        int dx = (g_mouse_target_x - g_xoff) * 256 / g_scale256;
        int dy = (g_mouse_target_y - g_yoff) * 256 / g_scale256;
        int right = right_btn;
        int app_open = g_explorer_open || g_launcher_open ||
                       g_settings_open || g_browser_open;
        u64 now = read_tsc();

        /* Right press: only Win+right-drag starts here. A plain right
         * click fires on release (below), like Windows, so a spurious
         * short button pulse never opens a menu. */
        if (right && !g_mouse_right) {
            g_press_right_active = 1;
            g_press_right_x = dx;
            g_press_right_y = dy;
            g_press_right_tsc = now;
            g_press_right_context = input_context();
            if (g_ps2_super && !g_editor_open && g_shell_open &&
                !app_open && !g_popup && !g_lock_open) {
                g_drag_mode = 2;
                g_ps2_super_used = 1;
                g_drag_start_x = dx;
                g_drag_start_y = dy;
                g_drag_start_w = g_win_w;
                g_drag_start_h = g_win_h;
                g_drag_start_split = g_split_permille;
                g_last_drag_draw = 0;
            }
        }
        if (g_drag_mode == 2 && right) {
            int changed = 0;
            if (g_tiling) {
                int split = g_drag_start_split +
                            (dx - g_drag_start_x) * 1000 / 1248;
                if (split < 340) split = 340;
                if (split > 780) split = 780;
                if (split != g_split_permille) {
                    g_split_permille = split;
                    changed = 1;
                }
            } else {
                int nw = g_drag_start_w + (dx - g_drag_start_x);
                int nh = g_drag_start_h + (dy - g_drag_start_y);
                if (nw < 420) nw = 420;
                if (nh < 260) nh = 260;
                if (g_win_x + nw > 1272) nw = 1272 - g_win_x;
                if (g_win_y + nh > 664) nh = 664 - g_win_y;
                if (nw != g_win_w || nh != g_win_h) {
                    g_win_w = nw;
                    g_win_h = nh;
                    g_win_max = 0;
                    changed = 1;
                }
            }
            if (changed && drag_redraw_due())
                redraw_shell_full();
        }
        if (!right && g_mouse_right) {
            if (g_drag_mode == 2) {
                g_drag_mode = 0;
                if (g_drag_dirty) {
                    g_drag_dirty = 0;
                    redraw_shell_full();
                }
            } else if (g_press_right_active && !g_ps2_super &&
                       !g_editor_open && !g_lock_open &&
                       (!g_tsc_per_ms ||
                        now - g_press_right_tsc >= g_tsc_per_ms * 35) &&
                       dx - g_press_right_x <= 14 &&
                       g_press_right_x - dx <= 14 &&
                       dy - g_press_right_y <= 14 &&
                       g_press_right_y - dy <= 14 &&
                       input_context() == g_press_right_context) {
                int px = g_press_right_x, py = g_press_right_y;
                if (app_open) {
                    g_ui_right_click_x = px;
                    g_ui_right_click_y = py;
                    g_ui_right_click_pending = 1;
                } else if (g_popup) {
                    close_popup();
                } else if (py < TASKBAR_Y &&
                           (!g_shell_open || px < g_win_x ||
                            px >= g_win_x + g_win_w || py < g_win_y ||
                            py >= g_win_y + g_win_h)) {
                    open_popup(3, px > 1000 ? 1000 : px,
                               py > 400 ? 400 : py);
                }
            }
            g_press_right_active = 0;
        }

        /* Slider drag: press on a registered slider grabs it;
         * tracking continues while held, release ends without a
         * click. This is what makes sliders usable. */
        if (left && !g_mouse_left && !g_slider_drag) {
            for (int i = 0; i < 4; i++) {
                int kind = g_slider_rects[i].kind;
                if (!kind)
                    continue;
                if ((kind <= 2 && g_popup != 2) ||
                    (kind >= 3 && !g_settings_open))
                    continue;
                int sx2 = g_slider_rects[i].x;
                int sy2 = g_slider_rects[i].y;
                int sw2 = g_slider_rects[i].w;
                if (dx >= sx2 - 12 && dx < sx2 + sw2 + 12 &&
                    dy >= sy2 - 14 && dy < sy2 + 22) {
                    g_slider_drag = kind;
                    int value = slider_value_at(sx2, sw2, dx);
                    if (kind == 1 || kind == 3)
                        set_volume(value, 1);
                    else if (backlight_available()) {
                        backlight_apply(value);
                        fs_save_if_changed();
                    }
                    if (kind <= 2)
                        draw_popup();
                    else
                        draw_settings_fast();
                    break;
                }
            }
        }
        if (g_slider_drag && left) {
            for (int i = 0; i < 4; i++) {
                if (g_slider_rects[i].kind != g_slider_drag)
                    continue;
                int value = slider_value_at(g_slider_rects[i].x,
                                            g_slider_rects[i].w, dx);
                int changed = 0;
                if (g_slider_drag == 1 || g_slider_drag == 3) {
                    if (value != g_hda_volume || g_muted) {
                        set_volume(value, 1);
                        changed = 1;
                    }
                } else if (backlight_available() &&
                           value != g_brightness) {
                    backlight_apply(value);
                    fs_save_if_changed();
                    changed = 1;
                }
                if (changed) {
                    if (g_slider_drag <= 2)
                        draw_popup();
                    else
                        draw_settings_fast();
                }
            }
        }
        if (g_slider_drag && !left) {
            g_slider_drag = 0;
            g_press_left_active = 0;
        }

        /* Left press: record it, maybe start a titlebar drag. The
         * click itself fires on release. */
        if (left && !g_mouse_left && !g_slider_drag) {
            g_press_left_active = 1;
            g_press_left_x = dx;
            g_press_left_y = dy;
            g_press_left_tsc = now;
            g_press_left_context = input_context();
            if (!g_tiling && !g_win_max && g_shell_open &&
                !g_editor_open && !app_open && !g_popup && !g_lock_open &&
                dx >= g_win_x && dx < g_win_x + g_win_w &&
                dy >= g_win_y && dy < g_win_y + 30 &&
                window_control_at(g_win_x, g_win_y, g_win_w, dx, dy) < 0) {
                g_drag_mode = 1;
                g_drag_off_x = dx - g_win_x;
                g_drag_off_y = dy - g_win_y;
                g_last_drag_draw = 0;
            }
        }
        if (g_drag_mode == 1 && left) {
            int nx = dx - g_drag_off_x;
            int ny = dy - g_drag_off_y;
            if (nx < 0) nx = 0;
            if (ny < 40) ny = 40;
            if (nx + g_win_w > 1280) nx = 1280 - g_win_w;
            if (ny + g_win_h > 672) ny = 672 - g_win_h;
            if (nx != g_win_x || ny != g_win_y) {
                g_win_x = nx;
                g_win_y = ny;
                if (drag_redraw_due())
                    redraw_shell_full();
            }
        }
        if (!left && g_mouse_left) {
            int was_drag = g_drag_mode == 1;
            if (was_drag) {
                g_drag_mode = 0;
                if (g_drag_dirty) {
                    g_drag_dirty = 0;
                    redraw_shell_full();
                }
            } else if (!g_slider_drag && g_press_left_active &&
                       (!g_tsc_per_ms ||
                        now - g_press_left_tsc >= g_tsc_per_ms * 35) &&
                       dx - g_press_left_x <= 16 &&
                       g_press_left_x - dx <= 16 &&
                       dy - g_press_left_y <= 16 &&
                       g_press_left_y - dy <= 16 &&
                       input_context() == g_press_left_context) {
                int px = g_press_left_x, py = g_press_left_y;
                g_press_left_active = 0;
                /* Consume the edge before dispatch: mouse_click can
                 * nest a whole app loop that polls the mouse itself.
                 * Leaving g_mouse_left stale made the nested loop
                 * re-fire the same click ~0.5s later, toggling back
                 * to the previous screen. */
                g_mouse_left = left;
                g_mouse_right = right;
                mouse_click(px, py);
                if (poll_gen != g_mouse_poll_gen)
                    return;     /* nested polls own the state now */
            }
            g_press_left_active = 0;
        }
        g_mouse_right = right;
        taskbar_tooltip_update(dx, dy);
    }
    if (!g_mouse_visible && g_graphics)
        mouse_show();
    g_mouse_left = left;
}

/* --- notepad -------------------------------------------------------------- */

static void render_editor(const char *path, const char *buf, const char *status)
{
    if (!g_graphics)
        return;
    mouse_hide();
    rect(66, 96, 1148, 526, COL_WINDOW);
    char title[LINE_LEN];
    scopy(title, g_editor_nano ? "GNU nano - " : "notepad - ");
    sappend(title, path);
    draw_text_clipped(88, 112, 1100, COL_ACCENT, title);
    int y = 142;
    int x = 88;
    int col = 0;
    for (int i = 0; buf[i] && y < 580; i++) {
        if (buf[i] == '\n' || col >= 104) {
            y += 22;
            x = 88;
            col = 0;
            if (buf[i] == '\n')
                continue;
        }
        char one[2] = {buf[i], 0};
        draw_text(x, y, 1, 0, COL_TEXT, one);
        x += 10;
        col++;
    }
    rect(x, y, 8, 16, COL_ACCENT);
    draw_text_clipped(88, 594, 1100, COL_DIM, status);
    mouse_show();
}

static void notepad_editor(const char *path)
{
    fs_init();
    int node = fs_resolve(path);
    if (node < 0)
        node = fs_create("notepad", path, 0);
    if (node < 0)
        return;
    if (g_nodes[node].is_dir) {
        print_error("notepad", path, "Is a directory");
        return;
    }
    static char buf[NODE_CONTENT_LEN];
    copy_bounded(buf, sizeof(buf), g_nodes[node].content);
    int len = slen(buf);
    int dirty = 0;
    int esc_armed = 0;
    const char *status = g_editor_nano ? "^O Write Out    ^X Exit" : "Ctrl+S save    Esc close";
    g_editor_open = 1;
    render_editor(path, buf, status);

    efi_read_key read_key = *(efi_read_key *)((char *)g_st->con_in + 8);
    for (;;) {
        mouse_poll();
        efi_input_key key;
        int ps2 = ps2_keyboard_poll(&key);
        if (ps2 == 2) {
            stall_ms(1);
            continue;           /* Win shortcuts do not leave the editor */
        }
        if (!ps2 && read_key(g_st->con_in, &key) != 0) {
            stall_ms(1);
            continue;
        }
        u16 ch = key.unicode_char;
        if (key.scan_code == 0x17 || ch == 24 ||
            (key.scan_code == 14 && g_ps2_alt)) {  /* Esc/Ctrl+X/Alt+F4 */
            if (dirty && !esc_armed) {
                esc_armed = 1;
                status = "Unsaved changes. Save first, or exit again to discard.";
                render_editor(path, buf, status);
                continue;
            }
            break;
        }
        esc_armed = 0;
        if (ch == 19 || ch == 15) {            /* Ctrl+S / Ctrl+O */
            copy_bounded(g_nodes[node].content, NODE_CONTENT_LEN, buf);
            fs_save_if_changed();
            dirty = 0;
            status = g_editor_nano ? "Wrote file. ^X Exit" : "Saved. Esc close.";
            render_editor(path, buf, status);
        } else if (ch == '\r' || ch == '\n') {
            if (len < (int)sizeof(buf) - 1) {
                buf[len++] = '\n';
                buf[len] = 0;
                dirty = 1;
                status = g_editor_nano ? "^O Write Out    ^X Exit" : "Ctrl+S save    Esc close";
                render_editor(path, buf, status);
            }
        } else if (ch == 8) {
            if (len > 0) {
                buf[--len] = 0;
                dirty = 1;
                status = g_editor_nano ? "^O Write Out    ^X Exit" : "Ctrl+S save    Esc close";
                render_editor(path, buf, status);
            }
        } else if (ch == 9) {
            for (int i = 0; i < 4 && len < (int)sizeof(buf) - 1; i++)
                buf[len++] = ' ';
            buf[len] = 0;
            dirty = 1;
            render_editor(path, buf, status);
        } else if (ch >= 32 && ch <= 126 && len < (int)sizeof(buf) - 1) {
            buf[len++] = (char)ch;
            buf[len] = 0;
            dirty = 1;
            status = g_editor_nano ? "^O Write Out    ^X Exit" : "Ctrl+S save    Esc close";
            render_editor(path, buf, status);
        }
    }
    g_editor_open = 0;
    print_line(dirty ? "editor: closed without saving" : "editor: closed");
}

/* --- Tab completion --------------------------------------------------------- */
static void complete_input(void)
{
    int start = g_input_len;
    while (start > 0 && g_input[start - 1] != ' ')
        start--;
    int first = 1;
    for (int i = 0; i < start; i++)
        if (g_input[i] != ' ')
            first = 0;
    char prefix[80];
    copy_bounded(prefix, sizeof(prefix), g_input + start);

    static char cand[32][80];
    static char suffix[32];
    int count = 0;
    if (first) {
        for (int i = 0; g_commands[i] && count < 128; i++) {
            if (starts(g_commands[i], prefix)) {
                copy_bounded(cand[count], 80, g_commands[i]);
                suffix[count++] = ' ';
            }
        }
    } else {
        char dirpart[80];
        char base[80];
        int slash = -1;
        for (int i = 0; prefix[i]; i++)
            if (prefix[i] == '/')
                slash = i;
        if (slash >= 0) {
            copy_bounded(dirpart, sizeof(dirpart), prefix);
            dirpart[slash + 1] = 0;
            copy_bounded(base, sizeof(base), prefix + slash + 1);
        } else {
            dirpart[0] = 0;
            copy_bounded(base, sizeof(base), prefix);
        }
        int dir = dirpart[0] ? fs_resolve(dirpart) : g_cwd;
        if (dir >= 0 && g_nodes[dir].is_dir) {
            for (int i = 0; i < g_node_count && count < 128; i++) {
                if (!g_nodes[i].used || g_nodes[i].parent != dir)
                    continue;
                if (starts(g_nodes[i].name, base)) {
                    copy_bounded(cand[count], 80, dirpart);
                    append_bounded(cand[count], 80, g_nodes[i].name);
                    suffix[count++] = g_nodes[i].is_dir ? '/' : ' ';
                }
            }
        }
    }
    if (count == 0)
        return;

    int common = slen(cand[0]);
    for (int i = 1; i < count; i++) {
        int j = 0;
        while (j < common && cand[0][j] && cand[0][j] == cand[i][j])
            j++;
        common = j;
    }
    if (count > 1 && common <= slen(prefix)) {
        char line[LINE_LEN];
        line[0] = 0;
        for (int i = 0; i < count; i++) {
            if (slen(line) + slen(cand[i]) + 3 >= LINE_LEN) {
                print_line(line);
                line[0] = 0;
            }
            if (line[0]) sappend(line, "  ");
            sappend(line, cand[i]);
            if (suffix[i] == '/') sappend(line, "/");
        }
        if (line[0]) print_line(line);
        if (g_graphics) render_shell_content(g_input);
        return;
    }

    char completed[80];
    copy_bounded(completed, sizeof(completed), cand[0]);
    completed[common] = 0;
    if (count == 1 && suffix[0]) {
        int n = slen(completed);
        if (n < 78) {
            completed[n] = suffix[0];
            completed[n + 1] = 0;
        }
    }
    g_input[start] = 0;
    append_bounded(g_input, 80, completed);
    g_input_len = slen(g_input);
    if (g_graphics) render_input_line(g_input);
}

/* --- Explorer, launcher/Start menu, PS/2 keyboard Super key ------------- */
int g_explorer_open;
int g_launcher_open;
int g_settings_open;
int g_browser_open;
int g_ui_wheel;
int g_ui_click_pending, g_ui_click_x, g_ui_click_y;
int g_ui_right_click_pending, g_ui_right_click_x, g_ui_right_click_y;
static int g_pending_super;
static int g_pending_click, g_pending_click_x, g_pending_click_y;
/* PS/2 keyboard: UEFI console input never reports the Super key, so read
 * scancodes directly. Returns 1 with a key, 2 with a Super shortcut
 * (unicode_char = shortcut key), 0 when nothing is waiting. */
int g_ps2_super;
static int g_ps2_shift, g_ps2_ctrl, g_ps2_e0, g_ps2_alt;
int g_ps2_super_used;
static int ps2_keyboard_poll(efi_input_key *key)
{
    u8 status = inb(0x64);
    if (!(status & 0x01) || (status & 0x20))
        return 0;
    u8 code = inb(0x60);
    if (code == 0xe0) {
        g_ps2_e0 = 1;
        return 0;
    }
    int released = (code & 0x80) != 0;
    int make = code & 0x7f;
    int e0 = g_ps2_e0;
    g_ps2_e0 = 0;
    if (e0 && (make == 0x5b || make == 0x5c)) {
        if (!released) {
            g_ps2_super = 1;
            g_ps2_super_used = 0;
            g_super_since = read_tsc();
        } else {
            int tap = g_ps2_super && !g_ps2_super_used;
            g_ps2_super = 0;
            if (tap) {
                /* Win key tapped alone: open the launcher on release. */
                key->scan_code = 0;
                key->unicode_char = ' ';
                return 2;
            }
        }
        return 0;
    }
    if (make == 0x38) {                 /* Alt (left or right) */
        g_ps2_alt = !released;
        return 0;
    }
    if (make == 0x2a || make == 0x36) {
        g_ps2_shift = !released;
        return 0;
    }
    if (make == 0x1d) {
        g_ps2_ctrl = !released;
        return 0;
    }
    if (released)
        return 0;
    key->scan_code = 0;
    key->unicode_char = 0;
    if (!e0 && make >= 0x3b && make <= 0x44) {  /* F1-F10 */
        key->scan_code = (u16)(11 + (make - 0x3b));
        return 1;
    }
    if (!e0 && (make == 0x57 || make == 0x58)) { /* F11/F12 */
        key->scan_code = (u16)(make == 0x57 ? 21 : 22);
        return 1;
    }
    if (e0) {
        if (make == 0x48) key->scan_code = 1;       /* Up */
        else if (make == 0x50) key->scan_code = 2;  /* Down */
        else if (make == 0x4d) key->scan_code = 3;  /* Right */
        else if (make == 0x4b) key->scan_code = 4;  /* Left */
        else if (make == 0x49) key->scan_code = 9;  /* PgUp */
        else if (make == 0x51) key->scan_code = 10; /* PgDn */
        else if (make == 0x47) key->scan_code = 5;  /* Home */
        else if (make == 0x4f) key->scan_code = 6;  /* End */
        else if (make == 0x1c) key->unicode_char = '\r';
        else return 0;
        if (g_ps2_super && key->unicode_char == '\r') {
            g_ps2_super_used = 1;
            return 2;
        }
        return 1;
    }
    static const char rows[] =
        "" "1234567890-=\b\t" "qwertyuiop[]\r" " " "asdfghjkl;'`" " " "\\zxcvbnm,./";
    static const char rows_shift[] =
        "" "!@#$%^&*()_+\b\t" "QWERTYUIOP{}\r" " " "ASDFGHJKL:\"~" " " "|ZXCVBNM<>?";
    char ch = 0;
    if (make == 0x39) ch = ' ';
    else if (make >= 0x01 && make <= 0x35) {
        const char *table = g_ps2_shift ? rows_shift : rows;
        int idx = make - 1;
        if (idx < (int)sizeof(rows) - 1) ch = table[idx];
    }
    if (!ch)
        return 0;
    if (ch == 0x1b) {
        key->scan_code = 0x17;
        return 1;
    }
    if (g_ps2_ctrl && ch >= 'a' && ch <= 'z')
        ch = (char)(ch - 'a' + 1);
    key->unicode_char = (u16)(u8)ch;
    if (g_ps2_super && g_tsc_per_ms &&
        read_tsc() - g_super_since < g_tsc_per_ms * 2000) {
        g_ps2_super_used = 1;
        return 2;
    }
    if (g_ps2_super)
        g_ps2_super = 0;    /* stale Win state: treat as plain key */
    return 1;
}

static void launch_app(int app, const char *arg);
static void switch_workspace(int target)
{
    if (target < 0 || target > 4 || target == g_workspace)
        return;
    g_workspace = target;
    fs_save_if_changed();
    g_shell_open = g_shell_ws == target;
    g_dock_active = g_shell_open ? 2 : -1;
    g_popup = 0;
    redraw_shell_full();
    int app = g_focus_app[target];
    if (app > 0 && app < APP_COUNT && g_app_ws[app] == target) {
        g_pending_launch = app;
        g_pending_launch_arg[0] = 0;
    }
}
static void open_terminal(void)
{
    if (g_shell_ws >= 0 && g_shell_ws != g_workspace)
        switch_workspace(g_shell_ws);
    g_shell_ws = g_workspace;
    g_shell_open = 1;
    g_dock_active = 2;
    if (g_graphics)
        redraw_shell_full();
}
static void close_terminal(void)
{
    g_shell_ws = -1;
    g_shell_open = 0;
    g_dock_active = -1;
    if (g_graphics)
        draw_shell_static();
}
static void handle_super_shortcut(u16 ch)
{
    int had_popup = g_popup;
    g_popup = 0;
    g_tooltip_shown = 0;
    g_tip_w = 0;
    if (had_popup && (ch == ' ' || ch == 'e' || ch == 'i' || ch == 'l' ||
                      (ch >= '1' && ch <= '5')))
        redraw_shell_full();    /* erase popup before the app opens */
    if (ch == 'q' || ch == 't' || ch == '\r') {
        open_terminal();
    } else if (ch == 'c') {
        close_terminal();
    } else if (ch == ' ') {
        execute("launcher");
    } else if (ch == 'e') {
        execute("explorer");
    } else if (ch == 'b') {
        execute("browser");
    } else if (ch == 'f') {
        /* Tiling toggle. Remember the free geometry so toggling back
         * restores the window where it was instead of teleporting. */
        if (g_shell_ws >= 0 && g_shell_ws != g_workspace)
            switch_workspace(g_shell_ws);
        g_shell_ws = g_workspace;
        g_shell_open = 1;
        g_dock_active = 2;
        if (!g_tiling) {
            if (!g_win_max) {
                g_free_x = g_win_x; g_free_y = g_win_y;
                g_free_w = g_win_w; g_free_h = g_win_h;
                g_free_valid = 1;
            }
            g_win_max = 0;
            g_tiling = 1;
        } else {
            g_tiling = 0;
            if (g_free_valid) {
                g_win_x = g_free_x; g_win_y = g_free_y;
                g_win_w = g_free_w; g_win_h = g_free_h;
            } else {
                g_win_x = 180; g_win_y = 90; g_win_w = 920; g_win_h = 520;
            }
        }
        draw_shell_static();
        print_line(g_tiling ? "tiling: on (Win+right-drag adjusts split, Win+F free)"
                            : "free window: drag titlebar, Win+right-drag resize");
        render_shell_content(g_input);
    } else if (ch == 'i') {
        execute("settings");
    } else if (ch == 'l') {
        run_lock_screen();
    } else if (ch >= '1' && ch <= '5') {
        switch_workspace(ch - '1');
        if (g_pending_launch && !g_launching) {
            int app = g_pending_launch;
            g_pending_launch = 0;
            launch_app(app, "");
        }
    }
}
/* Inside a modal app: returns 1 when the app should close. own1/own2
 * are the app's toggle keys (close only); any other Win shortcut is
 * queued and run after the app has closed and redrawn. */
static int app_super_key(u16 ch, u16 own1, u16 own2)
{
    if (ch >= '1' && ch <= '5') {
        if (ch - '1' == g_workspace)
            return 0;                   /* already here: stay */
        g_pending_ws_switch = ch - '1';
        return 1;                       /* hide, keep on this workspace */
    }
    if (ch == own1 || ch == own2 || ch == 'c') {
        g_app_close_request = 1;
        return 1;
    }
    g_pending_super = ch;
    return 1;
}
static void run_pending_actions(void)
{
    if (g_launching)
        return;                 /* the launch trampoline handles these */
    if (g_pending_ws_switch >= 0) {
        int target = g_pending_ws_switch;
        g_pending_ws_switch = -1;
        switch_workspace(target);
        if (g_pending_launch) {
            int app = g_pending_launch;
            g_pending_launch = 0;
            launch_app(app, "");
        }
    } else if (g_pending_super) {
        int ch = g_pending_super;
        g_pending_super = 0;
        handle_super_shortcut((u16)ch);
    } else if (g_pending_click) {
        int cx = g_pending_click_x, cy = g_pending_click_y;
        g_pending_click = 0;
        mouse_click(cx, cy);
    }
}

/* Iterative app launcher: switching workspaces or apps from inside a
 * modal app queues the next launch instead of recursing, so bouncing
 * between workspaces does not grow the stack. */
static void run_explorer(void);
static void run_settings(void);
static void run_browser_gui(const char *url);
static void launch_app(int app, const char *arg)
{
    if (!g_graphics || app <= 0 || app >= APP_COUNT)
        return;
    if (g_launching) {
        g_pending_launch = app;
        copy_bounded(g_pending_launch_arg, sizeof(g_pending_launch_arg),
                     arg ? arg : "");
        return;
    }
    g_launching = 1;
    int cur = app;
    char cur_arg[160];
    copy_bounded(cur_arg, sizeof(cur_arg), arg ? arg : "");
    while (cur != APP_NONE) {
        if (g_app_ws[cur] >= 0 && g_app_ws[cur] != g_workspace) {
            /* Already open on another workspace: go to it. */
            int target = g_app_ws[cur];
            g_workspace = target;
            fs_save_if_changed();
            g_shell_open = g_shell_ws == target;
            g_popup = 0;
        }
        g_app_fresh = g_app_ws[cur] < 0;
        if (g_app_fresh)
            g_app_ws[cur] = g_workspace;
        g_focus_app[g_workspace] = cur;
        g_app_close_request = 0;
        if (cur == APP_EXPLORER)
            run_explorer();
        else if (cur == APP_SETTINGS)
            run_settings();
        else if (cur == APP_BROWSER)
            run_browser_gui(cur_arg);
        if (g_app_close_request) {
            g_app_ws[cur] = -1;
            if (g_focus_app[g_workspace] == cur)
                g_focus_app[g_workspace] = APP_NONE;
            g_app_close_request = 0;
        }
        cur = APP_NONE;
        cur_arg[0] = 0;
        if (g_pending_ws_switch >= 0) {
            int target = g_pending_ws_switch;
            g_pending_ws_switch = -1;
            switch_workspace(target);
        }
        if (g_pending_launch) {
            cur = g_pending_launch;
            copy_bounded(cur_arg, sizeof(cur_arg), g_pending_launch_arg);
            g_pending_launch = 0;
            continue;
        }
        if (g_pending_super) {
            int ch = g_pending_super;
            g_pending_super = 0;
            /* handle_super_shortcut may queue a launch via execute() */
            g_launching = 0;
            handle_super_shortcut((u16)ch);
            g_launching = 1;
            if (g_pending_launch) {
                cur = g_pending_launch;
                copy_bounded(cur_arg, sizeof(cur_arg),
                             g_pending_launch_arg);
                g_pending_launch = 0;
                continue;
            }
            if (g_pending_ws_switch >= 0) {
                int target = g_pending_ws_switch;
                g_pending_ws_switch = -1;
                switch_workspace(target);
                if (g_pending_launch) {
                    cur = g_pending_launch;
                    g_pending_launch = 0;
                    continue;
                }
            }
        }
        if (g_pending_click) {
            int cx = g_pending_click_x, cy = g_pending_click_y;
            g_pending_click = 0;
            g_launching = 0;
            mouse_click(cx, cy);
            g_launching = 1;
            if (g_pending_launch) {
                cur = g_pending_launch;
                copy_bounded(cur_arg, sizeof(cur_arg),
                             g_pending_launch_arg);
                g_pending_launch = 0;
                continue;
            }
        }
    }
    g_launching = 0;
    g_dock_active = g_shell_open ? 2 : -1;
    redraw_shell_full();
}

/* Launcher / Start menu: pinned grid + working search over apps and
 * commands. Typing filters; arrows/hjkl move; Enter launches. */
typedef struct {
    const char *name;
    const char *desc;
    const char *cmd;
    int icon;
    u32 color;
    int needs_shell;
} launcher_app;
static const launcher_app g_launcher_all[] = {
    {"Terminal", "Arch-like shell", "terminal", 2, 0x22303f, 0},
    {"Explorer", "Files", "explorer", 3, 0x3a2f1a, 0},
    {"Browser", "MASSANGO Browser", "browser", 4, 0x16324f, 0},
    {"Settings", "System settings", "settings", 5, 0x2a3648, 0},
    {"nano", "Edit notes.txt", "nano notes.txt", 6, 0x2c3a2a, 1},
    {"Calc", "Calculator", "calc", 7, 0x2a3648, 1},
    {"Neofetch", "System info", "neofetch", 8, 0x173a36, 1},
    {"Help", "Command list", "help", 8, 0x2a3648, 1},
    {"IP address", "Network status", "ip", 9, 0x173a36, 1},
    {"DHCP", "Get an IP address", "dhcp", 9, 0x173a36, 1},
    {"Battery", "Charge and AC status", "battery", 11, 0x1e3320, 1},
    {"Audio", "Volume and output", "audio", 8, 0x2a3648, 1},
    {"Lock", "Lock screen", "lock", 10, 0x3a2f1a, 0},
    {"Wallpaper", "Cycle theme", "theme", 1, 0x2a3648, 1},
    {"Sync", "Save to boot USB", "sync", 3, 0x2a3648, 1},
    {"Version", "MASSANGO OS version", "version", 8, 0x2a3648, 1},
    {"Uptime", "Time since boot", "uptime", 8, 0x2a3648, 1},
    {"Wi-Fi", "AX200 probe", "wifi", 9, 0x2a3648, 1},
    {"Devices", "PCI device list", "lspci", 8, 0x2a3648, 1},
    {"Packages", "mpacman", "pacman -Q", 3, 0x2a3648, 1},
    {"Restart", "Reboot MASSANGO OS", "reboot", 10, 0x3a1a1a, 1},
    {"Shut down", "Power off", "poweroff", 10, 0x3a1a1a, 1},
};
#define LAUNCHER_PINNED 8
#define LAUNCHER_ALL (int)(sizeof(g_launcher_all) / sizeof(g_launcher_all[0]))
static int g_launcher_power;
static char g_launcher_query[32];
static int g_launcher_results[LAUNCHER_ALL];
static int g_launcher_result_count;
#define LAUNCHER_X 320
#define LAUNCHER_Y 104
#define LAUNCHER_W 640
#define LAUNCHER_H 512
static int launcher_contains(const char *hay, const char *needle)
{
    if (!needle[0])
        return 1;
    for (int i = 0; hay[i]; i++) {
        int j = 0;
        while (needle[j] && hay[i + j]) {
            char a = hay[i + j], b = needle[j];
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != b)
                break;
            j++;
        }
        if (!needle[j])
            return 1;
    }
    return 0;
}
static void launcher_filter(void)
{
    g_launcher_result_count = 0;
    if (!g_launcher_query[0]) {
        for (int i = 0; i < LAUNCHER_PINNED; i++)
            g_launcher_results[g_launcher_result_count++] = i;
        return;
    }
    for (int i = 0; i < LAUNCHER_ALL; i++) {
        const launcher_app *a = &g_launcher_all[i];
        if (launcher_contains(a->name, g_launcher_query) ||
            launcher_contains(a->cmd, g_launcher_query) ||
            launcher_contains(a->desc, g_launcher_query))
            g_launcher_results[g_launcher_result_count++] = i;
    }
}
static void draw_launcher_at(int selected, int y_offset, int dim)
{
    mouse_hide();
    int x = LAUNCHER_X, y = LAUNCHER_Y + y_offset;
    int w = LAUNCHER_W, h = LAUNCHER_H;
    soft_shadow(x, y, w, h, 24);
    rounded_gradient(x, y, w, h, 24, 0x1e2a3c, 0x141e2c);
    rounded_frame_alpha(x, y, w, h, 24, 0xffffff, 46);
    /* search box */
    rounded_rect(x + 24, y + 20, w - 48, 44, 14, 0x0d141f);
    rounded_frame_alpha(x + 24, y + 20, w - 48, 44, 14,
                        g_launcher_query[0] ? COL_ACCENT : 0xffffff,
                        g_launcher_query[0] ? 170 : 40);
    ring_aa(x + 48, y + 41, 7, 2, COL_DIM, 255);
    rounded_rect(x + 53, y + 47, 8, 3, 2, COL_DIM);
    if (g_launcher_query[0]) {
        draw_text(x + 68, y + 33, 1, 0, COL_TEXT, g_launcher_query);
        int cx = x + 68 + text_width(1, 0, g_launcher_query) + 2;
        rect(cx, y + 32, 2, 20, COL_ACCENT);
    } else {
        draw_text(x + 68, y + 33, 1, 0, COL_FAINT,
                  "Search apps and commands");
    }
    if (!g_launcher_query[0]) {
        draw_text(x + 24, y + 84, 1, 0, COL_TEXT, "Pinned");
        draw_text(x + w - 24 - text_width(1, 0, "Win+1..5 workspace"),
                  y + 84, 1, 0, COL_FAINT, "Win+1..5 workspace");
        for (int i = 0; i < LAUNCHER_PINNED; i++) {
            const launcher_app *a = &g_launcher_all[i];
            int col = i % 4, row = i / 4;
            int ix = x + 24 + col * 148;
            int iy = y + 112 + row * 128;
            if (i == selected) {
                rounded_rect_alpha(ix, iy, 136, 116, 18, 0xffffff, 34);
                rounded_frame_alpha(ix, iy, 136, 116, 18, COL_ACCENT,
                                    150);
            }
            rounded_rect(ix + 38, iy + 14, 60, 60, 16, a->color);
            rounded_frame_alpha(ix + 38, iy + 14, 60, 60, 16,
                                0xffffff, 36);
            draw_app_icon(ix + 68, iy + 44, 17, a->icon);
            draw_text(ix + 68 - text_width(1, 0, a->name) / 2, iy + 84,
                      1, 0, i == selected ? COL_TEXT : COL_DIM, a->name);
        }
        /* status strip: battery / network / workspace */
        int sy = y + 380;
        rounded_rect_alpha(x + 24, sy, w - 48, 52, 14, 0xffffff, 18);
        char batt[64];
        draw_text_clipped(x + 44, sy + 9, 260, COL_DIM,
                          battery_status_text(batt, sizeof(batt)));
        char net[64];
        if (g_have_ip) {
            copy_bounded(net, sizeof(net), "LAN  ");
            fmt_ip(net, sizeof(net), g_ip);
        } else {
            copy_bounded(net, sizeof(net), "LAN  not connected");
        }
        draw_text_clipped(x + 44, sy + 29, 260, COL_DIM, net);
        char ws[48];
        copy_bounded(ws, sizeof(ws), "Workspace ");
        fmt_num(ws, sizeof(ws), g_workspace + 1);
        append_bounded(ws, sizeof(ws), " / 5");
        draw_text(x + w - 44 - text_width(1, 0, ws), sy + 9, 1, 0,
                  COL_DIM, ws);
        char vol[48];
        copy_bounded(vol, sizeof(vol), "Volume ");
        fmt_num(vol, sizeof(vol), g_hda_volume);
        append_bounded(vol, sizeof(vol), g_muted ? "% muted" : "%");
        draw_text(x + w - 44 - text_width(1, 0, vol), sy + 29, 1, 0,
                  COL_DIM, vol);
    } else {
        draw_text(x + 24, y + 84, 1, 0, COL_TEXT, "Results");
        if (g_launcher_result_count == 0)
            draw_text(x + 24, y + 124, 1, 0, COL_DIM,
                      "No matches. Backspace to edit, Esc to clear.");
        int rows = g_launcher_result_count > 7 ? 7
                                               : g_launcher_result_count;
        for (int i = 0; i < rows; i++) {
            const launcher_app *a = &g_launcher_all[g_launcher_results[i]];
            int iy = y + 112 + i * 46;
            if (i == selected) {
                rounded_rect_alpha(x + 24, iy, w - 48, 42, 12,
                                   0xffffff, 36);
                rounded_frame_alpha(x + 24, iy, w - 48, 42, 12,
                                    COL_ACCENT, 140);
            }
            rounded_rect(x + 36, iy + 5, 32, 32, 9, a->color);
            draw_app_icon(x + 52, iy + 21, 10, a->icon);
            draw_text(x + 84, iy + 13, 1, 0, COL_TEXT, a->name);
            draw_text(x + 240, iy + 13, 1, 0, COL_DIM, a->desc);
            draw_text(x + w - 40 - text_width(1, 0, a->cmd), iy + 13,
                      1, 0, COL_FAINT, a->cmd);
        }
    }
    /* footer */
    rect(x + 24, y + h - 68, w - 48, 1, 0x2a3648);
    circle_aa(x + 44, y + h - 38, 17, COL_ACCENT, 200);
    draw_text(x + 40, y + h - 47, 1, 0, COL_BG_TOP, "m");
    draw_text(x + 72, y + h - 47, 1, 0, COL_TEXT, "mass");
    draw_text(x + 150, y + h - 47, 1, 0, COL_FAINT,
              "type to search   Enter open   Esc close");
    rounded_rect_alpha(x + w - 72, y + h - 56, 48, 38, 12,
                       g_launcher_power ? 0xc23b4e : 0xffffff,
                       g_launcher_power ? 180 : 26);
    rounded_frame_alpha(x + w - 72, y + h - 56, 48, 38, 12,
                        0xffffff, 40);
    ring_aa(x + w - 48, y + h - 36, 9, 2, COL_TEXT, 255);
    rect(x + w - 50, y + h - 50, 4, 12, 0x1a2432);
    rect(x + w - 50, y + h - 50, 4, 10, COL_TEXT);
    if (g_launcher_power) {
        int mx = x + w - 252, my = y + h - 216;
        soft_shadow(mx, my, 220, 140, 16);
        rounded_gradient(mx, my, 220, 140, 16, 0x232f42, 0x182233);
        rounded_frame_alpha(mx, my, 220, 140, 16, 0xffffff, 44);
        const char *items[3] = {"Lock", "Restart", "Shut down"};
        const char *keys[3] = {"l", "r", "s"};
        for (int i = 0; i < 3; i++) {
            draw_text(mx + 20, my + 16 + i * 44, 1, 0, COL_TEXT,
                      items[i]);
            draw_text(mx + 190, my + 16 + i * 44, 1, 0, COL_FAINT,
                      keys[i]);
        }
    }
    if (dim > 0)
        rounded_rect_alpha(x, y, w, h, 24, 0x0b0f14, dim);
    mouse_show();
}
static void draw_launcher(int selected)
{
    int saved_no_present = g_no_present;
    g_no_present = 1;
    region_restore();
    draw_launcher_at(selected, 0, 0);
    g_no_present = saved_no_present;
    present();
}
static int launcher_item_at(int cx, int cy)
{
    int x = LAUNCHER_X, y = LAUNCHER_Y;
    if (!g_launcher_query[0]) {
        for (int i = 0; i < LAUNCHER_PINNED; i++) {
            int ix = x + 24 + (i % 4) * 148;
            int iy = y + 112 + (i / 4) * 128;
            if (cx >= ix && cx < ix + 136 && cy >= iy && cy < iy + 116)
                return i;
        }
    } else {
        int rows = g_launcher_result_count > 7 ? 7
                                               : g_launcher_result_count;
        for (int i = 0; i < rows; i++) {
            int iy = y + 112 + i * 46;
            if (cx >= x + 24 && cx < x + LAUNCHER_W - 24 &&
                cy >= iy && cy < iy + 42)
                return i;
        }
    }
    return -1;
}
static void run_launcher(void)
{
    if (!g_graphics)
        return;
    int selected = 0;
    g_launcher_open = 1;
    g_launcher_power = 0;
    g_launcher_query[0] = 0;
    launcher_filter();
    g_dock_active = 0;
    mouse_hide();
    region_save(LAUNCHER_X - 20, LAUNCHER_Y - 20, LAUNCHER_W + 40,
                LAUNCHER_H + 40);
    int frames = g_animations ? 3 : 0;
    for (int frame = 0; frame <= frames; frame++) {
        int t = frames ? frame * 100 / frames : 100;
        int ease = 100 - (100 - t) * (100 - t) / 100;
        g_no_present = 1;
        region_restore();
        draw_launcher_at(selected, (100 - ease) * 28 / 100,
                         (100 - ease) * 150 / 100);
        g_no_present = 0;
        present();
    }
    efi_read_key read_key = *(efi_read_key *)((char *)g_st->con_in + 8);
    int hover_x = -1, hover_y = -1;
    for (;;) {
        mouse_poll();
        /* hover selection */
        {
            int dx = (g_mouse_target_x - g_xoff) * 256 / g_scale256;
            int dy = (g_mouse_target_y - g_yoff) * 256 / g_scale256;
            if ((dx != hover_x || dy != hover_y) && !g_launcher_power) {
                hover_x = dx;
                hover_y = dy;
                int item = launcher_item_at(dx, dy);
                if (item >= 0 && item != selected) {
                    selected = item;
                    draw_launcher(selected);
                }
            }
        }
        if (g_ui_click_pending) {
            int cx = g_ui_click_x, cy = g_ui_click_y;
            g_ui_click_pending = 0;
            if (cy >= TASKBAR_Y) {
                if (!(cx >= TASKBAR_CENTER_X &&
                      cx < TASKBAR_CENTER_X + 168)) {
                    g_pending_click = 1;
                    g_pending_click_x = cx;
                    g_pending_click_y = cy;
                }
                selected = -1;
                break;
            }
            if (g_launcher_power) {
                int mx = LAUNCHER_X + LAUNCHER_W - 252;
                int my = LAUNCHER_Y + LAUNCHER_H - 216;
                if (cx >= mx && cx < mx + 220 && cy >= my &&
                    cy < my + 140) {
                    selected = -2 - (cy - my) / 44;
                    break;
                }
                g_launcher_power = 0;
                draw_launcher(selected);
                continue;
            }
            if (cx >= LAUNCHER_X + LAUNCHER_W - 72 &&
                cx < LAUNCHER_X + LAUNCHER_W - 24 &&
                cy >= LAUNCHER_Y + LAUNCHER_H - 56 &&
                cy < LAUNCHER_Y + LAUNCHER_H - 18) {
                g_launcher_power = 1;
                draw_launcher(selected);
                continue;
            }
            int item = launcher_item_at(cx, cy);
            if (item >= 0) {
                selected = item;
                break;
            }
            if (cx < LAUNCHER_X || cx >= LAUNCHER_X + LAUNCHER_W ||
                cy < LAUNCHER_Y || cy >= LAUNCHER_Y + LAUNCHER_H) {
                selected = -1;
                break;
            }
            continue;
        }
        efi_input_key key;
        int ps2 = ps2_keyboard_poll(&key);
        if (!ps2 && read_key(g_st->con_in, &key) != 0) {
            stall_ms(1);
            continue;
        }
        if (ps2 == 2) {
            if (key.unicode_char >= '1' && key.unicode_char <= '5') {
                /* workspace switch from launcher: close, then switch */
                g_pending_ws_switch = key.unicode_char - '1';
                selected = -1;
                break;
            }
            if (app_super_key(key.unicode_char, ' ', 0))
                break;
            continue;
        }
        if (key.scan_code == 14 && g_ps2_alt) {
            selected = -1;
            break;
        }
        if (g_launcher_power) {
            if (key.unicode_char == 'l') { selected = -2; break; }
            if (key.unicode_char == 'r') { selected = -3; break; }
            if (key.unicode_char == 's') { selected = -4; break; }
            if (key.scan_code == 0x17) {
                g_launcher_power = 0;
                draw_launcher(selected);
                continue;
            }
        }
        int grid = !g_launcher_query[0];
        int count = g_launcher_result_count;
        if (key.scan_code == 0x17) {    /* Esc */
            if (g_launcher_query[0]) {
                g_launcher_query[0] = 0;
                launcher_filter();
                selected = 0;
                draw_launcher(selected);
                continue;
            }
            selected = -1;
            break;
        }
        if (key.unicode_char == 8) {    /* Backspace */
            int len = slen(g_launcher_query);
            if (len > 0) {
                g_launcher_query[len - 1] = 0;
                launcher_filter();
                selected = 0;
                draw_launcher(selected);
            }
            continue;
        }
        if (key.unicode_char == '\r' || key.unicode_char == '\n') {
            if (count > 0)
                break;
            continue;
        }
        if (key.scan_code == 3 || (grid && key.unicode_char == 'l')) {
            if (selected < count - 1) selected++;
        } else if (key.scan_code == 4 ||
                   (grid && key.unicode_char == 'h')) {
            if (selected > 0) selected--;
        } else if (key.scan_code == 2 || key.unicode_char == 'j') {
            int step = grid ? 4 : 1;
            if (selected + step < count) selected += step;
        } else if (key.scan_code == 1 || key.unicode_char == 'k') {
            int step = grid ? 4 : 1;
            if (selected - step >= 0) selected -= step;
        } else if (key.unicode_char >= 32 && key.unicode_char <= 126) {
            int len = slen(g_launcher_query);
            if (len < 30) {
                g_launcher_query[len] = (char)key.unicode_char;
                g_launcher_query[len + 1] = 0;
                launcher_filter();
                selected = 0;
            }
        } else {
            continue;
        }
        draw_launcher(selected);
    }
    g_launcher_open = 0;
    g_launcher_power = 0;
    if (selected < 0)
        g_dock_active = g_shell_open ? 2 : -1;
    redraw_shell_full();
    if (selected >= 0 && selected < g_launcher_result_count) {
        const launcher_app *a =
            &g_launcher_all[g_launcher_results[selected]];
        if (a->needs_shell && !g_shell_open)
            open_terminal();
        execute(a->cmd);
        if (g_shell_open)
            render_shell_content(g_input);
    } else if (selected == -2) {
        run_lock_screen();
    } else if (selected == -3) {
        execute("reboot");
    } else if (selected == -4) {
        execute("poweroff");
    }
    run_pending_actions();
}

/* Explorer: Windows 11-style file manager window. */
static int g_explorer_dir, g_explorer_selected;
static int g_explorer_view;             /* 0 grid, 1 list/details */
static int g_explorer_max;
static int g_exp_x, g_exp_y, g_exp_w, g_exp_h;
static char g_explorer_filter[32];
static int g_explorer_filtering;
static int g_explorer_renaming;
static char g_explorer_rename_buf[32];
static int g_explorer_menu, g_explorer_menu_x, g_explorer_menu_y;
static int g_explorer_back[32], g_explorer_back_count;
static int g_explorer_fwd[32], g_explorer_fwd_count;

static int name_contains(const char *name, const char *filter)
{
    if (!filter[0])
        return 1;
    for (int i = 0; name[i]; i++) {
        int j = 0;
        while (filter[j] && name[i + j]) {
            char a = name[i + j], b = filter[j];
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != b)
                break;
            j++;
        }
        if (!filter[j])
            return 1;
    }
    return 0;
}
static int explorer_entries(int *out, int cap)
{
    int n = 0;
    for (int i = 0; i < g_node_count && n < cap; i++) {
        if (g_nodes[i].used && g_nodes[i].parent == g_explorer_dir &&
            name_contains(g_nodes[i].name, g_explorer_filter))
            out[n++] = i;
    }
    /* folders first, then name */
    for (int i = 0; i < n; i++) {
        for (int j = i + 1; j < n; j++) {
            int a = out[i], b = out[j];
            int swap = 0;
            if (g_nodes[a].is_dir != g_nodes[b].is_dir)
                swap = g_nodes[b].is_dir;
            else {
                int k = 0;
                while (g_nodes[a].name[k] && g_nodes[b].name[k] &&
                       g_nodes[a].name[k] == g_nodes[b].name[k])
                    k++;
                swap = (u8)g_nodes[b].name[k] < (u8)g_nodes[a].name[k];
            }
            if (swap) {
                out[i] = b;
                out[j] = a;
            }
        }
    }
    return n;
}
static void explorer_geom(void)
{
    if (g_explorer_max) {
        g_exp_x = 16; g_exp_y = 54; g_exp_w = 1248; g_exp_h = 600;
    } else {
        g_exp_x = 140; g_exp_y = 70; g_exp_w = 1000; g_exp_h = 560;
    }
}
static int explorer_cols(void)
{
    explorer_geom();
    int cols = (g_exp_w - 228) / 126;
    return cols < 1 ? 1 : cols;
}
static int explorer_visible_rows(void)
{
    explorer_geom();
    int mh = g_exp_h - 136 - 36;
    int rows = g_explorer_view ? mh / 38 : mh / 118;
    return rows < 1 ? 1 : rows;
}
static int explorer_scroll_row(void)
{
    int rows = explorer_visible_rows();
    int sel_row = g_explorer_view ? g_explorer_selected
                                  : g_explorer_selected / explorer_cols();
    return sel_row >= rows ? sel_row - rows + 1 : 0;
}
static void explorer_go(int node)
{
    if (node < 0 || node == g_explorer_dir || !g_nodes[node].is_dir)
        return;
    if (g_explorer_back_count < 128)
        g_explorer_back[g_explorer_back_count++] = g_explorer_dir;
    g_explorer_fwd_count = 0;
    g_explorer_dir = node;
    g_explorer_selected = 0;
}
static void draw_button(int x, int y, int w, const char *label, int accent)
{
    rounded_rect_alpha(x, y, w, 34, 11, accent ? COL_ACCENT : 0xffffff,
                       accent ? 62 : 28);
    rounded_frame_alpha(x, y, w, 34, 11,
                        accent ? COL_ACCENT : 0xffffff, accent ? 170 : 42);
    draw_text_clipped(x + 12, y + 9, w - 20, COL_TEXT, label);
}
static void draw_explorer_at(int y_offset, int dim)
{
    (void)y_offset;
    mouse_hide();
    draw_background();
    draw_topbar("explorer");
    draw_desktop_icons();
    explorer_geom();
    int wx = g_exp_x, wy = g_exp_y, ww = g_exp_w, wh = g_exp_h;
    draw_window(wx, wy, ww, wh, "Explorer", 1, 1);
    /* command bar */
    int bx = wx + 16;
    const char *cmds[5] = {"+ New file", "+ New folder", "Rename",
                           "Delete", g_explorer_view ? "View: List"
                                                      : "View: Grid"};
    const int cmd_w[5] = {104, 124, 88, 84, 112};
    for (int i = 0; i < 5; i++) {
        draw_button(bx, wy + 40, cmd_w[i], cmds[i], i == 0);
        bx += cmd_w[i] + 8;
    }
    /* address bar row */
    draw_button(wx + 16, wy + 84, 40, "<", 0);
    draw_button(wx + 62, wy + 84, 40, ">", 0);
    draw_button(wx + 108, wy + 84, 40, "^", 0);
    char path[96];
    fs_node_path(g_explorer_dir, path, sizeof(path));
    rounded_rect_alpha(wx + 156, wy + 84, ww - 156 - 240, 34, 11,
                       0xffffff, 24);
    rounded_frame_alpha(wx + 156, wy + 84, ww - 156 - 240, 34, 11,
                        0xffffff, 36);
    draw_text_clipped(wx + 170, wy + 93, ww - 156 - 268, COL_TEXT, path);
    rounded_rect_alpha(wx + ww - 228, wy + 84, 212, 34, 17, 0xffffff, 24);
    rounded_frame_alpha(wx + ww - 228, wy + 84, 212, 34, 17,
                        g_explorer_filtering ? COL_ACCENT : 0xffffff,
                        g_explorer_filtering ? 170 : 36);
    if (g_explorer_filter[0] || g_explorer_filtering) {
        char search[40];
        copy_bounded(search, sizeof(search), g_explorer_filter);
        if (g_explorer_filtering)
            append_bounded(search, sizeof(search), "_");
        draw_text_clipped(wx + ww - 214, wy + 93, 188, COL_TEXT, search);
    } else {
        draw_text(wx + ww - 214, wy + 93, 1, 0, COL_DIM, "Search  ( / )");
    }
    /* sidebar */
    rounded_rect_alpha(wx + 10, wy + 130, 188, wh - 164, 14, 0x0d141f, 150);
    const char *side[5] = {"Home", "at-x", "sotomi", "Videos", "NAS"};
    const char *side_paths[5] = {"~", "~/at-x", "~/sotomi",
                                 "~/Videos", "~/NAS"};
    for (int i = 0; i < 5; i++) {
        int sy = wy + 148 + i * 52;
        int node = fs_resolve(side_paths[i]);
        if (node == g_explorer_dir)
            rounded_rect_alpha(wx + 16, sy - 8, 168, 42, 11, 0xffffff, 42);
        rect(wx + 22, sy, 26, 18, COL_GOLD);
        rect(wx + 22, sy - 5, 12, 6, COL_GOLD);
        draw_text(wx + 60, sy + 1, 1, 0, COL_TEXT, side[i]);
    }
    draw_text_clipped(wx + 22, wy + wh - 96, 160, COL_FAINT, "This PC");
    draw_text_clipped(wx + 22, wy + wh - 72, 160, COL_FAINT,
                      g_storage_persistent ? "USB: persistent" : "RAM only");
    /* main area */
    int mx = wx + 212, my = wy + 130, mw = ww - 228, mh = wh - 164;
    rounded_rect_alpha(mx, my, mw, mh, 14, 0x0d141f, 120);
    rounded_frame_alpha(mx, my, mw, mh, 14, 0xffffff, 28);
    int entries[128];
    int n = explorer_entries(entries, 128);
    if (g_explorer_selected >= n)
        g_explorer_selected = n > 0 ? n - 1 : 0;
    if (g_explorer_selected < 0)
        g_explorer_selected = 0;
    int scroll = explorer_scroll_row();
    if (g_explorer_view) {
        draw_text(mx + 52, my + 8, 1, 0, COL_DIM, "Name");
        draw_text(mx + mw - 250, my + 8, 1, 0, COL_DIM, "Type");
        draw_text(mx + mw - 110, my + 8, 1, 0, COL_DIM, "Size");
        rect(mx + 12, my + 30, mw - 24, 1, COL_BORDER);
        int rows = explorer_visible_rows();
        for (int r = 0; r < rows; r++) {
            int i = scroll + r;
            if (i >= n)
                break;
            int node = entries[i];
            int iy = my + 38 + r * 38;
            if (i == g_explorer_selected) {
                rounded_rect_alpha(mx + 6, iy - 4, mw - 12, 36, 10,
                                   0xffffff, 44);
                rounded_frame_alpha(mx + 6, iy - 4, mw - 12, 36, 10,
                                    COL_ACCENT, 140);
            }
            if (g_nodes[node].is_dir) {
                rect(mx + 18, iy + 4, 24, 16, COL_GOLD);
                rect(mx + 18, iy, 11, 5, COL_GOLD);
            } else {
                rect(mx + 22, iy, 16, 22, 0xe8edf2);
                rect(mx + 22, iy, 16, 5, COL_ACCENT);
            }
            draw_text_clipped(mx + 52, iy + 3, mw - 320, COL_TEXT,
                              g_nodes[node].name);
            draw_text(mx + mw - 250, iy + 3, 1, 0, COL_DIM,
                      g_nodes[node].is_dir ? "Folder" : "Text file");
            char size[24];
            size[0] = 0;
            if (!g_nodes[node].is_dir) {
                fmt_num(size, sizeof(size), slen(g_nodes[node].content));
                append_bounded(size, sizeof(size), " B");
            }
            draw_text(mx + mw - 110, iy + 3, 1, 0, COL_DIM, size);
        }
    } else {
        int cols = explorer_cols();
        int rows = explorer_visible_rows();
        for (int r = 0; r < rows; r++) {
            for (int c = 0; c < cols; c++) {
                int i = (scroll + r) * cols + c;
                if (i >= n)
                    break;
                int node = entries[i];
                int ix = mx + 16 + c * 126;
                int iy = my + 16 + r * 118;
                if (i == g_explorer_selected) {
                    rounded_rect_alpha(ix - 8, iy - 8, 112, 104, 14,
                                       0xffffff, 44);
                    rounded_frame_alpha(ix - 8, iy - 8, 112, 104, 14,
                                        COL_ACCENT, 140);
                }
                if (g_nodes[node].is_dir) {
                    rect(ix + 18, iy + 14, 60, 40, COL_GOLD);
                    rect(ix + 18, iy + 4, 26, 12, COL_GOLD);
                    rect(ix + 18, iy + 44, 60, 4, 0xb8934a);
                } else {
                    rect(ix + 28, iy + 2, 40, 52, 0xe8edf2);
                    rect(ix + 28, iy + 2, 40, 10, COL_ACCENT);
                    rect(ix + 34, iy + 22, 28, 3, COL_DIM);
                    rect(ix + 34, iy + 30, 28, 3, COL_DIM);
                    rect(ix + 34, iy + 38, 20, 3, COL_DIM);
                }
                int label_w = text_width(1, 0, g_nodes[node].name);
                if (label_w > 104)
                    draw_text_clipped(ix - 4, iy + 66, 104, COL_TEXT,
                                      g_nodes[node].name);
                else
                    draw_text(ix + 48 - label_w / 2, iy + 66, 1, 0,
                              COL_TEXT, g_nodes[node].name);
            }
        }
    }
    if (n == 0)
        draw_text_clipped(mx + 28, my + 28, mw - 56, COL_FAINT,
                          g_explorer_filter[0] ? "No items match your search"
                                                : "This folder is empty");
    /* status bar */
    rect(wx + 2, wy + wh - 32, ww - 4, 30, COL_PANEL);
    char status[128];
    status[0] = 0;
    fmt_num(status, sizeof(status), n);
    append_bounded(status, sizeof(status), " items");
    if (n > 0) {
        int node = entries[g_explorer_selected];
        append_bounded(status, sizeof(status), "   |   ");
        append_bounded(status, sizeof(status), g_nodes[node].name);
        if (!g_nodes[node].is_dir) {
            append_bounded(status, sizeof(status), "  ");
            fmt_num(status, sizeof(status), slen(g_nodes[node].content));
            append_bounded(status, sizeof(status), " B");
        }
    }
    if (g_explorer_renaming) {
        copy_bounded(status, sizeof(status), "Rename: ");
        append_bounded(status, sizeof(status), g_explorer_rename_buf);
        append_bounded(status, sizeof(status), "_   Enter OK   Esc cancel");
    }
    draw_text_clipped(wx + 18, wy + wh - 23, ww - 420, COL_DIM, status);
    draw_text_clipped(wx + ww - 400, wy + wh - 23, 384, COL_FAINT,
                      "Enter open  n/N new  r rename  d delete  v view");
    draw_dock();
    if (g_explorer_menu) {
        int mx2 = g_explorer_menu_x, my2 = g_explorer_menu_y;
        soft_shadow(mx2, my2, 220, 240, 16);
        rounded_gradient(mx2, my2, 220, 240, 16, 0x232f42, 0x182233);
        rounded_frame_alpha(mx2, my2, 220, 240, 16, 0xffffff, 46);
        const char *items[6] = {"Open", "Rename", "Delete", "New file",
                                "New folder", "Toggle view"};
        for (int i = 0; i < 6; i++) {
            draw_text(mx2 + 18, my2 + 12 + i * 38, 1, 0, COL_TEXT, items[i]);
            if (i == 2)
                rect(mx2 + 14, my2 + 36 + i * 38, 192, 1, COL_BORDER);
        }
    }
    if (dim > 0)
        rounded_rect_alpha(wx, wy, ww, wh, 16, 0x0b0f14, dim);
    mouse_show();
}
static void draw_explorer(void)
{
    draw_explorer_at(0, 0);
}
static void explorer_new_item(int is_dir)
{
    for (int num = 0; num < 100; num++) {
        char name[NODE_NAME_LEN];
        copy_bounded(name, sizeof(name), is_dir ? "newfolder" : "newfile");
        if (num > 0)
            fmt_num(name, sizeof(name), num + 1);
        if (!is_dir)
            append_bounded(name, sizeof(name), ".txt");
        if (fs_find_child(g_explorer_dir, name, slen(name)) < 0) {
            int idx = fs_add(g_explorer_dir, name, is_dir, "");
            if (idx >= 0) {
                fs_save_if_changed();
                int entries[128];
                int n = explorer_entries(entries, 128);
                for (int i = 0; i < n; i++)
                    if (entries[i] == idx)
                        g_explorer_selected = i;
            }
            return;
        }
    }
}
static void explorer_delete_selected(void)
{
    int entries[128];
    int n = explorer_entries(entries, 128);
    if (n == 0)
        return;
    int node = entries[g_explorer_selected];
    int has_child = 0;
    for (int i = 0; i < g_node_count; i++)
        if (g_nodes[i].used && g_nodes[i].parent == node)
            has_child = 1;
    if (node > 0 && node != g_home_node && !has_child &&
        node != g_explorer_dir) {
        g_nodes[node].used = 0;
        fs_save_if_changed();
        if (g_explorer_selected > 0)
            g_explorer_selected--;
    }
}
static void explorer_start_rename(void)
{
    int entries[128];
    int n = explorer_entries(entries, 128);
    if (n == 0)
        return;
    copy_bounded(g_explorer_rename_buf, sizeof(g_explorer_rename_buf),
                 g_nodes[entries[g_explorer_selected]].name);
    g_explorer_renaming = 1;
}
static void explorer_open_selected(void)
{
    int entries[128];
    int n = explorer_entries(entries, 128);
    if (n == 0)
        return;
    int node = entries[g_explorer_selected];
    if (g_nodes[node].is_dir) {
        explorer_go(node);
    } else {
        char full[96];
        fs_node_path(node, full, sizeof(full));
        g_editor_nano = 1;
        notepad_editor(full);
        g_editor_nano = 0;
    }
}
static int explorer_item_at(int cx, int cy)
{
    explorer_geom();
    int mx = g_exp_x + 212, my = g_exp_y + 130;
    int entries[128];
    int n = explorer_entries(entries, 128);
    int scroll = explorer_scroll_row();
    if (g_explorer_view) {
        if (cx < mx || cx >= mx + g_exp_w - 228 || cy < my + 34)
            return -1;
        int r = (cy - my - 38 + 4) / 38;
        int i = scroll + r;
        return i >= 0 && i < n ? i : -1;
    }
    int cols = explorer_cols();
    for (int r = 0; r < explorer_visible_rows(); r++) {
        for (int c = 0; c < cols; c++) {
            int i = (scroll + r) * cols + c;
            if (i >= n)
                return -1;
            int ix = mx + 16 + c * 126;
            int iy = my + 16 + r * 118;
            if (cx >= ix - 8 && cx < ix + 104 && cy >= iy - 8 && cy < iy + 96)
                return i;
        }
    }
    return -1;
}
static void run_explorer(void)
{
    if (!g_graphics) {
        execute("ls");
        return;
    }
    if (g_app_fresh) {
        g_explorer_dir = g_cwd;
        g_explorer_selected = 0;
        g_explorer_filter[0] = 0;
        g_explorer_filtering = 0;
        g_explorer_renaming = 0;
        g_explorer_back_count = 0;
        g_explorer_fwd_count = 0;
    }
    g_explorer_menu = 0;
    g_explorer_open = 1;
    g_dock_active = 3;
    for (int frame = 0; frame <= (g_animations ? 5 : 0); frame++) {
        if (!g_animations)
            frame = 5;
        int t = frame * 100 / 5;
        int ease = 100 - (100 - t) * (100 - t) / 100;
        draw_explorer_at(0, g_animations ? (100 - ease) * 140 / 100 : 0);
    }
    efi_read_key read_key = *(efi_read_key *)((char *)g_st->con_in + 8);
    int last_click_idx = -1;
    u64 last_click_tsc = 0;
    for (;;) {
        mouse_poll();
        explorer_geom();
        int wx = g_exp_x, wy = g_exp_y, ww = g_exp_w;
        if (g_ui_right_click_pending) {
            int cx = g_ui_right_click_x, cy = g_ui_right_click_y;
            g_ui_right_click_pending = 0;
            if (g_explorer_menu) {
                g_explorer_menu = 0;
            } else if (cy < TASKBAR_Y) {
                int item = explorer_item_at(cx, cy);
                if (item >= 0)
                    g_explorer_selected = item;
                g_explorer_menu_x = cx > 1040 ? 1040 : cx;
                g_explorer_menu_y = cy > 420 ? 420 : cy;
                g_explorer_menu = 1;
            }
            draw_explorer();
            continue;
        }
        if (g_ui_click_pending) {
            int cx = g_ui_click_x, cy = g_ui_click_y;
            g_ui_click_pending = 0;
            if (g_explorer_menu) {
                int mx2 = g_explorer_menu_x, my2 = g_explorer_menu_y;
                g_explorer_menu = 0;
                if (cx >= mx2 && cx < mx2 + 220 && cy >= my2 && cy < my2 + 240) {
                    int item = (cy - my2) / 38;
                    if (item == 0) explorer_open_selected();
                    else if (item == 1) explorer_start_rename();
                    else if (item == 2) explorer_delete_selected();
                    else if (item == 3) explorer_new_item(0);
                    else if (item == 4) explorer_new_item(1);
                    else if (item == 5) g_explorer_view = !g_explorer_view;
                }
                draw_explorer();
                continue;
            }
            if (cy >= TASKBAR_Y) {
                if (!(cx >= 704 && cx < 744)) {  /* own icon toggles */
                    g_pending_click = 1;
                    g_pending_click_x = cx;
                    g_pending_click_y = cy;
                }
                break;
            }
            int ctl = window_control_at(wx, wy, ww, cx, cy);
            if (ctl == 0 || ctl == 2) {
                g_app_close_request = 1;
                break;
            }
            if (ctl == 1) {
                g_explorer_max = !g_explorer_max;
                draw_explorer();
                continue;
            }
            /* command bar */
            {
                const int cmd_w[5] = {104, 124, 88, 84, 112};
                int bx = wx + 16, hit = -1;
                for (int i = 0; i < 5; i++) {
                    if (cx >= bx && cx < bx + cmd_w[i] &&
                        cy >= wy + 40 && cy < wy + 74)
                        hit = i;
                    bx += cmd_w[i] + 8;
                }
                if (hit >= 0) {
                    if (hit == 0) explorer_new_item(0);
                    else if (hit == 1) explorer_new_item(1);
                    else if (hit == 2) explorer_start_rename();
                    else if (hit == 3) explorer_delete_selected();
                    else g_explorer_view = !g_explorer_view;
                    draw_explorer();
                    continue;
                }
            }
            if (cy >= wy + 84 && cy < wy + 118) {
                if (cx >= wx + 16 && cx < wx + 56 &&
                    g_explorer_back_count > 0) {
                    if (g_explorer_fwd_count < 128)
                        g_explorer_fwd[g_explorer_fwd_count++] =
                            g_explorer_dir;
                    g_explorer_dir =
                        g_explorer_back[--g_explorer_back_count];
                    g_explorer_selected = 0;
                } else if (cx >= wx + 62 && cx < wx + 102 &&
                           g_explorer_fwd_count > 0) {
                    if (g_explorer_back_count < 128)
                        g_explorer_back[g_explorer_back_count++] =
                            g_explorer_dir;
                    g_explorer_dir = g_explorer_fwd[--g_explorer_fwd_count];
                    g_explorer_selected = 0;
                } else if (cx >= wx + 108 && cx < wx + 148) {
                    int parent = g_nodes[g_explorer_dir].parent;
                    if (parent >= 0)
                        explorer_go(parent);
                } else if (cx >= wx + ww - 228 && cx < wx + ww - 16) {
                    g_explorer_filtering = 1;
                }
                draw_explorer();
                continue;
            }
            /* sidebar */
            {
                const char *side_paths[5] = {"~", "~/at-x", "~/sotomi",
                                             "~/Videos", "~/NAS"};
                int hit = 0;
                for (int i = 0; i < 5; i++) {
                    int sy = wy + 148 + i * 52;
                    if (cx >= wx + 10 && cx < wx + 190 &&
                        cy >= sy - 8 && cy < sy + 34) {
                        int node = fs_resolve(side_paths[i]);
                        if (node >= 0)
                            explorer_go(node);
                        hit = 1;
                    }
                }
                if (hit) {
                    draw_explorer();
                    continue;
                }
            }
            int item = explorer_item_at(cx, cy);
            if (item >= 0) {
                u64 now = read_tsc();
                int dbl = item == last_click_idx && g_tsc_per_ms &&
                          now - last_click_tsc < g_tsc_per_ms * 500;
                g_explorer_selected = item;
                last_click_idx = item;
                last_click_tsc = now;
                if (dbl) {
                    last_click_idx = -1;
                    explorer_open_selected();
                }
            }
            draw_explorer();
            continue;
        }
        efi_input_key key;
        int ps2 = ps2_keyboard_poll(&key);
        if (!ps2 && read_key(g_st->con_in, &key) != 0) {
            stall_ms(1);
            continue;
        }
        if (ps2 == 2) {
            if (app_super_key(key.unicode_char, 'e', 0))
                break;
            continue;
        }
        int entries[128];
        int n = explorer_entries(entries, 128);
        if (g_explorer_menu && key.scan_code == 0x17) {
            g_explorer_menu = 0;
            draw_explorer();
            continue;
        }
        if (g_explorer_filtering || g_explorer_renaming) {
            char *buf = g_explorer_filtering ? g_explorer_filter
                                             : g_explorer_rename_buf;
            int cap = 32;
            if (key.scan_code == 0x17) {
                if (g_explorer_filtering)
                    g_explorer_filter[0] = 0;
                g_explorer_filtering = 0;
                g_explorer_renaming = 0;
                g_explorer_selected = 0;
            } else if (key.unicode_char == '\r' || key.unicode_char == '\n') {
                if (g_explorer_renaming && buf[0] && n > 0) {
                    int node = entries[g_explorer_selected];
                    int bad = 0;
                    for (int i = 0; buf[i]; i++)
                        if (buf[i] == '/' || buf[i] == ' ')
                            bad = 1;
                    int dup = fs_find_child(g_explorer_dir, buf, slen(buf));
                    if (!bad && (dup < 0 || dup == node)) {
                        copy_bounded(g_nodes[node].name, NODE_NAME_LEN, buf);
                        fs_save_if_changed();
                    }
                }
                g_explorer_filtering = 0;
                g_explorer_renaming = 0;
            } else if (key.unicode_char == 8) {
                int len = slen(buf);
                if (len > 0)
                    buf[len - 1] = 0;
                if (g_explorer_filtering)
                    g_explorer_selected = 0;
            } else if (key.unicode_char >= 32 && key.unicode_char <= 126) {
                int len = slen(buf);
                if (len < cap - 1) {
                    buf[len] = (char)key.unicode_char;
                    buf[len + 1] = 0;
                }
                if (g_explorer_filtering)
                    g_explorer_selected = 0;
            }
            draw_explorer();
            continue;
        }
        int cols = explorer_cols();
        int step_down = g_explorer_view ? 1 : cols;
        if ((key.scan_code == 14 && g_ps2_alt) ||
            key.scan_code == 0x17 || key.unicode_char == 'q') {
            g_app_close_request = 1;
            break;
        }
        if (key.unicode_char == 'n')
            explorer_new_item(0);
        else if (key.unicode_char == 'N')
            explorer_new_item(1);
        else if (key.unicode_char == 'd')
            explorer_delete_selected();
        else if (key.unicode_char == 'r')
            explorer_start_rename();
        else if (key.unicode_char == 'v')
            g_explorer_view = !g_explorer_view;
        else if (key.unicode_char == '/')
            g_explorer_filtering = 1;
        else if (key.unicode_char == '[' && g_explorer_back_count > 0) {
            if (g_explorer_fwd_count < 128)
                g_explorer_fwd[g_explorer_fwd_count++] = g_explorer_dir;
            g_explorer_dir = g_explorer_back[--g_explorer_back_count];
            g_explorer_selected = 0;
        } else if (key.unicode_char == ']' && g_explorer_fwd_count > 0) {
            if (g_explorer_back_count < 128)
                g_explorer_back[g_explorer_back_count++] = g_explorer_dir;
            g_explorer_dir = g_explorer_fwd[--g_explorer_fwd_count];
            g_explorer_selected = 0;
        } else if ((key.scan_code == 2 || key.unicode_char == 'j') &&
                   g_explorer_selected + step_down < n)
            g_explorer_selected += step_down;
        else if ((key.scan_code == 1 || key.unicode_char == 'k') &&
                 g_explorer_selected - step_down >= 0)
            g_explorer_selected -= step_down;
        else if ((key.scan_code == 3 || key.unicode_char == 'l') &&
                 g_explorer_selected < n - 1)
            g_explorer_selected++;
        else if ((key.scan_code == 4 || key.unicode_char == 'h') &&
                 g_explorer_selected > 0)
            g_explorer_selected--;
        else if (key.scan_code == 10) {         /* PgDn */
            g_explorer_selected += step_down * explorer_visible_rows();
            if (g_explorer_selected >= n)
                g_explorer_selected = n > 0 ? n - 1 : 0;
        } else if (key.scan_code == 9) {        /* PgUp */
            g_explorer_selected -= step_down * explorer_visible_rows();
            if (g_explorer_selected < 0)
                g_explorer_selected = 0;
        } else if (key.scan_code == 5)
            g_explorer_selected = 0;
        else if (key.scan_code == 6)
            g_explorer_selected = n > 0 ? n - 1 : 0;
        else if (key.unicode_char == 8) {
            int parent = g_nodes[g_explorer_dir].parent;
            if (parent >= 0)
                explorer_go(parent);
        } else if (key.unicode_char == '\r' || key.unicode_char == '\n')
            explorer_open_selected();
        else
            continue;
        draw_explorer();
    }
    g_explorer_open = 0;
    g_explorer_menu = 0;
    g_cwd = g_explorer_dir;
    g_dock_active = g_shell_open ? 2 : -1;
    redraw_shell_full();
    run_pending_actions();
}

typedef struct { u32 w, h, mode; } res_mode;
static res_mode g_res_modes[16];
static int g_res_mode_count;
/* --- Settings: Windows 11-style settings window -------------------------- */
static int g_settings_cat;   /* 0 system 1 display 2 sound 3 personal
                                4 mouse 5 network 6 about */
static int g_settings_row;
static int g_settings_max;
static int g_settings_action;           /* 1 lock 2 restart 3 shutdown 4 browser */
static const int g_settings_rows[7] = {5, 5, 3, 4, 4, 3, 1};
static const char *g_settings_cats[7] = {
    "System", "Display", "Sound", "Personalization",
    "Mouse & input", "Network", "About"
};
static const int g_settings_icons[7] = {5, 12, 13, 14, 15, 9, 8};
static const int g_settings_row_h[7][5] = {
    {64, 64, 64, 64, 64},               /* system */
    {118, 64, 64, 64, 64},              /* display */
    {92, 64, 64, 64, 64},                   /* sound */
    {176, 64, 64, 64, 64},                  /* personal */
    {64, 64, 64, 64, 64},               /* mouse */
    {64, 64, 64, 64, 64},               /* network */
    {64, 64, 64, 64, 64},               /* about */
};
static const u32 g_accent_choices[6] = {
    0x7fd4c1, 0x4cc2ff, 0xb18cff, 0xff7eb6, 0xe8c15a, 0x46c26a
};
static int apply_resolution(u32 want_w, u32 want_h);
static void apply_cursor_pref(void);
static void compute_display_scale(void);

static void settings_geom(int *x, int *y, int *w, int *h)
{
    if (g_settings_max) {
        *x = 16; *y = 54; *w = 1248; *h = 600;
    } else {
        *x = 120; *y = 62; *w = 1040; *h = 580;
    }
}
static int settings_row_y(int wy, int cat, int row)
{
    int y = wy + 104;
    for (int i = 0; i < row; i++)
        y += g_settings_row_h[cat][i] + 12;
    return y;
}
static void draw_setting_card_h(int x, int y, int w, int h, int selected,
                                const char *title, const char *desc)
{
    rounded_rect_alpha(x, y, w, h, 14, 0xffffff, selected ? 40 : 20);
    rounded_frame_alpha(x, y, w, h, 14,
                        selected ? COL_ACCENT : 0xffffff,
                        selected ? 150 : 32);
    draw_text_clipped(x + 20, y + 12, w - 40, COL_TEXT, title);
    if (desc)
        draw_text_clipped(x + 20, y + 36, w - 40, COL_DIM, desc);
}
static void draw_choice_chips(int x, int y, const char **labels, int count,
                              int current, int chip_w)
{
    for (int i = 0; i < count; i++) {
        int bx = x + i * (chip_w + 8);
        rounded_rect_alpha(bx, y, chip_w, 36, 11,
                           i == current ? COL_ACCENT : 0xffffff,
                           i == current ? 235 : 30);
        rounded_frame_alpha(bx, y, chip_w, 36, 11, 0xffffff, 40);
        draw_text(bx + chip_w / 2 - text_width(1, 0, labels[i]) / 2,
                  y + 10, 1, 0, i == current ? COL_BG_TOP : COL_TEXT,
                  labels[i]);
    }
}
static int choice_chip_at(int x, int y, int count, int chip_w, int px,
                          int py)
{
    if (py < y || py >= y + 36)
        return -1;
    for (int i = 0; i < count; i++) {
        int bx = x + i * (chip_w + 8);
        if (px >= bx && px < bx + chip_w)
            return i;
    }
    return -1;
}
static int g_settings_fast;
static void draw_settings_fast(void)
{
    g_settings_fast = 1;
    draw_settings();
    g_settings_fast = 0;
}
static void draw_settings(void)
{
    slider_clear();
    mouse_hide();
    if (!g_settings_fast) {
        draw_background();
        draw_topbar("settings");
        draw_desktop_icons();
    }
    int wx, wy, ww, wh;
    settings_geom(&wx, &wy, &ww, &wh);
    draw_window(wx, wy, ww, wh, "Settings", 1, 1);
    /* sidebar */
    rounded_rect_alpha(wx + 10, wy + 42, 232, wh - 56, 16, 0x0d141f, 150);
    circle_aa(wx + 46, wy + 74, 20, COL_ACCENT, 200);
    draw_text(wx + 42, wy + 65, 1, 0, COL_BG_TOP, "m");
    draw_text(wx + 78, wy + 58, 1, 0, COL_TEXT, "mass");
    draw_text(wx + 78, wy + 80, 1, 0, COL_DIM, "MASSANGO OS");
    for (int i = 0; i < 7; i++) {
        int cy = wy + 118 + i * 50;
        if (i == g_settings_cat) {
            rounded_rect_alpha(wx + 16, cy - 6, 208, 44, 12, 0xffffff, 42);
            rounded_rect(wx + 16, cy + 4, 4, 24, 2, COL_ACCENT);
        }
        draw_app_icon(wx + 44, cy + 16, 11, g_settings_icons[i]);
        draw_text_clipped(wx + 70, cy + 8, 150,
                          i == g_settings_cat ? COL_TEXT : COL_DIM,
                          g_settings_cats[i]);
    }
    draw_text_clipped(wx + 24, wy + wh - 40, 200, COL_FAINT,
                      "Tab category  j/k row");
    /* content */
    int cx = wx + 268, cw = ww - 292;
    draw_text(cx, wy + 50, 2, 0, COL_TEXT, g_settings_cats[g_settings_cat]);
    int cat = g_settings_cat;
    if (cat == 0) {                     /* System */
        int ry = settings_row_y(wy, cat, 0);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 0,
                            "Workspace",
                            "Apps stay on their workspace (Win+1..5)");
        for (int i = 0; i < 5; i++) {
            int bx = cx + cw - 260 + i * 50;
            int occupied = g_shell_ws == i;
            for (int a = 1; a < APP_COUNT; a++)
                if (g_app_ws[a] == i)
                    occupied = 1;
            rounded_rect_alpha(bx, ry + 14, 42, 36, 11,
                               i == g_workspace ? COL_ACCENT : 0xffffff,
                               i == g_workspace ? 235 : 30);
            rounded_frame_alpha(bx, ry + 14, 42, 36, 11, 0xffffff, 40);
            char num[2] = {(char)('1' + i), 0};
            draw_text(bx + 17, ry + 21, 1, 0,
                      i == g_workspace ? COL_BG_TOP : COL_TEXT, num);
            if (occupied && i != g_workspace)
                circle_aa(bx + 21, ry + 44, 2, COL_ACCENT, 255);
        }
        ry = settings_row_y(wy, cat, 1);
        {
            char batt[192];
            copy_bounded(batt, sizeof(batt),
                         battery_status_text(batt, sizeof(batt)));
            if (g_battery_path[0]) {
                append_bounded(batt, sizeof(batt), "   \\");
                append_bounded(batt, sizeof(batt), g_battery_path);
            } else if (g_battery_percent < 0) {
                append_bounded(batt, sizeof(batt),
                               "   AML objects ");
                fmt_num(batt, sizeof(batt), g_aml_obj_count);
                append_bounded(batt, sizeof(batt), " tables ");
                fmt_num(batt, sizeof(batt), g_aml_table_count);
                if (g_aml_error) {
                    append_bounded(batt, sizeof(batt), " err ");
                    fmt_hex(batt, sizeof(batt), g_aml_error, 3);
                    append_bounded(batt, sizeof(batt), " ");
                    append_bounded(batt, sizeof(batt),
                                   g_aml_error_path);
                }
            }
            draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 1,
                                "Battery", batt);
            if (g_battery_percent >= 0)
                draw_slider(cx + cw - 232, ry + 28, 200,
                            g_battery_percent);
        }
        ry = settings_row_y(wy, cat, 2);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 2,
                            "Storage",
                            g_storage_persistent
                                ? "Files auto-save to FS.DAT on the boot USB"
                                : "RAM only - boot volume is not writable");
        draw_button(cx + cw - 122, ry + 15, 102, "Sync now", 1);
        ry = settings_row_y(wy, cat, 3);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 3,
                            "Power",
                            "Lock, restart or shut down MASSANGO OS");
        draw_button(cx + cw - 332, ry + 15, 102, "Lock", 0);
        draw_button(cx + cw - 222, ry + 15, 102, "Restart", 0);
        draw_button(cx + cw - 112, ry + 15, 102, "Shut down", 0);
        ry = settings_row_y(wy, cat, 4);
        {
            char upd[192];
            copy_bounded(upd, sizeof(upd), "v");
            append_bounded(upd, sizeof(upd), MASSANGO_VERSION);
            append_bounded(upd, sizeof(upd), " - ");
            append_bounded(upd, sizeof(upd), g_update_status);
            draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 4,
                                "Software update", upd);
        }
        draw_button(cx + cw - 222, ry + 15, 102, "Check", 0);
        draw_button(cx + cw - 112, ry + 15, 102, "Install", 1);
    } else if (cat == 1) {              /* Display */
        int ry = settings_row_y(wy, cat, 0);
        char cur[96];
        copy_bounded(cur, sizeof(cur), "Current ");
        fmt_num(cur, sizeof(cur), (int)g_fb_w);
        append_bounded(cur, sizeof(cur), "x");
        fmt_num(cur, sizeof(cur), (int)g_fb_h);
        append_bounded(cur, sizeof(cur), "  (GOP modes from firmware)");
        draw_setting_card_h(cx, ry, cw, 118, g_settings_row == 0,
                            "Resolution", cur);
        int shown = g_res_mode_count > 6 ? 6 : g_res_mode_count;
        for (int i = 0; i < shown; i++) {
            int bx = cx + 20 + i * 118;
            int is_cur = g_res_modes[i].w == g_fb_w &&
                         g_res_modes[i].h == g_fb_h;
            rounded_rect_alpha(bx, ry + 66, 110, 36, 11,
                               is_cur ? COL_ACCENT : 0xffffff,
                               is_cur ? 235 : 30);
            rounded_frame_alpha(bx, ry + 66, 110, 36, 11, 0xffffff, 40);
            char label[24];
            label[0] = 0;
            fmt_num(label, sizeof(label), (int)g_res_modes[i].w);
            append_bounded(label, sizeof(label), "x");
            fmt_num(label, sizeof(label), (int)g_res_modes[i].h);
            draw_text(bx + 55 - text_width(1, 0, label) / 2, ry + 76,
                      1, 0, is_cur ? COL_BG_TOP : COL_TEXT, label);
        }
        if (shown == 0)
            draw_text(cx + 20, ry + 76, 1, 0, COL_DIM,
                      "No modes enumerated");
        ry = settings_row_y(wy, cat, 1);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 1,
                            "Display scale",
                            "UI size (125%+ crops the edges)");
        {
            const char *labels[5] = {"50%", "75%", "100%", "125%",
                                     "150%"};
            int current = g_ui_scale_pct <= 50 ? 0
                        : g_ui_scale_pct <= 75 ? 1
                        : g_ui_scale_pct <= 100 ? 2
                        : g_ui_scale_pct <= 125 ? 3 : 4;
            draw_choice_chips(cx + cw - 5 * 76, ry + 14, labels, 5,
                              current, 68);
        }
        ry = settings_row_y(wy, cat, 2);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 2,
                            "Frame rate",
                            "Present pacing for smooth motion");
        {
            const char *labels[4] = {"30", "60", "120", "Max"};
            int current = g_fps_target == 30 ? 0 : g_fps_target == 60
                              ? 1 : g_fps_target == 120 ? 2 : 3;
            draw_choice_chips(cx + cw - 4 * 76, ry + 14, labels, 4,
                              current, 68);
        }
        ry = settings_row_y(wy, cat, 3);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 3,
                            "FPS counter",
                            "Show measured frame rate in the top bar");
        {
            const char *labels[2] = {"Off", "On"};
            draw_choice_chips(cx + cw - 2 * 76, ry + 14, labels, 2,
                              g_fps_counter, 68);
        }
        ry = settings_row_y(wy, cat, 4);
        {
            char bri[96];
            if (backlight_available()) {
                copy_bounded(bri, sizeof(bri), "ACPI _BCM at \\");
                append_bounded(bri, sizeof(bri), g_backlight_path);
            } else {
                copy_bounded(bri, sizeof(bri),
                             "No _BCM backlight in firmware AML");
            }
            draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 4,
                                "Brightness", bri);
            if (backlight_available())
                draw_slider_reg(cx + cw - 232, ry + 28, 200,
                                g_brightness, 4);
        }
    } else if (cat == 2) {              /* Sound */
        int ry = settings_row_y(wy, cat, 0);
        char vol[64];
        copy_bounded(vol, sizeof(vol), "Volume ");
        fmt_num(vol, sizeof(vol), g_hda_volume);
        append_bounded(vol, sizeof(vol), g_muted ? "%  muted" : "%");
        draw_setting_card_h(cx, ry, cw, 92, g_settings_row == 0,
                            "Output volume", vol);
        draw_slider_reg(cx + 20, ry + 62, cw - 40,
                        g_muted ? 0 : g_hda_volume, 3);
        ry = settings_row_y(wy, cat, 1);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 1,
                            "Mute / test",
                            "Wheel over the tray also adjusts volume");
        draw_button(cx + cw - 232, ry + 15, 102,
                    g_muted ? "Unmute" : "Mute", g_muted);
        draw_button(cx + cw - 122, ry + 15, 102, "Test beep", 0);
        ry = settings_row_y(wy, cat, 2);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 2,
                            "Output device",
                            g_hda_dac >= 0 ? g_hda_log
                                           : "HD Audio (generic driver) - not initialized yet");
        if (g_hda_dac < 0)
            draw_button(cx + cw - 122, ry + 15, 102, "Init", 0);
    } else if (cat == 3) {              /* Personalization */
        int ry = settings_row_y(wy, cat, 0);
        draw_setting_card_h(cx, ry, cw, 176, g_settings_row == 0,
                            "Wallpaper theme",
                            "Pick a wallpaper - applies immediately");
        for (int i = 0; i < 3; i++) {
            int bx = cx + 20 + i * ((cw - 64) / 3 + 12);
            int bw = (cw - 64) / 3;
            int by = ry + 64;
            const int *pal = g_wall_pal[i];
            u32 base_rgb = ((u32)pal[0] << 16) | ((u32)pal[1] << 8) |
                           (u32)pal[2];
            rect(bx, by, bw, 76, base_rgb);
            for (int px = 0; px < bw; px += 3) {
                int u = px * 1000 / bw;
                for (int band_i = 3; band_i >= 0; band_i--) {
                    const int *band = g_wall_bands[band_i];
                    int center = wall_band_center(band_i, u);
                    int cy2 = by + center * 76 / 1000;
                    int hh = band[5] * 76 / 1000;
                    if (hh < 2) hh = 2;
                    int top = cy2 - hh;
                    if (top < by) top = by;
                    int bottom = cy2 + hh;
                    if (bottom > by + 76) bottom = by + 76;
                    if (bottom <= top)
                        continue;
                    int strength = band[6];
                    int rr = pal[0] + (pal[band[7]] - pal[0]) * strength / 255;
                    int gg = pal[1] + (pal[band[7] + 1] - pal[1]) * strength / 255;
                    int bb = pal[2] + (pal[band[7] + 2] - pal[2]) * strength / 255;
                    rect(bx + px, top, 3, bottom - top,
                         ((u32)rr << 16) | ((u32)gg << 8) | (u32)bb);
                }
            }
            rounded_frame_alpha(bx, by, bw, 76, 12,
                                i == g_theme ? COL_ACCENT : 0xffffff,
                                i == g_theme ? 220 : 60);
            draw_text(bx + 12, by + 84, 1, 0,
                      i == g_theme ? COL_TEXT : COL_DIM, theme_name(i));
        }
        ry = settings_row_y(wy, cat, 1);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 1,
                            "Accent color", "Highlights and selection");
        for (int i = 0; i < 6; i++) {
            int bx = cx + cw - 6 * 48 + i * 48;
            circle_aa(bx + 18, ry + 32, 15, g_accent_choices[i], 255);
            if ((u32)g_accent == g_accent_choices[i])
                ring_aa(bx + 18, ry + 32, 19, 2, 0xffffff, 255);
        }
        ry = settings_row_y(wy, cat, 2);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 2,
                            "Clock", "Taskbar clock format");
        {
            const char *labels[2] = {"24h", "12h"};
            draw_choice_chips(cx + cw - 2 * 76, ry + 14, labels, 2,
                              g_clock12, 68);
        }
        ry = settings_row_y(wy, cat, 3);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 3,
                            "Animations",
                            "Launcher / Explorer open animation");
        {
            const char *labels[2] = {"Off", "On"};
            draw_choice_chips(cx + cw - 2 * 76, ry + 14, labels, 2,
                              g_animations, 68);
        }
    } else if (cat == 4) {              /* Mouse & input */
        int ry = settings_row_y(wy, cat, 0);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 0,
                            "Mouse sensitivity", "1 is slowest, 5 is fastest");
        int level = 6 - g_mouse_sens;
        for (int i = 0; i < 5; i++) {
            int bx = cx + cw - 260 + i * 50;
            rounded_rect_alpha(bx, ry + 14, 42, 36, 11,
                               i < level ? COL_ACCENT : 0xffffff,
                               i < level ? 235 : 30);
            rounded_frame_alpha(bx, ry + 14, 42, 36, 11, 0xffffff, 40);
            char num[2] = {(char)('1' + i), 0};
            draw_text(bx + 17, ry + 24, 1, 0,
                      i < level ? COL_BG_TOP : COL_TEXT, num);
        }
        ry = settings_row_y(wy, cat, 1);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 1,
                            "Cursor size", "Auto follows resolution");
        {
            const char *labels[4] = {"Auto", "Small", "Med", "Large"};
            draw_choice_chips(cx + cw - 4 * 76, ry + 14, labels, 4,
                              g_cursor_pref, 68);
        }
        ry = settings_row_y(wy, cat, 2);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 2,
                            "Scroll speed", "Lines per wheel notch");
        for (int i = 0; i < 5; i++) {
            int bx = cx + cw - 260 + i * 50;
            rounded_rect_alpha(bx, ry + 14, 42, 36, 11,
                               i < g_scroll_lines ? COL_ACCENT : 0xffffff,
                               i < g_scroll_lines ? 235 : 30);
            rounded_frame_alpha(bx, ry + 14, 42, 36, 11, 0xffffff, 40);
            char num[2] = {(char)('1' + i), 0};
            draw_text(bx + 17, ry + 24, 1, 0,
                      i < g_scroll_lines ? COL_BG_TOP : COL_TEXT, num);
        }
        ry = settings_row_y(wy, cat, 3);
        char info[128];
        copy_bounded(info, sizeof(info), "pointer: simple=");
        fmt_num(info, sizeof(info), g_simple_pointer_count);
        append_bounded(info, sizeof(info), " absolute=");
        fmt_num(info, sizeof(info), g_absolute_pointer_count);
        append_bounded(info, sizeof(info), " ps2=");
        fmt_num(info, sizeof(info), g_ps2_mouse);
        append_bounded(info, sizeof(info), " wheel=");
        fmt_num(info, sizeof(info), g_ps2_wheel);
        append_bounded(info, sizeof(info), " dropped=");
        fmt_num(info, sizeof(info), g_ps2_dropped);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 3,
                            "Pointer device", info);
    } else if (cat == 5) {              /* Network */
        int ry = settings_row_y(wy, cat, 0);
        char status[160];
        if (g_have_ip) {
            copy_bounded(status, sizeof(status),
                         g_ip_static ? "Static IP " : "DHCP - IP ");
            fmt_ip(status, sizeof(status), g_ip);
            append_bounded(status, sizeof(status), "  gw ");
            fmt_ip(status, sizeof(status), g_gateway);
            append_bounded(status, sizeof(status), "  dns ");
            fmt_ip(status, sizeof(status), g_dns);
            if (g_ip_static)
                append_bounded(status, sizeof(status),
                               "  (terminal: ip dhcp / ip set ...)");
        } else if (g_ip_static) {
            copy_bounded(status, sizeof(status), "Static IP ");
            fmt_ip(status, sizeof(status), g_static_ip);
            append_bounded(status, sizeof(status),
                           " configured - plug in LAN");
        } else {
            copy_bounded(status, sizeof(status),
                         "Not connected - plug in LAN and run DHCP");
        }
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 0,
                            "Ethernet (Intel I219-V)", status);
        draw_button(cx + cw - 122, ry + 15, 102, "DHCP", 1);
        ry = settings_row_y(wy, cat, 1);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 1,
                            "Browser",
                            "MASSANGO Browser - Bing search, Japanese pages");
        draw_button(cx + cw - 122, ry + 15, 102, "Open", 0);
        ry = settings_row_y(wy, cat, 2);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 2,
                            "Wi-Fi (Intel AX200)",
                            "Native driver is a later stage - LAN works today");
    } else {                            /* About */
        int ry = settings_row_y(wy, cat, 0);
        draw_setting_card_h(cx, ry, cw, 64, g_settings_row == 0,
                            "MASSANGO OS",
                            "v1.15.18 - Powered by MASSANGO - built from scratch");
        ry += 76;
        char disp[160];
        copy_bounded(disp, sizeof(disp), "Display ");
        fmt_num(disp, sizeof(disp), (int)g_fb_w);
        append_bounded(disp, sizeof(disp), "x");
        fmt_num(disp, sizeof(disp), (int)g_fb_h);
        append_bounded(disp, sizeof(disp), "  ");
        fmt_num(disp, sizeof(disp), g_fps_measured);
        append_bounded(disp, sizeof(disp), " FPS measured, target ");
        if (g_fps_target)
            fmt_num(disp, sizeof(disp), g_fps_target);
        else
            append_bounded(disp, sizeof(disp), "max");
        draw_setting_card_h(cx, ry, cw, 64, 0, "This PC", disp);
        ry += 76;
        {
            char batt[96];
            draw_setting_card_h(cx, ry, cw, 64, 0, "Battery",
                                battery_status_text(batt, sizeof(batt)));
        }
        ry += 76;
        draw_setting_card_h(cx, ry, cw, 64, 0, "Storage",
                            g_storage_persistent
                                ? "Persistent on boot volume (FS.DAT)"
                                : "RAM only");
        ry += 76;
        draw_setting_card_h(cx, ry, cw, 64, 0, "Shortcuts",
                            "Win launcher  Win+Q shell  Win+E explorer  Win+B browser  Win+1..5 workspace");
    }
    draw_text_clipped(cx, wy + wh - 40, cw, COL_FAINT,
                      "h/l change   Enter activate   Esc close");
    draw_dock();
    mouse_show();
}
static void settings_set_theme(int theme)
{
    g_suppress_shell_redraw = 1;
    apply_theme(theme);
    g_suppress_shell_redraw = 0;
    fs_save_if_changed();
}
static void settings_move_workspace(int target)
{
    if (target == g_workspace || target < 0 || target > 4)
        return;
    /* Settings itself moves with you, like dragging the window. */
    g_app_ws[APP_SETTINGS] = target;
    g_focus_app[target] = APP_SETTINGS;
    g_workspace = target;
    g_shell_open = g_shell_ws == target;
    fs_save_if_changed();
}
static void settings_adjust(int dir)
{
    int cat = g_settings_cat, row = g_settings_row;
    if (cat == 0 && row == 0) {
        settings_move_workspace((g_workspace + dir + 5) % 5);
    } else if (cat == 1 && row == 0) {
        /* cycle resolution */
        int cur = -1;
        for (int i = 0; i < g_res_mode_count; i++)
            if (g_res_modes[i].w == g_fb_w && g_res_modes[i].h == g_fb_h)
                cur = i;
        if (g_res_mode_count > 0) {
            int next = (cur + dir + g_res_mode_count) % g_res_mode_count;
            if (apply_resolution(g_res_modes[next].w,
                                 g_res_modes[next].h))
                fs_save_if_changed();
        }
    } else if (cat == 1 && row == 1) {
        static const int pcts[5] = {50, 75, 100, 125, 150};
        int cur = g_ui_scale_pct <= 50 ? 0 : g_ui_scale_pct <= 75 ? 1
                : g_ui_scale_pct <= 100 ? 2
                : g_ui_scale_pct <= 125 ? 3 : 4;
        g_ui_scale_pct = pcts[(cur + dir + 5) % 5];
        compute_display_scale();
        mouse_hide();
        fs_save_if_changed();
    } else if (cat == 1 && row == 2) {
        static const int targets[4] = {30, 60, 120, 0};
        int cur = g_fps_target == 30 ? 0 : g_fps_target == 60 ? 1
                  : g_fps_target == 120 ? 2 : 3;
        g_fps_target = targets[(cur + dir + 4) % 4];
        fs_save_if_changed();
    } else if (cat == 1 && row == 3) {
        g_fps_counter = !g_fps_counter;
        fs_save_if_changed();
    } else if (cat == 1 && row == 4) {
        if (backlight_available()) {
            backlight_apply(g_brightness + dir * 10);
            fs_save_if_changed();
        }
    } else if (cat == 2 && row == 0) {
        set_volume(g_hda_volume + dir * 5, 1);
    } else if (cat == 2 && row == 1) {
        set_muted(!g_muted, 1);
    } else if (cat == 3 && row == 0) {
        settings_set_theme((g_theme + dir + 3) % 3);
    } else if (cat == 3 && row == 1) {
        int cur = 0;
        for (int i = 0; i < 6; i++)
            if ((u32)g_accent == g_accent_choices[i])
                cur = i;
        g_accent = (int)g_accent_choices[(cur + dir + 6) % 6];
        fs_save_if_changed();
    } else if (cat == 3 && row == 2) {
        g_clock12 = !g_clock12;
        fs_save_if_changed();
    } else if (cat == 3 && row == 3) {
        g_animations = !g_animations;
        fs_save_if_changed();
    } else if (cat == 4 && row == 0) {
        int level = 6 - g_mouse_sens + dir;
        if (level < 1) level = 1;
        if (level > 5) level = 5;
        g_mouse_sens = 6 - level;
        fs_save_if_changed();
    } else if (cat == 4 && row == 1) {
        g_cursor_pref = (g_cursor_pref + dir + 4) % 4;
        apply_cursor_pref();
        fs_save_if_changed();
    } else if (cat == 4 && row == 2) {
        g_scroll_lines += dir;
        if (g_scroll_lines < 1) g_scroll_lines = 1;
        if (g_scroll_lines > 5) g_scroll_lines = 5;
        fs_save_if_changed();
    }
}
static void run_settings(void)
{
    if (!g_graphics) {
        print_line("settings: system / display / sound / personalization / mouse / network / about");
        char line[LINE_LEN];
        scopy(line, "volume ");
        fmt_num(line, LINE_LEN, g_hda_volume);
        sappend(line, "  fps target ");
        fmt_num(line, LINE_LEN, g_fps_target);
        sappend(line, "  theme ");
        sappend(line, theme_name(g_theme));
        print_line(line);
        return;
    }
    g_settings_open = 1;
    g_settings_action = 0;
    g_dock_active = 5;
    if (g_settings_row >= g_settings_rows[g_settings_cat])
        g_settings_row = 0;
    draw_settings();
    efi_read_key read_key = *(efi_read_key *)((char *)g_st->con_in + 8);
    for (;;) {
        mouse_poll();
        int wx, wy, ww, wh;
        settings_geom(&wx, &wy, &ww, &wh);
        int cx = wx + 268, cw = ww - 292;
        if (g_ui_click_pending) {
            int px = g_ui_click_x, py = g_ui_click_y;
            g_ui_click_pending = 0;
            if (py >= TASKBAR_Y) {
                if (!(px >= 800 && px < 840)) {
                    g_pending_click = 1;
                    g_pending_click_x = px;
                    g_pending_click_y = py;
                } else {
                    g_app_close_request = 1;
                }
                break;
            }
            int ctl = window_control_at(wx, wy, ww, px, py);
            if (ctl == 0 || ctl == 2) {
                g_app_close_request = 1;
                break;
            }
            if (ctl == 1) {
                g_settings_max = !g_settings_max;
                draw_settings();
                continue;
            }
            int handled = 0;
            for (int i = 0; i < 7; i++) {
                int cy = wy + 118 + i * 50;
                if (px >= wx + 12 && px < wx + 232 &&
                    py >= cy - 6 && py < cy + 38) {
                    g_settings_cat = i;
                    g_settings_row = 0;
                    handled = 1;
                }
            }
            if (!handled && px >= cx && px < cx + cw) {
                int cat = g_settings_cat;
                int row = -1;
                for (int r = 0; r < g_settings_rows[cat]; r++) {
                    int ry = settings_row_y(wy, cat, r);
                    if (py >= ry && py < ry + g_settings_row_h[cat][r])
                        row = r;
                }
                if (row >= 0) {
                    g_settings_row = row;
                    int ry = settings_row_y(wy, cat, row);
                    if (cat == 0 && row == 0) {
                        for (int i = 0; i < 5; i++) {
                            int bx = cx + cw - 260 + i * 50;
                            if (px >= bx && px < bx + 42 &&
                                py >= ry + 14 && py < ry + 50)
                                settings_move_workspace(i);
                        }
                    } else if (cat == 0 && row == 2) {
                        if (px >= cx + cw - 122 && px < cx + cw - 20)
                            fs_save_if_changed();
                    } else if (cat == 0 && row == 3) {
                        if (py >= ry + 15 && py < ry + 49) {
                            if (px >= cx + cw - 332 && px < cx + cw - 230)
                                g_settings_action = 1;
                            else if (px >= cx + cw - 222 &&
                                     px < cx + cw - 120)
                                g_settings_action = 2;
                            else if (px >= cx + cw - 112 &&
                                     px < cx + cw - 10)
                                g_settings_action = 3;
                        }
                    } else if (cat == 0 && row == 4) {
                        if (py >= ry + 15 && py < ry + 49) {
                            if (px >= cx + cw - 222 &&
                                px < cx + cw - 120)
                                do_update("check");
                            else if (px >= cx + cw - 112 &&
                                     px < cx + cw - 10)
                                do_update(NULL);
                            input_reset_buttons();
                        }
                    } else if (cat == 1 && row == 0) {
                        int shown = g_res_mode_count > 6 ? 6
                                                         : g_res_mode_count;
                        for (int i = 0; i < shown; i++) {
                            int bx = cx + 20 + i * 118;
                            if (px >= bx && px < bx + 110 &&
                                py >= ry + 66 && py < ry + 102) {
                                if (apply_resolution(g_res_modes[i].w,
                                                     g_res_modes[i].h))
                                    fs_save_if_changed();
                            }
                        }
                    } else if (cat == 1 && row == 1) {
                        int c = choice_chip_at(cx + cw - 5 * 76, ry + 14,
                                               5, 68, px, py);
                        if (c >= 0) {
                            static const int pcts[5] =
                                {50, 75, 100, 125, 150};
                            g_ui_scale_pct = pcts[c];
                            compute_display_scale();
                            mouse_hide();
                            fs_save_if_changed();
                        }
                    } else if (cat == 1 && row == 2) {
                        int c = choice_chip_at(cx + cw - 4 * 76, ry + 14,
                                               4, 68, px, py);
                        if (c >= 0) {
                            static const int targets[4] = {30, 60, 120, 0};
                            g_fps_target = targets[c];
                            fs_save_if_changed();
                        }
                    } else if (cat == 1 && row == 3) {
                        int c = choice_chip_at(cx + cw - 2 * 76, ry + 14,
                                               2, 68, px, py);
                        if (c >= 0) {
                            g_fps_counter = c;
                            fs_save_if_changed();
                        }
                    } else if (cat == 1 && row == 4) {
                        if (backlight_available() &&
                            px >= cx + cw - 242 && px < cx + cw - 22 &&
                            py >= ry + 18 && py < ry + 46) {
                            backlight_apply(slider_value_at(
                                cx + cw - 232, 200, px));
                            fs_save_if_changed();
                        }
                    } else if (cat == 2 && row == 0) {
                        if (py >= ry + 52 && py < ry + 82)
                            set_volume(slider_value_at(cx + 20, cw - 40,
                                                       px), 1);
                    } else if (cat == 2 && row == 1) {
                        if (py >= ry + 15 && py < ry + 49) {
                            if (px >= cx + cw - 232 &&
                                px < cx + cw - 130)
                                set_muted(!g_muted, 1);
                            else if (px >= cx + cw - 122 &&
                                     px < cx + cw - 20) {
                                hda_beep(880, 250);
                                input_reset_buttons();
                            }
                        }
                    } else if (cat == 2 && row == 2) {
                        if (g_hda_dac < 0 && px >= cx + cw - 122 &&
                            px < cx + cw - 20 && py >= ry + 15 &&
                            py < ry + 49) {
                            hda_setup_output();
                            input_reset_buttons();
                        }
                    } else if (cat == 3 && row == 0) {
                        int by = ry + 64;
                        if (py >= by && py < by + 76) {
                            for (int i = 0; i < 3; i++) {
                                int bx = cx + 20 +
                                         i * ((cw - 64) / 3 + 12);
                                int bw = (cw - 64) / 3;
                                if (px >= bx && px < bx + bw)
                                    settings_set_theme(i);
                            }
                        }
                    } else if (cat == 3 && row == 1) {
                        for (int i = 0; i < 6; i++) {
                            int bx = cx + cw - 6 * 48 + i * 48;
                            int dx = px - (bx + 18), dy = py - (ry + 32);
                            if (dx * dx + dy * dy <= 20 * 20) {
                                g_accent = (int)g_accent_choices[i];
                                fs_save_if_changed();
                            }
                        }
                    } else if (cat == 3 && row == 2) {
                        int c = choice_chip_at(cx + cw - 2 * 76, ry + 14,
                                               2, 68, px, py);
                        if (c >= 0) {
                            g_clock12 = c;
                            fs_save_if_changed();
                        }
                    } else if (cat == 3 && row == 3) {
                        int c = choice_chip_at(cx + cw - 2 * 76, ry + 14,
                                               2, 68, px, py);
                        if (c >= 0) {
                            g_animations = c;
                            fs_save_if_changed();
                        }
                    } else if (cat == 4 && row == 0) {
                        for (int i = 0; i < 5; i++) {
                            int bx = cx + cw - 260 + i * 50;
                            if (px >= bx && px < bx + 42 &&
                                py >= ry + 14 && py < ry + 50) {
                                g_mouse_sens = 6 - (i + 1);
                                fs_save_if_changed();
                            }
                        }
                    } else if (cat == 4 && row == 1) {
                        int c = choice_chip_at(cx + cw - 4 * 76, ry + 14,
                                               4, 68, px, py);
                        if (c >= 0) {
                            g_cursor_pref = c;
                            apply_cursor_pref();
                            fs_save_if_changed();
                        }
                    } else if (cat == 4 && row == 2) {
                        for (int i = 0; i < 5; i++) {
                            int bx = cx + cw - 260 + i * 50;
                            if (px >= bx && px < bx + 42 &&
                                py >= ry + 14 && py < ry + 50) {
                                g_scroll_lines = i + 1;
                                fs_save_if_changed();
                            }
                        }
                    } else if (cat == 5 && row == 0) {
                        if (px >= cx + cw - 122 && px < cx + cw - 20 &&
                            py >= ry + 15 && py < ry + 49) {
                            mouse_hide();
                            rect(cx + cw - 122, ry + 15, 102, 34,
                                 0x22303f);
                            draw_text(cx + cw - 102, ry + 24, 1, 0,
                                      COL_DIM, "...");
                            mouse_show();
                            do_dhcp();
                            input_reset_buttons();
                        }
                    } else if (cat == 5 && row == 1) {
                        if (px >= cx + cw - 122 && px < cx + cw - 20)
                            g_settings_action = 4;
                    }
                }
                handled = 1;
            }
            if (g_settings_action)
                break;
            draw_settings();
            continue;
        }
        efi_input_key key;
        int ps2 = ps2_keyboard_poll(&key);
        if (!ps2 && read_key(g_st->con_in, &key) != 0) {
            stall_ms(1);
            continue;
        }
        if (ps2 == 2) {
            if (app_super_key(key.unicode_char, 'i', 0))
                break;
            continue;
        }
        if ((key.scan_code == 14 && g_ps2_alt) ||
            key.scan_code == 0x17 || key.unicode_char == 'q') {
            g_app_close_request = 1;
            break;
        }
        if (key.unicode_char == 9) {            /* Tab: next category */
            g_settings_cat = (g_settings_cat + 1) % 7;
            g_settings_row = 0;
        } else if ((key.scan_code == 2 || key.unicode_char == 'j') &&
                   g_settings_row < g_settings_rows[g_settings_cat] - 1)
            g_settings_row++;
        else if ((key.scan_code == 1 || key.unicode_char == 'k') &&
                 g_settings_row > 0)
            g_settings_row--;
        else if (key.scan_code == 3 || key.unicode_char == 'l')
            settings_adjust(1);
        else if (key.scan_code == 4 || key.unicode_char == 'h')
            settings_adjust(-1);
        else if (key.unicode_char == '\r' || key.unicode_char == '\n') {
            int cat = g_settings_cat, row = g_settings_row;
            if (cat == 0 && row == 4) {
                do_update("check");
                input_reset_buttons();
            } else if (cat == 0 && row == 2)
                fs_save_if_changed();
            else if (cat == 0 && row == 3)
                g_settings_action = 1;
            else if (cat == 2 && row == 1) {
                hda_beep(880, 250);
                input_reset_buttons();
            } else if (cat == 2 && row == 2) {
                if (g_hda_dac < 0)
                    hda_setup_output();
            } else if (cat == 5 && row == 0) {
                do_dhcp();
                input_reset_buttons();
            } else if (cat == 5 && row == 1)
                g_settings_action = 4;
            else
                settings_adjust(1);
            if (g_settings_action)
                break;
        } else
            continue;
        draw_settings();
    }
    g_settings_open = 0;
    g_dock_active = g_shell_open ? 2 : -1;
    redraw_shell_full();
    if (g_settings_action == 1)
        run_lock_screen();
    else if (g_settings_action == 2)
        execute("reboot");
    else if (g_settings_action == 3)
        execute("poweroff");
    else if (g_settings_action == 4)
        execute("browser");
    g_settings_action = 0;
    run_pending_actions();
}

static void draw_lock_screen(void)
{
    mouse_hide();
    fill_rect_px(0, 0, (int)g_fb_w, (int)g_fb_h, 0x000000);
    efi_time now;
    char clock[8] = "--:--";
    char date[32];
    date[0] = 0;
    if (get_time(&now) == 0) {
        clock[0] = (char)('0' + (now.hour / 10) % 10);
        clock[1] = (char)('0' + now.hour % 10);
        clock[3] = (char)('0' + (now.minute / 10) % 10);
        clock[4] = (char)('0' + now.minute % 10);
        fmt_num(date, sizeof(date), now.year);
        append_bounded(date, sizeof(date), " / ");
        fmt_num(date, sizeof(date), now.month);
        append_bounded(date, sizeof(date), " / ");
        fmt_num(date, sizeof(date), now.day);
    }
    draw_text(640 - text_width(6, 6, clock) / 2, 250, 6, 6, 0xf2f2f2, clock);
    draw_text(640 - text_width(1, 2, date) / 2, 370, 1, 2, 0x9a9a9a, date);
    rounded_rect_alpha(640 - 24, 440, 48, 48, 16, 0xffffff, 34);
    rounded_frame_alpha(640 - 24, 440, 48, 48, 16, 0xffffff, 60);
    draw_text(640 - 5, 455, 1, 0, 0xf2f2f2, "m");
    draw_text(640 - text_width(1, 0, "mass") / 2, 504, 1, 0, COL_TEXT, "mass");
    draw_text(640 - text_width(1, 0, "Click or press any key to unlock") / 2,
              548, 1, 0, 0x9a9a9a, "Click or press any key to unlock");
    draw_text(640 - text_width(1, 2, "Powered by MASSANGO") / 2, 660, 1, 2,
              0x666666, "Powered by MASSANGO");
    mouse_show();
}
static void run_lock_screen(void)
{
    if (!g_graphics)
        return;
    g_lock_open = 1;
    g_popup = 0;
    g_tooltip_shown = 0;
    draw_lock_screen();
    efi_read_key read_key = *(efi_read_key *)((char *)g_st->con_in + 8);
    int last_minute = -1;
    for (;;) {
        mouse_poll();
        if (g_ui_click_pending) {
            g_ui_click_pending = 0;
            break;
        }
        efi_input_key key;
        int ps2 = ps2_keyboard_poll(&key);
        if (ps2) {
            if (ps2 == 2 && key.unicode_char == 'l')
                continue;       /* the Win+L that locked us */
            break;
        }
        if (read_key(g_st->con_in, &key) == 0)
            break;
        efi_time now;
        if (get_time(&now) == 0 && now.minute != last_minute) {
            if (last_minute >= 0)
                draw_lock_screen();
            last_minute = now.minute;
        }
        stall_ms(2);
    }
    g_lock_open = 0;
    g_ui_click_pending = 0;
    g_ui_right_click_pending = 0;
    redraw_shell_full();
}

/* --- Browser GUI ------------------------------------------------------- */
static int g_browser_max;
static int g_browser_scroll;
static int g_browser_editing;
static int g_browser_edit_form;
static int g_input_rects[FORM_MAX_FIELDS][4];
static int g_input_rect_field[FORM_MAX_FIELDS];
static int g_input_rect_count;
static char g_browser_edit[256];
static char g_browser_hist[16][384];
static int g_browser_hist_count, g_browser_hist_pos;
static int g_link_rects[96][4];        /* x y w h */
static char g_link_hrefs[96][320];
static int g_button_rects[FORM_MAX_BUTTONS + 4][4];
static signed char g_button_rect_idx[FORM_MAX_BUTTONS + 4];
static int g_button_rect_count;
static int g_browser_loading;
static int g_link_rect_count;
static void browser_geom(int *x, int *y, int *w, int *h)
{
    if (g_browser_max) {
        *x = 16; *y = 54; *w = 1248; *h = 600;
    } else {
        *x = 140; *y = 70; *w = 1000; *h = 560;
    }
}
/* Browser geometry: tab strip, toolbar, address bar, page card. */
#define BR_TAB_Y 36
#define BR_TOOL_Y 76
#define BR_CONTENT_Y 124
static int browser_line_height(int i)
{
    int kind = g_page_kind[i];
    if (kind == 10) return 12;
    if (kind == 6) return 22;
    if (kind == 5) return 54;
    if (kind == 11)
        return g_page_img[i] >= 0 ? g_img_h[g_page_img[i]] + 22 : 84;
    if (kind == 7) return 48;
    if (kind == 1)
        return g_page_line_height[i] > 50 ? g_page_line_height[i]
                                          : 50;
    if (kind == 2)
        return g_page_line_height[i] > 38 ? g_page_line_height[i]
                                          : 38;
    if (kind == 12)
        return g_page_line_height[i] > 32 ? g_page_line_height[i]
                                          : 32;
    if (kind == 3) return 46;
    int base = g_page_size[i] == 1 ? 42
               : g_page_size[i] == 2 ? 22 : 27;
    if (g_page_line_height[i]) {
        /* author line-height, but never below the glyph box */
        int floor_h = g_page_size[i] == 1 ? 36
                      : g_page_size[i] == 2 ? 18 : 20;
        int lh = g_page_line_height[i];
        return lh > floor_h ? lh : floor_h;
    }
    return base;
}
static int color_luminance(u32 rgb)
{
    return (int)(((rgb >> 16) & 0xff) * 3 + ((rgb >> 8) & 0xff) * 6 +
                 (rgb & 0xff)) / 10;
}
static void draw_browser_address(void)
{
    int wx, wy, ww, wh;
    browser_geom(&wx, &wy, &ww, &wh);
    (void)wh;
    mouse_hide();
    rect(wx + 212, wy + BR_TOOL_Y - 4, ww - 224, 42, 0x1b2635);
    int ax = wx + 216, aw = ww - 232;
    rounded_rect(ax, wy + BR_TOOL_Y, aw, 34, 17, 0x0f1622);
    rounded_frame_alpha(ax, wy + BR_TOOL_Y, aw, 34, 17,
                        g_browser_editing ? COL_ACCENT : 0xffffff,
                        g_browser_editing ? 200 : 44);
    if (starts(g_browser_url, "https://") && !g_browser_editing) {
        ring_aa(ax + 20, wy + BR_TOOL_Y + 14, 5, 2, COL_ACCENT, 255);
        rounded_rect(ax + 14, wy + BR_TOOL_Y + 15, 13, 10, 3, COL_ACCENT);
    } else {
        ring_aa(ax + 20, wy + BR_TOOL_Y + 16, 6, 2, COL_DIM, 255);
        rounded_rect(ax + 24, wy + BR_TOOL_Y + 21, 7, 3, 2, COL_DIM);
    }
    char shown[400];
    copy_bounded(shown, sizeof(shown),
                 g_browser_editing ? g_browser_edit : g_browser_url);
    if (g_browser_editing)
        append_bounded(shown, sizeof(shown), "_");
    draw_text_clipped(ax + 40, wy + BR_TOOL_Y + 9, aw - 56,
                      g_browser_editing ? COL_TEXT : COL_DIM, shown);
    mouse_show();
}
static void draw_browser(void)
{
    mouse_hide();
    draw_background();
    draw_topbar("browser");
    draw_desktop_icons();
    int wx, wy, ww, wh;
    browser_geom(&wx, &wy, &ww, &wh);
    char title[160];
    copy_bounded(title, sizeof(title), "Browser");
    if (g_page_title[0]) {
        append_bounded(title, sizeof(title), " - ");
        append_bounded(title, sizeof(title), g_page_title);
    }
    draw_window(wx, wy, ww, wh, title, 1, 1);
    /* tab strip */
    rounded_rect(wx + 14, wy + BR_TAB_Y, 356, 34, 10, 0x232f42);
    draw_app_icon(wx + 34, wy + BR_TAB_Y + 17, 9, 4);
    draw_text_clipped(wx + 52, wy + BR_TAB_Y + 9, 268, COL_TEXT,
                      g_page_title[0] ? g_page_title : "新しいタブ");
    draw_text(wx + 340, wy + BR_TAB_Y + 9, 1, 0, COL_DIM, "x");
    circle_aa(wx + 392, wy + BR_TAB_Y + 17, 13, 0x232f42, 255);
    draw_text(wx + 388, wy + BR_TAB_Y + 9, 1, 0, COL_TEXT, "+");
    /* toolbar */
    for (int i = 0; i < 4; i++) {
        int bx = wx + 16 + i * 48;
        int enabled = (i == 0 && g_browser_hist_pos > 0) ||
                      (i == 1 && g_browser_hist_pos <
                                    g_browser_hist_count - 1) ||
                      i >= 2;
        circle_aa(bx + 20, wy + BR_TOOL_Y + 17, 17, 0x232f42, 255);
        u32 col = enabled ? COL_TEXT : COL_FAINT;
        int cx = bx + 20, cy = wy + BR_TOOL_Y + 17;
        if (i == 0)
            draw_text(cx - 5, cy - 8, 1, 0, col, "<");
        else if (i == 1)
            draw_text(cx - 4, cy - 8, 1, 0, col, ">");
        else if (i == 2) {
            ring_aa(cx, cy, 8, 3, col, 255);
            rect(cx + 2, cy - 12, 11, 9, 0x232f42);
            for (int r = 0; r < 6; r++)
                rect(cx + 3 + r, cy - 11 + r, 9 - r, 2, col);
        } else {
            for (int r = 0; r < 8; r++)
                rect(cx - 2 - r, cy - 10 + r, 5 + r * 2, 2, col);
            rounded_rect(cx - 8, cy - 2, 16, 12, 2, col);
            rounded_rect(cx - 3, cy + 3, 6, 7, 2, 0x232f42);
        }
    }
    /* address bar (drawn by the partial-redraw helper's geometry) */
    {
        int ax = wx + 216, aw = ww - 232;
        rounded_rect(ax, wy + BR_TOOL_Y, aw, 34, 17, 0x0f1622);
        rounded_frame_alpha(ax, wy + BR_TOOL_Y, aw, 34, 17,
                            g_browser_editing ? COL_ACCENT : 0xffffff,
                            g_browser_editing ? 200 : 44);
        if (starts(g_browser_url, "https://") && !g_browser_editing) {
            ring_aa(ax + 20, wy + BR_TOOL_Y + 14, 5, 2, COL_ACCENT,
                    255);
            rounded_rect(ax + 14, wy + BR_TOOL_Y + 15, 13, 10, 3,
                         COL_ACCENT);
        } else {
            ring_aa(ax + 20, wy + BR_TOOL_Y + 16, 6, 2, COL_DIM, 255);
            rounded_rect(ax + 24, wy + BR_TOOL_Y + 21, 7, 3, 2,
                         COL_DIM);
        }
        char shown[400];
        copy_bounded(shown, sizeof(shown),
                     g_browser_editing ? g_browser_edit : g_browser_url);
        if (g_browser_editing)
            append_bounded(shown, sizeof(shown), "_");
        draw_text_clipped(ax + 40, wy + BR_TOOL_Y + 9, aw - 56,
                          g_browser_editing ? COL_TEXT : COL_DIM, shown);
    }
    if (g_browser_loading)
        rounded_rect(wx + 14, wy + BR_CONTENT_Y - 6, ww * 2 / 5, 3, 2,
                     COL_ACCENT);
    /* page card */
    int card_x = wx + 14, card_y = wy + BR_CONTENT_Y;
    int card_w = ww - 28, card_h = wh - BR_CONTENT_Y - 36;
    u32 page_bg = g_page_bg_color ? g_page_bg_color : 0xffffff;
    int dark_page = color_luminance(page_bg) < 110;
    u32 text_col = dark_page ? 0xe8edf2 : 0x202124;
    u32 muted_col = dark_page ? 0x9aa0a6 : 0x5f6368;
    u32 link_col = dark_page ? 0x6fc3ff : 0x1a5fd7;
    rounded_rect(card_x, card_y, card_w, card_h, 12, page_bg);
    int col_w = card_w - 72;
    if (col_w > 950)
        col_w = 950;
    int cx = card_x + (card_w - col_w) / 2;
    int cy = card_y + 14;
    int ch = card_h - 28;
    /* clamp scroll */
    int total_h = 0;
    for (int i = 0; i < g_page_count; i++)
        total_h += browser_line_height(i);
    int max_scroll = total_h > ch ? total_h - ch : 0;
    if (g_browser_scroll > max_scroll)
        g_browser_scroll = max_scroll;
    if (g_browser_scroll < 0)
        g_browser_scroll = 0;
    g_link_rect_count = 0;
    g_input_rect_count = 0;
    g_button_rect_count = 0;
    int y = cy - g_browser_scroll;
    for (int i = 0; i < g_page_count; i++) {
        int kind = g_page_kind[i];
        int lh = browser_line_height(i);
        if (y + lh > cy && y < cy + ch && kind != 10) {
            int indent_px = g_page_indent[i] * 9;
            int tx = cx + indent_px;
            int large = kind == 1 || g_page_size[i] == 1;
            int scale = large ? 2 : 1;
            if (g_page_bg[i] && g_page_bg[i] != page_bg)
                rounded_rect(cx - 10, y + 1, col_w + 20, lh - 3, 8,
                             g_page_bg[i]);
            if (kind == 6) {
                rect(cx, y + 10, col_w, 1,
                     dark_page ? 0x3a4a5e : 0xd8dce1);
            } else if (kind == 5) {
                int fidx = g_page_field[i];
                int focused = g_browser_editing &&
                              g_browser_edit_form &&
                              fidx >= 0 && fidx == g_form_focus;
                int iw = col_w > 640 ? 640 : col_w;
                int ix = g_page_align[i] == 1 ? cx + (col_w - iw) / 2
                         : g_page_align[i] == 2 ? cx + col_w - iw
                                                : cx + indent_px;
                if (ix + iw > cx + col_w)
                    ix = cx + col_w - iw;
                if (ix < cx)
                    ix = cx;
                rounded_rect(ix, y + 4, iw, 42, 21,
                             dark_page ? 0x232f42 : 0xffffff);
                rounded_frame_alpha(ix, y + 4, iw, 42, 21,
                                    focused ? 0x1a73e8
                                            : (dark_page ? 0xffffff
                                                         : 0x80868b),
                                    focused ? 255 : 160);
                ring_aa(ix + 24, y + 24, 7, 2, muted_col, 255);
                rounded_rect(ix + 29, y + 29, 8, 3, 2, muted_col);
                const char *raw = focused ? g_browser_edit
                    : (fidx >= 0 && g_form_fields[fidx].value[0])
                        ? g_form_fields[fidx].value
                        : g_page_lines[i];
                int is_sel = fidx >= 0 &&
                             g_form_fields[fidx].is_select;
                int has_value = is_sel
                    ? g_form_fields[fidx].opt_count > 0
                    : focused
                        ? g_browser_edit[0] != 0
                        : (fidx >= 0 &&
                           g_form_fields[fidx].value[0]);
                char buf[400];
                form_field_display(fidx, raw, buf, sizeof(buf));
                if (focused && is_sel &&
                    g_form_fields[fidx].is_multiple)
                    append_bounded(buf, sizeof(buf),
                                   "  (Space\xe3\x81\xa7\xe9\x81\xb8\xe6\x8a\x9e/\xe8\xa7\xa3\xe9\x99\xa4)");
                else if (focused && is_sel)
                    append_bounded(buf, sizeof(buf),
                                   "  (Space\xe3\x81\xa7\xe5\xa4\x89\xe6\x9b\xb4)");
                else if (focused)
                    append_bounded(buf, sizeof(buf), "_");
                draw_text_clipped(ix + 46, y + 17, iw - 64,
                                  has_value ? text_col : muted_col,
                                  buf);
                if (fidx >= 0 &&
                    g_input_rect_count < FORM_MAX_FIELDS) {
                    int r = g_input_rect_count++;
                    g_input_rects[r][0] = ix;
                    g_input_rects[r][1] = y;
                    g_input_rects[r][2] = iw;
                    g_input_rects[r][3] = lh;
                    g_input_rect_field[r] = fidx;
                }
            } else if (kind == 7) {
                int tw = text_width(1, 0, g_page_lines[i]) + 44;
                int bx = g_page_align[i] == 1 ? cx + (col_w - tw) / 2
                         : g_page_align[i] == 2 ? cx + col_w - tw
                                                : cx + indent_px;
                if (bx + tw > cx + col_w)
                    bx = cx + col_w - tw;
                if (bx < cx)
                    bx = cx;
                rounded_rect(bx, y + 4, tw, 38, 10, 0x1a73e8);
                draw_text(bx + 22, y + 15, 1, 0, 0xffffff,
                          g_page_lines[i]);
                if (g_button_rect_count <
                    FORM_MAX_BUTTONS + 4) {
                    int r = g_button_rect_count++;
                    g_button_rects[r][0] = bx;
                    g_button_rects[r][1] = y;
                    g_button_rects[r][2] = tw;
                    g_button_rects[r][3] = lh;
                    g_button_rect_idx[r] = g_page_button[i];
                }
            } else if (kind == 11 && g_page_img[i] >= 0) {
                int slot = g_page_img[i];
                int iw = g_img_w[slot], ih = g_img_h[slot];
                int ix = g_page_align[i] == 1
                             ? cx + (col_w - iw) / 2
                         : g_page_align[i] == 2 ? cx + col_w - iw
                                                : cx + indent_px;
                if (ix + iw > cx + col_w)
                    ix = cx + col_w - iw;
                if (ix < cx)
                    ix = cx;
                int px0 = sx(ix), py0 = sy(y + 4);
                int px1 = sx(ix + iw), py1 = sy(y + 4 + ih);
                int clip_x0 = sx(cx), clip_x1 = sx(cx + col_w);
                int clip_y0 = sy(cy), clip_y1 = sy(cy + ch);
                if (px0 < clip_x0) px0 = clip_x0;
                if (px1 > clip_x1) px1 = clip_x1;
                if (py0 < clip_y0) py0 = clip_y0;
                if (py1 > clip_y1) py1 = clip_y1;
                if (px0 < 0) px0 = 0;
                if (py0 < 0) py0 = 0;
                if (px1 > (int)g_fb_w) px1 = (int)g_fb_w;
                if (py1 > (int)g_fb_h) py1 = (int)g_fb_h;
                for (int py = py0; py < py1; py++) {
                    int iy = (py - sy(y + 4)) * ih /
                             (sy(y + 4 + ih) - sy(y + 4) > 0
                                  ? sy(y + 4 + ih) - sy(y + 4) : 1);
                    if (iy < 0) iy = 0;
                    if (iy >= ih) iy = ih - 1;
                    for (int px = px0; px < px1; px++) {
                        int ixx = (px - sx(ix)) * iw /
                                  (sx(ix + iw) - sx(ix) > 0
                                       ? sx(ix + iw) - sx(ix) : 1);
                        if (ixx < 0) ixx = 0;
                        if (ixx >= iw) ixx = iw - 1;
                        u32 p = g_img_px[slot][iy * IMG_MAX_W + ixx];
                        blend_px(px, py, p & 0xffffff,
                                 (int)(p >> 24));
                    }
                }
                mark_dirty_rect(px0, py0, px1, py1);
                if (g_page_lines[i][0] &&
                    !seq(g_page_lines[i], "image"))
                    draw_text_clipped(ix, y + 6 + ih, iw, muted_col,
                                      g_page_lines[i]);
            } else if (kind == 11) {
                int iw = col_w > 560 ? 560 : col_w;
                int ix = g_page_align[i] == 1 ? cx + (col_w - iw) / 2
                         : g_page_align[i] == 2 ? cx + col_w - iw
                                                : cx + indent_px;
                if (ix + iw > cx + col_w)
                    ix = cx + col_w - iw;
                if (ix < cx)
                    ix = cx;
                rounded_rect(ix, y + 2, iw, 68, 10,
                             dark_page ? 0x232f42 : 0xeef1f4);
                rounded_frame_alpha(ix, y + 2, iw, 68, 10,
                                    dark_page ? 0xffffff : 0x80868b,
                                    90);
                circle_aa(ix + 34, y + 26, 9, 0xf5c542, 255);
                circle_aa(ix + 70, y + 52, 22,
                          dark_page ? 0x3a4a5e : 0xb9c6d4, 255);
                circle_aa(ix + 108, y + 56, 16,
                          dark_page ? 0x2c3a4e : 0x9fb4c8, 255);
                rect(ix + 14, y + 58, iw - 28, 10,
                     dark_page ? 0x232f42 : 0xeef1f4);
                draw_text_clipped(ix + 140, y + 28, iw - 156, muted_col,
                                  g_page_lines[i]);
            } else if (kind == 3 && g_page_seg_count[i] == 1 &&
                       g_page_segs[i][0].link) {
                /* whole-line link: shortcut card */
                int iw = col_w > 640 ? 640 : col_w;
                int ix = g_page_align[i] == 1 ? cx + (col_w - iw) / 2
                         : g_page_align[i] == 2 ? cx + col_w - iw
                                                : cx + indent_px;
                if (ix + iw > cx + col_w)
                    ix = cx + col_w - iw;
                if (ix < cx)
                    ix = cx;
                rounded_rect(ix, y + 3, iw, 38, 10,
                             dark_page ? 0x232f42 : 0xf1f5fb);
                draw_app_icon(ix + 24, y + 22, 10, 4);
                draw_text_clipped(ix + 48, y + 14, iw - 64, link_col,
                                  g_page_lines[i]);
                if (g_link_rect_count < 96) {
                    int r = g_link_rect_count++;
                    g_link_rects[r][0] = ix;
                    g_link_rects[r][1] = y;
                    g_link_rects[r][2] = iw;
                    g_link_rects[r][3] = lh;
                    copy_bounded(g_link_hrefs[r], 320,
                                 g_page_segs[i][0].href);
                }
            } else {
                if (kind == 8)
                    rounded_rect(cx - 14, y + 2, 4, lh - 5, 2,
                                 0x1a73e8);
                if (kind == 9)
                    rounded_rect(cx - 10, y + 1, col_w + 20, lh - 3, 6,
                                 dark_page ? 0x1c2736 : 0xf1f3f4);
                /* total width for centering */
                int line_tw = 0;
                for (int si = 0; si < g_page_seg_count[i]; si++)
                    line_tw += text_width(scale, 0,
                                          g_page_segs[i][si].text);
                int sx2 = tx;
                if (g_page_align[i] == 1 && line_tw < col_w)
                    sx2 = cx + (col_w - line_tw) / 2;
                else if (g_page_align[i] == 2 && line_tw < col_w)
                    sx2 = cx + col_w - line_tw;
                int base_y = y + (large ? 8 : kind == 2 ? 9 : 5);
                for (int si = 0; si < g_page_seg_count[i]; si++) {
                    page_seg *sg = &g_page_segs[i][si];
                    int tw = text_width(scale, 0, sg->text);
                    u32 color;
                    if (sg->link)
                        color = link_col;
                    else if (sg->color) {
                        color = sg->color;
                        /* contrast guard: CSS colors meant for a
                         * background we did not capture */
                        int bg_lum = color_luminance(
                            sg->bg ? sg->bg
                                   : (g_page_bg[i] ? g_page_bg[i]
                                                   : page_bg));
                        int fg_lum = color_luminance(color);
                        if (fg_lum - bg_lum < 45 &&
                            bg_lum - fg_lum < 45)
                            color = text_col;
                    } else if (kind == 2 || kind == 12)
                        color = text_col;
                    else if (g_page_size[i] == 2)
                        color = muted_col;
                    else
                        color = text_col;
                    if (sg->bg)
                        rounded_rect(sx2 - 3, base_y - 2, tw + 6, 21,
                                     5, sg->bg);
                    g_font_bold = sg->bold;
                    draw_text_clipped_s(sx2, base_y,
                                      cx + col_w - sx2 > 0
                                          ? cx + col_w - sx2
                                          : 9,
                                      scale, color, sg->text);
                    g_font_bold = 0;
                    if (sg->link) {
                        int uw = tw;
                        if (sx2 + uw > cx + col_w)
                            uw = cx + col_w - sx2;
                        if (uw > 0)
                            rect(sx2, base_y + 18, uw, 1,
                                 dark_page ? 0x2c5a80 : 0xa8c7fa);
                        if (g_link_rect_count < 96) {
                            int r = g_link_rect_count++;
                            g_link_rects[r][0] = sx2;
                            g_link_rects[r][1] = y;
                            g_link_rects[r][2] = tw;
                            g_link_rects[r][3] = lh;
                            copy_bounded(g_link_hrefs[r], 320,
                                         sg->href);
                        }
                    }
                    sx2 += tw;
                }
            }
        }
        y += lh;
        if (y > cy + ch + 80)
            break;
    }
    /* scrollbar */
    if (max_scroll > 0) {
        int track_x = card_x + card_w - 12;
        rounded_rect(track_x, cy, 5, ch, 3,
                     dark_page ? 0x2c3a4e : 0xd8dce1);
        int thumb_h = ch * ch / (total_h > 0 ? total_h : ch);
        if (thumb_h < 36)
            thumb_h = 36;
        int thumb_y = cy + (ch - thumb_h) * g_browser_scroll /
                           max_scroll;
        rounded_rect(track_x, thumb_y, 5, thumb_h, 3, 0x80868b);
    }
    /* status bar */
    draw_text_clipped(wx + 20, wy + wh - 26, ww - 260, COL_DIM,
                      g_browser_status);
    draw_text(wx + ww - 230, wy + wh - 26, 1, 0, COL_FAINT,
              "Ctrl+L  j/k スクロール");
    draw_dock();
    mouse_show();
}
static void draw_browser_input(void)
{
    int r = -1;
    for (int i = 0; i < g_input_rect_count; i++)
        if (g_input_rect_field[i] == g_form_focus)
            r = i;
    if (r < 0) {
        draw_browser();
        return;
    }
    int x = g_input_rects[r][0], y = g_input_rects[r][1];
    int w = g_input_rects[r][2];
    u32 page_bg = g_page_bg_color ? g_page_bg_color : 0xffffff;
    int dark_page = color_luminance(page_bg) < 110;
    mouse_hide();
    rect(x - 4, y, w + 8, 54, page_bg);
    rounded_rect(x, y + 4, w, 42, 21, dark_page ? 0x232f42 : 0xffffff);
    rounded_frame_alpha(x, y + 4, w, 42, 21, 0x1a73e8, 255);
    ring_aa(x + 24, y + 24, 7, 2, dark_page ? 0x9aa0a6 : 0x5f6368, 255);
    rounded_rect(x + 29, y + 29, 8, 3, 2,
                 dark_page ? 0x9aa0a6 : 0x5f6368);
    char buf[400];
    form_field_display(g_form_focus, g_browser_edit, buf, sizeof(buf));
    if (g_form_focus >= 0 && g_form_focus < g_form_field_count &&
        g_form_fields[g_form_focus].is_select &&
        g_form_fields[g_form_focus].is_multiple)
        append_bounded(buf, sizeof(buf),
                       "  (Space\xe3\x81\xa7\xe9\x81\xb8\xe6\x8a\x9e/\xe8\xa7\xa3\xe9\x99\xa4)");
    else if (g_form_focus >= 0 &&
             g_form_focus < g_form_field_count &&
             g_form_fields[g_form_focus].is_select)
        append_bounded(buf, sizeof(buf),
                       "  (Space\xe3\x81\xa7\xe5\xa4\x89\xe6\x9b\xb4)");
    else
        append_bounded(buf, sizeof(buf), "_");
    draw_text_clipped(x + 46, y + 17, w - 64,
                      dark_page ? 0xe8edf2 : 0x202124, buf);
    mouse_show();
}
static void browser_navigate_ex(const char *url, int push_history,
                                const char *post_body,
                                const char *referer);
static void browser_submit_form(void)
{
    if (g_form_focus >= 0 && g_form_focus < g_form_field_count)
        copy_bounded(g_form_fields[g_form_focus].value, 256,
                     g_browser_edit);
    /* Enter = implicit submission: the first submit button is the
     * default button and sends its name=value too. */
    if (g_form_submit_idx == -1 && g_form_button_count > 0)
        g_form_submit_idx = 0;
    int method_post = g_form_method_post;
    char body[2048];
    form_build_all_body(body, sizeof(body));
    char url[768];
    copy_bounded(url, sizeof(url),
                 g_form_action[0] ? g_form_action
                                  : "https://www.bing.com/search");
    if (g_form_submit_idx >= 0 &&
        g_form_submit_idx < g_form_button_count) {
        form_button *b = &g_form_buttons[g_form_submit_idx];
        if (b->formaction[0])
            copy_bounded(url, sizeof(url), b->formaction);
        if (b->formmethod >= 0)
            method_post = b->formmethod;
    }
    char referer[384];
    copy_bounded(referer, sizeof(referer), g_browser_url);
    g_browser_edit_form = 0;
    if (method_post) {
        /* POST: action query string is kept, fields go in the body.
         * History stores the action URL only, so Back/reload re-GETs
         * it instead of silently resubmitting. */
        browser_navigate_ex(url, 1, body, referer);
        return;
    }
    /* GET form: fields replace any query already on the action. */
    for (int i = 0; url[i]; i++)
        if (url[i] == '?') {
            url[i] = 0;
            break;
        }
    append_bounded(url, sizeof(url), "?");
    append_bounded(url, sizeof(url), body);
    browser_navigate_ex(url, 1, NULL, referer);
}
static void browser_search_page(void)
{
    g_page_count = 0;
    g_page_bg_color = 0xffffff;
    g_cur_color = 0; g_cur_bg = 0; g_cur_size = 0;
    g_cur_align = 1; g_cur_indent = 0; g_cur_line_height = 0;
    copy_bounded(g_page_title, sizeof(g_page_title), "検索");
    copy_bounded(g_browser_url, sizeof(g_browser_url),
                 "massango://search");
    copy_bounded(g_form_action, sizeof(g_form_action),
                 "https://www.bing.com/search");
    copy_bounded(g_form_name, sizeof(g_form_name), "q");
    copy_bounded(g_form_extra, sizeof(g_form_extra), "setlang=ja&cc=JP");
    g_form_method_post = 0;
    g_form_field_count = 1;
    g_form_focus = 0;
    copy_bounded(g_form_fields[0].name, 64, "q");
    g_form_fields[0].value[0] = 0;
    g_form_fields[0].password = 0;
    g_form_fields[0].is_select = 0;
    g_form_fields[0].is_multiple = 0;
    g_form_fields[0].opt_count = 0;
    g_form_fields[0].opt_sel = -1;
    g_form_fields[0].opt_mask = 0;
    g_form_query[0] = 0;
    copy_bounded(g_form_placeholder, sizeof(g_form_placeholder),
                 "検索ワードを入力");
    page_add_spacer();
    page_add_spacer();
    page_add_spacer();
    page_add_line("検索", 1, "");
    page_add_spacer();
    copy_bounded(g_form_fields[0].placeholder, 96,
                 g_form_placeholder);
    page_add_line(g_form_placeholder, 5, "");
    if (g_page_count > 0)
        g_page_field[g_page_count - 1] = 0;
    page_add_spacer();
    g_cur_size = 2;
    page_add_wrapped("GoogleはJavaScript必須のページになったため、"
                     "検索結果を取得できません。代わりにBingの"
                     "検索結果を表示します。",
                     0, "");
    g_cur_size = 0;
    g_cur_align = 0;
    copy_bounded(g_browser_status, sizeof(g_browser_status),
                 "Search - type and press Enter");
}
static void browser_navigate(const char *url, int push_history)
{
    browser_navigate_ex(url, push_history, NULL, NULL);
}
static void browser_navigate_ex(const char *url, int push_history,
                                const char *post_body,
                                const char *referer)
{
    char target[512];
    copy_bounded(target, sizeof(target), url);
    g_browser_scroll = 0;
    g_browser_editing = 0;
    if (seq(target, "massango://home") || !target[0]) {
        browser_home_page();
    } else if (seq(target, "google") || seq(target, "google.com") ||
               seq(target, "www.google.com") ||
               seq(target, "www.google.co.jp") ||
               seq(target, "https://www.google.com") ||
               seq(target, "https://www.google.com/") ||
               seq(target, "https://www.google.co.jp") ||
               seq(target, "https://www.google.co.jp/") ||
               seq(target, "massango://google") ||
               seq(target, "massango://search") ||
               seq(target, "bing") || seq(target, "bing.com") ||
               seq(target, "www.bing.com") ||
               seq(target, "https://www.bing.com") ||
               seq(target, "https://www.bing.com/")) {
        browser_search_page();
        g_browser_editing = 1;
        g_browser_edit_form = 1;
        g_form_focus = 0;
        g_browser_edit[0] = 0;
    } else if (seq(target, "massango://test")) {
        static const char test_html[] =
            "<html><head><title>CSS/JSテスト</title><style>"
            "body{background-color:#ffffff;color:#202124}"
            "h1{color:#1a73e8}.warn{color:#b06000;"
            "background-color:#fef7e0}.big{font-size:28px}"
            ".mid{text-align:center;color:#1a5fd7}</style></head><body>"
            "<h1>日本語とCSSのテスト</h1>"
            "<p>段落の中に<a href='https://example.com/'>リンク</a>や"
            "<b>太字</b>があっても、文章は一つの段落として"
            "折り返されます。漢字・ひらがな・カタカナが"
            "表示できれば成功です。</p>"
            "<p class='warn'>注意書き（クラス指定の色と背景）</p>"
            "<p class='big'>大きい文字</p>"
            "<p class='mid'>中央寄せの青い文字</p>"
            "<ul><li>外側の項目<ul><li>入れ子"
            "<ul><li>さらに深い</li></ul></li></ul></li>"
            "<li>2つ目の項目</li></ul>"
            "<blockquote>引用ブロック</blockquote>"
            "<table><tr><th>項目</th><th>状態</th></tr>"
            "<tr><td>日本語</td><td>対応</td></tr></table>"
            "<script>var name='MASSANGO';"
            "document.write('<p>JSからこんにちは: '+name+'</p>');"
            "</script>"
            "<noscript><p>noscriptの内容</p></noscript>"
            "</body></html>";
        copy_bounded(g_browser_url, sizeof(g_browser_url), target);
        parse_html_page(test_html, target, 0, 0);
        copy_bounded(g_browser_status, sizeof(g_browser_status),
                     "Built-in CSS/JS test");
    } else {
        int has_dot = 0, has_space = 0;
        for (int i = 0; target[i]; i++) {
            if (target[i] == '.')
                has_dot = 1;
            if (target[i] == ' ')
                has_space = 1;
        }
        if (!post_body && (!has_dot || has_space) &&
            !ci_starts(target, "http://") &&
            !ci_starts(target, "https://") &&
            !seq(target, "localhost")) {
            char enc[512];
            url_encode(target, enc, sizeof(enc));
            char search_url[768];
            copy_bounded(search_url, sizeof(search_url),
                         "https://www.bing.com/search?q=");
            append_bounded(search_url, sizeof(search_url), enc);
            append_bounded(search_url, sizeof(search_url),
                           "&setlang=ja&cc=JP");
            copy_bounded(target, sizeof(target), search_url);
        }
        copy_bounded(g_browser_status, sizeof(g_browser_status),
                     "Loading...");
        copy_bounded(g_browser_url, sizeof(g_browser_url), target);
        g_browser_loading = 1;
        draw_browser();
        g_ui_pump = 1;
        int fetch_rc = browser_fetch(target, post_body, referer);
        g_ui_pump = 0;
        g_browser_loading = 0;
        if (fetch_rc < 0) {
            char reason[256];
            copy_bounded(reason, sizeof(reason), g_browser_status);
            browser_message_page("読み込めませんでした",
                                 "ページを読み込めませんでした",
                                 reason, target);
            copy_bounded(g_browser_url, sizeof(g_browser_url), target);
        }
    }
    if (push_history) {
        if (g_browser_hist_pos < g_browser_hist_count - 1)
            g_browser_hist_count = g_browser_hist_pos + 1;
        if (g_browser_hist_count < 16) {
            copy_bounded(g_browser_hist[g_browser_hist_count], 384,
                         g_browser_url);
            g_browser_hist_pos = g_browser_hist_count;
            g_browser_hist_count++;
        } else {
            for (int i = 1; i < 16; i++)
                copy_bounded(g_browser_hist[i - 1], 384,
                             g_browser_hist[i]);
            copy_bounded(g_browser_hist[15], 384, g_browser_url);
            g_browser_hist_pos = 15;
        }
    }
    input_reset_buttons();
    draw_browser();
}
static void run_browser_gui(const char *url)
{
    if (!g_graphics) {
        if (url && url[0])
            browser_fetch(url, NULL, NULL);
        return;
    }
    g_browser_open = 1;
    g_dock_active = 4;
    g_browser_editing = 0;
    g_ui_wheel = 0;
    if (url && url[0]) {
        g_browser_hist_count = 0;
        g_browser_hist_pos = -1;
        browser_navigate(url, 1);
    } else if (g_page_count == 0) {
        g_browser_hist_count = 0;
        g_browser_hist_pos = -1;
        browser_navigate("massango://home", 1);
    } else {
        draw_browser();
    }
    efi_read_key read_key = *(efi_read_key *)((char *)g_st->con_in + 8);
    for (;;) {
        mouse_poll();
        int wx, wy, ww, wh;
        browser_geom(&wx, &wy, &ww, &wh);
        if (g_ui_wheel) {
            g_browser_scroll += g_ui_wheel * g_scroll_lines * 27;
            if (g_browser_scroll < 0)
                g_browser_scroll = 0;
            g_ui_wheel = 0;
            draw_browser();
            continue;
        }
        if (g_ui_right_click_pending) {
            g_ui_right_click_pending = 0;
            continue;
        }
        if (g_ui_click_pending) {
            int cx = g_ui_click_x, cy = g_ui_click_y;
            g_ui_click_pending = 0;
            if (cy >= TASKBAR_Y) {
                if (!(cx >= 752 && cx < 792)) {
                    g_pending_click = 1;
                    g_pending_click_x = cx;
                    g_pending_click_y = cy;
                }
                break;
            }
            int ctl = window_control_at(wx, wy, ww, cx, cy);
            if (ctl == 0 || ctl == 2) {
                g_app_close_request = 1;
                break;
            }
            /* tab close / new tab */
            if (cy >= wy + BR_TAB_Y && cy < wy + BR_TAB_Y + 34 &&
                cx >= wx + 332 && cx < wx + 370) {
                g_app_close_request = 1;
                break;
            }
            if (cy >= wy + BR_TAB_Y && cy < wy + BR_TAB_Y + 34 &&
                cx >= wx + 376 && cx < wx + 408) {
                browser_navigate("massango://home", 1);
                continue;
            }
            if (ctl == 1) {
                g_browser_max = !g_browser_max;
                draw_browser();
                continue;
            }
            /* toolbar buttons */
            int hit = -1;
            for (int i = 0; i < 4; i++) {
                int bx = wx + 16 + i * 48;
                if (cx >= bx && cx < bx + 40 &&
                    cy >= wy + BR_TOOL_Y && cy < wy + BR_TOOL_Y + 34)
                    hit = i;
            }
            if (hit == 0 && g_browser_hist_pos > 0) {
                g_browser_hist_pos--;
                browser_navigate(
                    g_browser_hist[g_browser_hist_pos], 0);
                continue;
            }
            if (hit == 1 &&
                g_browser_hist_pos < g_browser_hist_count - 1) {
                g_browser_hist_pos++;
                browser_navigate(
                    g_browser_hist[g_browser_hist_pos], 0);
                continue;
            }
            if (hit == 2) {
                browser_navigate(g_browser_url, 0);
                continue;
            }
            if (hit == 3) {
                browser_navigate("massango://home", 1);
                continue;
            }
            /* address bar */
            if (cx >= wx + 216 && cx < wx + ww - 16 &&
                cy >= wy + BR_TOOL_Y && cy < wy + BR_TOOL_Y + 34) {
                g_browser_editing = 1;
                g_browser_edit_form = 0;
                copy_bounded(g_browser_edit, sizeof(g_browser_edit),
                             g_browser_url);
                draw_browser();
                continue;
            }
            /* form input field (any of them) */
            {
                int hit_field = -1;
                for (int i = 0; i < g_input_rect_count; i++)
                    if (cx >= g_input_rects[i][0] &&
                        cx < g_input_rects[i][0] +
                                 g_input_rects[i][2] &&
                        cy >= g_input_rects[i][1] &&
                        cy < g_input_rects[i][1] +
                                 g_input_rects[i][3])
                        hit_field = g_input_rect_field[i];
                if (hit_field >= 0 && g_browser_editing &&
                    g_browser_edit_form &&
                    hit_field == g_form_focus &&
                    g_form_fields[hit_field].is_select) {
                    /* Clicking the focused select picks the next
                     * option (no dropdown list yet). */
                    form_select_cycle(hit_field, 1);
                    copy_bounded(g_browser_edit,
                                 sizeof(g_browser_edit),
                                 g_form_fields[hit_field].value);
                    draw_browser();
                    continue;
                }
                if (hit_field >= 0) {
                    if (g_browser_editing && g_browser_edit_form &&
                        g_form_focus >= 0 &&
                        g_form_focus < g_form_field_count)
                        copy_bounded(
                            g_form_fields[g_form_focus].value, 256,
                            g_browser_edit);
                    g_browser_editing = 1;
                    g_browser_edit_form = 1;
                    g_form_focus = hit_field;
                    copy_bounded(g_browser_edit,
                                 sizeof(g_browser_edit),
                                 g_form_fields[hit_field].value);
                    draw_browser();
                    continue;
                }
            }
            /* form button (each submitter is its own rect) */
            {
                int hit_btn = -1, hit_idx = -1;
                for (int i = 0; i < g_button_rect_count; i++)
                    if (cx >= g_button_rects[i][0] &&
                        cx < g_button_rects[i][0] +
                                 g_button_rects[i][2] &&
                        cy >= g_button_rects[i][1] &&
                        cy < g_button_rects[i][1] +
                                 g_button_rects[i][3]) {
                        hit_btn = i;
                        hit_idx = g_button_rect_idx[i];
                    }
                if (hit_btn >= 0) {
                    /* type=button/reset/disabled: never submits
                     * (no JS onclick / reset handling yet). */
                    if (hit_idx == -2)
                        continue;
                    g_form_submit_idx = hit_idx; /* -3 = past cap, no pair */
                    if (hit_idx >= 0 &&
                        hit_idx < g_form_button_count &&
                        g_form_buttons[hit_idx].is_image) {
                        int bx = cx - g_button_rects[hit_btn][0];
                        int by = cy - g_button_rects[hit_btn][1] - 4;
                        g_form_buttons[hit_idx].click_x =
                            bx > 0 ? bx : 0;
                        g_form_buttons[hit_idx].click_y =
                            by > 0 ? by : 0;
                    }
                    int any_value = g_browser_edit[0] != 0;
                    for (int i = 0; i < g_form_field_count; i++)
                        if (g_form_fields[i].value[0])
                            any_value = 1;
                    if (any_value || g_form_field_count > 1 ||
                        hit_idx >= 0) {
                        browser_submit_form();
                    } else {
                        g_browser_editing = 1;
                        g_browser_edit_form = 1;
                        g_form_focus = 0;
                        draw_browser();
                    }
                    continue;
                }
            }
            /* links */
            int navigated = 0;
            for (int i = 0; i < g_link_rect_count; i++) {
                if (cx >= g_link_rects[i][0] &&
                    cx < g_link_rects[i][0] + g_link_rects[i][2] &&
                    cy >= g_link_rects[i][1] &&
                    cy < g_link_rects[i][1] + g_link_rects[i][3]) {
                    if (g_link_hrefs[i][0]) {
                        browser_navigate(g_link_hrefs[i], 1);
                        navigated = 1;
                    }
                    break;
                }
            }
            if (!navigated && g_browser_editing) {
                g_browser_editing = 0;
                draw_browser();
            }
            continue;
        }
        efi_input_key key;
        int ps2 = ps2_keyboard_poll(&key);
        if (ps2 == 2) {
            if (app_super_key(key.unicode_char, 'b', 0))
                break;
            continue;
        }
        if (!ps2 && read_key(g_st->con_in, &key) != 0) {
            stall_ms(1);
            continue;
        }
        u16 ch = key.unicode_char;
        if ((key.scan_code == 14 && g_ps2_alt))
            break;
        if (ch == 12) {                 /* Ctrl+L */
            g_browser_editing = 1;
            g_browser_edit_form = 0;
            g_browser_edit[0] = 0;
            draw_browser();
            continue;
        }
        if (g_browser_editing) {
            /* Drain every queued key first, then redraw only the
             * address bar once. A full-window redraw per keystroke
             * is what made typing feel stuck several steps behind. */
            int action = 0;  /* 1 navigate, 2 cancel, 3 next field */
            for (int drained = 0; drained < 64; drained++) {
                if (key.scan_code == 0x17) {
                    action = 2;
                    break;
                } else if (ch == '\r' || ch == '\n') {
                    /* Enter moves to the next field (user -> pass);
                     * on the last field it submits. */
                    action = (g_browser_edit_form &&
                              form_next_focus(g_form_focus,
                                              g_form_field_count) >= 0)
                                 ? 3 : 1;
                    break;
                } else if (ch == 9 && g_browser_edit_form) {
                    action = form_next_focus(g_form_focus,
                                             g_form_field_count) >= 0
                                 ? 3 : 0;
                    break;
                } else if (g_browser_edit_form &&
                           g_form_focus >= 0 &&
                           g_form_focus < g_form_field_count &&
                           g_form_fields[g_form_focus].is_select) {
                    /* Select: Right/Down = next, Left/Up =
                     * previous; Space = next (single) or toggle
                     * cursor option (multiple). Typing ignored. */
                    int dir = 0;
                    if (ch == ' ' &&
                        g_form_fields[g_form_focus].is_multiple) {
                        form_select_toggle(g_form_focus);
                        copy_bounded(
                            g_browser_edit, sizeof(g_browser_edit),
                            g_form_fields[g_form_focus].value);
                    } else if (ch == ' ' || key.scan_code == 3 ||
                        key.scan_code == 2)
                        dir = 1;
                    else if (key.scan_code == 4 ||
                             key.scan_code == 1)
                        dir = -1;
                    if (dir) {
                        form_select_cycle(g_form_focus, dir);
                        copy_bounded(
                            g_browser_edit, sizeof(g_browser_edit),
                            g_form_fields[g_form_focus].value);
                    }
                } else if (ch == 8) {
                    int len = slen(g_browser_edit);
                    if (len > 0)
                        g_browser_edit[len - 1] = 0;
                } else if (ch >= 32 && ch <= 126) {
                    int len = slen(g_browser_edit);
                    if (len < 254) {
                        g_browser_edit[len] = (char)ch;
                        g_browser_edit[len + 1] = 0;
                    }
                }
                if (!ps2_keyboard_poll(&key))
                    break;
                ch = key.unicode_char;
            }
            if (action == 3) {
                copy_bounded(g_form_fields[g_form_focus].value, 256,
                             g_browser_edit);
                g_form_focus = form_next_focus(g_form_focus,
                                               g_form_field_count);
                copy_bounded(g_browser_edit, sizeof(g_browser_edit),
                             g_form_fields[g_form_focus].value);
                draw_browser();
            } else if (action == 1) {
                if (g_browser_edit_form)
                    browser_submit_form();
                else
                    browser_navigate(g_browser_edit, 1);
            } else if (action == 2) {
                g_browser_editing = 0;
                if (g_browser_edit_form) {
                    g_browser_edit_form = 0;
                    draw_browser();
                } else {
                    draw_browser_address();
                }
            } else if (g_browser_edit_form) {
                if (g_form_focus >= 0 &&
                    g_form_focus < g_form_field_count)
                    copy_bounded(g_form_fields[g_form_focus].value,
                                 256, g_browser_edit);
                if (g_form_focus == 0)
                    copy_bounded(g_form_query, sizeof(g_form_query),
                                 g_browser_edit);
                draw_browser_input();
            } else {
                draw_browser_address();
            }
            continue;
        }
        if (key.scan_code == 0x17 || ch == 'q') {
            g_app_close_request = 1;
            break;
        }
        if (ch == 'j' || key.scan_code == 2) {
            g_browser_scroll += 81;
            draw_browser();
        } else if (ch == 'k' || key.scan_code == 1) {
            g_browser_scroll -= 81;
            if (g_browser_scroll < 0)
                g_browser_scroll = 0;
            draw_browser();
        } else if (ch == ' ') {
            g_browser_scroll += 360;
            draw_browser();
        } else if (ch == 'g') {
            g_browser_scroll = 0;
            draw_browser();
        } else if (ch == 'G') {
            g_browser_scroll = 1000000;
            draw_browser();
        } else if (ch == 'r') {
            browser_navigate(g_browser_url, 0);
        } else if (ch == '/' ) {
            g_browser_editing = 1;
            g_browser_edit[0] = 0;
            draw_browser();
        }
    }
    g_browser_open = 0;
    redraw_shell_full();
    run_pending_actions();
}

static void shell_loop(void)
{
    fs_init();
    g_input_len = 0;
    g_input[0] = 0;
    efi_read_key read_key = *(efi_read_key *)((char *)g_st->con_in + 8);

    print_line("MASSANGO OS v1.15.18  -  Powered by MASSANGO");
    print_line("Type 'help' and press Enter.");
    print_line("Win launcher  Win+Q shell  Win+E explorer  Win+I settings  Win+L lock");
    print_line(g_storage_persistent
                   ? (g_storage_loaded
                          ? "storage: loaded from FS.DAT (auto-save on)"
                          : "storage: persistent on boot volume (auto-save on)")
                   : "storage: RAM only (boot volume not writable)");
    print_line("");
    if (g_graphics) {
        boot_stage("pointer setup...");
        mouse_setup();
        /* Do NOT take over xHCI at boot: it can stall boot and kills
         * firmware access to the boot USB (FS.DAT auto-save) and any
         * firmware USB keyboard. The receiver mouse is opt-in via
         * the usbmouse command. */
        print_line("usb receiver mouse: run 'usbmouse' to enable (pauses auto-save)");
        {
            char msg[LINE_LEN];
            scopy(msg, "pointer: simple=");
            char n[2] = {(char)('0' + g_simple_pointer_count), 0};
            sappend(msg, n);
            sappend(msg, " absolute=");
            n[0] = (char)('0' + g_absolute_pointer_count);
            sappend(msg, n);
            sappend(msg, " ps2=");
            n[0] = (char)('0' + g_ps2_mouse);
            sappend(msg, n);
            sappend(msg, " wheel=");
            n[0] = (char)('0' + g_ps2_wheel);
            sappend(msg, n);
            print_line(msg);
            print_line("");
        }
        boot_stage("desktop...");
        redraw_shell_full();
        mouse_show();
        /* OS-like: if a LAN cable is already plugged in, get an IP
         * without waiting for the user to type dhcp. */
        if (g_ip_static && apply_static_ip(1)) {
            print_static_summary("net: static IP ");
            input_reset_buttons();
            redraw_dock();
        } else if (net_init() && g_net_backend == 2 && i219_link_up()) {
            print_line("net: LAN link up - auto dhcp");
            do_dhcp();
            input_reset_buttons();
            redraw_dock();
        }
    }

    int last_minute = -1;
    u64 last_blink = read_tsc();
    u64 last_clock_check = 0;
    for (;;) {
        mouse_poll();

        efi_input_key key;
        int ps2 = ps2_keyboard_poll(&key);
        if (ps2 == 2) {
            handle_super_shortcut(key.unicode_char);
            continue;
        }
        if (!ps2) {
            efi_status st = read_key(g_st->con_in, &key);
            if (st != 0) {          /* EFI_NOT_READY */
                if (g_graphics && g_tsc_per_ms) {
                    u64 now = read_tsc();
                    if (now - last_blink >= g_tsc_per_ms * 530) {
                        last_blink = now;
                        g_cursor_on = !g_cursor_on;
                        render_input_line(g_input);
                    }
                    if (now - last_clock_check >= g_tsc_per_ms * 500) {
                        last_clock_check = now;
                        usb_hotplug_poll();
                        efi_time t;
                        if (get_time(&t) == 0 && t.minute != last_minute) {
                            last_minute = t.minute;
                            redraw_dock();
                        }
                    }
                }
                stall_ms(1);
                continue;
            }
        }
        if (g_popup && key.scan_code == 0x17) {
            close_popup();
            continue;
        }
        if (!g_shell_open)
            continue;           /* desktop: typing does nothing */
        if (key.scan_code == 14 && g_ps2_alt) {  /* Alt+F4 */
            close_terminal();
            continue;
        }
        g_cursor_on = 1;
        last_blink = read_tsc();
        u16 ch = key.unicode_char;
        if (ch == '\r' || ch == '\n') {
            submit_current_input();
        } else if (ch == 9) {   /* Tab completion */
            complete_input();
        } else if (key.scan_code == 1 || key.scan_code == 2) {
            if (g_history_count > 0) {
                if (key.scan_code == 1) {       /* Up */
                    if (g_history_pos < 0)
                        g_history_pos = g_history_count - 1;
                    else if (g_history_pos > 0)
                        g_history_pos--;
                } else {                        /* Down */
                    if (g_history_pos >= 0 && g_history_pos < g_history_count - 1)
                        g_history_pos++;
                    else
                        g_history_pos = -1;
                }
                copy_bounded(g_input, 80,
                             g_history_pos >= 0 ? g_history[g_history_pos] : "");
                g_input_len = slen(g_input);
                if (g_graphics) render_input_line(g_input);
            }
        } else if (ch == 3) {   /* Ctrl+C */
            g_input_len = 0;
            g_input[0] = 0;
            g_history_pos = -1;
            if (g_graphics) render_input_line(g_input);
        } else if (ch == 12) {  /* Ctrl+L */
            g_line_count = 0;
            if (g_graphics) render_shell_content(g_input);
        } else if (ch == 8) {   /* backspace */
            if (g_input_len > 0) {
                g_input[--g_input_len] = 0;
                if (g_graphics) render_input_line(g_input);
            }
        } else if (ch >= 32 && ch <= 126 && g_input_len < 79) {
            g_input[g_input_len++] = (char)ch;
            g_input[g_input_len] = 0;
            if (g_graphics) render_input_line(g_input);
        }
    }
}

/* --- GOP setup ------------------------------------------------------------ */
/* --- display modes ------------------------------------------------------- */
static void *g_gop_saved;
static void enumerate_res_modes(void *gop)
{
    g_res_mode_count = 0;
    gop_query_mode query = *(gop_query_mode *)((char *)gop + 0);
    gop_mode *mode = *(gop_mode **)((char *)gop + 24);
    for (u32 i = 0; i <= mode->max_mode; i++) {
        u64 size = 0;
        gop_mode_info *info = NULL;
        if (query(gop, i, &size, &info) != 0 || !info)
            continue;
        u32 w = info->horizontal_resolution;
        u32 h = info->vertical_resolution;
        int fmt = (int)info->pixel_format;
        BS_FN(g_st, 72, efi_free_pool)(info);
        if (fmt > 1 || w < 800 || h < 600)
            continue;
        int dup = 0;
        for (int k = 0; k < g_res_mode_count; k++)
            if (g_res_modes[k].w == w && g_res_modes[k].h == h)
                dup = 1;
        if (dup || g_res_mode_count >= 16)
            continue;
        g_res_modes[g_res_mode_count].w = w;
        g_res_modes[g_res_mode_count].h = h;
        g_res_modes[g_res_mode_count].mode = i;
        g_res_mode_count++;
    }
    /* sort by area descending */
    for (int i = 0; i < g_res_mode_count; i++)
        for (int j = i + 1; j < g_res_mode_count; j++)
            if ((u64)g_res_modes[j].w * g_res_modes[j].h >
                (u64)g_res_modes[i].w * g_res_modes[i].h) {
                res_mode tmp = g_res_modes[i];
                g_res_modes[i] = g_res_modes[j];
                g_res_modes[j] = tmp;
            }
}
static void compute_display_scale(void)
{
    int sx256 = (int)(g_fb_w * 256 / 1280);
    int sy256 = (int)(g_fb_h * 256 / 720);
    int base = sx256 < sy256 ? sx256 : sy256;
    g_scale256 = base * g_ui_scale_pct / 100;
    if (g_scale256 < 48) g_scale256 = 48;
    g_xoff = ((int)g_fb_w - (1280 * g_scale256) / 256) / 2;
    g_yoff = ((int)g_fb_h - (720 * g_scale256) / 256) / 2;
}
static void apply_cursor_pref(void)
{
    g_cursor_scale = g_cursor_pref ? g_cursor_pref
                                   : (g_fb_h >= 1000 ? 2 : 1);
    if (g_cursor_scale > CURSOR_MAX_SCALE)
        g_cursor_scale = CURSOR_MAX_SCALE;
}
/* Switch GOP mode and rebuild framebuffer-sized buffers. Returns 1 on
 * success. Old buffers are leaked (few MB, bounded by user clicks). */
static int apply_resolution(u32 want_w, u32 want_h)
{
    void *gop = g_gop_saved ? g_gop_saved : g_gop;
    if (!gop)
        return 0;
    int chosen = -1;
    for (int i = 0; i < g_res_mode_count; i++)
        if (g_res_modes[i].w == want_w && g_res_modes[i].h == want_h)
            chosen = (int)g_res_modes[i].mode;
    if (chosen < 0)
        return 0;
    gop_set_mode set_mode = *(gop_set_mode *)((char *)gop + 8);
    if (set_mode(gop, (u32)chosen) != 0)
        return 0;
    gop_mode *mode = *(gop_mode **)((char *)gop + 24);
    if (!mode || !mode->info || mode->info->pixel_format > 1)
        return 0;
    g_gop = gop;
    g_fb = (volatile u32 *)(u64)mode->frame_buffer_base;
    g_fb_w = mode->info->horizontal_resolution;
    g_fb_h = mode->info->vertical_resolution;
    g_fb_pitch = mode->info->pixels_per_scan_line;
    g_pixel_format = mode->info->pixel_format;
    compute_display_scale();
    typedef efi_status (EFIAPI *alloc_pages_fn)(int, int, u64, u64 *);
    alloc_pages_fn alloc = BS_FN(g_st, 40, alloc_pages_fn);
    u64 bytes = (u64)g_fb_pitch * g_fb_h * 4;
    u64 addr = 0;
    if (alloc(0, 2, (bytes + 4095) / 4096, &addr) == 0 && addr)
        g_back = (u32 *)(u64)addr;
    addr = 0;
    if (alloc(0, 2, (bytes + 4095) / 4096, &addr) == 0 && addr)
        g_wallpaper = (u32 *)(u64)addr;
    if (g_wallpaper)
        g_wallpaper[0] = 0;
    g_dirty_x0 = g_dirty_y0 = g_dirty_x1 = g_dirty_y1 = 0;
    g_mouse_x = g_mouse_target_x = (int)g_fb_w / 2;
    g_mouse_y = g_mouse_target_y = (int)g_fb_h / 2;
    g_mouse_visible = 0;
    apply_cursor_pref();
    g_saved_res_w = (int)g_fb_w;
    g_saved_res_h = (int)g_fb_h;
    return 1;
}
static int setup_graphics(void)
{
    void *gop = NULL;
    efi_locate_protocol locate = BS_FN(g_st, 320, efi_locate_protocol);
    if (locate(&gop_guid, NULL, &gop) != 0 || !gop)
        return 0;
    g_gop = gop;
    g_gop_saved = gop;
    enumerate_res_modes(gop);

    gop_query_mode query = *(gop_query_mode *)((char *)gop + 0);
    gop_set_mode set_mode = *(gop_set_mode *)((char *)gop + 8);
    gop_mode *mode = *(gop_mode **)((char *)gop + 24);

    /* Prefer 1920x1080, then 1280x720, then the largest 16:9 mode. */
    static const u32 prefs[2][2] = {{1920, 1080}, {1280, 720}};
    int chosen = -1;
    for (int p = 0; p < 2 && chosen < 0; p++) {
        for (u32 i = 0; i <= mode->max_mode; i++) {
            u64 size = 0;
            gop_mode_info *info = NULL;
            if (query(gop, i, &size, &info) != 0 || !info)
                continue;
            int ok = info->horizontal_resolution == prefs[p][0] &&
                     info->vertical_resolution == prefs[p][1] &&
                     info->pixel_format <= 1;
            BS_FN(g_st, 72, efi_free_pool)(info);
            if (ok) { chosen = (int)i; break; }
        }
    }
    if (chosen < 0) {
        u64 best_area = 0;
        for (u32 i = 0; i <= mode->max_mode; i++) {
            u64 size = 0;
            gop_mode_info *info = NULL;
            if (query(gop, i, &size, &info) != 0 || !info)
                continue;
            u32 w = info->horizontal_resolution, h = info->vertical_resolution;
            int ok = info->pixel_format <= 1 && w * 9 == h * 16 && w >= 1024;
            u64 area = (u64)w * h;
            BS_FN(g_st, 72, efi_free_pool)(info);
            if (ok && area > best_area) { best_area = area; chosen = (int)i; }
        }
    }
    if (chosen >= 0 && (u32)chosen != mode->mode)
        set_mode(gop, (u32)chosen);

    mode = *(gop_mode **)((char *)gop + 24);
    if (!mode || !mode->info || mode->info->pixel_format > 1)
        return 0;
    g_fb = (volatile u32 *)(u64)mode->frame_buffer_base;
    g_fb_w = mode->info->horizontal_resolution;
    g_fb_h = mode->info->vertical_resolution;
    g_fb_pitch = mode->info->pixels_per_scan_line;
    g_pixel_format = mode->info->pixel_format;

    compute_display_scale();
    {
        typedef efi_status (EFIAPI *alloc_pages_fn)(int, int, u64, u64 *);
        alloc_pages_fn alloc = BS_FN(g_st, 40, alloc_pages_fn);
        u64 addr = 0;
        u64 bytes = (u64)g_fb_pitch * g_fb_h * 4;
        if (alloc(0, 2, (bytes + 4095) / 4096, &addr) == 0 && addr)
            g_back = (u32 *)(u64)addr;
        addr = 0;
        if (alloc(0, 2, (bytes + 4095) / 4096, &addr) == 0 && addr)
            g_wallpaper = (u32 *)(u64)addr;
        u64 t0 = read_tsc();
        BS_FN(g_st, 248, efi_stall)(20000);
        g_tsc_per_ms = (read_tsc() - t0) / 20;
    }
    return 1;
}

efi_status EFIAPI efi_main(efi_handle image_handle, efi_system_table *st)
{
    g_image_handle = image_handle;
    g_st = st;
    g_boot_tsc = read_tsc();

    /* Do not let the firmware watchdog reboot us after 5 minutes. */
    BS_FN(st, 256, efi_set_watchdog)(0, 0, 0, NULL);

    g_graphics = setup_graphics();
    if (!g_tsc_per_ms) {
        u64 t0 = read_tsc();
        BS_FN(st, 248, efi_stall)(20000);
        g_tsc_per_ms = (read_tsc() - t0) / 20;
    }
    if (g_graphics)
        draw_splash();
    boot_stage("loading filesystem...");
    fs_init();                  /* loads saved files + settings */
    if (g_graphics && g_saved_res_w &&
        ((u32)g_saved_res_w != g_fb_w || (u32)g_saved_res_h != g_fb_h))
        apply_resolution((u32)g_saved_res_w, (u32)g_saved_res_h);
    if (g_graphics)
        compute_display_scale();        /* saved UI scale */
    apply_cursor_pref();
    xhci_init();                /* probe only; takeover on hotplug */
    boot_stage("starting shell...");
    if (!g_graphics) {
        con_print("M A S S A N G O");
        con_print("Powered by MASSANGO");
        con_print("");
    }
    shell_loop();
    return 0;
}
