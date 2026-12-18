# BarCodeReader02 Arduino版 プログラム仕様書（v1.0 案）

| 項目 | 内容 |
|---|---|
| 対象 | Raspberry Pi Pico 2 W + シリアルバーコード/QRリーダー + ILI9341 LCD |
| 開発環境 | Arduino IDE 2.x + **arduino-pico**（Earle F. Philhower 版）, C/C++ |
| 前提資料 | `SPEC_BarCodeReader02.md`（現行 MicroPython 版の解析）, `SPEC_Server_mysql_gateway.md`（サーバー解析） |
| ファームウェア版数 | **1000 から開始**（MicroPython 版の最終版 901 より大きくする） |
| 作成日 | 2026-12-08 |
| ブランチ | 仕様書 `beta01` / 開発 `ArduinoIDE` |

---

## 0. 決定事項（2026-12-08 の打合せ結果）

| No | 項目 | 決定 |
|---|---|---|
| 1 | サーバー | `mysql_gateway.py` が受信している。サーバー側も変更してよい → 通信の取り決め v2（6章）。**改修は `shoji4638/kadoma_seisan` の `barcode_v2` ブランチ（v1.04）で実施済み** |
| 2 | `Set_PROCESS` 等の設定コード | **サーバーへは送らない**。端末の中だけで処理する |
| 3 | OTA | 続ける。`.bin` は **GitHub Releases** に置く |
| 4 | LCD の文字 | こだわらない（見やすさを優先） |
| 5 | 設定 | Wi-Fi（SSID/PASS）とサーバーの IP/ポートを**FS 上の設定ファイル**に置き、変更できるようにする |
| 6 | 追加機能 | **Bluetooth キーボード機能**（10章）。近くの PC にキーボードとして接続し、**サーバーへの送信が終わったらブラウザを更新する（F5 または Ctrl+R）** |
| 7 | サーバーのプログラム | 別リポジトリ `shoji4638/kadoma_seisan` で管理（`work/mysql_gateway.py`） |

---

## 1. システム概要

```
                         ┌──────── Wi-Fi / TCP ────────▶ mysql_gateway (サーバー)
[バーコード/QRリーダー] ─UART─▶ [Pico 2 W] ┤
                         └──────── Bluetooth HID ─────▶ ライン脇の PC（ブラウザ更新 F5 / Ctrl+R）
                               │
                               ├─ ILI9341 LCD 320x240（状態表示）
                               ├─ 状態LED x4 + 基板LED
                               ├─ LittleFS（設定ファイル / OTA 一時領域）
                               └─ USB シリアル（設定コンソール / ログ）
```

### Bluetooth の役割

Wi-Fi でのサーバー送信は常に行う。Bluetooth（`bt_enable=1`）は、ライン脇の PC に
**キーボードとして接続し、サーバーの登録が終わったらブラウザの更新キー（F5 / Ctrl+R）を送る**ためだけに使う。
PC のブラウザで開いている画面（乾燥炉履歴 `line_detail.php` など。自動更新は5分ごと）に、読んだ結果がすぐ出る。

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

## 3. ハードウェア（基板 V1.00）

基板: **BarCodeReader_ILI9341_2.4/2.8inch Rev V1.00**（2026-01-20, EMANAK）
回路図: `hardware/BarCode_Reader_V100.pdf` / `hardware/BarCode_Reader_V100.kicad_sch`
ソフトのピン定義: `BarCodeReader02/Pins.h`（`BOARD_REV=100`。`0` にするとブレッドボード試作＝MicroPython 版の配線）

### 3.1 GPIO 割り当て

| GPIO | ネット名 | 機能 | ソフトでの名前 | 備考 |
|---|---|---|---|---|
| GP0 | T_IRQ | タッチ割込み | `PIN_T_IRQ` | v1.0 では使わない |
| GP1 | LED1 (D1) | 状態 LED（緑） | `PIN_LED_WIFI` | Wi-Fi 状態 |
| GP2 | LED2 (D2) | 状態 LED（黄） | `PIN_LED_CODE` | 読取処理中 |
| GP3 | LED3 (D3) | 状態 LED（青） | `PIN_LED_NET` | サーバー通信中 |
| GP4 | LED4 (D4) | 状態 LED（赤） | `PIN_LED_ERROR` | エラー |
| GP5 | SD_CS | SD カード CS | `PIN_SD_CS` | v1.0 では使わない（起動時に High） |
| GP6 | LCD_SCK | SPI0 SCK | `PIN_LCD_SCK` | |
| GP7 | LCD_SDI | SPI0 TX (MOSI) | `PIN_LCD_MOSI` | |
| GP8 | T_DO | SPI1 RX (MISO) | `PIN_T_MISO` | タッチと SD で共用 |
| GP9 | LCD_LED | バックライト | `PIN_LCD_BL` | **High で点灯、PWM で明るさ調整**（新規） |
| GP10 | T_CLK | SPI1 SCK | `PIN_T_SCK` | タッチと SD で共用 |
| GP11 | T_DIN | SPI1 TX (MOSI) | `PIN_T_MOSI` | タッチと SD で共用 |
| GP12 | T_CS | タッチ CS | `PIN_T_CS` | v1.0 では使わない（起動時に High） |
| GP13 | LCD_CS | LCD CS | `PIN_LCD_CS` | |
| GP14 | LCD_RESET | LCD リセット | `PIN_LCD_RST` | |
| GP15 | LCD_DC | LCD D/C | `PIN_LCD_DC` | |
| GP16 | TX_OUT | **Serial1**（UART0）TX | `PIN_SCAN_TX` | BSS138(Q1) でレベル変換 → J1 |
| GP17 | RX_IN | **Serial1**（UART0）RX | `PIN_SCAN_RX` | J1 → BSS138(Q2) → 9600bps 8N1 |
| GP18 | — | TP5 | — | 空き（試験用） |
| GP19 | — | TP6 | — | 空き（試験用） |
| GP20 | — | TP7 | — | 空き（試験用） |
| GP21 | — | SW2 | `PIN_BTN1` | 押すと GND（内部プルアップ）。**情報ページ** |
| GP22 | — | SW3 | `PIN_BTN2` | 同上。**BT 試験**（更新キーを1回送る） |
| GP26 | — | SW4 | `PIN_BTN3` | 同上。**明るさ** 100→70→40→20%（保存） |
| GP27 | — | SW5 | `PIN_BTN4` | 同上。**長押し（1.5秒）で再起動** |
| GP28 | — | 未接続 | — | |
| (CYW43) | — | 基板 LED | `LED_BUILTIN` | **BT 状態**（点滅＝接続待ち, 点灯＝接続済み） |

