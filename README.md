# MASSANGO OS

A from-scratch, keyboard-first personal OS for one PC.

Boot splash:

```text
M A S S A N G O

Powered by MASSANGO
```

## v0.1 milestone

This first version is intentionally tiny:

- BIOS boot sector written in assembly
- Stage-2 kernel loaded from the boot disk
- VGA text-mode boot splash with `Powered by MASSANGO`
- Loading bar
- Keyboard shell with `help`, `about`, `clear`, and `reboot`

It is not Arch customization and it does not use a Linux kernel. The long-term
direction is a stylish, Hyprland-like, keyboard-first environment with a
Linux-like filesystem and terminal, built up piece by piece.

## Build

Requirements: `clang`, GNU `ld`, `make`, and QEMU for running it.

On Arch Linux, the relevant packages are typically:

```sh
sudo pacman -S clang make qemu-full
```

Build the floppy image:

```sh
make
make check
```

Run it in QEMU:

```sh
make run
```

Equivalent QEMU command:

```sh
qemu-system-x86_64 -fda build/massango.img -boot a
```

## Write to USB from Windows

Use `build/massango-usb.img`, not the floppy image. Writing it will erase the
USB stick, so back up anything important first and double-check the target
device before starting.

Recommended tool: Rufus.

1. Insert a spare USB stick.
2. Open Rufus and select the USB stick under **Device**.
3. Click **SELECT** and choose `massango-usb.img`.
4. If Rufus asks for the write mode, choose **DD Image mode**.
5. Click **START** and confirm that the USB stick may be erased.
6. Reboot and open the firmware boot menu, then choose the USB stick.

Important: v0.1 is a legacy BIOS/MBR bootloader. It needs CSM/Legacy Boot
enabled in firmware. A UEFI-only machine with CSM disabled will not boot it
yet; UEFI support is on the roadmap. If the USB stick does not appear as a
boot option, check for settings named **CSM**, **Legacy Boot**, or
**UEFI/Legacy Boot**, and try a USB 2.0 port if available.

balenaEtcher can also write the raw `.img` file, but Rufus DD mode is the
clearest option for this image.

## UEFI graphical edition (current: v1.8.0)

`uefi/main.c` is a from-scratch UEFI application (`BOOTX64.EFI`, no libc,
only UEFI Boot/Runtime Services): a 16:9 GOP framebuffer boot splash with
the Hyprland-style top bar / tiling preview / dock, then a keyboard-first
shell with a Linux-like feel on a mutable in-memory filesystem:
`ls`/`cd`/`pwd`/`mkdir`/`touch`/`cat`/`rm`/`rmdir`/`mv`/`cp`,
`echo text > file`, a `notepad` editor (Ctrl+S save, Esc close),
Tab completion for commands and file names, and Up/Down history. Typing redraws only the input line, not
the whole screen. Mouse support uses UEFI Simple/Absolute Pointer when the
firmware exposes it, with a small built-in PS/2 mouse driver as fallback;
clicking the dock or workspace buttons runs shell actions and the wheel
scrolls. It still runs on firmware services; `ExitBootServices` plus own
drivers are the next step.

Build the GPT + FAT16 ESP USB image (no mtools needed):

```sh
make uefi        # build/massango-uefi.img, needs clang + ld.lld + python3
```

Write it to USB in DD/raw mode (Rufus on Windows, see
`USB-UEFI-WINDOWS.txt`). No CSM needed, but Secure Boot must be off
because the binary is unsigned. Verified booting in QEMU + OVMF at
1920x1080 (`screenshots/uefi-splash.png`, `screenshots/uefi-shell.png`).

## Shell commands

```text
help about uname ls pwd cd echo clear reboot
```

## Roadmap

1. Protected mode / long mode transition
2. Interrupt handling and a real keyboard driver
3. Timer, memory map, and a simple allocator
4. Framebuffer graphics for a stylish boot screen and tiling UI
5. Linux-like filesystem and terminal
6. Window manager with Hyprland-style keyboard operation
7. ~~UEFI boot for modern hardware~~ (v0.2; ExitBootServices next)

## v1.2.0 additions

- Persistent storage: filesystem + settings (mouse sensitivity, wallpaper
  theme, workspace) auto-save to `\MASSANGO\FS.DAT` on the boot volume
  via UEFI Simple File System, with magic/version/checksum validation on
  load and a RAM-only fallback. `sync` forces a save; `df`/`version`
  show the storage state. Reflashing the USB erases the saved image.
- Settings app (`settings`, Super+I, taskbar gear, launcher): mouse
  sensitivity, wallpaper theme (bloom/sunset/graphite, also `theme`),
  workspace, storage status, sync.
- Explorer: `n` creates a new file, `d` deletes the selected file or
  empty folder.
- `calc` integer expression evaluator, `uptime`, `version`, `curl` alias.
- Live taskbar clock (updates every minute) and blinking prompt cursor.

## v1.3.0 additions

- Cursor is composited into the backbuffer and presented in the same
  transfer as the frame, fixing the launcher cursor hole/flicker class
  of bugs. Tooltips got their own save buffer.
- Desktop icons and the taskbar Terminal icon actually launch now
  (the terminal icon previously ran `clear` into a closed shell).
  Taskbar clicks also work from inside Explorer/Settings/Launcher.
- Terminal wraps and clips to the current window size; prompt keeps
  its tail visible. Tiling remembers the free-window geometry,
  Win+right-drag resize is relative, and drag redraws are coalesced
  to frame rate.
- Explorer is a Windows 11-style window: command bar, back/forward/up,
  address bar, search filter (`/`), sidebar, grid/list views, status
  bar, rename (`r`), new file/folder, right-click context menu,
  double-click to open, minimize/maximize/close caption buttons.
