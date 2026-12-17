#!/usr/bin/env python3
"""Build a GPT disk image with a FAT16 EFI System Partition.

Usage: make_uefi_image.py BOOTX64.EFI OUTPUT.img [README.txt]

The image can be written to a USB stick in DD/raw mode (e.g. Rufus) and
boots on UEFI firmware via the removable-media path \\EFI\\BOOT\\BOOTX64.EFI.
No external tools (mtools/mkfs) required.
"""
import binascii
import struct
import sys
import uuid

SECTOR = 512
DISK_SECTORS = 131072            # 64 MiB
ESP_START = 2048                 # 1 MiB offset
ESP_SECTORS = DISK_SECTORS - ESP_START - 34
ESP_TYPE = uuid.UUID("C12A7328-F81F-11D2-BA4B-00A0C93EC93B")


def fat16_partition(files):
    """files: list of (path tuple of 8.3 names, bytes). Returns bytes."""
    sec_per_cluster = 4
    reserved = 1
    nfats = 2
    root_entries = 512
    root_sectors = root_entries * 32 // SECTOR
    total = ESP_SECTORS

    # Iterate FAT size until stable.
    fat_sectors = 1
    while True:
        data_sectors = total - reserved - nfats * fat_sectors - root_sectors
        clusters = data_sectors // sec_per_cluster
        need = ((clusters + 2) * 2 + SECTOR - 1) // SECTOR
        if need <= fat_sectors:
            break
        fat_sectors = need
    assert 4085 <= clusters < 65525, f"not FAT16-sized: {clusters} clusters"

    img = bytearray(total * SECTOR)
    # Boot sector / BPB
    img[0:3] = b"\xeb\x3c\x90"
    img[3:11] = b"MASSANGO"
    struct.pack_into("<H", img, 11, SECTOR)          # bytes/sector
    img[13] = sec_per_cluster
    struct.pack_into("<H", img, 14, reserved)
    img[16] = nfats
    struct.pack_into("<H", img, 17, root_entries)
    struct.pack_into("<H", img, 19, 0)               # total16 (use total32)
    img[21] = 0xF8                                   # media
    struct.pack_into("<H", img, 22, fat_sectors)
    struct.pack_into("<H", img, 24, 63)              # sectors/track
    struct.pack_into("<H", img, 26, 255)             # heads
    struct.pack_into("<I", img, 28, ESP_START)       # hidden sectors
    struct.pack_into("<I", img, 32, total)           # total32
    img[36] = 0x80                                   # drive number
    img[38] = 0x29                                   # extended boot sig
    struct.pack_into("<I", img, 39, 0x4D415353)      # volume id "MASS"
    img[43:54] = b"MASSANGO   "
    img[54:62] = b"FAT16   "
    img[510:512] = b"\x55\xaa"

    fat_off = reserved * SECTOR
    root_off = (reserved + nfats * fat_sectors) * SECTOR
    data_off = root_off + root_sectors * SECTOR
    cluster_bytes = sec_per_cluster * SECTOR

    fat = [0] * (fat_sectors * SECTOR // 2)
    fat[0] = 0xFFF8
    fat[1] = 0xFFFF
    next_cluster = [2]

    def alloc(data):
        """Store data in a fresh cluster chain; return first cluster."""
        n = max(1, (len(data) + cluster_bytes - 1) // cluster_bytes)
        first = next_cluster[0]
        for i in range(n):
            c = first + i
            fat[c] = 0xFFFF if i == n - 1 else c + 1
            off = data_off + (c - 2) * cluster_bytes
            chunk = data[i * cluster_bytes:(i + 1) * cluster_bytes]
            img[off:off + len(chunk)] = chunk
        next_cluster[0] += n
        return first

    def dir_entry(name83, attr, cluster, size):
        e = bytearray(32)
        e[0:11] = name83
        e[11] = attr
        struct.pack_into("<H", e, 26, cluster)
        struct.pack_into("<I", e, 28, size)
        return bytes(e)

    def name83(name):
        if "." in name:
            base, ext = name.rsplit(".", 1)
        else:
            base, ext = name, ""
        return base.upper().ljust(8).encode() + ext.upper().ljust(3).encode()

    # Build directory tree: {dir_path: [(name, attr, data_or_subdir)]}
    dirs = {(): []}
    for path, data in files:
        for i in range(1, len(path)):
            parent, d = path[:i - 1], path[i - 1]
            if path[:i] not in dirs:
                dirs[path[:i]] = []
                dirs[parent].append((d, 0x10, path[:i]))
        dirs[path[:-1]].append((path[-1], 0x20, data))

    dir_clusters = {}

    def build_dir(path, parent_cluster):
        entries = []
        if path:
            entries.append(dir_entry(b".          ", 0x10, 0, 0))  # patched below
            entries.append(dir_entry(b"..         ", 0x10, parent_cluster, 0))
        subdirs = []
        for name, attr, payload in dirs[path]:
            if attr == 0x10:
                subdirs.append((name, payload))
                entries.append([name, attr, payload])  # placeholder
            else:
                cluster = alloc(payload)
                entries.append(dir_entry(name83(name), attr, cluster, len(payload)))
        # Reserve this directory's cluster first so children can point back.
        my_cluster = next_cluster[0]
        dir_clusters[path] = my_cluster
        placeholder = alloc(b"\x00" * cluster_bytes)
        assert placeholder == my_cluster
        for name, sub in subdirs:
            child = build_dir(sub, my_cluster if path else 0)
            for i, e in enumerate(entries):
                if isinstance(e, list) and e[2] == sub:
                    entries[i] = dir_entry(name83(name), 0x10, child, 0)
        if path:
            entries[0] = dir_entry(b".          ", 0x10, my_cluster, 0)
        blob = b"".join(entries)
        off = data_off + (my_cluster - 2) * cluster_bytes
        img[off:off + len(blob)] = blob
        return my_cluster

    # Root directory is a fixed area, not a cluster.
    root_entries_blob = []
    for name, attr, payload in dirs[()]:
        if attr == 0x10:
            child = build_dir(payload, 0)
            root_entries_blob.append(dir_entry(name83(name), 0x10, child, 0))
        else:
            cluster = alloc(payload)
            root_entries_blob.append(dir_entry(name83(name), attr, cluster, len(payload)))
    blob = b"".join(root_entries_blob)
    img[root_off:root_off + len(blob)] = blob

    fat_bytes = struct.pack(f"<{len(fat)}H", *fat)
    for i in range(nfats):
        off = fat_off + i * fat_sectors * SECTOR
        img[off:off + len(fat_bytes)] = fat_bytes
    return bytes(img)


def gpt_disk(esp_bytes):
    img = bytearray(DISK_SECTORS * SECTOR)
    # Protective MBR
    img[446 + 4] = 0xEE
    struct.pack_into("<I", img, 446 + 8, 1)
    struct.pack_into("<I", img, 446 + 12, min(DISK_SECTORS - 1, 0xFFFFFFFF))
    img[510:512] = b"\x55\xaa"

    entries = bytearray(128 * 128)
    part = bytearray(128)
    part[0:16] = ESP_TYPE.bytes_le
    part[16:32] = uuid.uuid5(uuid.NAMESPACE_URL, "massango-esp").bytes_le
    struct.pack_into("<Q", part, 32, ESP_START)
    struct.pack_into("<Q", part, 40, ESP_START + ESP_SECTORS - 1)
    name = "MASSANGO ESP".encode("utf-16-le")
    part[56:56 + len(name)] = name
    entries[0:128] = part
    entries_crc = binascii.crc32(bytes(entries)) & 0xFFFFFFFF

    def header(current_lba, backup_lba, entries_lba):
        h = bytearray(SECTOR)
        h[0:8] = b"EFI PART"
        struct.pack_into("<I", h, 8, 0x00010000)     # revision 1.0
        struct.pack_into("<I", h, 12, 92)            # header size
        struct.pack_into("<Q", h, 24, current_lba)
        struct.pack_into("<Q", h, 32, backup_lba)
        struct.pack_into("<Q", h, 40, 34)            # first usable
        struct.pack_into("<Q", h, 48, DISK_SECTORS - 34)  # last usable
        h[56:72] = uuid.uuid5(uuid.NAMESPACE_URL, "massango-disk").bytes_le
        struct.pack_into("<Q", h, 72, entries_lba)
        struct.pack_into("<I", h, 80, 128)           # entry count
        struct.pack_into("<I", h, 84, 128)           # entry size
        struct.pack_into("<I", h, 88, entries_crc)
        crc = binascii.crc32(bytes(h[:92])) & 0xFFFFFFFF
        struct.pack_into("<I", h, 16, crc)
        return h

    img[SECTOR:2 * SECTOR] = header(1, DISK_SECTORS - 1, 2)
    img[2 * SECTOR:34 * SECTOR] = entries
    img[(DISK_SECTORS - 33) * SECTOR:(DISK_SECTORS - 1) * SECTOR] = entries
    img[(DISK_SECTORS - 1) * SECTOR:] = header(DISK_SECTORS - 1, 1, DISK_SECTORS - 33)
    img[ESP_START * SECTOR:(ESP_START + ESP_SECTORS) * SECTOR] = esp_bytes
    return bytes(img)


def main():
    efi_path, out_path = sys.argv[1], sys.argv[2]
    with open(efi_path, "rb") as f:
        efi = f.read()
    # Pre-create an empty \MASSANGO\FS.DAT placeholder: on firmware
    # where directory/file creation fails, the OS only has to
    # overwrite it (it also falls back to \FS.DAT / \EFI\BOOT\FS.DAT).
    files = [(("EFI", "BOOT", "BOOTX64.EFI"), efi),
             (("MASSANGO", "FS.DAT"), b"")]
    if len(sys.argv) > 3:
        with open(sys.argv[3], "rb") as f:
            files.append((("README.TXT",), f.read()))
    esp = fat16_partition(files)
    disk = gpt_disk(esp)
    with open(out_path, "wb") as f:
        f.write(disk)
    print(f"{out_path}: {len(disk)} bytes, ESP at LBA {ESP_START}, "
          f"BOOTX64.EFI {len(efi)} bytes")


if __name__ == "__main__":
    main()