### 3.2 周辺回路のメモ

| 部分 | 内容 | ソフトへの影響 |
|---|---|---|
| LCD U2/U3 | 2.4 インチ（U2）または 2.8 インチ（U3）のどちらかを実装。信号は同じ | なし |
| LCD の MISO | 未接続 | SPI0 の RX は割り当てない（`NOPIN`）。LCD からの読み返しはできない |
| タッチ・SD | SPI1 を共用（SD_SCK=T_CLK, SD_MOSI=T_DIN, SD_MISO=T_DO） | 使うときは CS（GP12/GP5）で切り替える。未使用でも CS を High にしておく |
| J1（D-SUB 9） | 3番/4番 = TX/RX（JP1/JP2 で入替）、6番 = +5V 出力（リーダーへ給電）、9番 = Vin（DC-DC U1 へ）、5番 = GND | リーダーの TX/RX が逆のときは、ソフトではなく JP1/JP2 で入れ替える |
| レベル変換 Q1/Q2 | BSS138 で 3.3V ⇔ 5V | 信号の論理は反転しない |
| 電源 | U1（DC-DC）で +5V を作り、JP3 で Pico の VSYS か VBUS に入れる | なし |
| SW1 | RUN（リセット） | なし |

### 3.3 MicroPython 版（ブレッドボード試作）からの変更点

| 項目 | 試作 | 基板 V1.00 |
|---|---|---|
| LED（WIFI/CODE/NET/ERROR） | GP26 / GP22 / GP21 / GP20 | **GP1 / GP2 / GP3 / GP4** |
| バックライト | 常時点灯 | **GP9 で制御** |
| 押しボタン | なし | **SW2〜SW5（GP21/22/26/27）** |
| SD カード | なし | GP5（CS）、SPI1 共用 |
| LCD・タッチ・リーダーの配線 | — | 変更なし |

- LED1〜LED4 の役割（WIFI/CODE/NET/ERROR の順）は、回路図に記載がないためソフト側で決めた。入れ替える場合は `Pins.h` を直す
- SW2〜SW5 の役割は未定（14章）。ステップ1では確認用の仮の動作を割り当てている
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
server_host=10.16.200.15     # サーバー IP またはホスト名
server_port=12345
connect_timeout_ms=3000    # TCP 接続のタイムアウト（500〜6000）
reply_timeout_ms=15000     # 応答待ち（製番は Oracle 問合せがあるため長めにする）
bt_enable=1                # 1: BT キーボードで PC のブラウザを更新する / 0: 使わない
bt_type=ble                # ble | classic
bt_name=                   # BT デバイス名（空なら BCR_<BTアドレス下6桁>_<工程> 例 BCR_A1B2C3_42）
bt_refresh_key=url         # url（工程の画面を開き直す）| f5 | ctrl_r
bt_kbd_layout=jis          # jis | us   PC のキーボード設定
web_base_url=              # 画面の URL の頭（空なら http://<server_host>/）
bt_refresh_on=ok           # ok: 返信が 8/9/E2（登録できた）ときだけ / always: 返信があれば毎回
bt_refresh_delay_ms=0      # 返信を受けてから更新キーを送るまでの待ち時間
ota_enable=1
ota_url=https://github.com/shoji4638/BarCodeReader02_picoOTA/releases/latest/download/
setting_code_enable=1      # 0: 設定バーコードを受け付けない（いたずら対策）
lcd_backlight=100          # LCD の明るさ 10〜100 [%]（SW4 で変えると保存される）
remote_enable=0            # 1: Wi-Fi 越しの保守コンソール（5.4）
remote_port=2323
remote_password=           # 4〜32文字（show などでは伏字）
config_version=2           # 設定ファイルの版（本体が使う。変えない）
```

- 知らないキーは無視し、警告をログに出す（起動画面の Config 行に `WARN n`）
- 足りないキー（版が上がって増えたキー）は既定値を使い、ファイルにも書き足す
- 移行: `config_version` が無い / 2 未満のファイル（step7 より前の版が作ったもの）は1回だけ、当時の既定値のまま残っている値を新しい既定値に直して保存する（`bt_refresh_key=f5`→`url`、`server_host=10.16.1.41`→`10.16.200.15`）。UF2 を書き込んでも FS は消えないため
- 保存は `config.txt.tmp` に書いてから rename で置き換える（書込み中に電源が切れても元のファイルが残る）
- `#` は行頭か、空白の直後にあるときだけコメントの始まりとみなす（値の中の `#` はそのまま）
- 値の検証: `process_code` は数字2桁、`server_port` は 1〜65535、`bt_type` などは列挙値のどれか。不正な値は既定値に戻して警告を出す

### 4.2 `/wifi.txt`（現行の `ssid_list.txt` と同じ形式）

```
Factory-AP-1,password1
Factory-AP-2,password2
```

- **最初の `,` で分ける**（パスワードに `,` を含めてもよい。SSID には `,` を使えない）
- 行頭が `#` の行はコメント
- 最大 8 件。起動時にスキャンし、登録済みの中で RSSI が最大の AP に接続する（現行と同じ）

> 注意: MicroPython と Arduino では FS の配置が異なるため、現行端末の `ssid_list.txt` / `config.txt` は引き継げない。初回の書込み後に 5章の方法で設定し直す。

---

## 5. 設定の変更方法

FS 上のファイルは次の3通りで書き換えられる。どれで変更しても `/config.txt`・`/wifi.txt` に保存され、**再起動せずに反映される**（Wi-Fi・サーバー・BT の設定は該当機能を再初期化する）。

### 5.1 設定バーコード / QR コード（現場での変更）

読み取ったデータの先頭が `Set_` または `WIFI:` のときは設定コードとして扱い、**サーバーへは送らず、ブラウザ更新もしない**。

