/* Host-side storage volume-selection test with a mock UEFI SFS.
 * Build: clang -O1 -fshort-wchar -o /tmp/storage_test tools/storage_test.c
 * Simulates the real-hardware failure: chainloaded image whose
 * LoadedImage DeviceHandle is NULL, firmware that denies WRITE on
 * an existing directory, and an unrelated internal ESP that also
 * has \EFI\BOOT\BOOTX64.EFI. FS.DAT must land on the MASSANGO USB. */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../uefi/main.c"

#define EFI_ERR(n) (0x8000000000000000ULL | (n))
typedef struct Node Node;
typedef struct Vol Vol;
struct Node {
    char name[32];
    int is_dir;
    Node *parent;
    unsigned char *data;
    int len, cap;
    int mt[6];                  /* y,mo,d,h,mi,s for GetInfo */
};
struct Vol {
    void *sfs_vt[2];
    char label[32];
    int deny_dir_create;        /* firmware refuses mkdir */
    int deny_root_fsdat;        /* firmware refuses \FS.DAT create */
    Node nodes[64];
    int node_count;
};
typedef struct {
    void *vt[16];
    Node *node;
    Vol *vol;
    int pos;
} MockFile;

static Vol g_vols[8];
static int g_vol_count;
static char g_loaded_image[64];
static char g_bs[512];
static efi_system_table g_mock_st;
static int fails;
static int g_sfs_hidden;        /* SFS invisible until ConnectController */
static int g_connected;
static int g_connect_noop;      /* connect does not reveal SFS */
static int g_connect_calls;
static int g_block_dummy[2];

static void check(const char *label, int ok)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", label);
    if (!ok) fails++;
}

static Node *node_find(Vol *v, Node *parent, const char *name)
{
    for (int i = 0; i < v->node_count; i++)
        if (v->nodes[i].parent == parent &&
            strcmp(v->nodes[i].name, name) == 0)
            return &v->nodes[i];
    return NULL;
}
static Node *node_add(Vol *v, Node *parent, const char *name, int is_dir)
{
    Node *n = &v->nodes[v->node_count++];
    memset(n, 0, sizeof(*n));
    strcpy(n->name, name);
    n->parent = parent;
    n->is_dir = is_dir;
    return n;
}
static void node_set(Node *n, const void *data, int len)
{
    free(n->data);
    n->data = malloc(len > 0 ? len : 1);
    memcpy(n->data, data, len);
    n->len = n->cap = len;
}