- Settings is a Windows 11-style window with sidebar categories
  (System / Personalization / Mouse & input / Network / About),
  clickable workspace, theme swatches, sensitivity, DHCP and power.
- Calm black boot screen. Desktop right-click context menu, tray
  quick-settings panel, taskbar clock calendar, Win+L lock screen,
  and a Start-menu power menu (lock/restart/shut down).

## v1.3.1 additions (input audit)

- Spurious clicks fixed at the root: PS/2 packets are validated before
  their button bits are trusted, button changes must persist ~18ms,
  clicks fire on release with a minimum press duration and movement
  limit (like Windows), the click edge is consumed before dispatch so
  a nested app loop cannot re-fire it ~0.5s later, and present() no
  longer spin-waits (that starved PS/2 polling and desynced packets).
  Simple/Absolute Pointer right buttons and held-button state are
  handled too.
- Desktop icons stay visible and clickable beside the terminal and
  app windows; the default terminal geometry leaves the icon column
  clear.
- Battery presence is detected via ACPI (PNP0C0A) and SMBIOS Type 22
  instead of assuming a desktop on AC power. The taskbar icon is
  hollow with "?" until ACPI AML `_BST` evaluation provides a real
  percentage; `battery` prints the detection result. Network tray
  icon only lights up when an IP is actually configured.
- Alt+F4 closes apps/shell/editor; popup pixels no longer survive
  Win shortcuts; tooltips cannot restore stale pixels over fresh
  terminal content; Explorer no longer truncates folders at 64 items.

## v1.3.2 additions (LAN/DNS)

- Real hardware confirmed: I219-V native driver + DHCP lease works.
- DHCP now parses options from both OFFER and ACK (some servers only
  put DNS in one), validates xid/chaddr/message type, handles NAK,
  accepts long option lists, and stores a secondary DNS server.
  `ip` shows mask/gateway/DNS; Settings Network shows DNS too.
- DNS resolution tries DHCP DNS (twice), secondary DNS, the gateway,
  then 1.1.1.1, with response validation. `dns` prints which server
  it queries. `ping` accepts hostnames. Missing netmask no longer
  makes the whole Internet look on-link.
- Auto-DHCP at boot when the LAN link is already up.

## v1.3.3 additions (wallpaper)

- New flowing-fabric wallpaper: Windows-like in spirit (soft abstract
  folds, calm blue) but an original MASSANGO composition - teal/violet
  silk ribbons sweeping up to the right, lit fold edge, upper-right
  glow, vignette and dither grain. No logo, no window pane. All three
  themes (bloom/sunset/graphite) share the geometry with their own
  palettes; Settings shows mini ribbon previews. Procedural, cached
  after first render.

## v1.4.0 additions (modern rounded GUI)

- New shape primitives: antialiased rounded rectangles/frames,
  vertical-gradient panels, one-pass soft drop shadows.
- Floating rounded top bar and taskbar (acrylic-style translucent
  pills), rounded windows with gradient + pill caption buttons
  (red close), rounded launcher/popups/tooltip/context menus,
  glass desktop-icon tiles, pill buttons/cards/search fields,
  rounded selection highlights everywhere, rounded splash progress.
- `chrome` remains an alias for the built-in text browser (TLS 1.3,
  no JS/CSS/images, certificate not yet verified) - it is not
  Google Chrome.

## v1.5.0 additions (browser GUI + network reliability)

- Full GUI browser window: toolbar (back/forward/reload/home),
  pill address bar (click or Ctrl+L), clickable links, history,
  wheel/j/k scrolling, maximize, home page with test links.
  `browser [url]`, `chrome`, Win+B, taskbar/desktop/launcher icons
  all open it.
- Fetch core: redirects, chunked decoding, HTML parsed into
  headings/text/links, stage-by-stage log (DNS -> TCP -> TLS ->
  HTTP status/bytes) shown on failure instead of bare "no data".
- TCP reliability: MSS option on SYN, SYN retransmission, sequence
  trim/drop with dup-ACK for out-of-order segments, request resend,
  larger window. TLS: ALPN http/1.1, alert diagnostics, GCM tag
  verification, one automatic retry.

## v1.5.1 fixes (partial-redraw alpha accumulation)

- Taskbar/topbar partial redraws now restore the cached wallpaper
  first. Before, the per-minute clock redraw painted a solid strip
  under the floating taskbar pill, and workspace switches darkened
  the topbar corners a little more each time.
- Launcher selection redraws start from the saved pre-launcher
  screen (one present, no desktop flash), so its shadow and alpha
  tiles no longer accumulate on every arrow-key move.
- Quick-settings mouse-sensitivity buttons redraw fully and reopen
  the popup instead of painting the popup over itself.

## v1.6.0 additions (fast typing, CSS/JS subset, nested pages)

- Rendering primitives rewritten span/band-based (rounded rect,
  frame, shadow): full-window redraws no longer iterate every
  pixel of every panel. Address-bar typing redraws only the pill
  and drains queued keys before drawing once - typing should no
  longer lag several steps behind.
- CSS subset: <style>, external stylesheets, inline style;
  tag/.class/#id selectors; color, background, font-size,
  font-weight, text-align, display:none.
- JS-lite interpreter: variables, string concatenation/template
  literals, document.write/writeln, getElementById textContent/
  innerHTML, location redirects, external scripts. Functions,
  loops and frameworks (React etc.) are skipped; <noscript>
  content is shown.
- Nested/recursive content: iframe/frame pages fetched inline
  (depth-limited, self-reference guarded), nested list indent,
  img alt text, input placeholders. Built-in massango://test
  page demonstrates CSS/JS/nesting without network.

