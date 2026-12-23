---
id: okf-root-index
type: convention
tags: [okf, index, overview]
status: active
source_files: [src/main.c, src/app_config.h]
---

# PicoToyCam 知識ベース（OKF）

PicoToyCam は、Adafruit PiCowbell Adalogger 上の Raspberry Pi Pico W と Arducam Mini 5MP Plus（OV5642）で構成されたトイデジタルカメラのファームウェアである。タイマー自動撮影・シャッターボタン単写・ハイブリッド Wi-Fi Web 閲覧の 3 モードを備え、撮影した JPEG を microSD カード（FatFs）へ保存する。

## ドメイン一覧

| ドメイン | インデックス | 対象領域 |
| :--- | :--- | :--- |
| `system` | [system/index.md](system/index.md) | ハードウェア配線・バス分離、動作モード状態遷移、LED 表示、ビルド時設定規約 |
| `input` | [input/index.md](input/index.md) | モード切替スイッチ、シャッターボタン、USB シリアルコマンド入力 |
| `capture` | [capture/index.md](capture/index.md) | タイマー撮影スケジュール、OV5642 設定・初期化、FIFO JPEG ストリーミング |
| `rtc` | [rtc/index.md](rtc/index.md) | PCF8523 日時モデル・検証、I2C ハードウェア制御・AON Timer 同期 |
| `storage` | [storage/index.md](storage/index.md) | DCIM フォルダ・命名規則、ストレージデータモデル、保存・リカバリ・一覧取得 |
| `network` | [network/index.md](network/index.md) | ハイブリッド Wi-Fi（STA/SoftAP/mDNS）、`/wifi.cfg` 仕様、DHCP サーバ、lwIP 設定 |
| `web` | [web/index.md](web/index.md) | 軽量 HTTP サーバ構造、HTTP API 仕様、自己完結 SPA Web UI の挙動 |

## 運用規約

- 機能追加や仕様変更の前には、本インデックスから該当ドメインを辿って既存ルール・制約を確認する。
- 新しい独立概念を追加する場合は 1 概念 1 ファイルで作成し、親ディレクトリの `index.md` にリンクを追記する。
- 仕様廃止時はファイルを削除せず、frontmatter の `status` を `deprecated` に変更して代替仕様へリンクする。