static MockFile *mock_file_new(Vol *v, Node *n);
static efi_status EFIAPI mock_open(void *file, void **out,
                                   const efi_char16 *name,
                                   u64 mode, u64 attr)
{
    MockFile *mf = file;
    char buf[32];
    int i = 0;
    while (name[i] && i < 31) { buf[i] = (char)name[i]; i++; }
    buf[i] = 0;
    Node *n = node_find(mf->vol, mf->node, buf);
    if (!n) {
        if (!(mode & EFI_FILE_MODE_CREATE))
            return EFI_ERR(14);         /* NOT_FOUND */
        if ((attr & EFI_FILE_DIRECTORY) && mf->vol->deny_dir_create)
            return EFI_ERR(15);         /* ACCESS_DENIED on mkdir */
        if (mf->node == &mf->vol->nodes[0] &&
            strcmp(buf, "FS.DAT") == 0 && mf->vol->deny_root_fsdat)
            return EFI_ERR(15);         /* ACCESS_DENIED on root file */
        n = node_add(mf->vol, mf->node, buf,
                     (attr & EFI_FILE_DIRECTORY) != 0);
    } else if (n->is_dir && (mode & EFI_FILE_MODE_WRITE)) {
        return EFI_ERR(15);             /* ACCESS_DENIED: strict fw */
    }
    *out = mock_file_new(mf->vol, n);
    return 0;
}
static efi_status EFIAPI mock_close(void *file) { free(file); return 0; }
static efi_status EFIAPI mock_delete(void *file)
{
    MockFile *mf = file;
    mf->node->name[0] = 0;
    free(file);
    return 0;
}
static efi_status EFIAPI mock_read(void *file, u64 *size, void *buf)
{
    MockFile *mf = file;
    int avail = mf->node->len - mf->pos;
    if (avail < 0) avail = 0;
    if (*size > (u64)avail) *size = (u64)avail;
    memcpy(buf, mf->node->data + mf->pos, *size);
    mf->pos += (int)*size;
    return 0;
}
static efi_status EFIAPI mock_write(void *file, u64 *size, void *buf)
{
    MockFile *mf = file;
    int end = mf->pos + (int)*size;
    if (end > mf->node->cap) {
        mf->node->data = realloc(mf->node->data, end);
        mf->node->cap = end;
    }
    memcpy(mf->node->data + mf->pos, buf, *size);
    if (end > mf->node->len) mf->node->len = end;
    mf->pos = end;
    return 0;
}
static efi_status EFIAPI mock_get_info(void *file, const efi_guid *type,
                                       u64 *size, void *buf)
{
    MockFile *mf = file;
    if (type->data1 == 0x09576e92) {    /* EFI_FILE_INFO */
        memset(buf, 0, *size);
        *(u64 *)buf = 80;
        *(u64 *)((char *)buf + 8) = (u64)mf->node->len;
        unsigned char *t = (unsigned char *)buf + 56;
        t[0] = (unsigned char)mf->node->mt[0];
        t[1] = (unsigned char)(mf->node->mt[0] >> 8);
        for (int i = 1; i < 6; i++) t[i + 1] = (unsigned char)mf->node->mt[i];
        *size = 96;
        return 0;
    }
    if (type->data1 != 0x09576e93)
        return EFI_ERR(3);
    memset(buf, 0, *size);
    *(u64 *)buf = 48 + 64;
    efi_char16 *label = (efi_char16 *)((char *)buf + 48);
    for (int i = 0; mf->vol->label[i]; i++)
        label[i] = (efi_char16)mf->vol->label[i];
    *size = 48 + 64;
    return 0;
}
static efi_status EFIAPI mock_set_info(void *file, const efi_guid *type,
                                       u64 size, void *buf)
{
    MockFile *mf = file;
    (void)type; (void)size;
    mf->node->len = (int)*(u64 *)((char *)buf + 8);   /* FileSize */
    return 0;
}
static efi_status EFIAPI mock_flush(void *file) { (void)file; return 0; }

static MockFile *mock_file_new(Vol *v, Node *n)
{
    MockFile *mf = calloc(1, sizeof(*mf));
    mf->vt[1] = (void *)mock_open;      /* +8   */
    mf->vt[2] = (void *)mock_close;     /* +16  */
    mf->vt[3] = (void *)mock_delete;    /* +24  */
    mf->vt[4] = (void *)mock_read;      /* +32  */
    mf->vt[5] = (void *)mock_write;     /* +40  */
    mf->vt[8] = (void *)mock_get_info;  /* +64  */
    mf->vt[9] = (void *)mock_set_info;  /* +72  */
    mf->vt[10] = (void *)mock_flush;    /* +80  */
    mf->node = n;
    mf->vol = v;
    return mf;
}
static efi_status EFIAPI mock_open_volume(void *sfs, void **root)
{
    Vol *v = (Vol *)sfs;                        /* sfs_vt is member 0 */
    *root = mock_file_new(v, &v->nodes[0]);
    return 0;
}
/* Full GUID match for the 964e5b2x-6459-11d2-8e39-00a0c969723b family
 * (BlockIO/SimpleFileSystem). Checking data1 alone let a 0x11d3 typo
 * through, which made every SFS volume invisible on real firmware. */
