# PicoToyCam

Adafruit PiCowbell Adalogger 上の Raspberry Pi Pico W と Arducam Mini 5MP Plus (OV5642) で動作するトイデジカメです。タイマー撮影・通常撮影・Web 閲覧の 3 モードを備え、撮影した JPEG を microSD カードに保存します。

> 詳細な動作仕様・設定変更・設計制約は [okf/index.md](okf/index.md) に一元管理しています。

## ハードウェア
* Raspberry Pi Pico W
* Adafruit PiCowbell Adalogger ( https://learn.adafruit.com/adafruit-picowbell-adalogger-for-pico/ )
* Arducam Mini 5MP Plus (OV5642) ( https://docs.arducam.com/Arduino-SPI-camera/Legacy-SPI-camera/Pico/Camera-Module/SPI-Camera/ )

## 配線（GPIO ピン配置）

### Adafruit PiCowbell Adalogger（Pico W 直結）
| 機能 | バス | Pico GPIO |
| :--- | :--- | :--- |
| microSD MISO | SPI0 | GP16 |
| microSD CS | SPI0 | GP17 |
| microSD SCK | SPI0 | GP18 |
| microSD MOSI | SPI0 | GP19 |
| RTC SDA | I2C0 | GP4 |
| RTC SCL | I2C0 | GP5 |

### Arducam Mini 5MP Plus (OV5642)
| Arducam ピン | 機能 | バス | Pico GPIO |
| :--- | :--- | :--- | :--- |
| CS | Chip Select | SPI1 | GP13 |
| MOSI | SPI TX | SPI1 | GP11 |
| MISO | SPI RX | SPI1 | GP12 |
| SCK | SPI Clock | SPI1 | GP10 |
| SDA | SCCB Data | I2C1 | GP6 |
| SCL | SCCB Clock | I2C1 | GP7 |
| VCC | 電源 | - | 3V3 |
| GND | グラウンド | - | GND |

### モード切替スイッチ・シャッターボタン
| 機能 | 接続 | Pico GPIO |
| :--- | :--- | :--- |
| SW1: 閲覧モード選択スイッチ | GP15 ⇔ GND（内蔵プルアップ） | GP15 |
| SW2: 通常撮影モード選択スイッチ | GP21 ⇔ GND（内蔵プルアップ） | GP21 |
| シャッターボタン | GP20 ⇔ GND（内蔵プルアップ） | GP20 |

いずれも **GND へショートで「選択」**、解放中は内部プルアップで High になります。SW2 とシャッターボタンを配線しない場合は、タイマー撮影＋閲覧の構成でそのまま動作します。

> **Note:** GP15 は PiCowbell Adalogger の SD Detect ジャンパと共有です。SW1 を使用する場合はジャンパを開放しておいてください。

### 状態表示 LED
| 機能 | 接続 | Pico GPIO |
| :--- | :--- | :--- |
| 状態表示 LED | GP2（Pin 4）⇔ GND（Pin 3）（アノードを GP2、カソードを GND） | GP2 |

抵抗内蔵 LED（3.3V 対応）または電流制限抵抗を直列に入れた LED を使用します。`src/app_config.h` の `STATUS_LED_GPIO` を `-1` に変更してビルドすると、Pico W の内蔵 LED に戻せます。

## ビルドと書き込み

```bash
cmake -B build
cmake --build build
```

ビルドが成功すると `build/PicoToyCam.uf2` が生成されます。BOOTSEL ボタンを押しながら Pico W を PC に接続し、`.uf2` ファイルをコピーしてください。

## 基本的な使い方

### モード切替
| SW1 (GP15) | SW2 (GP21) | 動作モード |
| :--- | :--- | :--- |
| 解放 | 解放 | タイマー撮影（既定） |
| 解放 | ショート | 通常撮影（シャッターボタン 1 押しで 1 枚撮影） |
| ショート | 問わない | 閲覧（Wi-Fi + Web ブラウザで写真確認） |

USB シリアルコンソールからもログ確認やモード切替・シャッター操作ができます（コマンド一覧は [okf/input/serial-console-commands.md](okf/input/serial-console-commands.md) を参照）。

### Web ブラウザでの写真閲覧・初回時刻合わせ
1. **既存の Wi-Fi に接続する場合（STA モード）**:
   * [doc/wifi.cfg.sample](doc/wifi.cfg.sample) を参考に、microSD カードのルートへ `/wifi.cfg` を作成し `ssid` と `password` を記入します。
   * 閲覧モードに切り替えた後、`http://picotoycam.local/`（またはシリアルログに表示される IP アドレス）をブラウザで開きます。
2. **`/wifi.cfg` 未設定・接続失敗時（SoftAP モード）**:
   * SSID `PicoToyCam` / パスワード `picotoycam` にスマホや PC から接続し、`http://192.168.4.1/` を開きます。
   * > **Note:** スマートフォンの Chrome 等で `http://192.168.4.1/` に接続できない場合は、OS のアプリ設定でブラウザの「ローカルネットワーク」または「付近のデバイス」権限が許可されているか確認してください。
3. **初回・時刻ズレ時の RTC 時刻合わせ**:
   * Web 画面上部の「時刻合わせ」ボタンで、ブラウザの現在時刻を PCF8523 RTC に書き込めます。

## 詳細仕様・カスタマイズ

仕様の詳細や `src/app_config.h` の設定変更（解像度・JPEG 品質・フォルダ上限・GPIO・Wi-Fi 既定値など）は `okf/` を参照してください。設定を変更した場合は、再ビルドして `build/PicoToyCam.uf2` を書き込み直します。

* 全体インデックス: [okf/index.md](okf/index.md)
* 動作モード・LED 表示・設定マクロ: [okf/system/index.md](okf/system/index.md)
* スイッチ・シャッター・シリアル操作: [okf/input/index.md](okf/input/index.md)
* カメラ設定（解像度・JPEG 品質・512 KB FIFO 制約）・タイマー撮影: [okf/capture/index.md](okf/capture/index.md)
* 保存パス・命名規則・フォルダ分割: [okf/storage/index.md](okf/storage/index.md)
* Wi-Fi (`/wifi.cfg`)・SoftAP DHCP・lwIP: [okf/network/index.md](okf/network/index.md)
* HTTP API・Web UI: [okf/web/index.md](okf/web/index.md)
