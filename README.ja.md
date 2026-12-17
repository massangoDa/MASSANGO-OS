# MASSANGO OS

[English](README.md)

自分のPC専用に一から作るグラフィカルOS。LinuxディストリでもArchの
カスタマイズでもなく、libcなしのCで書かれた単一のUEFIアプリを
少しずつ積み上げている。

```text
M A S S A N G O

Powered by MASSANGO
```

## 特徴

- **オシャレでキーボード中心のデスクトップ** — Hyprland風の上部バーと
  ワークスペース、Windows 11風タスクバー/ドック、Superキーのタップで
  ランチャー、マウスは補助。16:9デザイン、表示スケール、フラットUI。
- **Arch風ターミナル** — 書き換え可能なファイルシステム
  （`ls/cd/mkdir/touch/cat/rm/mv/cp`、`echo > file`）、`nano`/`notepad`、
  Tab補完、履歴、`grep/head/tail/find/tree`、`df/free/ps`、`neofetch`、
  `pacman -Syu`（っぽいもの）、`mpacman` と組み込みPythonサブセット。
- **永続化** — ファイルシステムと設定は起動USBの `\MASSANGO\FS.DAT` に
  保存され、再起動しても残る。
- **ネットワークも自作** — Intel I219-V ネイティブドライバの上に
  IPv4スタック（Ethernet/ARP/DHCP/ICMP/UDP/DNS/TCP）。固定IP・DHCP対応。
- **本物のドキュメントブラウザ** — 自作TLS 1.3によるHTTP/HTTPS、
  HTML/CSSサブセット（色、カスタムプロパティ、余白、配置）、
  JavaScriptサブセット（関数、配列、オブジェクト、JSON、アロー関数）、
  PNG/JPEG/GIFデコード、Cookie、POST含むフォーム対応。
  日本語表示対応（UTF-8、Shift_JIS/EUC/ISO-2022変換）。
- **ハードウェア周り** — バッテリー%と輝度のためのACPI AMLインタプリタ、
  汎用HDAオーディオ、USB HIDマウス（xHCI takeoverで無線レシーバ対応）、
  GOP解像度切替。
- **自己アップデート** — `update` で
  [update.massango.jp](https://update.massango.jp) から新しい
  `BOOTX64.EFI` を取得し、SHA-256検証してESPへ書き込み、
  PCを再起動せずに新版を起動する。

まだUEFIブートサービス上で動いている。`ExitBootServices` と自前の
割り込みドライバは今後の課題。

## ビルド

必要なもの：`clang`、`lld`、`make`、`python3`。

```sh
make uefi        # build/BOOTX64.EFI + build/massango-uefi.img
```

ホスト側テストは `tools/` にある（`js_test.c`、`css_test.c`、
`form_test.c`、`cookie_test.c`、`ip_test.c`、`storage_test.c` など）。
`uefi/main.c` の該当部分をネイティブにコンパイルして検証する。

## 実行

`build/massango-uefi.img` をUSBメモリにDD/rawモードで書き込み
（WindowsならRufusの「DD Image」モード。メモリの中身は消える）、
Secure Bootをオフにして（未署名のため）USBから起動する。
詳しくは `USB-UEFI-WINDOWS.txt` を参照。

[GitHub Releases](https://github.com/massangoDa/MASSANGO-OS/releases)
から取得してもよいし、OS上からそのまま更新もできる：

```text
update
```

## 構成

| パス | 内容 |
| --- | --- |
| `uefi/main.c` | OS本体：シェル、GUI、ドライバ、ネットワーク、ブラウザ |
| `uefi/aml.h` | ACPI AMLインタプリタ（バッテリー、輝度） |
| `uefi/font*.h`、`uefi/sjis.h` | フォントと文字コード変換表 |
| `tools/` | イメージ生成、フォント生成、ホストテスト |
| `update-server/` | アップデートサーバ（`server.py`、`publish.py`） |
| `boot/`、`kernel/` | 最初のBIOSブートセクタ＋ステージ2 |
