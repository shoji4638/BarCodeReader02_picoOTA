# BarCodeReader02（Arduino 版）スケッチ

Raspberry Pi Pico 2 W ＋ シリアルバーコードリーダー ＋ ILI9341 LCD。
基板は **BarCodeReader_ILI9341_2.4/2.8inch Rev V1.00**（回路図 `../hardware/BarCode_Reader_V100.pdf`）。
ブレッドボード試作（MicroPython 版の配線）で動かすときは、`Pins.h` の `BOARD_REV` を `0` にする。
仕様書は `../docs/SPEC_Arduino_BarCodeReader02.md`、変更履歴は `../CHANGELOG.md`。

## 1. 開発環境の準備（初回のみ）

1. Arduino IDE 2.x の「ファイル → 基本設定 → 追加のボードマネージャのURL」に次を追加
   `https://github.com/earlephilhower/arduino-pico/releases/download/global/package_rp2040_index.json`
2. 「ボードマネージャ」で **Raspberry Pi Pico/RP2040/RP2350**（Earle F. Philhower 版, 6.5.0 で確認）をインストール
3. 「ライブラリマネージャ」で **Adafruit ILI9341** をインストール（Adafruit GFX Library・Adafruit BusIO も一緒に入れる）

## 2. ボード設定（ツール メニュー）

| 項目 | 設定 |
|---|---|
| ボード | Raspberry Pi Pico 2W |
| Flash Size | 4MB (Sketch: 2MB, FS: 2MB) |
| IP/Bluetooth Stack | IPv4 + Bluetooth |
| CPU Speed | 150MHz（既定のまま） |

## 3. 書き込み

- 初回（MicroPython が入っている基板）: **BOOTSEL ボタンを押しながら USB を挿し**、Arduino IDE の書込み（ポートは「UF2 Board」）
  または、エクスポートした `BarCodeReader02.ino.uf2` を、現れた `RP2350` ドライブにコピーする
- 2回目以降: そのまま Arduino IDE の書込み

> MicroPython 版の `config.txt` / `ssid_list.txt` は引き継がれない（設定はステップ2以降で入れ直す）。

## 4. 開発ステップ1（骨組み・LCD・LED）の確認方法

電源を入れると、次の順に動けば OK。

| 順 | 動き | 確かめること |
|---|---|---|
| 1 | LED が 1個ずつ点灯（LED1 → LED2 → LED3 → LED4 → Pico の基板LED）→ 全点灯 → 全消灯 | 5個とも点く。順番が違えば知らせてください |
| 2 | バックライトが点き、LCD が 赤 → 緑 → 青 → 白 → 黒 | 色が正しい（赤と青が逆なら知らせてください）。上下が逆なら `Pins.h` の `LCD_ROTATION` を 3 に |
| 3 | 起動画面（題名・版数・LED OK / LCD OK / Board V1.00 / 残りは SKIP） | 文字が読める |
| 4 | 運用画面のデモ（3秒ごとに 6種類を繰り返す） | 下表 |

| デモ | ステータス行 | コード欄 | 結果欄 | LED |
|---|---|---|---|---|
| 0 | WiFi 緑 -48 / BT● | 10398538_0 | 緑 OK SEIBAN | CODE・NET が短く点灯、WiFi・基板LED 点灯 |
| 1 | WiFi 青 -58 | 123456_ABCD | 緑 OK | CODE・NET が短く点灯 |
| 2 | WiFi 黄 -66 / BT○ | 10403230_0 | 黄 NO ORDER | 基板LED 点滅（1Hz） |
| 3 | WiFi ...（黄） | 019_Break_end | 赤 NG CONNECT | WiFi 点滅（2Hz）、ERROR 3秒点灯 |
| 4 | WiFi 赤 -75 / BT - | Set_PROCESS_42 | 紺 SET PROCESS=42 | WiFi 点灯、基板LED 消灯 |
| 5 | WiFi -- | 長いコード（3行で折返し、末尾 ~） | 赤 NG SERVER E9 (long text)（小さい文字） | ERROR 3秒点滅 |

### 押しボタン（基板 V1.00。確認用の仮の動作）

| ボタン | 押す | 長押し（1.5秒） |
|---|---|---|
| SW2 (GP21) | デモを次へ | 補助情報欄に「SW2 long press」 |
| SW3 (GP22) | デモの自動切替 ON/OFF | 同上 |
| SW4 (GP26) | LED の順次点灯 | 同上 |
| SW5 (GP27) | バックライト 100 → 50 → 20 % | 同上 |

押すと USB シリアルにも `SW2 pressed` などと出る。1回押して1回だけ反応すれば、チャタリング除去も OK。

### USB シリアル（115200bps）のコマンド

| キー | 動作 |
|---|---|
| `h` | ヘルプ |
| `d` | デモの自動切替 ON/OFF |
| `n` | デモを1つ進める |
| `l` | LED の順次点灯をもう一度 |
| `c` | LCD の色テストをもう一度 |
| `b` | バックライト 100 → 50 → 20 % |
| `r` | 再起動 |

## 5. ファイル構成

| ファイル | 内容 |
|---|---|
| `BarCodeReader02.ino` | setup()/loop()・状態遷移（ステップ1はデモ表示） |
| `Version.h` | 版数（FW_VERSION = 1000〜） |
| `Pins.h` | ピン定義（基板 V1.00 / 試作を `BOARD_REV` で切替）・LCD の SPI 速度と向き |
| `Buttons.{h,cpp}` | 押しボタン SW2〜SW5（デバウンス 20ms、押した瞬間・長押しを1回だけ通知） |
| `Leds.{h,cpp}` | 状態 LED（点灯・点滅・一定時間点灯を millis() で管理） |
| `Ui.{h,cpp}` | LCD の画面（起動画面・運用画面。変わった欄だけ描き直す）・バックライト |

以降のステップで AppConfig / Console / NetManager / Sender / Scanner / BtKeyboard / OtaUpdater を追加する（仕様書 7.1）。
