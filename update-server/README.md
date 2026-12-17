# MASSANGO OS update server

OS side: `update` / `update check` / `update url <url>` / `reload`
commands, plus Settings > System > Software update.
Default manifest URL: https://update.massango.jp/manifest.txt
(Docker + Caddy TLS; `update url <url>` persists in FS.DAT v5,
`update url default` restores this address; a saved copy of the
old LAN default http://10.100.0.3:8080/manifest.txt migrates
automatically)

Flow: manifest -> download BOOTX64.EFI -> SHA-256 verify ->
write ESP \EFI\BOOT\BOOTX64.EFI (old kept as BOOTX64.BAK) ->
chainload in place. No PC reboot, no USB reflash.
`reload` chainloads the ESP image as-is.

## Publish
    make uefi   (in ../)
    python3 publish.py <version> https://update.massango.jp
    # drop public/manifest.txt + public/BOOTX64.EFI into the
    # server's public/ directory, then run `update` in the OS

## Self-host (LAN/VPS)
    python3 publish.py 1.15.0 http://<host>:8080
    python3 server.py 8080
    # OS: update url http://<host>:8080/manifest.txt

## Security notes
- Serve over HTTPS in production. The OS checks SHA-256 from the
  manifest; over plain HTTP both could be swapped together.
- TLS certificate verification in the OS is not implemented yet;
  Ed25519 manifest signing is the planned hardening.
