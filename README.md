# PicoToyCam

Raspberry Pi Pico W を使用したトイデジカメ。  
起動後、Adafruit PiCowbell Adalogger の RTC (PCF8523) を参照して毎分 0 秒に 1600x1200 の JPEG 写真を撮影し、microSD カードの `/DCIM/YYYYMMDD/` 以下へ連番（`IMG_0001.JPG`, `IMG_0002.JPG`, ...）で保存します。

## ハードウェア
* Raspberry Pi Pico W
* Adafruit PiCowbell Adalogger ( https://learn.adafruit.com/adafruit-picowbell-adalogger-for-pico/ )
* Arducam Mini 5MP Plus (OV5642) ( https://docs.arducam.com/Arduino-SPI-camera/Legacy-SPI-camera/Pico/Camera-Module/SPI-Camera/ )

## 配線（GPIO ピン配置）

PiCowbell Adalogger は `SPI0`（microSD）と `I2C0`（PCF8523 RTC）を使用するため、Arducam Mini 5MP Plus は干渉しない `SPI1` と `I2C1` に接続します。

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

## 動作仕様
* **撮影タイミング**: PCF8523 RTC の秒が `00` になるタイミング（毎分0秒）で撮影します（RTC が検出できない場合は 60 秒タイマーにフォールバックします）。
* **保存形式**: 1600x1200 JPEG (`/DCIM/YYYYMMDD/IMG_0001.JPG` ～ `IMG_1000.JPG`)。
  * 同一日付で 1 フォルダの上限枚数（初期値 1,000 枚）に達すると、自動的に `/DCIM/YYYYMMDD_02/IMG_0001.JPG` ～ `_99` へ分割して保存を継続します。
  * RTC が未検出または時刻取得に失敗した場合は `/DCIM/00000000/` 以下へ保存します。
  * 再起動時は対象日付の最新フォルダ内の最大番号 + 1 から連番を継続します。ファイルのタイムスタンプには PCF8523 RTC の日時が記録されます。
* **LED 表示**:
  * 撮影・保存中: オンボード LED 点灯
  * SD カードマウント失敗: 3回点滅して5秒後にリトライ
  * カメラ初期化失敗: 5回点滅して5秒後にリトライ
  * 撮影/保存エラー: 2回点滅
* **シリアルログ**: USB CDC (`stdio_usb`) 経由でデバッグログを確認できます。

## 撮影設定の変更方法

設定を変更した後は、再ビルドして生成された `build/PicoToyCam.uf2` を Pico W に書き込み直してください。

### 1. 解像度の変更
`src/app_config.h` にある `CAM_DEFAULT_RESOLUTION` マクロを変更します：

```c
#define CAM_DEFAULT_RESOLUTION OV5642_RES_1600x1200
```

以下の解像度定数に変更できます：
* `OV5642_RES_320x240` (320×240)
* `OV5642_RES_640x480` (640×480)
* `OV5642_RES_1024x768` (1024×768)
* `OV5642_RES_1280x960` (1280×960)
* `OV5642_RES_1600x1200` (1600×1200・初期設定)
* `OV5642_RES_2048x1536` (2048×1536)
* `OV5642_RES_2592x1944` (2592×1944 / 5MP)

### 2. JPEG 圧縮品質の変更
`src/app_config.h` にある `CAM_DEFAULT_JPEG_QUALITY` マクロ（レジスタ `0x4407` の値）を変更します：

```c
#define CAM_DEFAULT_JPEG_QUALITY 0x04u
```

* `0x02u`: 高画質（ファイルサイズ大）
* `0x04u`: 標準（初期設定）
* `0x08u`: 低画質・軽量（ファイルサイズ小）

> **Note:** Arducam Mini 5MP Plus の内蔵 FIFO 容量は **512 KB** (`OV5642_MAX_FIFO_SIZE`) です。高解像度設定で被写体が細かく、1枚の JPEG サイズが 512 KB 以上になって保存エラー（LED 2回点滅）が出る場合は、`0x4407` を `0x08` に変更してファイルサイズを抑えてください。

### 3. ファイル名・フォルダ上限・撮影タイミングの変更
* **ファイル名・フォルダ設定**: `src/app_config.h` の `PHOTO_DCIM_DIR`（初期値 `"DCIM"`）、`PHOTO_MAX_FILES_PER_DIR`（1 フォルダあたりの最大枚数、初期値 `1000u`、設定範囲 `1u`～`9999u`）、`PHOTO_PREFIX`（初期値 `"IMG_"`）、`PHOTO_EXT`（初期値 `".JPG"`）、`PHOTO_INDEX_DIGITS`（初期値 `4u`）、`CAPTURE_INTERVAL_MS`（フォールバック時の撮影間隔）で変更できます。
* **撮影タイミング**: `src/main.c` の `scheduler_wait_next_shot()` で毎分 `00` 秒を待機しています。

## ビルド方法

```bash
cmake -B build
cmake --build build
```

ビルドが成功すると `build/PicoToyCam.uf2` が生成されます。BOOTSEL ボタンを押しながら Pico W を PC に接続し、`.uf2` ファイルをコピーしてください。