## v1.7.0 additions (Google search)

- Opening google.com (or the Google link on the browser home page)
  shows a Google search page with an auto-focused search box;
  Enter fetches real Google results (gbv=1 basic HTML) and result
  links are clickable (/url?q= unwrapped).
- Generic HTML form support: form action, text/search inputs as
  clickable pill fields, hidden fields, GET submission with
  URL encoding. Search again from the results page field.
- Address bar: typing words without a dot searches Google.
- Larger page buffer (128KB) and browser-like headers for big
  result pages.

## v1.8.0 additions (USB receiver mouse, page rendering fix)

- Full xHCI host-controller driver: takeover, port reset, slot
  allocation, device enumeration, HID boot-mouse endpoint
  configuration and interrupt polling. Wireless USB receivers
  (composite HID) supported; auto-init at boot, `usbmouse`
  command to retry/report. Note: firmware USB input stops after
  takeover; PS/2 keyboard/mouse keep working.
- Page rendering root-cause fix: ARP was resolved for every TCP
  segment and incoming data was discarded while waiting - now an
  ARP cache is used. Browser log shows parsed line count and a
  raw-text fallback instead of a blank page.

## v1.9.0: mpacman + embedded Python
- `python file.py [args]`, `python -c "code"`: embedded Python subset
  (variables, lists, dict-free, if/while/for, functions, f-strings,
  comprehensions, sys.argv, open().read()).
- `pacman -Syu/-Ss/-S/-Q/-R`: mpacman package manager. Built-in
  packages (hello, atx-boundary, sysinfo, fizzbuzz) install to
  /usr/bin and run by name. For your own repo, serve index.txt +
  script files from any static HTTP/HTTPS server and put its URL
  in /etc/mpacman.conf.

## v1.10.0: generic HDA audio playback
- Any HD Audio controller/codec: output path pin->mixer/selector->DAC
  discovered from the codec widget graph (speaker > headphone > line
  out), amps unmuted, EAPD enabled, 48kHz/16-bit/stereo DMA stream.
- `audio` (info), `audio vol 0..100`, `beep [freq] [ms]`,
  Python: `massango.beep(880, 300)`.

## v1.10.1: HDA audit fixes (flash this instead of v1.10.0)
- STATESTS codec-presence was read from the wrong register (WAKEEN),
  so v1.10.0 would have found zero codecs and stayed silent. Fixed,
  with presence polling after controller reset.
- RIRBWP reset offset, CORB/RIRB ring size from capability bits,
  solicited-response tag checking.
- Connection-list scan steps by entries-per-response; selector and
  mixer input-amp indices now match the chosen input.
- Best output pin is chosen across all codecs (analog speaker beats
  an HDMI codec enumerated first); amp gain scaled by each codec's
  own step count.
- Beep sine phase (was a DC-offset half-sine) and stream completion
  via BCIS/LPIB-wrap instead of looping the buffer.
- Tray/quick-settings volume text updated; `beep` in tab completion.

## v1.10.2: xHCI/HDA audit fixes (flash this instead of v1.10.1)
- IMPORTANT tradeoff found: taking over xHCI for the USB receiver mouse
  kills firmware access to the boot USB stick, so FS.DAT auto-save
  cannot work after takeover. v1.10.2 flushes before takeover, then
  stays RAM-only for that boot (shown on screen) instead of risking a
  hang on a dead firmware filesystem. Proper fix (own USB mass-storage
  + FAT write) or manual `usbmouse` default is a pending decision.
- xHCI: control-transfer data stage now reports real byte counts
  (short reads were invisible), status-stage direction fixed,
  full-speed EP0 max-packet corrected via Evaluate Context, composite
  receiver fallback interface must declare a mouse in its report
  descriptor (was: first HID interface, often the keyboard),
  SET_PROTOCOL stall recovery, interrupt-endpoint halt recovery,
  Max ESIT Payload set, DNCTRL off, halt/reset timeouts bail out.
- HDA: codec presence accumulated for 50ms (HDMI codec reporting
  first could hide the analog codec), path amps unmuted at 0dB with
  volume on PCM amplitude only (stacked amp scaling could be nearly
  silent; vol 0 now silent), selector choice re-sent after D0,
  digital converter enabled on HDMI/SPDIF fallback, BDL total == CBL,
  beep reports DMA failure honestly with LPIB/SDSTS.
- Version banner updated (was still showing v1.8.0).

## v1.10.3: boot safety
- xHCI takeover (USB receiver mouse) no longer runs at boot; it could
  stall boot and kills firmware boot-USB access. Run `usbmouse`
  manually to enable it. Splash shows boot stage markers.

## v1.11.0: browser document rendering + smooth UI
- Japanese text everywhere: embedded Noto Sans CJK JP (6,955 glyphs),
  UTF-8 aware layout, Shift_JIS / EUC-JP / ISO-2022-JP pages converted
  to UTF-8. Terminal and UI display Japanese too.
- Real antialiased text: glyph alpha is bilinear-sampled and blended
  (it used to be thresholded into blocks, hence the dot-picture feel).
  Cursor is bilinear-sampled too; icons redrawn as smooth shapes.
- Taskbar/topbar are solid opaque bars. The translucent "blur" pills
  and their offset shadows are gone.
- Tooltip bug fixed: the save buffer was too small at 1920x1080, so
  the tooltip was never erased after the cursor left. Verified
  pixel-identical restore in the host harness.
- Snappier: cursor tracks the pointer directly (no interpolation
  lag), boot splash stalls cut, launcher animation shortened,
  HTTP reads stop at Content-Length / end of chunked body instead of
  waiting for close, external CSS capped at 3 files, external JS no
  longer fetched.