| コード | 動作 | 例 |
|---|---|---|
| `Set_PROCESS_XX` | 工程コードを変更（現行と互換） | `Set_PROCESS_42` |
| `Set_BT_ON` / `Set_BT_OFF` | BT のブラウザ更新を使う／使わない | |
| `Set_BT_KEY_URL` / `Set_BT_KEY_F5` / `Set_BT_KEY_CTRLR` | 更新の方法を変更（工程の画面を開き直す / F5 / Ctrl+R） | |
| `Set_BT_TEST` | 今すぐ更新キーを1回送る（ペアリングの確認用） | |
| `Set_SERVER_<ip>_<port>` | サーバーを変更 | `Set_SERVER_10.16.200.15_12345` |
| `WIFI:S:<ssid>;T:WPA;P:<pass>;;` | Wi-Fi を追加（同じ SSID があれば上書き） | スマホの「Wi-Fi共有QR」と同じ標準形式。`\;` `\,` `\:` `\\` のエスケープに対応 |
| `Set_WIFI_CLEAR` | Wi-Fi 設定をすべて削除 | |
| `Set_BT_UNPAIR` | BT のペアリング情報を消去 | |
| `Set_OTA` | 今すぐ OTA 確認 | |
| `Set_INFO` | 設定内容を画面に表示（パスワードは `****`） | |
| `Set_REBOOT` | 再起動 | |
| `Set_REMOTE_OFF` | リモートコンソール（5.4）を止める（`remote_enable=0`）。入れるのはコンソールか config.txt で | |

- 処理後、結果欄に英字で緑3秒（例 `SET PROCESS=42`、`WIFI + Factory-AP-1`）。不正な形式なら赤（`SET ERROR` / `WIFI QR ERROR` / `UNKNOWN SET`）と LED4（赤）3秒。理由はシリアルに出す
- `WIFI:` の QR は、コード欄・ログではパスワードを `****` にする。T: が WEP のものは受け付けない（arduino-pico が未対応）。H:（ステルス）などの他の項目は読み飛ばす
- `Set_SERVER_<host>_<port>` は最後の `_` で分け、両方を検証してから保存する（片方だけ変わらない）
- Wi-Fi QR で AP を追加しても、いまつながっている AP が一覧に残っていれば接続を切らない。つながっていなければすぐスキャンする
- 印刷用シートは `tools/make_setting_codes.py`（Set_～ は Code128、WIFI: は QR）で作る
- `setting_code_enable=0` のときは、上記のコードも通常データとして扱う

### 5.2 USB シリアルコンソール（115200bps, 保守用）→ ステップ2で実装

1行ずつ入力して Enter で実行（BackSpace 可）。空白を含む SSID などは `"..."` で囲む。

| コマンド | 動作 |
|---|---|
| `help` | コマンド一覧 |
| `show` | 全設定と Wi-Fi 一覧を表示（パスワードは伏字） |
| `keys` | 設定キーの一覧と説明 |
| `get <key>` | 1つの値を表示 |
| `set <key> <value>` | 値を検証して `/config.txt` に保存し、すぐ反映（画面・明るさ・送信先） |
| `defaults yes` | 全設定を既定値に戻す（Wi-Fi 一覧は残す） |
| `wifi list` / `wifi add <ssid> <pass>` / `wifi del <n>` / `wifi clear yes` | Wi-Fi 設定の操作 |
| `ls` / `df` / `cat <file>` / `rm <file>` | ファイルの一覧・容量・表示・削除（`cat /wifi.txt` はパスワードを伏字） |
| `put <file>` | ファイルを受け取って保存（5.3）。設定ファイルならすぐ読み直して反映 |
| `format yes` | FS の初期化 |
| `info` | 情報ページを LCD に表示（SW2 と同じ） |
| `demo on\|off\|next` / `led` / `lcd` / `bl <10-100>` | 画面のデモ・LED テスト・色テスト・明るさ（一時的） |
| `reboot` | 再起動 |
| `ota` | OTA 確認（ステップ8） |
| `scan <text>` | バーコードを読んだときと同じ処理を行う（試験用, ステップ4） |

### 5.3 PC からのファイル転送

サンプル: `BarCodeReader02/fs_sample/config.txt`・`wifi.txt`。手順の詳細は `BarCodeReader02/README.md` 4.5。

| 方法 | FS の他のファイル | 用途 |
|---|---|---|
| `tools/bcr_fs.py put <file>`（USB シリアル, 本体の `put` を使う） | 残る | ふだんの設定変更・配布 |
| Arduino IDE「Upload LittleFS to Pico」（スケッチの `data/` フォルダ） | 全部消える | 新品の基板 |

`put` の取り決め（Console.cpp）:

1. PC → `put /config.txt`、本体 → `READY …`
2. PC → 1行ずつ送る（行末は LF / CR / CR+LF）。`.` で始まる行は先頭に `.` を足す（ドット詰め）
3. PC → `.` だけの行で終わり。本体は `.tmp` に書いて rename し `OK: <file> <bytes> bytes, <n> lines`
4. `/config.txt`・`/wifi.txt` なら読み直して反映（不正値は `WARN:` と内容）
- 中止: `.abort` の行、Ctrl+C（0x03）、60秒受信なし。上限 16KB・1行 255 バイト。ファイル名は `/` 直下の英数字 `. _ -` のみ
- 受信中はエコーしない。UTF-8 のコメントもそのまま保存する

### 5.4 リモートコンソール（Wi-Fi の TCP）→ ステップ7 の追加

USB シリアルと**同じコマンド**（5.2）と `put`（5.3）を、Wi-Fi 越しに使う。PC からは `telnet` / `nc` / PuTTY（Raw か Telnet）/ `tools/bcr_fs.py --host` でつなぐ。

| 設定キー | 既定 | 内容 |
|---|---|---|
| `remote_enable` | 0 | 1 で使う。**`remote_password` が 4文字以上のときだけ**待ち受ける |
| `remote_port` | 2323 | 待受けポート |
| `remote_password` | （空） | 4〜32文字。`show` / `get` / `cat` では `****` |

最初の1回は USB コンソールで入れる: `set remote_password <pw>` → `set remote_enable 1`（すぐ待ち受ける。再起動は不要）。

**接続の流れ**

