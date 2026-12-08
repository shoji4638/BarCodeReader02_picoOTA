# BarCodeReader02 Arduino版 プログラム仕様書（v1.0 案）

| 項目 | 内容 |
|---|---|
| 対象 | Raspberry Pi Pico 2 W + シリアルバーコード/QRリーダー + ILI9341 LCD |
| 開発環境 | Arduino IDE 2.x + **arduino-pico**（Earle F. Philhower 版）, C/C++ |
| 前提資料 | `SPEC_BarCodeReader02.md`（現行 MicroPython 版の解析）, `SPEC_Server_mysql_gateway.md`（サーバー解析） |
| ファームウェア版数 | **1000 から開始**（MicroPython 版の最終版 901 より大きくする） |
| 作成日 | 2026-12-08 |
| ブランチ | `beta01` |

---

## 0. 決定事項（2026-12-08 の打合せ結果）

| No | 項目 | 決定 |
|---|---|---|
| 1 | サーバー | `mysql_gateway.py` が受信している。サーバー側も変更してよい → 通信の取り決め v2（6章） |
| 2 | `Set_PROCESS` 等の設定コード | **サーバーへは送らない**。端末の中だけで処理する |
| 3 | OTA | 続ける。`.bin` は **GitHub Releases** に置く |
| 4 | LCD の文字 | こだわらない（見やすさを優先） |
| 5 | 設定 | Wi-Fi（SSID/PASS）とサーバーの IP/ポートを**FS 上の設定ファイル**に置き、変更できるようにする |
| 6 | 追加機能 | **Bluetooth キーボード機能**（9章） |

---

## 1. システム概要

```
                         ┌──────── Wi-Fi / TCP ────────▶ mysql_gateway (サーバー)
[バーコード/QRリーダー] ─UART─▶ [Pico 2 W] ┤
                         └──────── Bluetooth HID ─────▶ PC / タブレット（キーボード入力）
                               │
                               ├─ ILI9341 LCD 320x240（状態表示）
                               ├─ 状態LED x4 + 基板LED
                               ├─ LittleFS（設定ファイル / OTA 一時領域）
                               └─ USB シリアル（設定コンソール / ログ）
```

### 動作モード（設定 `mode`）

| mode | Wi-Fi 送信 | BT キーボード | 用途 |
|---|---|---|---|
| `wifi`（既定） | ○ | × | 現行と同じ。サーバーに登録する |
| `bt` | × | ○ | PC やタブレットのアプリに直接入力する（サーバーなし） |
| `both` | ○ | ○ | サーバーに登録しつつ、手元の PC にも入力する |

※ `bt` モードでも Wi-Fi が設定されていれば、起動時の OTA 確認だけは Wi-Fi で行う（`ota_enable=1` のとき）。

---

## 2. 開発環境・ビルド設定

| 項目 | 設定値 |
|---|---|
| ボードマネージャURL | `https://github.com/earlephilhower/arduino-pico/releases/download/global/package_rp2040_index.json` |
| ボード | Raspberry Pi Pico 2 W |
| Flash Size | **4MB（Sketch: 2MB, FS: 2MB）**を推奨。OTA では新しいファームを一旦 FS に保存するため、FS の空き容量が `.bin` のサイズ以上必要 |
| IP/Bluetooth Stack | **IPv4 + Bluetooth** |
| CPU Speed | 150MHz（既定） |
| USB Stack | Pico SDK（USB シリアルを設定コンソールに使う） |

### 使用ライブラリ

| 機能 | ライブラリ | 備考 |
|---|---|---|
| Wi-Fi | `WiFi.h`（arduino-pico 内蔵） | |
| TCP | `WiFiClient` | |
| HTTPS / OTA | `HTTPClient`, `WiFiClientSecure`, `HTTPUpdate`（内蔵） | |
| FS | `LittleFS.h`（内蔵） | |
| BT キーボード | `KeyboardBLE.h`（BLE） / `KeyboardBT.h`（Classic）（内蔵） | 10章参照 |
| LCD | `Adafruit_GFX` + `Adafruit_ILI9341` | ライブラリマネージャから導入 |
| JSON | `ArduinoJson` v7 | version.json の解析 |
| ウォッチドッグ | `rp2040.wdt_begin()`（内蔵） | |