static int guid_is(const efi_guid *g, u32 data1)
{
    static const u8 tail[8] = {0x8e, 0x39, 0x00, 0xa0,
                               0xc9, 0x69, 0x72, 0x3b};
    return g && g->data1 == data1 && g->data2 == 0x6459 &&
           g->data3 == 0x11d2 && memcmp(g->data4, tail, 8) == 0;
}
static efi_status EFIAPI mock_handle_protocol(efi_handle handle,
                                              const efi_guid *guid,
                                              void **iface)
{
    if (guid->data1 == 0x5b1b31a1) {            /* LoadedImage */
        *iface = g_loaded_image;
        return 0;
    }
    if (guid_is(guid, 0x964e5b22)) {            /* SimpleFileSystem */
        *iface = ((Vol *)handle)->sfs_vt;
        return 0;
    }
    return EFI_ERR(14);
}
static efi_status EFIAPI mock_locate_handles(int type,
                                             const efi_guid *guid,
                                             void *key, u64 *count,
                                             efi_handle **buffer)
{
    (void)key;
    *count = 0;
    *buffer = NULL;
    if (type == 0) {                    /* AllHandles */
        *count = (u64)g_vol_count + 2;
        *buffer = malloc(sizeof(efi_handle) * *count);
        for (int i = 0; i < g_vol_count; i++)
            (*buffer)[i] = &g_vols[i];
        (*buffer)[g_vol_count] = &g_block_dummy[0];
        (*buffer)[g_vol_count + 1] = &g_block_dummy[1];
        return 0;
    }
    if (!guid)
        return EFI_ERR(14);
    if (guid_is(guid, 0x964e5b21)) {    /* BlockIO */
        *count = 2;
        *buffer = malloc(sizeof(efi_handle) * 2);
        (*buffer)[0] = &g_block_dummy[0];
        (*buffer)[1] = &g_block_dummy[1];
        return 0;
    }
    if (!guid_is(guid, 0x964e5b22))      /* not SimpleFileSystem */
        return EFI_ERR(14);
    if (g_sfs_hidden && !g_connected)
        return EFI_ERR(14);             /* NOT_FOUND: 0 SFS volumes */
    *count = (u64)g_vol_count;
    *buffer = malloc(sizeof(efi_handle) * (g_vol_count ? g_vol_count : 1));
    for (int i = 0; i < g_vol_count; i++)
        (*buffer)[i] = &g_vols[i];
    return 0;
}
static efi_status EFIAPI mock_locate_handle(int type,
                                            const efi_guid *guid,
                                            void *key, u64 *size,
                                            efi_handle *buffer)
{
    (void)type; (void)key;
    if (!guid || !guid_is(guid, 0x964e5b22) ||
        (g_sfs_hidden && !g_connected))
        return EFI_ERR(14);
    u64 need = sizeof(efi_handle) * (u64)g_vol_count;
    if (*size < need) { *size = need; return EFI_ERR(5); }
    for (int i = 0; i < g_vol_count; i++)
        buffer[i] = &g_vols[i];
    *size = need;
    return 0;
}
static efi_status EFIAPI mock_connect(efi_handle h, efi_handle *drv,
                                      void *path, u8 recursive)
{
    (void)h; (void)drv; (void)path; (void)recursive;
    g_connect_calls++;
    if (!g_connect_noop)
        g_connected = 1;                /* FAT driver binds -> SFS */
    return 0;
}
static efi_status EFIAPI mock_open_protocol(efi_handle handle,
                                            const efi_guid *guid,
                                            void **iface,
                                            efi_handle agent,
                                            efi_handle controller,
                                            u32 attrs)
{
    (void)agent; (void)controller; (void)attrs;
    if (guid_is(guid, 0x964e5b22)) {
        for (int i = 0; i < g_vol_count; i++)
            if (handle == (efi_handle)&g_vols[i]) {
                *iface = g_vols[i].sfs_vt;
                return 0;
            }
    }
    return EFI_ERR(14);
}
static efi_status EFIAPI mock_close_protocol(efi_handle h,
                                             const efi_guid *guid,
                                             efi_handle agent,
                                             efi_handle controller)
{
    (void)h; (void)guid; (void)agent; (void)controller;
    return 0;
}
static efi_status EFIAPI mock_free_pool(void *p) { free(p); return 0; }