1. 接続 → 本体 `BarCodeReader02 v1000 … L42` と `password: `
2. パスワード + Enter → `OK` とプロンプト `> `。違えば `NG`（**3回まちがえると 60秒 受け付けない**。その間の接続は `LOCKED` で切る）
3. あとは USB と同じ。`exit` / `quit` で切断。30秒パスワードが来ない・10分操作がないときは本体が切る

**作りの考え方**

- 出力は `Con`（ConOut.h, `Print` の派生）にまとめた。書いた内容は USB シリアルと、ログイン中のリモートの両方へ出る。
  そのためリモートでは**本体のログ（`[scan]` `[send]` `[net]` など）もそのまま流れる**
- どちらから打ったコマンドかは、もう一方に `[usb] …` / `[remote] > …` で見せる（`wifi add` と `set remote_password` のパスワードは `****`）
- 入力は入力元ごとに行をためる（USB はエコーする、リモートは相手の端末が表示するのでエコーしない）。telnet のオプション交渉（IAC …）は読み捨てる
- `put` はそれを始めた入力元の文字だけ受け取る。もう一方の入力は「put 受信中」で断る。リモートが切れたら put は中止
- 同時に1台だけ。2台目は `BUSY` で切る。USB コンソールはリモート接続中も使える
- **本体を止めない送信**: 出力はリングバッファ（8KB）にため、`loop()` で `availableForWrite()` の分だけ送る（lwIP の送信バッファ 11.6KB に入る分だけ書くので待たない）。
  リングがいっぱいのときだけ最大 0.3秒待ち（ウォッチドッグは蹴る）、それでも空かなければ捨てて、あとで `[... n bytes lost ...]` と知らせる。2秒間は待たずに捨てる（受け取らない相手で本体が遅くならないように）
- Wi-Fi が切れたら接続も待受けも止め、つながったら待受けを始め直す。`remote_*` を変えたらすぐ反映（ポート変更・無効化なら今の接続を切る）
- 情報ページの IP 行に `R2323`（待受け中）、`R2323*`（接続中）。コンソールの `remote` で状態、`remote kick` で切断

**注意**: telnet と同じく**暗号化されない**（パスワードも平文で流れる）。工場内 LAN だけで使う。現場ですぐ止めるときは `Set_REMOTE_OFF` を読む。

**Modbus TCP / Bluetooth にしなかった理由**

- Modbus TCP は 16bit レジスタの読み書きなので、数値（工程番号・送信件数・状態）の監視には向くが、SSID・パスワード・URL などの文字列、`put`・`cat` には向かない。PLC / SCADA から監視したくなったら、読み出し専用で別に足す（同じ Con の仕組みとは独立）
- Bluetooth は今 HID キーボード（BLE / Classic）に使っている。arduino-pico の KeyboardBLE は自分で GATT を作るので、そこに Nordic UART Service を足すにはライブラリの作り直しが要る。
  Classic の SPP（SerialBT）と KeyboardBT も同じ BT スタックを取り合うので同時には使えない。必要になったら、HID の代わりに BLE UART だけにする版を検討する

---

## 6. 通信の取り決め（v2）

| 項目 | 内容 |
|---|---|
| 方式 | TCP。1件ごとに 接続 → 送信 → 応答受信 → 切断 |
| 送信 | `<バーコード>_<process_code>\n`（UTF-8, LF 終端） 例: `10398538_0_42\n`。**数字8桁だけの製番（枝番なし）は `_0` を補って** `<8桁>_0_<process_code>` にする（例 `10403371` → `10403371_0_53`）。`10403371_1` / `_A` / `_Z` などの枝番付きや、作業者・作業コードは `_<process_code>` だけを付ける（サーバーは製番を 製番_枝番_工程 の3つに分けて使うため） |
| 応答 | 1行（`8` / `9` / `E1` / `E2` / `E9`）。詳細は `SPEC_Server_mysql_gateway.md` 5.1 |
| タイムアウト | 接続 `connect_timeout_ms`、応答 `reply_timeout_ms` |
| 互換性 | 現行サーバーでも動く（LF は strip され、`8`/`9` が返る） |

### 応答と表示

| 結果 | 表示（結果欄） | LED | BT ブラウザ更新 |
|---|---|---|---|
| `8` | 緑「OK SEIBAN (xxx ms)」 | — | する |
| `9` | 緑「OK (xxx ms)」 | — | する |
| `E2` | 黄「NO ORDER」（登録は済み） | — | する |
| `E1` / `E9` / その他 | 赤「NG SERVER Ex」 | ERROR 点灯 3秒 | `bt_refresh_on=always` のときだけ |
| 接続失敗 | 赤「NG CONNECT」 | ERROR 点灯 3秒 | しない |
| 応答なし | 赤「NG NO REPLY」 | ERROR 点灯 3秒 | しない |

- **失敗しても止まらない**（現行の `sys.exit` は廃止）。次の読取をそのまま受け付ける
- 再送はしない（サーバー側で受信時刻を記録しているため、後から送ると時刻がずれる）。作業者に再読取してもらう

**実装（ステップ5, `Sender`）**