---

## 3. ハードウェア（現行の配線を引き継ぐ）

| GPIO | 機能 | 備考 |
|---|---|---|
| GP6 / GP7 | SPI0 SCK / MOSI | LCD |
| GP13 / GP14 / GP15 | LCD CS / RST / DC | |
| GP16 / GP17 | **Serial1**（UART0）TX / RX | リーダー 9600bps 8N1 |
| GP20 | LED_ERROR | |
| GP21 | LED_NET（旧 LED_DB） | サーバー通信中 |
| GP22 | LED_CODE | 読取処理中 |
| GP26 | LED_WIFI | Wi-Fi 状態 |
| LED_BUILTIN | **BT 状態** | 点滅＝接続待ち, 点灯＝接続済み |
| GP8/10/11/12, GP0 | XPT2046 タッチ（SPI1） | v1.0 では使わない（将来メニュー用に予約） |

- SPI0 は **40MHz** にする（現行の 51.2MHz は規格を外れている）。画面にノイズが出る場合は 20MHz に下げる
- Serial1 の受信 FIFO を `Serial1.setFIFOSize(512)` で拡張し、通信中に読んだデータを取りこぼさないようにする

---

## 4. ファイル構成（LittleFS）

| パス | 内容 | 無いときの動作 |
|---|---|---|
| `/config.txt` | 動作設定（`key=value`） | 既定値で作成する |
| `/wifi.txt` | 接続候補 AP（`SSID,PASSWORD` を1行に1件） | 「Wi-Fi未設定」と表示し、設定コードの読取を待つ |
| `/ota/…` | OTA の一時領域（HTTPUpdate が使う） | — |

### 4.1 `/config.txt`

```ini
# BarCodeReader02 設定ファイル  (# から行末はコメント)
process_code=42            # 工程+ライン 2桁 (例: 1X=受入, 4X=コーター)
mode=wifi                  # wifi | bt | both
server_host=10.16.1.41     # サーバー IP またはホスト名
server_port=12345
connect_timeout_ms=3000    # TCP 接続のタイムアウト
reply_timeout_ms=15000     # 応答待ち（製番は Oracle 問合せがあるため長めにする）
bt_type=ble                # ble | classic
bt_name=BCR02-42           # BT デバイス名（空なら BCR02-<MAC下4桁>）
bt_layout=jis              # jis | us  ホスト側のキーボード配列
bt_suffix=enter            # enter | tab | none  入力後に送るキー
bt_append_process=0        # 1: BT 入力にも _<process_code> を付ける
bt_key_delay_ms=8          # キー入力の間隔
ota_enable=1
ota_url=https://github.com/shoji4638/BarCodeReader02_picoOTA/releases/latest/download/
setting_code_enable=1      # 0: 設定バーコードを受け付けない（いたずら対策）
```

- 知らないキーは無視し、警告をログに出す
- 値の検証: `process_code` は数字2桁、`server_port` は 1〜65535、`mode` などは列挙値のどれか。不正な値は既定値に戻して警告を出す

### 4.2 `/wifi.txt`（現行の `ssid_list.txt` と同じ形式）

```
Factory-AP-1,password1
Factory-AP-2,password2
```

- **最初の `,` で分ける**（パスワードに `,` を含めてもよい。SSID には `,` を使えない）
- 最大 8 件。起動時にスキャンし、登録済みの中で RSSI が最大の AP に接続する（現行と同じ）

> 注意: MicroPython と Arduino では FS の配置が異なるため、現行端末の `ssid_list.txt` / `config.txt` は引き継げない。初回の書込み後に 5章の方法で設定し直す。

---

## 5. 設定の変更方法

FS 上のファイルは次の3通りで書き換えられる。どれで変更しても `/config.txt`・`/wifi.txt` に保存され、**再起動せずに反映される**（Wi-Fi・サーバー・BT の設定は該当機能を再初期化する）。

### 5.1 設定バーコード / QR コード（現場での変更）

読み取ったデータの先頭が `Set_` または `WIFI:` のときは設定コードとして扱い、**サーバーにも BT にも送らない**。

