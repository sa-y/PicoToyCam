---
id: camera-ov5642-config-and-init
type: architecture-decision
tags: [capture, ov5642, arducam, spi, i2c]
status: active
source_files: [src/cam_ov5642.c, src/cam_ov5642.h, src/cam_ov5642_regs.h, src/cam_ov5642_regs.c, src/main.c, src/app_config.h]
---

# OV5642 カメラ設定・初期化設計

## 解像度と JPEG 品質設定

`ov5642_resolution_t` は 7 段階の解像度を定義する（各解像度に対応する `struct sensor_reg` 配列は、`{SENSOR_REG_TERM_16BIT (0xFFFF), SENSOR_VAL_TERM_8BIT (0xFF)}` を終端とする）。

- `OV5642_RES_320x240` (`"320x240"`)
- `OV5642_RES_640x480` (`"640x480"`)
- `OV5642_RES_1024x768` (`"1024x768"`)
- `OV5642_RES_1280x960` (`"1280x960"`)
- `OV5642_RES_1600x1200` (`"1600x1200"`)
- `OV5642_RES_2048x1536` (`"2048x1536"`)
- `OV5642_RES_2592x1944` (`"2592x1944"`)

JPEG 圧縮品質はレジスタ `OV5642_REG_JPEG_CTRL07`（`0x4407`）へ書き込む量子化スケール値で指定する（`0x02`: 高画質、`0x04`: 標準、`0x08`: 低画質・軽量）。

## モード別既定設定の設計判断

| モード | 解像度マクロ（既定） | 品質マクロ（既定） | 理由 |
| :--- | :--- | :--- | :--- |
| タイマー撮影 | `CAM_TIMER_RESOLUTION` (`OV5642_RES_1600x1200`) | `CAM_TIMER_JPEG_QUALITY` (`0x04u`) | バランス重視の定期撮影 |
| 通常撮影 | `CAM_SHUTTER_RESOLUTION` (`OV5642_RES_2592x1944`) | `CAM_SHUTTER_JPEG_QUALITY` (`0x08u`) | 512 KB FIFO ガード（`OV5642_MAX_FIFO_SIZE`）超過を抑えるため、高解像度既定値には低品質を組み合わせる |

## 初期化シーケンス (`arducam_ov5642_init`)

1. **バス初期化 (`arducam_bus_init`)**: `s_bus_initialized` フラグにより初回のみ `i2c1`（100 kHz, プルアップ有効）と `spi1`（4 MHz, CS=GP13 High）を初期化する。
2. **CPLD リセット・SPI 検証 (`arducam_reset_and_check_spi`)**: `ARDUCHIP_RESET`（`0x07`）に `ARDUCHIP_RESET_CPLD_MASK`（`0x80`）を書き 100 ms 待機後、`0x00` を書き 100 ms 待機。続いて `ARDUCHIP_TEST1`（`0x00`）へ `0x55` を書き込み、読み戻した値と一致するかを最大 `5` 回（`200` ms 間隔）検証する。
3. **OV5642 チップ ID 検証 (`ov5642_verify_chip_id`)**: バンク選択 `0x00FF = 0x01` 後、`0x300A == 0x56` かつ `0x300B == 0x42` を最大 `5` 回（`200` ms 間隔）確認する。I2C タイムアウトは `10000` us。
4. **JPEG 構成 (`ov5642_configure_jpeg`)**:
   - ソフトリセット `0x3008 = 0x80`（5 ms 待機）→ `OV5642_QVGA_Preview` → 100 ms 待機
   - `OV5642_JPEG_Capture_QSXGA` → 選択解像度レジスタ表 → 100 ms 待機
   - チューニングレジスタ: `0x3818 = 0xA8`（ミラー OFF・圧縮有効）、`0x3621 = 0x10`、`0x3801 = 0xB0`、`0x4407 = s_jpeg_quality`
   - `ARDUCHIP_TIM`（`0x03`）に `VSYNC_LEVEL_MASK`（`0x02`, Active HIGH）を設定
   - AE/AWB 安定待ち `CAM_AE_AWB_STABILIZE_MS`（`1000` ms）
   - `ARDUCHIP_FIFO` クリア（`0x01`）と `ARDUCHIP_FRAMES = 0x00`（単一フレーム撮影）

全体で約 1.5 秒を要する。

## 再初期化・フォールバックポリシー

- **モード切替時の差分再初期化**: `ensure_camera_ready()` は、初期化済みかつ現在の解像度・品質が目標モードの設定と一致する場合は再初期化をスキップする。異なる場合のみ `arducam_ov5642_set_config()` の後に `arducam_ov5642_init()` を呼ぶ。
- **範囲外解像度のフォールバック**: `arducam_ov5642_set_config()` では `CAM_TIMER_RESOLUTION`、`get_resolution_reglist()` では `OV5642_RES_1600x1200` にフォールバックする。
- **連続エラー時の自動復旧**: `handle_capture_result()` は `PHOTO_SAVE_ERR_CAMERA` が `CAM_REINIT_FAILURE_THRESHOLD`（`3`）回連続した場合に `arducam_ov5642_init()` で復旧を試みる。