- 接続（`WiFiClient::connect`）は arduino-pico では**つながるか時間切れまで止まる**。ウォッチドッグ 8秒に掛からないよう `connect_timeout_ms` の上限を **6000** にした（範囲 500〜6000）
- 返信待ち（`reply_timeout_ms`, 既定 15秒）は止めない。その間も画面・LED・ボタン・リーダー受信は動き、読んだコードは待ち行列（8件）に入って順に送られる
- 返信の終わり: 改行 / サーバーの切断 / 文字が来てから 300ms 途切れた、のどれか（本番の mysql_gateway は改行なしで送って切断する）
- `server_host` が IP の形なら DNS を引かない。`setNoDelay(true)`（1件が小さいので Nagle を切ってすぐ送る）
- 結果欄の例: 緑 `OK SEIBAN 312ms` / 緑 `OK 128ms` / 黄 `NO ORDER` / 赤 `NG SERVER E1` / 赤 `NG CONNECT` / 赤 `NG NO REPLY` / 赤 `NG NO WIFI`。送信中は `SENDING...` と LED3（青）点灯
- 試験用サーバー `tools/test_server.py`（本番と同じ返信。`--reply E2` / `--delay 20` / `--no-reply` で異常系も試せる）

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
├── Console.{h,cpp}       … 保守コンソール（USB シリアル / リモートの入力を処理）
├── ConOut.{h,cpp}        … 出力先 Con（USB シリアル ＋ リモート）
├── RemoteConsole.{h,cpp} … Wi-Fi（TCP）越しのコンソール（5.4）
├── NetManager.{h,cpp}    … 最良 AP の選択・接続・再接続・RSSI
├── Sender.{h,cpp}        … TCP 送受信（v2 の取り決め）
├── BtKeyboard.{h,cpp}    … BLE/Classic HID、ブラウザ更新キー（F5 / Ctrl+R）の送出
├── Scanner.{h,cpp}       … Serial1 の受信・行への切出し・読取待ち行列
├── Ui.{h,cpp}            … LCD の画面構成
├── Leds.{h,cpp}          … LED（点滅は millis() で管理し、処理を止めない）
├── Buttons.{h,cpp}       … 押しボタン SW2〜SW5（デバウンス・長押し）
├── OtaUpdater.{h,cpp}    … version.json の取得・比較・ダウンロード・MD5 確認（11章）
├── OtaJson.h             … version.json の小さな読み取り（PC で試験できる）
└── Health.{h,cpp}        … 前回の終わり方（WDT か・どこで固まったか）・ループ時間・空きメモリ（12.1）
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
4. **サーバー送信**: 6章の手順で送り、返信を待つ
5. **ブラウザ更新**（`bt_enable=1`）: 返信が `bt_refresh_on` の条件に合えば、`bt_refresh_delay_ms` 待ってから更新キーを送る。BT が未接続なら黄「BT OFF」を表示して飛ばす（サーバーへの登録には影響しない）
6. 結果を表示し、LED を戻す
7. 処理中に次の読取があれば、最大 8 件まで待ち行列に入れて順に処理する

### 7.4 Wi-Fi 監視（現行の 10秒ごとのスキャンを廃止）

- 1秒ごとに `WiFi.status()` を確認し、5秒ごとに `WiFi.RSSI()` で電波の強さを表示する（**スキャンしないので通信が途切れない**）
- 切断したら、再スキャンして最良の AP に再接続する。間隔は 5秒 → 10秒 → 30秒 → 60秒と延ばす
- **10分間つながらなければ再起動する**（現行は5秒で即リセットしていたが、何度も再起動を繰り返さないようにする）
- ウォッチドッグ 8秒。`loop()` が止まったら自動で再起動する

**実装（ステップ3, `NetManager`）**

| 状態 | 意味 | 次へ |
|---|---|---|
| NO CONFIG | `/wifi.txt` が空 | AP を登録すると SCANNING |
| SCANNING | 非同期スキャン（`scanNetworks(true)`, 上限 8秒） | 登録済み SSID ごとに RSSI 最大の BSSID を候補にし、強い順に JOINING |
| JOINING | `beginNoBlock(ssid, pass, bssid)` で参加を依頼（すぐ戻る。下の注） | 依頼できた → WAIT IP / 失敗 → 次の候補 |
| WAIT IP | 参加の完了（認証・鍵交換）＋ DHCP を待つ（止まらない, 上限 10秒） | CONNECTED / NONET・FAIL → 1秒後に同じ AP をやり直す（2回まで）/ それでも駄目・BADAUTH → 次の候補 |
| CONNECTED | 1秒ごとに状態、5秒ごとに RSSI | 切断 → RETRY WAIT |
| RETRY WAIT | 候補が尽きた / 切断。5 → 10 → 30 → 60秒 待つ | SCANNING |

- 同じ SSID の AP が複数あるときは、BSSID を指定して一番強い AP につなぐ
- スキャンで見えない SSID（ステルス AP）は、見える候補が1つも無いときだけ BSSID なしで試す
- 暗号化なしの AP（パスワード空）はパスワード nullptr で参加する
- 注（2026-12-18 実機ログと CYW43 ドライバで確認）: CYW43 ドライバは参加を依頼した時点で join_state を ACTIVE(=1) にし、
  認証・リンク・鍵交換のイベントがそろうとビットが立ち、全部そろうとまた 1 に戻す。arduino-pico は「1 なら接続済み」と
  みなすので、`beginNoBlock` は**依頼の直後に戻る**（止まらない）。参加の成否は後から CYW43 のリンク状態
  （NONET=AP が見つからない / FAIL / BADAUTH=パスワード）で分かるので、WAIT IP でそれを見て理由を表示する。
  起動直後は NONET / FAIL になりやすく（原因は CYW43 側。5秒後のやり直しではつながっていた）、同じ AP を 1秒おいてやり直す。
  実機（2026-12-18）: 電源投入後の1回目は依頼から約3.1秒で FAIL、1秒後のやり直しで毎回つながった