| コード | 動作 | 例 |
|---|---|---|
| `Set_PROCESS_XX` | 工程コードを変更（現行と互換） | `Set_PROCESS_42` |
| `Set_MODE_WIFI` / `_BT` / `_BOTH` | 動作モードを変更 | |
| `Set_SERVER_<ip>_<port>` | サーバーを変更 | `Set_SERVER_10.16.1.41_12345` |
| `WIFI:S:<ssid>;T:WPA;P:<pass>;;` | Wi-Fi を追加（同じ SSID があれば上書き） | スマホの「Wi-Fi共有QR」と同じ標準形式。`\;` `\,` `\:` `\\` のエスケープに対応 |
| `Set_WIFI_CLEAR` | Wi-Fi 設定をすべて削除 | |
| `Set_BT_UNPAIR` | BT のペアリング情報を消去 | |
| `Set_OTA` | 今すぐ OTA 確認 | |
| `Set_INFO` | 設定内容を画面に表示（パスワードは `****`） | |
| `Set_REBOOT` | 再起動 | |

- 処理後、画面に「設定変更: …」を緑で3秒表示する。不正な形式なら赤で「設定エラー」
- `setting_code_enable=0` のときは、上記のコードも通常データとして扱う

### 5.2 USB シリアルコンソール（115200bps, 保守用）

| コマンド | 動作 |
|---|---|
| `help` | コマンド一覧 |
| `show` | 全設定を表示（パスワードは伏字） |
| `set <key> <value>` | `/config.txt` の値を変更 |
| `wifi list` / `wifi add <ssid> <pass>` / `wifi del <n>` | Wi-Fi 設定の操作 |
| `cat <file>` / `rm <file>` | ファイルの表示・削除 |
| `ota` / `reboot` | OTA 確認 / 再起動 |
| `scan <text>` | バーコードを読んだときと同じ処理を行う（試験用） |

### 5.3 Arduino IDE の LittleFS アップロード

`data/` フォルダに `config.txt` / `wifi.txt` を置き、「Pico LittleFS Data Upload」で書き込む（初回の量産設定用）。

---

## 6. 通信の取り決め（v2）

| 項目 | 内容 |
|---|---|
| 方式 | TCP。1件ごとに 接続 → 送信 → 応答受信 → 切断 |
| 送信 | `<バーコード>_<process_code>\n`（UTF-8, LF 終端） 例: `10398538_0_42\n` |
| 応答 | 1行（`8` / `9` / `E1` / `E2` / `E9`）。詳細は `SPEC_Server_mysql_gateway.md` 5.1 |
| タイムアウト | 接続 `connect_timeout_ms`、応答 `reply_timeout_ms` |
| 互換性 | 現行サーバーでも動く（LF は strip され、`8`/`9` が返る） |

### 応答と表示

| 結果 | 表示（結果欄） | LED |
|---|---|---|
| `8` | 緑「OK 製番 (xxx ms)」 | — |
| `9` | 緑「OK (xxx ms)」 | — |
| `E2` | 黄「受注データなし」 | — |
| `E1` / `E9` / その他 | 赤「NG サーバー応答 Ex」 | ERROR 点灯 3秒 |
| 接続失敗 | 赤「NG 接続できません」 | ERROR 点灯 3秒 |
| 応答なし | 赤「NG 応答なし」 | ERROR 点灯 3秒 |

- **失敗しても止まらない**（現行の `sys.exit` は廃止）。次の読取をそのまま受け付ける
- 再送はしない（サーバー側で受信時刻を記録しているため、後から送ると時刻がずれる）。作業者に再読取してもらう

---

## 7. ソフトウェア構成

### 7.1 ファイル分割

```
BarCodeReader02/
├── BarCodeReader02.ino   … setup()/loop()・状態遷移
├── Version.h             … FW_VERSION (1000〜)
├── Pins.h                … ピン定義
├── AppConfig.{h,cpp}     … /config.txt, /wifi.txt の読み書きと検証
├── SettingCode.{h,cpp}   … Set_～ / WIFI: の解析と実行
├── Console.{h,cpp}       … USB シリアルコンソール
├── NetManager.{h,cpp}    … 最良 AP の選択・接続・再接続・RSSI
├── Sender.{h,cpp}        … TCP 送受信（v2 の取り決め）
├── BtKeyboard.{h,cpp}    … BLE/Classic HID、JIS/US 配列の変換
├── Scanner.{h,cpp}       … Serial1 の受信・行への切出し・読取待ち行列
├── Ui.{h,cpp}            … LCD の画面構成
├── Leds.{h,cpp}          … LED（点滅は millis() で管理し、処理を止めない）
└── OtaUpdater.{h,cpp}    … version.json の取得・比較・HTTPUpdate
```

