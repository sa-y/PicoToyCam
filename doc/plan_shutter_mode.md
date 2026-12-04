# 実装プラン: 通常撮影モード（シャッターボタン撮影）の追加

## 1. 目的

既存の「タイマー撮影モード（PCF8523 RTC の毎分 00 秒に 1600x1200 で自動撮影）」に加えて、
**シャッターボタンを押して 1 枚撮影する「通常撮影モード」** を追加する。
通常撮影モードではタイマー撮影を行わず、タイマー撮影モードではシャッターボタンを無視する。

### 確定した仕様（確認済み）

| 項目 | 決定内容 |
| :--- | :--- |
| モード構成 | トップレベルの第 3 モード（`CAPTURE` / `SHUTTER` / `VIEWER`） |
| モード選択 | 既存 SW1 (GP15) + 新規 SW2 (GP21) の 2 入力 |
| シャッターボタン | **GP20**、GND へショートして押下、内部プルアップ |
| ボタン挙動 | 1 押し = 1 枚のみ。離すまで再撮影しない（連写なし） |
| 撮影条件 | 通常撮影モードのみ高解像度（他モードは従来どおり） |

見送り（将来オプション化可能）: セルフタイマー、ブザー音、Web UI からのリモート撮影、
シリアルキー `p` によるテスト撮影。

---

## 2. モード選択の真理値表

`MODE_SWITCH_GPIO`（SW1, GP15, 既存）と `MODE_SHUTTER_SWITCH_GPIO`（SW2, GP21, 新規）は
どちらも **GND へショート = 「選択」**、解放は内部プルアップで High。
スイッチ未実装のピンは「解放 = 未選択」として扱われるため、既存構成のままでも動作する。

| SW1 (GP15) | SW2 (GP21) | 動作モード |
| :--- | :--- | :--- |
| 解放 | 解放 | `APP_DEFAULT_MODE`（初期値 `CAPTURE` = タイマー撮影） |
| 解放 | **ショート** | **`SHUTTER`（通常撮影）** |
| **ショート** | 問わない | `VIEWER`（閲覧モード） |

* 既定モードが `CAPTURE` の場合、SW1 ショート = `VIEWER` で**従来と同一の挙動**。
  ただし `alternate_mode()` による自動反転に代わり、上記の明示テーブルになる。
* `MODE_SWITCH_TYPE == MODE_SWITCH_TOGGLE`（タクトスイッチ）の場合は
  `CAPTURE → SHUTTER → VIEWER → CAPTURE` の順で巡回させる。
* シリアルキーは既存の `m`（巡回）に加え `c`=撮影 / `s`=通常撮影 / `v`=閲覧 を追加。
  オーバーライドはスイッチの状態変化で解除（現行ロジックを 3 モードに拡張）。

---

## 3. ハードウェア追加

| 機能 | 接続 | Pico GPIO | 備考 |
| :--- | :--- | :--- | :--- |
| シャッターボタン | GP20 ⇔ GND | GP20 | 内部プルアップ。PiCowbell Adalogger のはんだジャンパ穴あり |
| モード切替スイッチ SW2 | GP21 ⇔ GND | GP21 | 内部プルアップ。はんだジャンパ穴あり |

> **注意**: GP15 は PiCowbell Adalogger の SD Detect ジャンパ（基板裏の "SD Det"）と共有。
> SD 検出ジャンパを閉じるとモード切替スイッチと干渉するため閉じないこと（README にも記載）。
> GP23〜GP26 は Pico W の CYW43 側で使用済み、GP4〜GP7 / GP10〜GP13 / GP16〜GP19 もバス占有済み。

---

## 4. ファイル単位の変更点

### 4.1 `src/app_config.h`（設定マクロ追加）

```c
/* --- Operation Modes --- */
#define APP_MODE_CAPTURE 0 /* タイマー撮影（毎分 00 秒） */
#define APP_MODE_SHUTTER 1 /* 通常撮影（シャッターボタン）  ★新規 */
#define APP_MODE_VIEWER  2 /* 閲覧モード */
```

* `APP_MODE_VIEWER` の数値が 1→2 に変わるが、値は保存せず全てマクロ参照のため影響なし。
* `APP_DEFAULT_MODE` は据え置き（解放時・既定値は `APP_MODE_CAPTURE`）。