- DHCP のホスト名は `bcr02-<工程コード>`（ルーターの一覧で見分ける）
- 起動時は最大 30秒、または候補を一巡するまで待つ。つながらなくても運用画面へ進み、裏でつなぎ直す
- `/wifi.txt` が変わったら（`wifi add` / `put wifi.txt`）すぐスキャンからやり直す
- 10分の再起動は、AP が登録されているときだけ（未設定で再起動を繰り返さない）
- コンソール: `wifi status`（状態・BSSID・RSSI・IP・再接続回数・最後のエラー）、`wifi scan`（周りの AP。`*` = 登録済み）、`wifi reconnect`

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
│ SV 10.16.200.15:12345   AP Factory-AP-1    │ ← 補助情報 (文字サイズ1)
└──────────────────────────────────────────┘
```

- 漢字は使わない（標準フォントは ASCII のみ）。実際の表示は「OK SEIBAN」「NO ORDER」等の英字。日本語が必要になったら別途フォントを検討する
- RSSI の色は現行と同じ（> -50 緑, > -60 青, > -70 黄, それ以下 赤）
- 起動中は、手順ごとの進み具合（FS → Wi-Fi スキャン → 接続 → OTA）を1行ずつ表示する
- **情報ページ**（SW2 / コンソール `info`）: 版数・基板・工程・サーバー・タイムアウト・Wi-Fi・BT・OTA・明るさ・FS 使用量・稼働時間を1画面に表示。SW2 をもう一度押すか 20秒で運用画面に戻る。表示中に届いた運用画面の変化は覚えておき、戻るときにまとめて描く

---

## 9. LED

| LED | 消灯 | 点灯 | 点滅 |
|---|---|---|---|
| LED_WIFI (LED1 緑, GP1) | Wi-Fi 未設定 | 接続済み | 接続中・再接続中（2Hz） |
| LED_CODE (LED2 黄, GP2) | 待機 | 読取処理中 | — |
| LED_NET (LED3 青, GP3) | 待機 | サーバーと通信中 | — |
| LED_ERROR (LED4 赤, GP4) | 正常 | エラー（3秒） | OTA 失敗・設定ファイル異常（1Hz, 10秒） |
| LED_BUILTIN | BT 無効 | BT 接続済み | ペアリング待ち（1Hz） |

---

## 10. Bluetooth キーボード機能（ブラウザ更新）→ ステップ7で実装

### 10.1 概要

Pico 2 W（CYW43439）を **Bluetooth の HID キーボード**としてライン脇の PC とペアリングする。
バーコードを読んでサーバーの登録が終わったら（返信を受けたら）、キー操作を送って **PC のブラウザに工程の画面を開き直させる**。
PC 側に専用のソフトやドライバは要らない（普通の Bluetooth キーボードとして認識される）。

| 工程コード | 開き直す画面（`bt_refresh_key=url`, 既定） |
|---|---|
| 4x（コーター） | `<web>/line_detail.php?line=4x` |
| 5x（乾燥炉 取出し） | `<web>/line_exit.php?line=4x`（line_exit.php はコーターのライン番号で開く。例 52 → `line=42`） |
| それ以外（1x 受入など） | F5（今の画面を更新） |

`<web>` は `web_base_url`（空なら `http://<server_host>/`。画面は サーバーの /var/www/html）。

```mermaid
sequenceDiagram
    participant R as リーダー
    participant P as Pico 2 W
    participant G as mysql_gateway
    participant PC as ライン脇の PC（ブラウザ）
    R->>P: 10398538
    P->>G: 10398538_0_42 + LF
    G-->>P: 8（task_file 登録済み）
    P->>PC: [BT] 英数 → Ctrl+L → http://10.16.200.15/line_detail.php?line=42 → Delete → Enter
    PC->>PC: 画面を開き直す（今の読込が出る）
```

### 10.2 仕様

| 項目 | 仕様 |
|---|---|
| 方式 | `bt_type=ble`（BLE HID, 既定）/ `classic`（Bluetooth Classic HID） |
| 対応する PC | BLE: Windows 10/11, macOS, Linux。Classic: BLE HID を使えない古い PC |
| デバイス名 | `bt_name`。**空なら `BCR_<BTアドレス下6桁>_<工程>`**（例 `BCR_A1B2C3_42`）。BT アドレス = Wi-Fi の MAC の最後の1バイト +1。名前は起動時に決まる（工程を変えたら再起動で反映） |
| ペアリング | 起動すると接続待ちになる。PC の「Bluetooth とデバイス → デバイスの追加」でデバイス名を選ぶ。ペアリング情報は保存され、次回から自動で再接続する |
| ペアリング解除 | `Set_BT_UNPAIR` またはコンソールで `bt unpair yes`（消して再起動） |
| 送るキー | `bt_refresh_key=url`（既定）: 英数（IME オフ, HID 0x91）→ Ctrl+L → URL → Delete（アドレスバーの自動補完を消す）→ Enter / `f5`: F5（0x3E）/ `ctrl_r`: Ctrl+R |
| キー配列 | `bt_kbd_layout=jis`（既定, 日本語 106/109）/ `us`。HID は「キーの位置」を送るので、URL の記号（`: = _ &` など）は PC の配列に合わせて打ち分ける（`KeyLayout.h`） |
| 送る条件 | `bt_refresh_on=ok`（既定）: 返信が 8/9/E2（登録できた）とき / `always`: サーバーの返信があれば毎回 |
| 遅らせる | `bt_refresh_delay_ms`（0〜5000）。サーバーの DB 反映を待ちたいとき |
| 時間 | URL は1文字ごとに 押す→離す の2報告。BLE は通信1回に1報告なので **1〜3秒ほど**かかる（その間は止まる。ウォッチドッグは都度リセット） |
| 状態表示 | ステータス行に BT●（接続中）/ BT○（接続待ち）、基板 LED（点灯＝接続中、1Hz 点滅＝接続待ち）。未接続で送れなかったときは補助欄に `BT OFF: page not updated` |
| Wi-Fi との同時使用 | CYW43439 は Wi-Fi と BT の同時動作に対応（アンテナは共有するが、1件数十バイトなので影響はない） |
| 実装メモ | arduino-pico の KeyboardBLE / KeyboardBT は `press()` で HID 0x77 までしか送れず（JIS の `_` = 0x87、英数 = 0x91 が送れない）、`sendReport()` は外から呼べないため、ライブラリと同じ手順（`PicoBluetoothBLEHID.send()` / `PicoBluetoothHID.send()`）で8バイトの報告を直接送る |

### 10.3 運用上の注意

- キー入力は**その時点で手前にある（フォーカスのある）ウィンドウ**に届く。ブラウザを全画面（F11）またはキオスクモードで開き、ほかのアプリを手前に出さない運用にする
  - Windows の例: `msedge --kiosk "http://10.16.200.15/line_detail.php?line=42" --edge-kiosk-type=fullscreen`
- **日本語入力（IME）**: URL を打つ前に「英数」キーを送って IME をオフにする（Windows 10 以降の日本語キーボード設定で有効）。効かない PC では、ブラウザで IME をオフにしておくか `bt_refresh_key=f5` にする
- **PC のキーボード設定が英語（US）なら** `bt_kbd_layout=us` にする（違うと `:` `=` `_` が別の文字になり、URL が壊れる）
- 1台の PC に1台のリーダーをペアリングする（BLE HID は1対1で接続）
- 画面を開き直すと、入力中のフォーム（メモ欄など）の内容は消える。入力欄を使う画面を開いておく PC では `bt_enable=0` にする
- 試験: SW3、`Set_BT_TEST` または コンソール `bt test` で1回送る。`bt` で名前・アドレス・開く URL を確認できる

