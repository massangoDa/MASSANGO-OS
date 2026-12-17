# MASSANGO OS

[日本語](README.ja.md)

A from-scratch graphical OS for one PC — mine. Not a Linux distro, not a
customized Arch: a single UEFI application written in C with no libc,
built up piece by piece.

```text
M A S S A N G O

Powered by MASSANGO
```

## What it is

- **Stylish, keyboard-first desktop** — Hyprland-style top bar and
  workspaces, Windows 11-like taskbar/dock, launcher on a Super-key tap,
  mouse as an auxiliary. 16:9 design space, display scaling, flat UI.
- **Arch-like terminal** — mutable filesystem (`ls/cd/mkdir/touch/cat/rm/
  mv/cp`, `echo > file`), `nano`/`notepad`, tab completion, history,
  `grep/head/tail/find/tree`, `df/free/ps`, `neofetch`, `pacman -Syu`
  (sort of), plus `mpacman` and an embedded Python subset.
- **Persistent** — filesystem and settings are serialized to
  `\MASSANGO\FS.DAT` on the boot USB and survive reboots.
- **Networking from scratch** — IPv4 stack (Ethernet/ARP/DHCP/ICMP/UDP/
  DNS/TCP) over a native Intel I219-V driver, static IP or DHCP.
- **A real document browser** — HTTP/HTTPS with a from-scratch TLS 1.3,
  HTML/CSS subset (colors, custom properties, margins, alignment),
  a JavaScript subset (functions, arrays, objects, JSON, arrow
  functions), PNG/JPEG/GIF decoding, cookies, and forms including POST.
  Japanese text throughout (UTF-8, Shift_JIS/EUC/ISO-2022 conversion).
- **Hardware bits** — ACPI AML interpreter for battery percentage and
  brightness, generic HDA audio, USB HID mouse (including wireless
  receivers via xHCI takeover), GOP resolution switching.
- **Self-updating** — `update` downloads a new `BOOTX64.EFI` from
  [update.massango.jp](https://update.massango.jp), verifies SHA-256,
  installs it to the ESP, and chainloads it without rebooting the PC.

It still runs on UEFI boot services; `ExitBootServices` and its own
interrupt drivers are future work.

## Build

Requirements: `clang`, `lld`, `make`, `python3`.

```sh
make uefi        # build/BOOTX64.EFI + build/massango-uefi.img
```

Host-side tests live in `tools/` (`js_test.c`, `css_test.c`,
`form_test.c`, `cookie_test.c`, `ip_test.c`, `storage_test.c`, …) and
compile the relevant parts of `uefi/main.c` natively.

## Run it

Write `build/massango-uefi.img` to a USB stick in DD/raw mode
(e.g. Rufus "DD Image" mode on Windows — this erases the stick),
disable Secure Boot (the image is unsigned), and boot from USB.
See `USB-UEFI-WINDOWS.txt` for details.

Or grab a release from
[GitHub Releases](https://github.com/massangoDa/MASSANGO-OS/releases),
or update in place from the OS itself:

```text
update
```

## Layout

| Path | What |
| --- | --- |
| `uefi/main.c` | The OS: shell, GUI, drivers, network, browser |
| `uefi/aml.h` | ACPI AML interpreter (battery, brightness) |
| `uefi/font*.h`, `uefi/sjis.h` | Fonts and encoding tables |
| `tools/` | Image builder, font generator, host tests |
| `update-server/` | Update server (`server.py`, `publish.py`) |
| `boot/`, `kernel/` | The original BIOS boot sector + stage 2 |
