---
id: rtc-time-model-and-validation
type: data-model
tags: [rtc, data-model, calendar, validation]
status: active
source_files: [src/rtc_pcf8523.h, src/rtc_pcf8523.c]
---

# RTC 日時モデルと検証規則

## `pcf8523_time_t`

| フィールド | 型 | 有効範囲 | 備考 |
| :--- | :--- | :--- | :--- |
| `sec` | `uint8_t` | `0..59` | 秒 |
| `min` | `uint8_t` | `0..59` | 分 |
| `hour` | `uint8_t` | `0..23` | 24 時間表記 |
| `day` | `uint8_t` | `1..days_in_month(year, month)` | 月末日（グレゴリオ暦うるう年対応） |
| `wday` | `uint8_t` | `0..6` | 曜日（`0` = 日曜〜`6` = 土曜） |
| `month` | `uint8_t` | `1..12` | 月 |
| `year` | `uint16_t` | `2000..2099` | 西暦（レジスタ上は下 2 桁 `year - 2000`） |

## バリデーション (`pcf8523_is_valid_time`)

- ポインタが `NULL` の場合は `false`。
- `days_in_month()` で月別最大日数を取得し、2 月は `(year % 4 == 0 && year % 100 != 0) || (year % 400 == 0)` のとき `29` 日とする。
- 上記すべてのフィールドが有効範囲内の場合のみ `true` を返す。

## 曜日自動計算と BCD 変換

- `calc_weekday()` は坂本アルゴリズムを用いて曜日（`0..6`）を算出する。`pcf8523_set_time()` および `pcf8523_sync_aon_timer()` では呼び出し元の `wday` に依存せず、年月日から再計算した値を使用する。
- 読み出し時は BCD 変換前にレジスタ固有マスク（秒/分: `0x7F`、時/日: `0x3F`、曜日: `0x07`、月: `0x1F`）を適用し、制御ビットの混入を防ぐ。