- Browser is a document browser now: tab strip, toolbar, lock icon,
  white page card, inline links inside paragraphs, headings, lists
  with bullets/numbers, tables, blockquotes, code blocks, buttons,
  search boxes, image placeholders with alt text, scrollbar.
  Reader mode suppresses nav/sidebar/footer when a page has a
  substantial <main>/<article>. Redirect wrappers (Google /url,
  DuckDuckGo uddg, Bing ck/a) are unwrapped to the real URL.
  Attribute entities (&amp; in URLs) are decoded. The raw-data dump
  is gone: failures show a proper error page with retry/home.
- Search uses Bing with Japanese parameters. Google search is now a
  JavaScript-only app shell and returns no results HTML, so it
  cannot work until the JS engine grows up; the search page says so.
- Still not Chrome: no image decoding (placeholders), only a subset
  JS interpreter (framework apps will not run), no cookies/sessions,
  layout is a single reading column rather than full CSS layout.
- Host-verified with tools/host_preview.c (desktop, tooltip erase,
  browser sample, home) and tools/page_test.c against live Bing
  search results and ja.wikipedia.org HTML. Real-hardware check
  still pending.

## v1.12.0: launcher search, settings, battery, volume, workspaces
- Launcher redesigned: search box with live filtering over 22 apps /
  commands (type to filter, arrows/hjkl, Enter), 4x2 pinned grid with
  real icons, status strip (battery / LAN / workspace / volume),
  power menu (lock / restart / shut down).
- Battery percentage is real now: a from-scratch ACPI AML subset
  interpreter (uefi/aml.h) indexes the DSDT/SSDT namespace and
  executes _BST/_BIF/_PSR, reading the Embedded Controller through
  ports 0x62/0x66. Tray shows percent + fill + charging bolt;
  `battery` prints full diagnostics. Backlight via _BCL/_BCM when
  the firmware exposes it. Verified against a synthetic DSDT
  (tools/aml_test.c); real-hardware percent still to confirm.
- Volume done properly: quick-settings and Settings sliders, mute,
  test beep, wheel over the tray speaker adjusts, HDA output-amp
  gain follows the setting. Persisted.
- Workspaces own their apps: an app opened on workspace 1 stays
  there when you Win+2 away; workspace 2 is clean, Win+1 returns to
  the app with its state intact. Topbar pills show occupancy dots,
  taskbar shows dim running indicators.
- Settings expanded to 7 categories: System (workspace / battery /
  storage / power), Display (GOP resolution modes, frame-rate
  target 30/60/120/Max, FPS counter, brightness), Sound (volume /
  mute / test / output device), Personalization (wallpaper previews,
  accent color, 12/24h clock, animations), Mouse (sensitivity,
  cursor size, scroll lines, pointer info), Network, About.
- Resolution switching via GOP SetMode with buffer rebuild; the
  choice persists and is reapplied at boot. Frame pacing holds
  presents to the target rate; FPS counter measures real presents.
- Settings persist in FS.DAT v2 (v1 files still load).

## v1.13.0: slider drag, tray, battery/USB/audio robustness, big pages
- Sliders drag properly: press grabs the knob/track and tracks the
  pointer while held (quick settings + Settings), with a larger hit
  area. Previously click-on-release only, so dragging did nothing.
- Tray redrawn: speaker cone + sound arcs, no solid-color clipping
  patches (the "bad bottom-right rendering").
- Battery: AML object table 1536 -> 8192 (real DSDT+SSDT namespaces
  overflowed it, so battery/EC objects could be missing), DSDT
  indexed before SSDTs, _OSI/_REV predefined (claims Windows so
  firmware enables EC paths), all _INI methods run once like a real
  OS. Settings > System shows AML object/table counts and the last
  AML error when the percent is still unknown.
- USB receiver: xHCI is probed at boot and a device plugged in
  after boot auto-takes-over and enumerates (no manual `usbmouse`).
  Enumeration checks every HID interface's report descriptor for a
  mouse usage (composite receivers), sets configuration before
  reading reports, and resets EP0 after any stall.
- Audio: every output pin in the codec is enabled (speaker +
  headphone + EAPD + pin amp), and AFG GPIOs are driven high for
  codecs that gate the speaker amp behind GPIO (Realtek).
- Browser: page buffer 512KB -> 2MB and 2048 page lines.
  massango.jp (537KB Nuxt SSR) now parses fully: 138 lines,
  Japanese text and resolved links verified with page_test.
  Images are still placeholders; image decoding is next.

## v1.13.1: PNG images in the browser

- From-scratch DEFLATE inflate + PNG decoder (gray/RGB/palette/
  gray+alpha/RGBA, 1/2/4/8/16-bit, tRNS; Adam7 interlace not yet).
  Up to 6 PNG `<img>`s per page are fetched (redirects + chunked
  transfer handled binary-safely), box-averaged down to fit
  512x320, alpha-blended into the page with the alt text as caption.
  JPEG/GIF still show the placeholder (next step).
- Host-verified with tools/img_test.c: massango.jp/me.png decodes
  pixel-identical to PIL (checksum match), flag.png scales to
  512x316, generated RGB/palette/gray/LA/large PNGs decode.
  page_test on massango.jp shows all 10 images with resolved URLs;
  the 4 PNGs (me, flag, veosa-flag, one article eyecatch) will load.
- Request Accept header now includes image/png,image/jpeg.

## v1.13.2: JPEG images in the browser

