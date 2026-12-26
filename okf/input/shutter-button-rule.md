---
id: shutter-button-rule
type: domain-rule
tags: [input, shutter, gpio, debounce]
status: active
source_files: [src/shutter_button.c, src/shutter_button.h, src/main.c, src/app_config.h]
---

# シャッターボタン制御規則

## 1 押し 1 撮影ルール

シャッターボタン（`SHUTTER_GPIO` = GP20、内蔵プルアップ、GND ショートで押下）は、1 回の押下で必ず 1 枚だけ撮影をトリガする。

- 押下がデバウンスにより確定し、`g_reported == false` かつクールダウン経過済みの場合のみ、`shutter_poll()` が 1 回だけ `true` を返す。
- 受理と同時に `g_reported = true` とし、`SHUTTER_COOLDOWN_MS` 後の時刻を `g_cooldown_until` に設定する。
- ボタンを離し、解放状態がデバウンスにより確定すると `g_reported = false` に戻り、次の押下が受理可能になる。

## タイミング定数

| 定数 | 値 | 役割 |
| :--- | :--- | :--- |
| 初期化安定待ち | `2` ms | `shutter_init()` でプルアップ有効化直後の待機 |
| `SHUTTER_DEBOUNCE_MS` | `30` ms | 押下・解放のデバウンス判定時間 |
| `SHUTTER_COOLDOWN_MS` | `300` ms | 連続受理の最小間隔 |
| `SHUTTER_POLL_STEP_MS` | `20` ms | 通常撮影モード待機ループのスリープ間隔 |

## 誤撮影防止とフラッシュ規約

- **起動時押しっぱなし防止**: `shutter_init()` は現在の生の信号レベルを `g_last_raw`, `g_pressed`, `g_reported` のすべてに設定するため、起動時にすでに押下中なら一度離すまで撮影しない。
- **モード開始時・撮影後のフラッシュ**: `run_shutter_mode()` はカメラ準備完了後および各撮影完了直後に `shutter_flush()` を呼ぶ。`shutter_flush()` は現在の生の信号レベルを状態に反映し、`g_cooldown_until` を現在から `SHUTTER_COOLDOWN_MS` 先に設定することで、撮影中の押下や押しっぱなしによる連続撮影を抑止する。