```c
/* --- Mode select switch #2 (CAPTURE / SHUTTER 選択, GND ショートで選択) --- */
#ifndef MODE_SHUTTER_SWITCH_GPIO
#define MODE_SHUTTER_SWITCH_GPIO 21
#endif

/* --- Shutter button (通常撮影モード) --- */
#ifndef SHUTTER_GPIO
#define SHUTTER_GPIO 20
#endif
#define SHUTTER_DEBOUNCE_MS 30    /* チャタリング除去（押下・解放とも） */
#define SHUTTER_COOLDOWN_MS 300   /* 撮影完了後の再発火抑止 */
#define SHUTTER_POLL_STEP_MS 20   /* 待機ループのポーリング間隔 */

/* --- Camera settings per capture mode --- */
#ifndef CAM_TIMER_RESOLUTION
#define CAM_TIMER_RESOLUTION CAM_DEFAULT_RESOLUTION    /* 1600x1200 */
#endif
#ifndef CAM_TIMER_JPEG_QUALITY
#define CAM_TIMER_JPEG_QUALITY CAM_DEFAULT_JPEG_QUALITY /* 0x04 */
#endif
#ifndef CAM_SHUTTER_RESOLUTION
#define CAM_SHUTTER_RESOLUTION OV5642_RES_2592x1944     /* ★通常撮影のみ高解像度 */
#endif
#ifndef CAM_SHUTTER_JPEG_QUALITY
#define CAM_SHUTTER_JPEG_QUALITY 0x08u                  /* 5MP は FIFO 上限対策で低品質側 */
#endif
```

* README に記載済みの `CAM_DEFAULT_RESOLUTION` / `CAM_DEFAULT_JPEG_QUALITY` は
  後方互換のため残し、`CAM_TIMER_*` の既定値として参照する。

### 4.2 `src/mode_switch.h` / `src/mode_switch.c`

* `app_mode_t` に `APP_MODE_VAL_SHUTTER` を追加。
* `mode_switch_init()` で SW2 (`MODE_SHUTTER_SWITCH_GPIO`) もプルアップ入力化。
* 内部に `mode_from_switches()` を追加し、2 つのスイッチから §2 の真理値表でモード決定。
  SW1 のみを使う `MODE_SWITCH_LEVEL` 既存挙動（解放時は `APP_DEFAULT_MODE`）を包含する。
* シリアルキー拡張: `m`=巡回、`c`/`s`/`v`=直接指定。
  既存の `g_serial_override`（bool）に加えて `g_serial_mode`（指定されたモード値）を保持し、
  スイッチが動いたら override を解除する。
* 公開 API は現状維持（`mode_switch_init` / `mode_switch_poll` / `mode_switch_get_mode`）。
  撮影系モードの判定は呼び出し側で `m != APP_MODE_VAL_VIEWER`。

### 4.3 `src/shutter_button.h` / `src/shutter_button.c`（新規モジュール）

```c
#ifndef SHUTTER_BUTTON_H
#define SHUTTER_BUTTON_H
#include <stdbool.h>

/* GP20 を内部プルアップ・入力として初期化 */
void shutter_init(void);

/* 非ブロッキングで押し下げエッジを 1 回だけ true で返す。
 * 離されるまで再度 true は返さない（1 押し = 1 枚）。 */
bool shutter_poll(void);

/* 現在の押し下げ状態（デバウンス後） */
bool shutter_is_pressed(void);

/* 撮影完了後などに呼び、ホールド・チャタリングによる再発火を破棄する */
void shutter_flush(void);
#endif
```

実装方針: `mode_switch.c` と同様の「raw レベル + `absolute_time_t` デバウンス」ステートマシン
（GPIO インタラプトは使わずポーリング前提で統一）。`shutter_poll()` はループ内で毎回呼ぶ。
撮影処理（ブロッキング）中に押された分は `shutter_flush()` + `SHUTTER_COOLDOWN_MS` で無視し、
ボタンを離してから次の押下を待つ。

### 4.4 `src/cam_ov5642.h` / `src/cam_ov5642.c`（モード別解像度）

現状 `ov5642_configure_jpeg()` が `CAM_DEFAULT_RESOLUTION` / `CAM_DEFAULT_JPEG_QUALITY`
（コンパイル時固定）を直接使用している。モジュール内 static に実行時設定を持たせる。

```c
/* 現構成のまま追加する最小 API */
void arducam_ov5642_set_config(ov5642_resolution_t res, uint8_t quality);
ov5642_resolution_t arducam_ov5642_get_resolution(void);
uint8_t arducam_ov5642_get_jpeg_quality(void);
```

* `s_resolution` / `s_jpeg_quality`（既定は `CAM_TIMER_*`）を保持し、
  `ov5642_configure_jpeg()` がそれを参照する（`get_resolution_reglist()` は既存を流用）。
* `arducam_ov5642_init()` は署名を変えない（既存の再初期化リトライロジックそのまま）。
* **適用タイミング**: モード遷移時に `set_config()` → `arducam_ov5642_init()` を 1 度だけ実行。
  再設定にはセンサリセット + レジスタ一括書き込み + AE 安定化（約 1.5 秒）が必要なため、
  撮影ごとに切り替えない。