- From-scratch baseline JPEG decoder (SOF0/SOF1, 8-bit, gray /
  YCbCr / RGB / Adobe CMYK+YCCK, any sampling up to 4x4, restart
  markers; progressive JPEG still shows the placeholder). Decoding
  streams MCU by MCU into box-average accumulators, so full-size
  photos need no full-resolution plane. The HTTP buffer grew
  2MB -> 10MB and the image file cap to 9MB so massango.jp's
  5184x3456 / 8.3MB rack2.jpeg hero photo can load.
- Host-verified with tools/img_test.c against PIL: 4:2:0 / 4:2:2 /
  4:4:4, restart markers, grayscale, CMYK and a 37x23 image all
  decode with channel means within ~0.1 of PIL; rack2.jpeg decodes
  to 480x320 with means within ~0.5. Progressive JPEG is rejected
  cleanly (placeholder).

## v1.13.3: GIF images in the browser

- From-scratch GIF87a/89a decoder: first frame only (animated GIFs
  show frame 1), global/local palettes, graphic-control
  transparency, interlaced rows, LZW. Frames composite onto the
  logical screen size and box-average down to 512x320 like PNG/JPEG.
  `.gif` joins the fetched image extensions; Accept header adds
  image/gif.
- Host-verified with tools/img_test.c against PIL: small gradient,
  interlaced 320x240 noise (LZW dictionary stress), animated
  (first frame) and a transparency test all decode pixel-identical
  (checksum match); a 1600x900 gradient downscales to 512x288 with
  matching means.

## v1.15.0: cookies in the browser

- Session cookie jar (RAM only, cleared on reboot): `Set-Cookie`
  parsing with Domain (host-only vs subdomain), Path (including
  default-path), Secure (HTTPS only, and Secure cookies set over
  plain HTTP are rejected), and Max-Age (<=0 deletes). Up to 64
  cookies; matching cookies are sent on page, subresource and image
  requests, including across redirects - the prerequisite for login
  sessions. Expires dates are not parsed yet, so cookies simply live
  until reboot.
- Host-verified with tools/cookie_test.c (14 checks: host-only,
  domain/subdomain, foreign-domain rejection, path scoping, Secure
  on/off, replacement, deletion, default-path).
- Next browser steps: form POST, then deeper JS.

## v1.14.0: cursor during load, flat UI, display scale, real CSS
- Browser loading no longer freezes the cursor: mouse is pumped
  during network waits, HTML parse and PNG/JPEG decode (move-only,
  no click dispatch into a half-loaded page). Present pacing no
  longer spins for cursor-sized updates.
- Slider drag redraws the popup/settings in place instead of
  reloading the whole shell (the flicker). Settings has a fast
  redraw path skipping background/topbar/icons.
- All GUI drop shadows removed (flat UI; also fixes launcher
  shadow remnants outside its saved region).
- Tray speaker icon smaller and aligned with network/battery.
- Browser icon is now a compass needle, readable at taskbar size.
- Display scale setting (Settings > Display): 50/75/100/125/150%,
  persisted in FS.DAT v3. 125%+ crops edges by design.
- CSS engine: 2048 rules (was 96), external CSS up to 256KB (was
  32KB), inline <style> up to 512KB, long selectors/declarations no
  longer abort parsing, escaped selectors (.bg-paper\/90),
  pseudo-class stripping, @media inner rules applied, CSS custom
  properties + var() with fallback, modern rgb(1 2 3/alpha)
  syntax, SPA root-div page background. massango.jp entry.css now
  parses 1102 rules and the page background is its paper color.

## v1.15.0: software update + hot reload (no reboot)
- `update` command + Settings > System > Software update:
  fetches manifest.txt (version/url/size/sha256) from the update
  server (default https://massango.jp/massango-os/manifest.txt,
  change with `update url <url>`), downloads BOOTX64.EFI,
  verifies SHA-256, installs to ESP \EFI\BOOT\BOOTX64.EFI
  (previous kept as BOOTX64.BAK), then chainloads the new image
  via LoadImage/StartImage. New version starts immediately:
  no PC reboot, no USB reflash. Settings/files persist via FS.DAT.
- `reload` chainloads the ESP image as-is (restart OS only).
- update-server/ in the repo: publish.py (manifest + sha256) and
  server.py (stdlib static server) for self-hosting; or upload
  public/ to massango.jp/massango-os/.
- Caveat: TLS certificate verification not yet implemented;
  serve the manifest over HTTPS. Ed25519 signing planned.

## v1.15.1: form POST in the browser
- `<form method="post">` now submits for real: fields (the visible
  input plus hidden fields, e.g. CSRF tokens) are sent as an
  `application/x-www-form-urlencoded` body over HTTP and HTTPS, with
  Content-Type/Content-Length, Origin, Referer and cookies. Together
  with the v1.15.0 cookie jar this is the login-form path.
- Redirect rules: 301/302/303 turn the POST into a GET (body
  dropped); 307/308 resend method and body. JS/meta-refresh
  navigation is always a GET. History stores only the action URL,
  so Back/reload never silently resubmits a POST.
- GET forms now replace any query already on the action URL instead
  of appending to it (spec behavior).
- Limits: still one editable text field per page (extra text inputs
  render but are not separately editable), and
  multipart/form-data / text/plain enctypes are sent as urlencoded.
  Multiple fields are the next form step.
- Host-verified with tools/form_test.c (29 checks: body encoding,
  method parsing, redirect rules, POST/GET request shape incl.
  cookie/Origin/Referer, parser picking up method/action/hidden
  fields); cookie_test.c still passes. make uefi clean (2
  pre-existing unused-function warnings).
- Unverified on hardware: an actual POST login round-trip.

## v1.15.2: multiple form fields (login user + password)
- Up to 8 editable fields per form, in document order, each with its
  own value/placeholder. Click a field to focus it; Enter or Tab
  moves to the next field, Enter on the last field submits.
  Password fields are masked with `*` while typing and shown.
