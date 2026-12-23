---
id: input-index
type: convention
tags: [input, index]
status: active
source_files: [src/mode_switch.h, src/shutter_button.h, src/serial_input.h]
---

# input ドメイン

物理スイッチによる動作モード切替、シャッターボタンの単写制御、および USB CDC シリアルコンソールからのコマンド入力仕様を管理する。

## ドキュメント一覧

- [mode-switch-selection-rule.md](mode-switch-selection-rule.md) — モード選択スイッチ（レベル式/トグル式）、優先順位、デバウンス、シリアル上書き協調
- [shutter-button-rule.md](shutter-button-rule.md) — 1 押し 1 撮影ルール、デバウンス・クールダウン・フラッシュ処理
- [serial-console-commands.md](serial-console-commands.md) — USB シリアルコマンド仕様、ドレイン上限、モード切替キー競合回避
