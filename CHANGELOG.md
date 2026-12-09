# 変更履歴（BarCodeReader02 Arduino 版）

版数は `BarCodeReader02/Version.h` の `FW_VERSION`。新しいものを上に追加する。
MicroPython 版（〜Ver.901）の履歴は git log（main ブランチ）を参照。

## v1000 step1 — 2026-12-09（ブランチ ArduinoIDE）

開発ステップ1：骨組み・LCD・LED。

- スケッチ `BarCodeReader02/` を新設（Version.h / Pins.h / Leds / Ui / BarCodeReader02.ino）
- Pins.h: MicroPython 版の配線を引継ぎ。LCD の SPI0 は 40MHz（旧 51.2MHz は規格外）。
  SPI0 の MISO を既定の GP16 から GP4 へ移した（GP16 は UART0 TX と重なるため。LCD からは読まない）
- Leds: 4個の状態 LED ＋ 基板 LED（BT 用）。点灯・点滅・一定時間点灯・一定時間点滅を millis() で管理し、
  処理を止めない。起動時の順次点灯テスト
- Ui: 仕様書 8章の画面（ステータス行／コード欄／結果欄／補助情報）。表示内容を覚えておき、変わった欄だけ描き直す。
  起動画面（手順ごとに OK/NG/SKIP）、色テスト。文字は Adafruit GFX 標準フォント（ASCII）
- BarCodeReader02.ino: 状態遷移の枠、ウォッチドッグ 8秒、USB シリアルのコマンド（h/d/n/l/c/r）、
  運用画面のデモ表示（6種類を3秒ごと）
- 確認: arduino-cli 1.3.1 ＋ arduino-pico 6.5.0（rpipico2w, Flash 4MB/FS 2MB, IPv4+Bluetooth）で
  警告なしでビルドできることを確認（プログラム 395KB = 18%, RAM 88KB = 16%）。**実機での確認はまだ**