- Checked checkbox/radio inputs now submit with the form (unchecked
  ones do not, per HTML); hidden fields as before. Nameless fields
  are editable but not submitted. Fields past the 8-field cap submit
  their initial value instead of being dropped.
- Together with cookies (v1.14.1) and POST (v1.15.1) this completes
  the ordinary login-form path: user + password + CSRF hidden field
  + remember-me checkbox.
- Host-verified tools/form_test.c 42 checks (login form parse,
  body order, masking, Enter/Tab focus, nameless/preset fields);
  cookie_test.c regression pass; make uefi clean (2 pre-existing
  warnings).
- Unverified on hardware: typing into a real login form, focus
  movement feel, and the POST round-trip.

## v1.15.3: static IP address

- `ip set 192.168.1.50/24 192.168.1.1 1.1.1.1` sets a manual IPv4
  address (gateway/DNS optional: defaults are /24, gateway = subnet
  .1, DNS = gateway). The dotted-mask form
  `ip set <ip> 255.255.255.0 [gw] [dns]` works too; gw/dns
  `0.0.0.0` means none. Validation rejects network/broadcast/
  loopback/multicast addresses, holey netmasks, and gateways
  outside the subnet, with the reason printed.
- The config persists in FS.DAT v4 (v3 images still load; a corrupt
  static block falls back to DHCP instead of stranding the machine
  offline) and is applied at boot instead of auto-DHCP. Applying
  sends an ARP probe (warns if another host already uses the
  address) plus a gratuitous ARP announcement.
- `ip dhcp` switches back to DHCP and runs it; `ip static`
  re-applies the saved address; running `dhcp` by hand (or the
  Settings > Network DHCP button) also switches the mode back to
  DHCP, keeping the static values saved. Plain `ip` and
  Settings > Network show the address and mode.
- Host-verified with tools/ip_test.c (45 checks: strict parsing,
  CIDR, mask contiguity, validation, FS.DAT v4 round-trip, v3
  compatibility, corrupt-config fallback); make uefi clean
  (2 pre-existing warnings).
- Unverified on hardware: static apply at boot, ARP conflict
  warning, and reaching the gateway/DNS with a manual address.

## v1.15.4: select / textarea form fields

- `<select>` now parses its `<option>`s (up to 16 per field):
  the `selected` option wins, otherwise the first; an option
  without a `value` submits its label; disabled options are
  skipped. The field shows the chosen label; click the focused
  select, or press Space / arrow keys, to cycle choices
  (no dropdown list yet). Typing into a select is ignored so
  the submitted value is always a real option.
- `<textarea>` keeps its initial text as the field value
  (previously it started empty and would submit blank).
- Disabled inputs/selects/textareas are no longer submitted.
- A select/textarea past the 8-field editable cap submits its
  initial choice/text instead of an empty value.
- Host-verified tools/form_test.c 57 checks (select parse,
  selected/default/label-value, disabled skipping, cycling
  with wrap, textarea preset, overflow select); cookie_test.c
  regression pass; make uefi clean (2 pre-existing warnings).
- Unverified on hardware: cycling a real select and submitting
  it; multi-select and optgroup labels are not handled yet.

## v1.15.5: submit-button name/value

- `<input type=submit>` now renders as a clickable button (it was
  invisible before), and up to 8 submit buttons per form are kept
  in document order, each with its own click rect.
- Only the clicked button sends its `name=value` (save vs delete
  style forms work); a nameless submitter sends nothing extra.
  Pressing Enter uses the first submit button as the HTML default
  button. A submitter past the 8-button cap still submits, just
  without its pair.
- `formaction` / `formmethod` on the clicked button override the
  form's action/method. `<button>` with missing/invalid type is a
  submit button; `type=button`/`reset`/disabled buttons render but
  never submit (JS onclick and reset are not handled yet). An
  empty `<button>` still gets a clickable "Submit" line.
- Host-verified tools/form_test.c 82 checks (button registration,
  per-line submitter index, chosen-only body, formaction/
  formmethod, type classification, empty button); cookie_test.c
  regression pass; make uefi clean (2 pre-existing warnings).
- Unverified on hardware: clicking between two real submit
  buttons and checking the server sees the right pair.

## v1.15.6: CSS layout (right align + indent), minified CSS fix

- `text-align: right`/`end` (and the `align` attribute) now
  right-aligns text lines, submit buttons, form fields, images
  and whole-line link cards; center/left behave as before.
- `margin-left` / `padding-left` / `margin-inline-start` /
  `padding-inline-start` / `text-indent`, plus the left component
  of `margin`/`padding` shorthand, indent blocks. Lengths convert
  at 1 unit = 9px (em/rem at a 16px root, %/vw against an ~800px
  column, capped); indent accumulates through nesting, the last
  matching rule wins, inline style adds on top of the parent, and
  a universal `*{margin:0}` reset no longer erases a parent indent.
  List items keep their bullet indent on top of the CSS indent,
  and wrapped lines narrow by the indent.
- Bug fix found by the new test: minified CSS declarations with no
  space after the colon (`display:none`, `text-align:right`,
  `font-weight:700`, ...) were silently ignored because every
  value check assumed a leading space. Values are now trimmed
  once, so minified stylesheets (Tailwind etc.) apply fully.
- Host-verified tools/css_test.c 36 checks (length/shorthand
  conversion, align via class/inline/attribute, nested indent
  accumulation, reset survival, field/submit align+indent,
  minified display/visibility); form_test.c and cookie_test.c
  regression pass; make uefi clean (2 pre-existing warnings).
- Unverified on hardware: right-aligned/ indented rendering on a
  real page (massango.jp) and click rects following the indent.