### 7.2 状態遷移

```mermaid
stateDiagram-v2
    [*] --> BOOT
    BOOT --> LOAD_CONFIG : LCD/LED/FS 初期化
    LOAD_CONFIG --> NET_CONNECT : Wi-Fi 設定あり
    LOAD_CONFIG --> READY : Wi-Fi 設定なし（設定コード待ち）
    NET_CONNECT --> OTA_CHECK : 接続成功
    NET_CONNECT --> READY : 30秒で失敗（再接続はバックグラウンド）
    OTA_CHECK --> UPDATING : 新しい版あり
    OTA_CHECK --> READY : 最新 / 確認失敗
    UPDATING --> [*] : 書込み完了 → 再起動
    READY --> PROCESS : 1件読取
    PROCESS --> READY : 送信・入力完了 / エラー表示
```

### 7.3 1件の読取処理

1. **受信**: Serial1 から1文字ずつ読み、`CR` か `LF` で1件とする。区切りが来なくても**受信が 50ms 途切れたら**1件とする（リーダー側の設定違いに備える）。前後の空白・制御文字を除き、最大 128 文字
2. **振り分け**: 先頭が `Set_` か `WIFI:` なら設定コードとして処理（5.1）して終わる
3. **表示**: 読み取ったコードを大きく表示し、LED_CODE を点灯
4. **BT 入力**（mode が `bt`/`both`）: コード（`bt_append_process=1` なら `_<process_code>` 付き）と `bt_suffix` のキーを送る。BT が未接続なら黄「BT未接続」と表示して飛ばす
5. **サーバー送信**（mode が `wifi`/`both`）: 6章の手順
6. 結果を表示し、LED を戻す
7. 処理中に次の読取があれば、最大 8 件まで待ち行列に入れて順に処理する

### 7.4 Wi-Fi 監視（現行の 10秒ごとのスキャンを廃止）

- 1秒ごとに `WiFi.status()` を確認し、5秒ごとに `WiFi.RSSI()` で電波の強さを表示する（**スキャンしないので通信が途切れない**）
- 切断したら、再スキャンして最良の AP に再接続する。間隔は 5秒 → 10秒 → 30秒 → 60秒と延ばす
- **10分間つながらなければ再起動する**（現行は5秒で即リセットしていたが、何度も再起動を繰り返さないようにする）
- ウォッチドッグ 8秒。`loop()` が止まったら自動で再起動する

---

## 8. 画面（320x240 横向き, Adafruit GFX 標準フォント）

```
┌──────────────────────────────────────────┐
│ L42  WIFI  ▂▄▆ -55dBm   BT●   v1000       │ ← ステータス行 (文字サイズ1〜2, 毎秒更新)
├──────────────────────────────────────────┤
│                                          │
│   10398538_0                             │ ← 最後に読んだコード (文字サイズ3, 最大16文字/行で折返し)
│                                          │
├──────────────────────────────────────────┤
│ ███  OK 製番   312ms  ███                 │ ← 結果欄 (背景色: 緑/黄/赤, 文字サイズ3)
├──────────────────────────────────────────┤
│ SV 10.16.1.41:12345   AP Factory-AP-1    │ ← 補助情報 (文字サイズ1)
└──────────────────────────────────────────┘
```

- 漢字は使わない（標準フォントは ASCII のみ）。実際の表示は「OK SEIBAN」「NO ORDER」等の英字。日本語が必要になったら別途フォントを検討する
- RSSI の色は現行と同じ（> -50 緑, > -60 青, > -70 黄, それ以下 赤）
- 起動中は、手順ごとの進み具合（FS → Wi-Fi スキャン → 接続 → OTA）を1行ずつ表示する

---

## 9. LED