* 解像度切り替えが失敗するケースに備え、`CAM_SHUTTER_RESOLUTION` が不正値の場合は
  `CAM_TIMER_RESOLUTION` へフォールバック（`get_resolution_reglist()` 側で既にガードあり）。

### 4.5 `src/main.c`（モードディスパッチ本体）

1. **共通化**: 現ループの撮影部を切り出して共有する。

```c
/* RTC から日付を取得 → AON タイマ同期 → 保存 → LED 処理 */
static photo_save_result_t take_photo(photo_storage_state_t *state,
                                      const photo_date_t *date);
static void handle_capture_result(photo_save_result_t res,
                                  unsigned int *consecutive_cam_errors);
```

* `take_photo()` は `pcf8523_read_time()` → `pcf8523_sync_aon_timer()`（FatFs タイムスタンプ）
  → `photo_storage_save_capture()` の順。RTC 未搭載時は `photo_date_t{0}` で
  既存どおり `/DCIM/00000000/` に保存。
* 日付をまたいだ場合は `photo_storage_save_capture()` 内の `photo_date_equals()` 判定で
  自動再スキャンされるため、モード別・撮影別の追加処理は不要。

2. **通常撮影ループ**（新規）:

```c
static void run_shutter_mode(photo_storage_state_t *state, bool *cam_ready,
                             unsigned int *consecutive_cam_errors) {
  shutter_flush();                 /* 押下状態で起動した場合を無視 */
  while (true) {
    app_mode_t cur;
    mode_switch_poll(&cur);        /* スイッチ/シリアルでモードが変わる */
    if (cur != APP_MODE_VAL_SHUTTER) {
      break;                       /* メインループでモード再構成 */
    }
    if (!ensure_camera_ready(cur, cam_ready)) {
      break;
    }
    if (shutter_poll()) {
      photo_date_t date = /* RTC から取得 */;
      photo_save_result_t res = take_photo(state, &date);
      handle_capture_result(res, consecutive_cam_errors);
      shutter_flush();             /* ホールドによる連写を防ぐ */
    }
    sleep_ms(SHUTTER_POLL_STEP_MS);
  }
}
```

* メインループは `mode_switch_poll()` → モードに応じて
  `run_capture_mode()`（既存の撮影待機）/ `run_shutter_mode()` / `run_viewer_mode()` を呼ぶ構成に整理。
* モード進入時に `ensure_camera_ready()` で
  `CAM_TIMER_*` / `CAM_SHUTTER_*` の解像度・品質を比較し、違っていれば再初期化。
  既存の `ensure_camera_initialized()` はこれに置き換え（Viewer ではカメラを使用しない）。
* `scheduler_*` の状態（`last_shot_min` / `next_fallback_shot`）はモード再進入時に
  `scheduler_resync()` で再同期し、SHUTTER→CAPTURE 復帰直後の連続撮影を防ぐ。
* 待機中の待ち時間は既存の `sleep_ms_check_mode()` / `scheduler_wait_next_shot()` が
  いずれも `mode_switch_poll()` でモード変化を検出して抜けるため、そのまま流用できる。

3. **起動ログ**: `Initial mode: CAPTURE|SHUTTER|VIEWER` に拡張、
   撮影時は解像度も印字（`arducam_ov5642_resolution_str()` 既存）。

### 4.6 `CMakeLists.txt`

```cmake
add_executable(PicoToyCam
    ...
    src/mode_switch.c
    src/shutter_button.c   # ★追加
    ...
)
```

### 4.7 `README.md`

* 「モード切替スイッチ」表に SW2 (GP21) とシャッターボタン (GP20) を追記し、§2 の真理値表を記載。
* 「動作モード」に通常撮影モードの説明（1 押し 1 枚 / GP20⇔GND / 高解像度）を追記。
* 「撮影設定の変更方法」に `CAM_SHUTTER_RESOLUTION` / `CAM_SHUTTER_JPEG_QUALITY` /
  `SHUTTER_GPIO` / `MODE_SHUTTER_SWITCH_GPIO` / `SHUTTER_DEBOUNCE_MS` を追記。
* LED 表示セクションに通常撮影モードのパターンを追記（§5）。

---

## 5. LED 表示（既存パターンとの整合）

| 状態 | 表示 | 実装 |
| :--- | :--- | :--- |
| 撮影・保存中 | 点灯 | 既存（`take_photo()` で点灯/消灯） |
| 撮影エラー | 2 回点滅 | 既存 `blink_error(LED_ERR_CAPTURE)` |
| SD マウント失敗 | 3 回点滅 → 5 秒後再試行 | 既存 |
| カメラ初期化失敗 | 5 回点滅 → 5 秒後再試行 | 既存 |
| 通常撮影モード待機中 | 消灯 | 新規（待機中 LED は消灯。必要なら 2 秒間隔の 1 回点滅をオプション化） |