## v1.15.7: JS control flow + LAN update server default

- Browser JS-lite grew up: arithmetic (`+ - * / %`, precedence,
  parentheses), comparison, `&&`/`||`/`!`, ternary, `if`/`else`/
  `else if`, `for`/`while` loops, user functions with parameters
  and `return`, `var a=1, b=2`, compound assignment
  (`+= -= *= /= %=`), `i++`/`i--`, `.length`, template literals
  with full `${expr}`, `document.write(a, b, ...)`, and builtins
  `parseInt`/`parseFloat`/`Number`/`String`/`Math.floor|ceil|
  round|abs|max|min`. Values carry a number/string flag, so
  `'5'+3` concatenates and `5+3` adds, like real JS. A statement
  budget stops runaway scripts (`while(1){}`) from hanging the
  page. Still no objects/arrays/DOM tree/async; external scripts
  are still skipped.
- Update server: the default manifest URL is now mass's LAN
  server `http://10.100.0.3:8080/manifest.txt`, so plain `update`
  works out of the box on his network. `update url <url>` now
  persists in FS.DAT (v5; v4 images still load, a corrupt URL
  keeps the default), and `update url default` restores the LAN
  address.
- Host-verified tools/js_test.c 66 checks (operators, typed
  +/+=, if/else-if, for/while/nested loops, loop guard,
  functions/shadowing/nested calls, builtins, HTML-embedded
  script, FS.DAT v5 round-trip + v4 compat + corrupt-URL
  fallback); css_test.c, form_test.c, cookie_test.c regression
  pass; make uefi clean (2 pre-existing warnings).
- Unverified on hardware: JS-driven page rendering on a real
  site, and `update` against the LAN server end to end.

## v1.15.8: JS string methods + index access

- Browser JS-lite strings grew methods: `toUpperCase`/`toLowerCase`,
  `trim`/`trimStart`/`trimEnd`, `indexOf`/`lastIndexOf`/`includes`/
  `startsWith`/`endsWith`, `slice`/`substring`/`substr`, `charAt`/
  `charCodeAt`, `replace` (string needle, first occurrence),
  `repeat`, `padStart`/`padEnd`, `concat`, `toString`/`valueOf`,
  plus `String.fromCharCode`. They work on variables, string
  literals, parenthesised values and call results, and chain
  (`s.trim().toLowerCase()`, `s.toUpperCase().length`).
- Index access `s[0]` / `'xyz'[1]` returns one whole UTF-8
  character, so Japanese text is not split into bytes. Offsets are
  byte-based and case folding is ASCII-only; `split()` waits for
  array support.
- Host-verified tools/js_test.c 99 checks (33 new: methods,
  chaining, index access, Japanese charAt, unknown method);
  css_test.c, form_test.c, cookie_test.c regression pass;
  make uefi clean (2 pre-existing warnings).
- Unverified on hardware: string-method-driven page rendering.

## v1.15.9: CSS vertical spacing (margin/padding top/bottom)

- `margin-top`/`padding-top`/`margin-block-start`/
  `padding-block-start` add blank space before a block (and before
  images, form fields and buttons); the bottom counterparts add
  space after it. The `margin`/`padding` shorthand contributes its
  top and bottom components too, and margin + padding in one rule
  add up. Lengths convert at 1 spacer line = 12px (em/rem at a
  16px root), capped at 8 lines (96px) per side; no space is
  added at the very top of the page or for hidden blocks.
- An explicit `margin-bottom` (even `0`) replaces the default
  paragraph spacer, so tight layouts stay tight. Vertical space
  is not inherited, and margin collapsing is not modelled (nested
  margins add).
- Host-verified tools/css_test.c 57 checks (21 new: conversion,
  shorthand sides, gaps for margin-top/bottom, zero, margin+
  padding sum, padding shorthand, inline, page-top/hidden);
  js_test.c, form_test.c, cookie_test.c regression pass;
  make uefi clean (2 pre-existing warnings).
- Unverified on hardware: spacing rhythm on a real page
  (massango.jp).

## v1.15.10: JS arrays + String.split + for-of

- Flat arrays in the browser JS subset: literals `[1,2,'a']`,
  index read/write (`a[i]`, `a[i]=x`, extending with holes),
  `a.length`, `join`, `push`/`pop` (mutating, on variables),
  `indexOf`/`lastIndexOf`/`includes`, `slice`, `concat`,
  `reverse`, and `String.split(sep[, limit])` (empty separator
  splits into UTF-8 characters). `for (var x of arr)` iterates
  arrays and strings, nesting included. Arrays pass through
  function arguments/returns and ternary/&&/||; displaying one
  (write, template, `+` concat, String()) gives the JS comma
  form, and `[]` is truthy.
- Internally elements travel as one `\x1f`-joined string with an
  is-array flag beside the number flag; nested arrays flatten to
  their display form as a single element, and element types are
  not tracked (a numeric-looking element acts as a number, so
  `a[0]+1` adds). Objects are still beyond this stage.
- Host-verified tools/js_test.c 135 checks (36 new: literal/index/
  length/join/push/pop/indexOf/slice/concat/reverse/assign/
  loop-sum/for-of incl. nested/split variants/func arg+return/
  ternary/truthiness); css_test.c, form_test.c, cookie_test.c
  regression pass; make uefi clean (2 pre-existing warnings).
- Unverified on hardware: array-driven page rendering.

## v1.15.11: CSS line-height + update server move