| LED | 消灯 | 点灯 | 点滅 |
|---|---|---|---|
| LED_WIFI (GP26) | 未設定 / bt モード | 接続済み | 接続中・再接続中（2Hz） |
| LED_CODE (GP22) | 待機 | 読取処理中 | — |
| LED_NET (GP21) | 待機 | サーバーと通信中 | — |
| LED_ERROR (GP20) | 正常 | エラー（3秒） | OTA 失敗・設定ファイル異常（1Hz, 10秒） |
| LED_BUILTIN | BT 無効 | BT 接続済み | ペアリング待ち（1Hz） |

---

## 10. Bluetooth キーボード機能

### 10.1 概要

Pico 2 W（CYW43439）を **Bluetooth の HID キーボード**として PC やタブレットとペアリングし、読み取ったバーコードを**キー入力として送る**。受け側は Excel・Web フォーム・業務アプリなど、キーボード入力を受け付けるものなら何でもよい（専用ドライバは不要）。

### 10.2 仕様

| 項目 | 仕様 |
|---|---|
| 方式 | `bt_type=ble`（BLE HID, 既定）/ `classic`（Bluetooth Classic HID） |
| 対応ホスト | BLE: Windows 10/11, iPadOS/iOS, Android, macOS。Classic: 古い PC など BLE HID を使えない機器 |
| デバイス名 | `bt_name`（既定 `BCR02-<MAC下4桁>`） |
| ペアリング | 起動すると接続待ちになる。ホスト側の Bluetooth 設定からデバイス名を選んで接続する。ペアリング情報は保存され、次回からは自動で再接続する |
| ペアリング解除 | `Set_BT_UNPAIR` またはコンソールで `bt unpair` |
| 入力内容 | コード（`bt_append_process=1` なら `_<process_code>` 付き）+ `bt_suffix`（Enter / Tab / なし） |
| 入力できる文字 | ASCII 0x20〜0x7E。それ以外の文字（漢字など）は入力せず、画面に警告を出す |
| 入力速度 | 1文字ごとに `bt_key_delay_ms`（既定 8ms）の間隔を空ける（取りこぼすホスト向け） |
| Wi-Fi との同時使用 | CYW43439 は Wi-Fi と BT の同時動作に対応している（`both` モード） |

### 10.3 キーボード配列（重要）

HID キーボードが送るのは「文字」ではなく「キーの位置（キーコード）」なので、**ホスト側の配列設定によって記号が変わる**。

| 文字 | US 配列での押し方 | JIS 配列での押し方 |
|---|---|---|
| `_` | Shift + `-` | Shift + `ろ` (キーコード 0x87) |
| `@` | Shift + `2` | `@` (0x2F) |
| `:` | Shift + `;` | `:` (0x34) |
| `"` | Shift + `'` | Shift + `2` |

- 製番に `_` が含まれるため、**日本語環境の PC（JIS 配列）向けに `bt_layout=jis` を既定にする**
- arduino-pico の標準の配列テーブルには JIS がないため、**ASCII→JIS キーコードの変換表を自作し**、HID レポートを直接送る（`BtKeyboard.cpp`）
- 試験用コード: `Set_BT_TEST`（`!"#$%&'()=~|-^\@[;:],./_` と英数字を入力し、ホスト側の配列と合っているか確認する）

### 10.4 制約・注意

- BLE HID は1台のホストとだけ接続する
- iPad では、BT キーボードを接続するとソフトウェアキーボードが出なくなる（iPadOS の仕様）
- Wi-Fi と BT を同時に使うとアンテナを共有するため、Wi-Fi の通信速度がやや落ちる（1件数十バイトなので実用上の影響はない）

---

## 11. OTA（GitHub Releases）

### 11.1 仕組み

```mermaid
sequenceDiagram
    participant P as Pico
    participant G as GitHub Releases (latest)
    P->>G: GET <ota_url>version.json（HTTPS, リダイレクトに従う）
    G-->>P: {"version":1001,"bin":"BarCodeReader02.ino.bin","size":812345}
    alt version > FW_VERSION かつ FS の空きが十分
        P->>G: GET <ota_url>BarCodeReader02.ino.bin
        G-->>P: バイナリ
        Note over P: HTTPUpdate: FS に保存 → 再起動時に書換え
        P->>P: 再起動（新しい版で起動）
    else
        Note over P: 今の版のまま運用を続ける
    end
```