### 10.4 将来の拡張（v1.0 では行わない）

- 画面（PHP/JS）がサーバーの新しい読込を検知して自分で再読込すれば、BT は不要になる
  （乾燥炉履歴はすでに `scan_alert.js` で通知をポーリングしているので、その仕組みを使える）。BT の更新と併用してもよい

---

## 11. OTA（GitHub Releases）→ ステップ8で実装

### 11.1 仕組み

```mermaid
sequenceDiagram
    participant P as Pico
    participant G as GitHub Releases (latest)
    participant A as release-assets.githubusercontent.com
    P->>G: GET <ota_url>version.json（HTTPS, HTTP/1.0）
    G-->>P: 302 → 署名付き URL
    P->>A: GET（リダイレクトに従う）
    A-->>P: {"version":1001,"bin":"BarCodeReader02_v1001.bin","size":717268,"md5":"…"}
    alt version > FW_VERSION
        P->>G: GET <ota_url>BarCodeReader02_v1001.bin（同じくリダイレクト）
        G-->>P: バイナリ（Content-Length = size を確認）
        Note over P: LittleFS の firmware.bin に書きながら MD5 を計算（Updater）<br/>合えば書換え指示を FS に書く（PicoOTA）
        P->>P: 再起動 → OTA ブートローダーが firmware.bin をフラッシュへ写す → 再起動
    else
        Note over P: 今の版のまま運用を続ける
    end
```

**3段のしくみ（arduino-pico の OTA）**

1. 本体（アプリ）: ダウンロードした `.bin` を LittleFS の `firmware.bin` に保存。大きさと MD5 が合ったら、
   「firmware.bin をフラッシュ先頭へ写せ」という**書換え指示**（CRC 付き）を FS に書いて再起動する
2. OTA ブートローダー（フラッシュ先頭の 12KB, 全スケッチに入っている）: 起動のたびに書換え指示を探し、
   あれば firmware.bin をアプリの領域へ写す（同じ内容のブロックは飛ばす）。終わったら指示を消して再起動
3. 新しい版のアプリが起動 → `firmware.bin` と書換え指示 `otacommand.bin` を消し、`/ota_last.txt`（更新前・更新先の版）と FW_VERSION を比べて結果をログに出す

- 写している途中で電源が切れても、指示が残っているので次の起動で最初から写し直す（ブートローダー自身の書換え中を除く）
- FS（2MB）に `.bin`（約 700KB）を置くので、空きが `size + 32KB` 未満なら更新しない

| 項目 | 仕様 |
|---|---|
| 確認するタイミング | 起動時（`ota_enable=1`, Wi-Fi 接続後）/ `Set_OTA` / コンソールの `ota`（入れる）・`ota check`（確認だけ）。運用中の依頼は送信中でないときに行う |
| URL | `ota_url`（既定 `https://github.com/shoji4638/BarCodeReader02_picoOTA/releases/latest/download/`）+ `version.json`。`http://` も可（PC の簡易サーバーで試験するとき） |
| version.json | `version`（整数）、基板 V1.00 用 `bin` `size` `md5`、試作基板用 `bin_proto` `size_proto` `md5_proto`（無ければ試作は更新しない） |
| 版数の比較 | `version` > `FW_VERSION` のときだけ（同じ・古い版には戻さない） |
| 検証 | Content-Length = `size`、全体の MD5 = `md5`。合わなければ firmware.bin を消して何もしない |
| HTTPS | `WiFiClientSecure::setInsecure()`（証明書は検証しない）。中身は md5 で確かめる（version.json ごと差し替えられると防げない → 将来ルート CA を組み込む） |
| 止まる時間 | ダウンロード中（1分ほど）は loop() が止まる。ウォッチドッグはその間だけ 16秒（RP2350 の上限 約16.7秒）にして蹴り続け、終わったら 8秒に戻す。20秒データが来なければ中止 |
| 失敗したとき | 今の版で運用を続ける。起動画面 / 結果欄に `HTTP NG` `MD5 NG` などを赤、LED4 3秒。Release が無い（404）ときは `NO REL`（灰） |
| 繰返し防止 | 入れたのに版が変わらなかった（`.bin` の中身が古い版など）ときは、その版を `/ota_skip.txt` に記録し、**自動では入れない**（手動の `ota` / `Set_OTA` なら入れ直す） |
| 実測 | 717KB を LAN の HTTP で 18秒、GitHub の HTTPS で 24秒（LittleFS への書込みが律速）。version.json は HTTPS で約 1.2秒 |
| 前提 | リポジトリが public であること（2026-12-17 時点で public。private にするとトークンが必要になる） |

結果の表示: 起動画面 `OTA ... v1000 OK`（最新）/ `v1001 OK` → 再起動 / 更新後の起動で `v1001 NEW`。
運用中は結果欄に `OTA D 45%`（ダウンロード中）→ `OTA v1001 REBOOT` / `OTA LATEST v1000`。情報ページの OTA 行に Release の版（`OTA on(R1001)`）。

### 11.2 リリース手順（GitHub Actions）

1. `Version.h` の `FW_VERSION` を上げる（例: 1001）。`CHANGELOG.md` に `## v1001 …` の節を書く
2. コミットして push し、タグ `v1001` を付けて push する
   ```
   git tag v1001
   git push origin v1001
   ```
3. `.github/workflows/release.yml` が動き、基板 V1.00 用・試作用をビルド → `tools/make_release.py` で `version.json` を作り →
   Release「BarCodeReader02 v1001」（`.bin` 2つ、`version.json`、書込み用の `.uf2`）を作って **Latest** にする。
   タグと FW_VERSION が違うと止まる（版数の上げ忘れ防止）
4. 各本体は次の起動時（または `Set_OTA` / `ota`）に更新する

手で作るときは、Arduino IDE の「スケッチ → コンパイルしたバイナリを出力」でできた `.bin` から
`python tools/make_release.py --bin <V1.00用.bin> [--bin-proto <試作用.bin>]` で `release/` に `version.json` を作り、Release に添付する。