- Browser CSS `line-height` now sets the real line box height:
  unitless and `%` values are multiples of an 18px base
  (`1.5` = the 27px default, `2` = 36px, `1` tightens to the
  20px glyph floor), `px`/`em`/`rem` are lengths, capped at
  72px. It inherits through nesting, `normal` resets it, the
  `font: size/line-height` shorthand is parsed, and headings
  only grow (never shrink below their glyph box). Tailwind
  `leading-*` utilities therefore space text as intended.
- Update server moved: the default manifest URL is now
  `https://update.massango.jp/manifest.txt` (the LAN server
  fetch kept failing). A saved copy of the old LAN default in
  FS.DAT migrates to the new default on load; a custom
  `update url` is kept. Publish with
  `publish.py <version> https://update.massango.jp`.
- Host-verified tools/css_test.c 75 checks (18 new:
  conversion incl. %/rem/cap/floor, inheritance, normal reset,
  font shorthand, inline, height floor); js_test.c 138 checks
  (3 new: new default + old-LAN migration), form/cookie
  regression pass; make uefi clean (2 pre-existing warnings).
- Unverified on hardware: line-height rhythm on massango.jp,
  and `update` against update.massango.jp end to end (TLS cert
  verification still not implemented).

## v1.15.12: Browser JS objects + JSON

- Browser JavaScript flat objects now run: literals (quoted,
  shorthand `{name}`, computed `{[k]: v}`, duplicate keys last-wins,
  spread `{...base}`), dot/bracket access (`o.name`, `o['name']`,
  `o[k]`, `({a:1}).a`), assignment (`o.b=2`, `o['x']=5`, compound
  `o.n+=4`, `o.n++`), `delete o.a`, `Object.keys`/`values`,
  `Object.assign` (returns the merged object; the target variable
  is not mutated), `hasOwnProperty`, the `in` operator, `for-in`
  over object keys and array indices, array spread `[...a]`, and
  `typeof`. Objects display as `[object Object]` and are always
  truthy, like JS.
- `JSON.stringify` (objects/arrays/scalars) and `JSON.parse`
  (flat objects/arrays/scalars, `\uXXXX` escapes) work, so
  config-style script data and embedded JSON blobs can drive page
  text.
- Internally the value kind beside each string is now
  0 scalar / 1 array / 2 object; objects travel as
  `\x1d` + `\x1f`-joined `key\x1evalue` entries. Nested objects
  flatten to `[object Object]` (JSON.parse keeps nested containers
  as their JSON text), property value types are not tracked (a
  numeric-looking value acts as a number), and object methods
  (`{foo(){}}`) are skipped. DOM trees, classes and async remain
  beyond this stage.
- Host-verified tools/js_test.c 182 checks (44 new: literal forms,
  access/assign/compound/delete, keys/values/assign,
  hasOwnProperty, in, for-in, spread, display/truthiness,
  func arg+return, ternary, typeof, JSON stringify/parse/
  round-trip); css_test.c, form_test.c, cookie_test.c regression
  pass; make uefi clean (2 pre-existing warnings).
- Unverified on hardware: object/JSON-driven page rendering, and
  `update` against update.massango.jp end to end (TLS cert
  verification still not implemented).

## v1.15.13: Browser multi-select, optgroup, image submit

- `<select multiple>` works: every `selected` option counts (no
  implicit first-option default), submission sends one
  `name=value` pair per selected option in document order, and
  nothing selected sends nothing. In the field, arrow keys /
  click move the `[cursor]`, Space toggles that option; the field
  shows `[cursor] selected, selected...`. A multiple select past
  the 8-field cap submits all its initially selected options.
- `<optgroup label>` groups options: the field shows
  `Group / Label`, a disabled optgroup's options are skipped
  (like disabled options), and an option's own `label` attribute
  wins over its text for display (the submitted value is
  unchanged).
- `<input type=image>` is a submitter: clicking it sends
  `name.x`/`name.y` click coordinates (bare `x`/`y` when
  nameless, `0,0` for keyboard submission) instead of a value,
  honouring `formaction`/`formmethod`; its `alt` text is the
  button label.
- Host-verified tools/form_test.c 108 checks (30 new: multiple
  set/toggle/display/body, optgroup display/disabled, label
  attribute, overflow multiple, image named/nameless/keyboard);
  css/js/cookie regression pass; make uefi clean (2 pre-existing
  warnings).
- Unverified on hardware: multiple-select toggling feel and
  image-button click coordinates, and `update` against
  update.massango.jp end to end (TLS cert verification still not
  implemented).

## v1.15.14: Browser JS arrow functions and array callbacks

- Arrow functions (`x=>x*2`, `(a,b)=>a+b`, `()=>9`, block bodies)
  and function expressions (`var f=function(x){...}`, named too)
  are values: assignable, callable through variables, immediately
  invocable (`(x=>x+1)(41)`), `typeof` reports `function`, and a
  declared function name can be passed as a callback. Closures
  see globals only; captured locals are not kept.
- Array callback methods run them: `map`, `filter`, `forEach`,
  `find`, `findIndex`, `some`, `every`, `reduce` (with or without
  an initial value), and `sort` (comparator or default string
  order; returns a sorted copy, the variable is not mutated).
  Callbacks receive `(element, index, array)`; reduce receives
  `(acc, element, index)`. Chaining works
  (`a.filter(...).map(...).join(...)`).
- Function table grew 16 -> 32 entries for anonymous functions.
- Host-verified tools/js_test.c 211 checks (29 new: arrow forms,
  IIFE, function expressions, typeof, ternary/object-return
  bodies, map/filter/forEach/find/findIndex/some/every/reduce/
  sort, named and variable callbacks); css/form/cookie
  regression pass; make uefi clean (2 pre-existing warnings).
- Unverified on hardware: arrow/callback-driven page rendering,
  and `update` against update.massango.jp end to end (TLS cert
  verification still not implemented).
