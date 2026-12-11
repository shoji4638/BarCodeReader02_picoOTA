# 変更履歴（BarCodeReader02 Arduino 版）

版数は `BarCodeReader02/Version.h` の `FW_VERSION`。新しいものを上に追加する。
MicroPython 版（〜Ver.901）の履歴は git log（main ブランチ）を参照。

## v1000 step3 — 2026-12-11（ブランチ ArduinoIDE）

開発ステップ3：Wi-Fi。

- NetManager（新規）: 非同期スキャン → 登録済み SSID の中で RSSI 最大の BSSID に接続 → DHCP 待ち（止めない）
  - 失敗したら次の候補、尽きたら 5 → 10 → 30 → 60秒 待ってやり直し。切断は1秒ごとの確認で検出
  - 接続中はスキャンしない。RSSI は 5秒ごと。10分つながらなければ再起動（AP 未登録時は除く）
  - join は arduino-pico の仕様で最大 5秒止まるため、タイムアウトを 5秒（ウォッチドッグ 8秒未満）にした
  - ステルス AP は、見える候補が無いときだけ試す。暗号化なしの AP に対応。ホスト名 `bcr02-<工程>`
- .ino: 起動時に最大 30秒待つ（つながらなくても先へ進む）。ステータス行の電波表示・補助欄の `AP <SSID>` /
  `AP retry Ns`・LED1（緑：点灯=接続, 点滅=接続中）。AP 一覧が変わるとすぐやり直す。ウォッチドッグは Wi-Fi の前から有効
- Console: `wifi status` / `wifi scan` / `wifi reconnect`
- 情報ページ: Wi-Fi の状態・SSID・RSSI・ch・IP・最後のエラー
- 確認: BOARD_REV=100 / 0 の両方で警告なしでビルド（プログラム 474KB = 22%）。**実機での確認はまだ**

## v1000 step2（FS 転送）— 2026-12-11（ブランチ ArduinoIDE）

- `fs_sample/config.txt`・`fs_sample/wifi.txt`：設定ファイルのサンプル（説明コメント付き。wifi はダミー）
- Console: `put <file>` を追加。USB シリアルでファイルを受け取り、安全に保存（.tmp → rename）。
  設定ファイルならすぐ読み直して反映。ドット詰め・.abort・60秒で中止・16KB 上限
- `tools/bcr_fs.py`（新規）：PC から put で送る Python ツール（Pico の自動検出、BOM・改行の正規化、putdir, cmd）
- `.gitignore`：スケッチの `data/`（本物のパスワード入り）を除外、`fs_sample/*.txt` は追跡
- README 4.5・仕様書 5.2/5.3 に転送方法（ツール / Arduino IDE LittleFS Upload / 貼り付け）
- 確認: ビルド警告なし。ツールは本体の取り決めをまねた疑似ポートで試験（BOM・CRLF・ドット詰め・サンプルが1バイトも変わらず届く）。**実機での確認はまだ**

## v1000 step2 — 2026-12-11（ブランチ ArduinoIDE）

開発ステップ2：LittleFS の設定ファイル・USB シリアルコンソール・押しボタンの役割。

- AppConfig（新規）: `/config.txt`（key=value, 15項目）と `/wifi.txt`（SSID,PASSWORD, 最大8件）の読書き
  - 起動時に FS をマウント（壊れていれば初期化して `FORMAT` と表示）。設定が無ければ既定値で作る
  - 値ごとに検証（数値の範囲・列挙値・文字数・URL の形）。不正な行は警告を出して既定値を使う
  - 足りないキーは既定値でファイルに書き足す（版が上がってキーが増えたとき用）
  - 保存は `.tmp` に書いてから rename（書込み中の電源断で設定が消えない）
  - `lcd_backlight`（10〜100%）を追加
- Console（新規）: 1行入力のコンソール。help / show / keys / get / set / defaults / wifi list|add|del|clear /
  ls / df / cat / rm / format / info / demo / led / lcd / bl / reboot。`set` はすぐ画面・明るさに反映。
  パスワードは表示時に伏字。ステップ1の1文字コマンドは廃止
- 押しボタンの役割を決定: SW2=情報ページ / SW3=BT 試験（ステップ7で実装）/ SW4=明るさ（保存）/ SW5 長押し=再起動
- Ui: 情報ページ（題名＋11行）。表示中に来た運用画面の変化は覚えておき、戻るときに描く
- 起動画面に FS / Config / WiFi list の結果を表示。運用画面は設定の値（工程・サーバー・AP）を表示し、デモは `demo on` のときだけ
- LED の色を記録: LED1 緑=WIFI / LED2 黄=CODE / LED3 青=NET / LED4 赤=ERROR（Pins.h・仕様書）
- 仕様書: 4.1（lcd_backlight・保存方式）、5.2（コンソール）、8（情報ページ）、9（LED の色）、13、14（決定事項）を更新
- 確認: BOARD_REV=100 / 0 の両方で警告なしでビルド（プログラム 440KB = 21%）。**実機での確認はまだ**

## v1000 step1（基板 V1.00 対応）— 2026-12-11（ブランチ ArduinoIDE）

回路図 `hardware/BarCode_Reader_V100.pdf`（Rev V1.00, 2026-01-20）に合わせてピン配置を作り直した。

- Pins.h: `BOARD_REV`（100=基板 V1.00〈既定〉/ 0=ブレッドボード試作）で配線を切り替えるようにした
  - LED1〜LED4 = GP1〜GP4（WIFI / CODE / NET / ERROR の順。試作は GP26/22/21/20）
  - LCD バックライト GP9、押しボタン SW2〜SW5 = GP21/22/26/27、SD_CS GP5 を追加
  - LCD の MISO は未接続なので、SPI0 の RX は割り当てない（`NOPIN`）。前版で逃がした GP4 は LED4 になったため
- Ui: バックライトの制御（初期化中は消灯 → 点灯、PWM 20kHz で 0〜100%）。
  SPI1 を共用するタッチ（GP12）・SD（GP5）の CS を起動時に High（非選択）にする
- Buttons（新規）: SW2〜SW5。内部プルアップ、デバウンス 20ms、押した瞬間・長押し（1.5秒）を1回だけ通知
- .ino: 押しボタンに確認用の仮の動作（SW2=デモ次へ, SW3=デモ ON/OFF, SW4=LED テスト, SW5=明るさ）、
  シリアルコマンド `b`（明るさ）、起動画面に基板の版を表示
- 仕様書 3章を回路図に合わせて書き直し（GPIO 表、周辺回路メモ、試作からの変更点）
- hardware/ に回路図（PDF・KiCad）を追加
- 確認: BOARD_REV=100 / 0 の両方で警告なしでビルド（プログラム 397KB = 18%）。**実機での確認はまだ**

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