**Release を作る前の試験**: PC で `python -m http.server 8000`（.bin と version.json のフォルダで）を動かし、
本体で `set ota_url http://<PCのIP>:8000/` → `ota`。終わったら `set ota_url` を元に戻す（README 3.0）。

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
| 処理が固まった | — | ウォッチドッグ（8秒）で再起動。どこで固まったかを記録（12.1） |

### 12.1 長時間運転の見張り（Health）→ ステップ9で実装

**前回どう終わったか**を、ウォッチドッグの scratch レジスタで本体自身が記録する。

| scratch | 内容 |
|---|---|
| 0 | `ALIVE`（動作中）/ `CLEAN`（自分で再起動した） |
| 1 | ALIVE のとき: 今の処理の区間（Phase）/ CLEAN のとき: 再起動の理由の番号 |
| 2 | 起動からの秒数（1秒ごとに更新） |
| 3 | 検算（0〜2 と鍵の XOR） |

- scratch はチップのリセット（電源投入・RUN ピン・ブラウンアウト）で 0 に戻るが、**ウォッチドッグの再起動では残る**。
  pico-sdk は scratch[4..7] しか使わない（`watchdog_reboot`）ので 0〜3 を使う
- 起動時に読み、`ALIVE` が残っていれば「自分で再起動していないのに再起動した」= **ウォッチドッグ**。
  scratch[1] で**どの処理の途中で固まったか**（Net / Sender / Bt / Ota / setup WiFi など）、[2] で何秒動いていたかが分かる
- `rebootNow()` は再起動の前に `CLEAN` と理由（console / Set_REBOOT / OTA / Wi-Fi 10分 …）を書く
- どちらでもなければ電源投入など（`rp2040.getResetReason()` で POWER ON / RUN PIN / BROWNOUT を見分ける）
- 起動画面に `Last ... POWER ON` / `WDT in Net`（赤, LED4 3秒）。`/bootlog.txt` に起動ごとに1行（直近 30行）、`/health.txt` に起動回数・WDT 回数の累計
- ウォッチドッグは setup() の最初から有効（これまでは Wi-Fi の前から）

**区間ごとの時間**: loop() の各処理の始めで `Health::phase(X)` を呼び、前の区間にかかった時間の最大値を残す。
`stat` で「loop 1回の最大」と区間ごとの最大を表示（固まる前に、どこが遅くなっていたかが分かる）。空きメモリ（最小値も）も1秒ごとに記録する。

| コマンド | 内容 |
|---|---|
| `stat` | 起動回数・動作時間・前回の終わり方・WDT 累計・空きメモリ（最小）・loop の最大・区間ごとの最大・Wi-Fi・送信件数 |
| `stat raw` | 同じ内容を1行の `STAT key=value ...`（`tools/longrun.py` が読む。`loopwin` は読むたびに 0 に戻る） |
| `wdt test yes` | わざと固まる → 8秒後にウォッチドッグで再起動 → 起動時に `WDT in Console` と出れば正常 |
| `cat /bootlog.txt` | 起動の履歴 |

**連続運転試験**（`tools/longrun.py`）: USB か リモートコンソールで一定間隔（既定 60秒）に `stat raw` を取り CSV に記録。
再起動（up が減る / boot が増える）を検出して前回の終わり方を記録、切れたら 10秒ごとにつなぎ直す。`--scan-every` で読取りを模擬して送信系も試す。
終わりに、空きメモリの推移（リークの有無）・loop の最大・再起動の一覧・送信件数をまとめる。

---

## 13. 開発ステップ（案）

| Step | 内容 | 確認方法 |
|---|---|---|
| 1 | 骨組み・ピン定義・LED・LCD の表示 → **`ArduinoIDE` ブランチで作成済み（ビルド確認済み・実機未確認）** | 画面に何か表示され、LED が順に点灯する（確認手順は `BarCodeReader02/README.md` 4章） |
| 2 | LittleFS の設定読書き・USB コンソール・押しボタンの役割 → **作成済み（ビルド確認済み・実機未確認）** | `show` / `set` / `wifi add` が使える |
| 3 | Wi-Fi（最良 AP の選択・再接続・RSSI 表示）→ **作成済み（ビルド確認済み・実機未確認）** | AP の電源を落として再接続を確認 |
| 4 | Serial1 の受信・設定コード → **作成済み（ビルド確認済み・実機未確認）** | `Set_PROCESS_42` と `WIFI:` の QR を読む |
| 5 | TCP 送信（v2 の取り決め）＋ 現行サーバーとの接続試験 → **作成済み（ビルド確認済み・実機未確認）** | task_file に登録される |
| 6 | サーバー改修（スレッド化・応答コード・バインド変数）→ **kadoma_seisan `barcode_v2` で実装済み（DB は偽物で試験済み）** | 本番 DB で、複数台を同時に読んでも詰まらない |
| 7 | BT キーボード（BLE, 工程の画面を開き直す / F5 / Ctrl+R）→ **作成済み（ビルド確認済み・実機未確認）** | 読込のたびに PC のブラウザが再読込される |
| 7+ | リモートコンソール（Wi-Fi の TCP, 5.4）→ **作成済み（ビルド確認済み・実機未確認）** | PC から `bcr_fs.py --host <IP> cmd show` |
| 8 | OTA（Releases）→ **実機で v1000→v1001 を確認（2026-12-18。PC の HTTP サーバー、GitHub プレリリースの HTTPS・リダイレクトとも成功）** | v1000 → v1001 に自動で更新される |
| 9 | ウォッチドッグ・連続運転試験 → **作成済み（ビルド確認済み・実機未確認）**（12.1, `tools/longrun.py`） | `wdt test yes` で WDT を記録 / 24時間の連続運転で再起動なし・メモリが減り続けない |

---

## 14. 未決事項

（決定済み 2026-12-11: 4x → line_detail.php?line=4x、5x → line_exit.php?line=4x。BT 名 BCR_<BTアドレス下6桁>_<工程>。サーバー 10.16.200.15:12345）
2. kadoma_seisan の `barcode_v2` を `kansou` にマージする時期（もう一方の Claude Code セッションと調整）

（決定済み 2026-12-11: 押しボタン SW2=情報ページ / SW3=BT 試験 / SW4=明るさ / SW5 長押し=再起動、
LED1 緑=WIFI / LED2 黄=CODE / LED3 青=NET / LED4 赤=ERROR）
