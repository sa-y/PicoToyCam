---
id: mode-switch-selection-rule
type: domain-rule
tags: [input, mode-switch, gpio, debounce]
status: active
source_files: [src/mode_switch.c, src/mode_switch.h, src/app_config.h]
---

# モード選択スイッチ規則

## スイッチ種別 (`MODE_SWITCH_TYPE`)

- `MODE_SWITCH_LEVEL` (`0`、既定): 2 つの物理スイッチ（SW1 / SW2）の開閉レベルでモードを決定する。
- `MODE_SWITCH_TOGGLE` (`1`): `MODE_SWITCH_GPIO`（SW1）の押下エッジごとにモードを順送りする。起動時モードは `APP_DEFAULT_MODE`。

いずれのピンも内蔵プルアップを有効にし、GND へのショートを「アクティブ（closed）」として扱う。未配線のピンは「非アクティブ（open）」となる。

## レベル式の優先順位

| SW1 (`MODE_SWITCH_GPIO` / GP15) | SW2 (`MODE_SHUTTER_SWITCH_GPIO` / GP21) | 選択されるモード |
| :--- | :--- | :--- |
| closed | 問わない | `APP_MODE_VAL_VIEWER` |
| open | closed | `APP_MODE_VAL_SHUTTER` |
| open | open | `APP_DEFAULT_MODE`（既定 `APP_MODE_VAL_CAPTURE`） |

SW1 が最優先であり、SW2 が閉じていても SW1 が閉じれば閲覧モードとなる。

## トグル式の順送り順序

`next_mode_in_cycle()` は以下の順序で循環する。

`APP_MODE_VAL_CAPTURE` → `APP_MODE_VAL_SHUTTER` → `APP_MODE_VAL_VIEWER` → `APP_MODE_VAL_CAPTURE`

## デバウンス仕様

`debounce_switch()` は各ピンの生の信号レベルが変化するたびに基準時刻 `raw_change` をリセットし、その状態が `MODE_SWITCH_DEBOUNCE_MS`（`50` ms）連続で維持された場合にのみ確定状態（`active`）を更新して `true` を返す。

## シリアルコマンドとの協調（レベル式）

- `mode_switch_poll()` 内でシリアルモードコマンド（`m` / `c` / `s` / `v`）を受理すると、`g_serial_override = true` および `g_serial_mode = next_mode` となり、物理スイッチ状態を上書きする。
- 物理スイッチのいずれかのデバウンス確定状態が変化（`switch_changed == true`）すると、`g_serial_override` が `false` に戻り上書きが解除され、現在の物理スイッチ位置から導出されるモードへ復帰する。