static Vol *make_vol(const char *label, int with_bootx)
{
    Vol *v = &g_vols[g_vol_count++];
    memset(v, 0, sizeof(*v));
    strcpy(v->label, label);
    v->sfs_vt[1] = (void *)mock_open_volume;
    node_add(v, NULL, "", 1);                   /* root = nodes[0] */
    if (with_bootx) {
        Node *efi = node_add(v, &v->nodes[0], "EFI", 1);
        Node *boot = node_add(v, efi, "BOOT", 1);
        Node *f = node_add(v, boot, "BOOTX64.EFI", 0);
        char big[4096];
        memset(big, 'X', sizeof(big));
        node_set(f, big, sizeof(big));
    }
    return v;
}
static void reset_state(void)
{
    g_fs_ready = 0;
    g_node_count = 0;
    g_stor_scanned = 0;
    g_stor_chosen = -1;
    g_stor_path = -1;
    for (int i = 0; i < STOR_PATHS; i++) g_stor_path_vol[i] = -1;
    g_stor_bad_mask = 0;
    g_storage_persistent = 0;
    g_storage_loaded = 0;
    g_saved_hash = 0;
    g_theme = 0;
}
static Node *find_path(Vol *v, const char *a, const char *b)
{
    Node *d = node_find(v, &v->nodes[0], a);
    return d && b ? node_find(v, d, b) : d;
}