| 項目 | 仕様 |
|---|---|
| 確認するタイミング | 起動時 / `Set_OTA` / コンソールの `ota` |
| URL | `https://github.com/shoji4638/BarCodeReader02_picoOTA/releases/latest/download/version.json`（「latest」なので、URL を変えずに常に最新の Release を参照できる） |
| 版数の比較 | `version.json` の `version`（整数）とファーム内の `FW_VERSION` を比べる |
| 失敗したとき | ダウンロードや検証が失敗したら更新せず、今の版で起動を続ける（LED_ERROR を点滅） |
| HTTPS | v1.0 は `WiFiClientSecure::setInsecure()`（証明書を検証しない）。将来、ルート CA を組み込む |
| 前提 | リポジトリが public であること（2026-12-08 時点で public を確認済み。private にするとトークンが必要になる） |

### 11.2 リリース手順

1. `Version.h` の `FW_VERSION` を上げる（例: 1001）
2. Arduino IDE の「スケッチ → コンパイルしたバイナリを出力」で `.bin` を作る
3. `version.json` を作る（`version`, `bin`, `size`）
4. GitHub で Release（タグ `v1001`）を作り、`.bin` と `version.json` を添付する
5. 「Latest」にすると、各端末が次の起動時に更新する

### 11.3 MicroPython 版からの移行（注意）

- 今動いている MicroPython 版の端末は、`main` ブランチの `version.json` と `main.py` を見て OTA 更新している。**MicroPython の OTA では Arduino の `.bin` を書き込めない**ため、移行は端末ごとに **USB で UF2 を書き込む**（BOOTSEL ボタンを押しながら USB を挿す）
- 移行が終わるまでは、**`main` ブランチの `main.py` / `version.json` を変更・削除しない**（変更すると、旧端末が意図しない更新をしてしまう）
- Arduino 版の開発は `beta01` で進め、OTA の配布は Releases に分ける

---

## 12. エラー処理の方針

| 場面 | 現行（MicroPython） | Arduino 版 |
|---|---|---|
| 設定ファイルがない・壊れている | 起動停止 | 既定値で作成し、警告を表示 |
| 登録済みの AP が見つからない | KeyError で停止 | 「AP なし」と表示し、バックオフしながら再スキャン |
| サーバーにつながらない・応答がない | `sys.exit` で停止 | 赤で表示し、次の読取を受け付ける |
| Wi-Fi 切断 | 5秒後に即リセット（実際は NameError で失敗） | バックオフで再接続し、10分続いたら再起動 |
| OTA 失敗 | 停止 | 今の版で起動を続ける |
| 処理が固まった | — | ウォッチドッグ（8秒）で再起動 |

---

## 13. 開発ステップ（案）

| Step | 内容 | 確認方法 |
|---|---|---|
| 1 | 骨組み・ピン定義・LED・LCD の表示 | 画面に何か表示され、LED が順に点灯する |
| 2 | LittleFS の設定読書き・USB コンソール | `show` / `set` / `wifi add` が使える |
| 3 | Wi-Fi（最良 AP の選択・再接続・RSSI 表示） | AP の電源を落として再接続を確認 |
| 4 | Serial1 の受信・設定コード | `Set_PROCESS_42` と `WIFI:` の QR を読む |
| 5 | TCP 送信（v2 の取り決め）＋ 現行サーバーとの接続試験 | task_file に登録される |
| 6 | サーバー改修（スレッド化・応答コード・バインド変数） | 複数台を同時に読んでも詰まらない |
| 7 | BT キーボード（BLE / JIS） | Windows のメモ帳に `10398538_0` と正しく入力される |
| 8 | OTA（Releases） | v1000 → v1001 に自動で更新される |
| 9 | ウォッチドッグ・連続運転試験 | 24時間の連続運転 |

---

## 14. 未決事項

1. BT 入力を Enter で終えるか Tab で終えるか（既定は Enter。受け側のアプリによる）
2. BT モードで、どの PC・アプリに入力するか（入力先によって配列や suffix の既定値を決める）
3. サーバー（mysql_gateway.py）をこのリポジトリで管理するか（`server/` に置くことを推奨）