---

## 6. リスク・要検証事項

1. **5MP JPEG と FIFO 上限**: `OV5642_MAX_FIFO_SIZE = 0x7FFFF`（512KB-1）でガードしているため、
   `2592x1944` + `quality 0x04` は上限超過で弾かれる可能性がある。既定は `0x08` にし、
   実機で保存サイズと成否を確認して決める（超過が続く場合は `2048x1536` を代替案にする）。
2. **撮影時間の増加**: 5MP での SPI 読み出し（4MHz）は数百 KB で 1 秒オーダー。
   `CAPTURE_TIMEOUT_MS`（5000ms）が足りるか実測する。押し下げから保存完了まで 1〜2 秒になる見込み。
3. **GP15 と SD Detect ジャンパの共有**: 基板裏の "SD Det" を閉じると SW1 が使えなくなる。
4. **GP20 / GP21 ははんだジャンパパッド**: 物理的な配線（ジャンパ線）が必要。
   既存 SW1 (GP15) 側がどのパッド配線かも実機で確認する。
5. **チャタリング**: 内部プルアップ + 長引き回しでは `SHUTTER_DEBOUNCE_MS`（既定 30ms）では
   不足する可能性。実機で連写・取りこぼしを確認して調整する。
6. **`m` キーの意味変更**: 2 モード巡回 → 3 モード巡回になる点、および
   「SW1 ショートで VIEWER」という明示テーブル化（既定 `APP_DEFAULT_MODE=CAPTURE` では従来同動作）を
   README で明示する。
7. **既存タイマー撮影の非回帰**: `take_photo()` 抽出は挙動を変えないこと。
   リファクタのみで先行コミットし、動作確認後に通常撮影モードを追加する。

---

## 7. テスト手順

### ビルド
```bash
cmake --build build            # -Wall -Wextra で警告 0 を確認
```

### ケース表

| # | 条件 | 期待結果 |
| :--- | :--- | :--- |
| 1 | SW1/SW2 解放で起動 | ログ `Initial mode: CAPTURE`、毎分 00 秒に 1600x1200 を保存（従来どおり） |
| 2 | SW2 ショートで起動 | ログ `Initial mode: SHUTTER`、自動撮影なし、LED 消灯 |
| 3 | #2 でシャッター 1 押し | `/DCIM/YYYYMMDD/IMG_xxxx.JPG` が 1 枚、2592x1944 |
| 4 | シャッターを 5 秒押し続け | 撮影は 1 枚のみ（連写しない） |
| 5 | シャッターを素早く連打 | 押下 1 回につき 1 枚、取りこぼし・重複なし |
| 6 | 稼働中に SW2 をショート/開放 | 待機中に割り込み即モード切替、復帰時に scheduler 再同期され連続撮影なし |
| 7 | SW1 ショート | 閲覧モードへ遷移、Wi-Fi/Web 従来どおり |
| 8 | SD 未挿入（#2） | LED 3 回点滅 + 5 秒再試行（従来どおり） |
| 9 | カメラ未接続（#2） | LED 5 回点滅 + 再初期化、その後復帰 |
| 10 | 日付跨ぎ（RTC を 23:59 に） | 翌日フォルダへ継続、タイムスタンプが RTC 基準 |
| 11 | 1 フォルダ上限到達 | `YYYYMMDD_02` へ自動分割（既存ロジック共通） |
| 12 | PC で保存 JPEG を確認 | 破損なし、解像度・品質がモード通り |

### 追加計測（必要時）
* `take_photo()` の前後に一時 `printf` を入れ、5MP での撮影〜保存完了時間を測定。
* 保存ファイルサイズが 512KB に達していないか確認（FIFO ガード超過の検証）。

---

## 8. 実装順序（各ステップでビルド可能・動作確認可能）

1. `app_config.h` にマクロ追加（既存挙動不変）
2. `cam_ov5642` に実行時解像度/品質設定を追加（コンパイル時既定で従来動作を維持しつつ切替動作を確認）
3. `mode_switch` を 3 モード + SW2 対応に拡張（シリアルログでモード遷移を確認）
4. `shutter_button` 新規追加 + `CMakeLists.txt` 更新（押下時にログだけ出す状態でデバウンス確認）
5. `main.c` の `take_photo()` 抽出リファクタ（**この時点でタイマー撮影の従来動作を回帰確認**）
6. `main.c` にモードディスパッチと `run_shutter_mode()` 追加（解像度切替込み）
7. 実機配線（GP20 / GP21）で §7 のケース表を実行、`SHUTTER_DEBOUNCE_MS`・品質を調整
8. README / `doc/TODO.md` 更新