int main(void)
{
    Vol *internal = make_vol("ESP", 1);         /* unrelated ESP first */
    Vol *usb = make_vol("MASSANGO", 1);
    /* Chainload: LoadedImage DeviceHandle is NULL. */
    memset(g_loaded_image, 0, sizeof(g_loaded_image));
    memset(g_bs, 0, sizeof(g_bs));
    *(void **)(g_bs + 72) = (void *)mock_free_pool;
    *(void **)(g_bs + 152) = (void *)mock_handle_protocol;
    *(void **)(g_bs + 312) = (void *)mock_locate_handles;
    *(void **)(g_bs + 176) = (void *)mock_locate_handle;
    *(void **)(g_bs + 264) = (void *)mock_connect;
    *(void **)(g_bs + 280) = (void *)mock_open_protocol;
    *(void **)(g_bs + 288) = (void *)mock_close_protocol;
    memset(&g_mock_st, 0, sizeof(g_mock_st));
    g_mock_st.boot_services = g_bs;
    g_st = &g_mock_st;
    g_image_handle = (efi_handle)0x1234;

    fs_init();                                  /* load or create FS.DAT */
    check("persistent after chainload (DeviceHandle NULL)",
          g_storage_persistent == 1);
    check("FS.DAT created on MASSANGO USB",
          find_path(usb, "MASSANGO", "FS.DAT") != NULL);
    check("nothing written to internal ESP",
          find_path(internal, "MASSANGO", NULL) == NULL);

    g_theme = 2;
    strcpy(g_update_url, "https://update.massango.jp");
    check("save with existing dir (WRITE-on-dir denied by fw)",
          fs_save_if_changed() == 1);

    /* Simulate reboot / next chainload. */
    g_fs_ready = 0;
    g_node_count = 0;
    g_stor_scanned = 0;
    g_stor_chosen = -1;
    g_storage_persistent = 0;
    g_storage_loaded = 0;
    g_theme = 0;
    strcpy(g_update_url, "https://example.invalid/manifest.txt");
    fs_init();
    check("settings survive reboot", g_storage_loaded == 1 && g_theme == 2);
    check("update URL survives reboot",
          strcmp(g_update_url, "https://update.massango.jp") == 0);

    char url[256] = "https://update.massango.jp";
    update_url_normalize(url, sizeof(url));
    check("bare update host gains /manifest.txt",
          strcmp(url, "https://update.massango.jp/manifest.txt") == 0);
    strcpy(url, "https://update.massango.jp/");
    update_url_normalize(url, sizeof(url));
    check("trailing slash gains manifest.txt",
          strcmp(url, "https://update.massango.jp/manifest.txt") == 0);

    /* ESP write must truncate (SetInfo is at +72, not +64). */
    check("esp write ok",
          esp_write_boot_file((const efi_char16 *)L"BOOTX64.EFI",
                              (const u8 *)"NEW", 3) == 1);
    Node *bootx = NULL;
    Node *efi = node_find(usb, &usb->nodes[0], "EFI");
    Node *boot = efi ? node_find(usb, efi, "BOOT") : NULL;
    if (boot) bootx = node_find(usb, boot, "BOOTX64.EFI");
    check("BOOTX64.EFI truncated to new size on USB",
          bootx && bootx->len == 3 && memcmp(bootx->data, "NEW", 3) == 0);

    /* Fallback 1: directory creation denied -> \FS.DAT at root. */
    g_vol_count = 0;
    Vol *usb2 = make_vol("MASSANGO", 1);
    usb2->deny_dir_create = 1;
    reset_state();
    fs_init();
    check("mkdir denied: persistent via root FS.DAT",
          g_storage_persistent == 1 && g_stor_path == 1 &&
          find_path(usb2, "FS.DAT", NULL) != NULL);
    g_theme = 1;
    check("mkdir denied: save ok", fs_save_if_changed() == 1);
    reset_state();
    fs_init();
    check("mkdir denied: settings survive reboot",
          g_storage_loaded == 1 && g_theme == 1 && g_stor_path == 1);

    /* Fallback 2: root file also denied -> \EFI\BOOT\FS.DAT. */
    g_vol_count = 0;
    Vol *usb3 = make_vol("MASSANGO", 1);
    usb3->deny_dir_create = 1;
    usb3->deny_root_fsdat = 1;
    reset_state();
    fs_init();
    Node *efi3 = node_find(usb3, &usb3->nodes[0], "EFI");
    Node *boot3 = efi3 ? node_find(usb3, efi3, "BOOT") : NULL;
    check("root denied: persistent via EFI\\BOOT\\FS.DAT",
          g_storage_persistent == 1 && g_stor_path == 2 && boot3 &&
          node_find(usb3, boot3, "FS.DAT") != NULL);
    g_theme = 2;
    fs_save_if_changed();
    reset_state();
    fs_init();
    check("root denied: settings survive reboot",
          g_storage_loaded == 1 && g_theme == 2 && g_stor_path == 2);

    /* Empty placeholder (fresh image) is overwritten, not loaded. */
    g_vol_count = 0;
    Vol *usb4 = make_vol("MASSANGO", 1);
    Node *mdir = node_add(usb4, &usb4->nodes[0], "MASSANGO", 1);
    Node *place = node_add(usb4, mdir, "FS.DAT", 0);
    reset_state();
    fs_init();
    check("empty placeholder overwritten with valid image",
          g_storage_persistent == 1 && place->len > 0);

    /* Newest valid copy wins across fallback locations. */
    g_theme = 1;
    int slen1 = fs_serialize();
    Node *rootcopy = node_add(usb4, &usb4->nodes[0], "FS.DAT", 0);
    node_set(rootcopy, g_fs_serial, slen1);     /* theme=1 at root */
    g_theme = 2;
    check("save for newest-wins setup", fs_save_if_changed() == 1);
    int mt_new[6] = {2026, 12, 17, 21, 30, 0};
    int mt_old[6] = {2026, 12, 17, 20, 0, 0};
    memcpy(place->mt, mt_new, sizeof(mt_new));
    memcpy(rootcopy->mt, mt_old, sizeof(mt_old));
    reset_state();
    fs_init();
    check("newest copy wins (MASSANGO theme=2)",
          g_storage_loaded == 1 && g_theme == 2 && g_stor_path == 0);
    memcpy(place->mt, mt_old, sizeof(mt_old));
    memcpy(rootcopy->mt, mt_new, sizeof(mt_new));
    reset_state();
    fs_init();
    check("newest copy wins (root theme=1)",
          g_storage_loaded == 1 && g_theme == 1 && g_stor_path == 1);

    /* 0 SFS volumes until ConnectController binds the FAT driver
     * (mass's machine): scan must connect BlockIO and rescan. */
    g_vol_count = 0;
    Vol *usb5 = make_vol("MASSANGO", 1);
    g_sfs_hidden = 1;
    g_connected = 0;
    g_connect_noop = 0;
    g_connect_calls = 0;
    *(void **)(g_loaded_image + 24) = &g_block_dummy[0];
    reset_state();
    fs_init();
    check("0 SFS: ConnectController rescan recovers volume",
          g_storage_persistent == 1 &&
          find_path(usb5, "MASSANGO", "FS.DAT") != NULL);
    check("0 SFS: diag records first=0 and connect attempts",
          g_stor_diag_sfs_first == 0 && g_connect_calls > 0 &&
          g_stor_diag_block == 2 && g_stor_diag_boot == 1);

    /* Enumeration stays empty even after connect, but the boot
     * device answers SFS directly: use it alone. */
    g_vol_count = 0;
    Vol *usb6 = make_vol("MASSANGO", 1);
    g_connected = 0;
    g_connect_noop = 1;
    *(void **)(g_loaded_image + 24) = usb6;
    reset_state();
    fs_init();
    check("0 SFS: boot-device direct SFS fallback persists",
          g_storage_persistent == 1 &&
          find_path(usb6, "MASSANGO", "FS.DAT") != NULL &&
          g_stor_diag_boot_sfs_err == 0);
    g_sfs_hidden = 0;
    g_connect_noop = 0;
    *(void **)(g_loaded_image + 24) = NULL;

    /* mv must not cycle the parent chain: moving a directory into
     * itself or a descendant used to hang find/tree and persist
     * the cycle in FS.DAT. */
    g_graphics = 1;             /* print_line buffers, no con_out */
    int home = fs_resolve("/home");
    int mass = fs_resolve("/home/mass");
    execute("mv /home /home/mass");
    check("mv dir into descendant rejected",
          g_nodes[home].parent == 0 && g_nodes[mass].parent == home);
    execute("mv /home/mass /home/mass");
    check("mv dir into itself rejected", g_nodes[mass].parent == home);
    execute("mv /home/mass/notes.txt /home");
    check("mv file to parent dir still works",
          fs_resolve("/home/notes.txt") >= 0);
    execute("mv /home/notes.txt /home/mass");
    check("mv file back still works",
          fs_resolve("/home/mass/notes.txt") >= 0);

    /* A cyclic image (saved before the mv fix) must not load. */
    static u8 img[FS_SERIAL_CAP];
    g_nodes[home].parent = mass;
    int img_len = fs_serialize();
    memcpy(img, g_fs_serial, img_len);
    g_nodes[home].parent = 0;
    check("cyclic FS.DAT image rejected",
          fs_deserialize(img, img_len) == 0 &&
          g_nodes[home].parent == 0);

    /* Node data must lie inside the checksummed payload: shrinking
     * payload_len (with a matching checksum) must not validate. */
    img_len = fs_serialize();
    memcpy(img, g_fs_serial, img_len);
    /* v5 header: 8 magic + 16 counts + 3 + 9 settings + 12 res/accent
     * + 1 scale + 17 IPv4 + 1 url_len + url, then len/checksum. */
    int slots = 8 + 16 + 3 + 9 + 12 + 1 + 17 + 1 + img[66];
    int payload = slots + 8;
    img[slots] = 10; img[slots + 1] = 0;
    img[slots + 2] = 0; img[slots + 3] = 0;
    u32 ck = fs_checksum(img + payload, 10);
    img[slots + 4] = (u8)ck; img[slots + 5] = (u8)(ck >> 8);
    img[slots + 6] = (u8)(ck >> 16); img[slots + 7] = (u8)(ck >> 24);
    check("payload_len not covering nodes rejected",
          fs_deserialize(img, img_len) == 0);

    /* Header truncated right before the len/checksum slots must be
     * rejected without reading past the buffer (ASan). */
    u8 *exact = malloc(slots);
    memcpy(exact, img, slots);
    check("truncated header rejected",
          fs_deserialize(exact, slots) == 0);
    free(exact);

    /* And a clean image still round-trips. */
    img_len = fs_serialize();
    memcpy(img, g_fs_serial, img_len);
    check("clean image still loads", fs_deserialize(img, img_len) == 1);

    printf(fails ? "%d FAILURES\n" : "all storage checks pass\n", fails);
    return fails != 0;
}
