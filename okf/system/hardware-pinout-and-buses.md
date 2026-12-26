---
id: hardware-pinout-and-buses
type: architecture-decision
tags: [system, hardware, gpio, spi, i2c]
status: active
source_files: [src/app_config.h, src/main.c, src/sd_hw_config.c, src/rtc_pcf8523.c, src/cam_ov5642.c]
---

# ハードウェアピン配置とバス分離

## 設計判断

Adafruit PiCowbell Adalogger が `spi0`（microSD）および `i2c0`（PCF8523 RTC）を占有するため、Arducam Mini 5MP Plus（OV5642）は物理的に独立した `spi1` と `i2c1` に割り当て、バス競合とクロック制約の干渉を避けている。

## ペリフェラル・バス割り当て

| デバイス | バス / ポート | ボーレート / アドレス | GPIO 割り当て | 備考 |
| :--- | :--- | :--- | :--- | :--- |
| microSD カード | `spi0` (`SD_SPI_PORT`) | `15625 * 1000` Hz（約 15.6 MHz） | MISO: GP16, CS: GP17, SCK: GP18, MOSI: GP19 | `sd_hw_config.c` の `sd_card_t`（`SD_IF_SPI`）、`sd_get_num() == 1` |
| PCF8523 RTC | `i2c0` (`PCF8523_I2C_PORT`) | `100 * 1000` Hz / `0x68` | SDA: GP4, SCL: GP5 | 内部プルアップ有効 |
| OV5642 SCCB | `i2c1` (`CAM_I2C_PORT`) | `100 * 1000` Hz / `0x3C` | SDA: GP6, SCL: GP7 | 内部プルアップ有効 |
| ArduChip CPLD | `spi1` (`CAM_SPI_PORT`) | `4 * 1000 * 1000` Hz（4 MHz） | SCK: GP10, MOSI: GP11, MISO: GP12, CS: GP13 | CS はソフトウェア制御 GPIO |

## 入力 GPIO 割り当て

すべて内蔵プルアップを有効にし、GND へのショートをアクティブ（選択・押下）として扱う。未配線のピンは High（未選択）となる。

| 機能 | 定数 | 既定 GPIO | 用途 |
| :--- | :--- | :--- | :--- |
| SW1（モード選択） | `MODE_SWITCH_GPIO` | GP15 | レベル式では閲覧モード選択、トグル式では順送り |
| SW2（通常撮影選択） | `MODE_SHUTTER_SWITCH_GPIO` | GP21 | レベル式で通常撮影モード選択 |
| シャッターボタン | `SHUTTER_GPIO` | GP20 | 通常撮影モードで 1 枚撮影をトリガ |

## 出力 GPIO 割り当て

| 機能 | 定数 | 既定 GPIO | 用途 |
| :--- | :--- | :--- | :--- |
| 状態表示 LED | `STATUS_LED_GPIO` / `STATUS_LED_ACTIVE_LOW` | GP2（`-1` で内蔵 LED） | 起動・撮影・Wi-Fi 接続状態およびエラー点滅表示（既定は High 点灯。抵抗内蔵 LED または電流制限抵抗を直列接続して GND へ配線） |

## ハードウェア制約

- **GP15 共有制約**: GP15 は Adafruit PiCowbell Adalogger のオプション「SD Det」（カード検出）ジャンパと共有されている。SW1 を使用するため、このジャンパは開放のまま維持する必要がある。
- `sd_get_by_num(num)` は `num == 0` の場合のみ単一の `sd_card_t` を返し、それ以外は `NULL` を返す。
