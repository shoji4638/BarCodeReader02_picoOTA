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

> MicroPython 版の `config.txt` / `ssid_list.txt` は引き継がれない（4.2 のコンソールで入れ直す）。

## 2.9 開発ステップ9（ウォッチドッグ・連続運転試験）の確認方法

1. **起動の記録**: 起動画面に `Last ... POWER ON`（電源を入れたとき）/ `console`（`reboot` のあと）が出る。
   シリアルに `[health] 起動 #N  前回: …`。`cat /bootlog.txt` で履歴
2. **ウォッチドッグの試験**: コンソールで `wdt test yes` → 8秒後に再起動 → 起動画面 `Last ... WDT in Console`（赤）、
   シリアル `前回: WDT in Console (up …)`。`stat` で `WDT 累計 1 回`
3. **見張り**: `stat` で動作時間・空きメモリ（最小）・loop の最大・区間ごとの最大を見る。loop の最大は数十 ms 以下が目安（ウォッチドッグは 8秒）
4. **24時間の連続運転**（PC から記録する）
   ```bash
   python tools/longrun.py --host <本体のIP> --hours 24
   ```
   USB なら `python tools/longrun.py -p COM5 --hours 24`。読取りも模擬して送信系も試すなら `--scan-every 300`（5分ごと）。
   ※ BT キーボードがつながっていると、模擬の読取りのたびに PC にキー入力が送られる。試験中は `set bt_enable 0` → `reboot`
   にするか、PC 側の BT を切っておく。リモートを使うときは本体で `remote_enable=1` と `remote_password` を設定しておく（3.1）
   - 終わるとまとめが出る: 再起動の回数と理由、空きメモリの最初・最後・最小、loop の最大、送信件数。記録は `longrun_<日時>.csv`
   - 合格の目安: 再起動 0 回（WDT 0）、空きメモリが減り続けない、loop の最大が 1秒未満

## 3.0 開発ステップ8（OTA）の確認方法

GitHub に Release を作る前に、**PC の簡易 HTTP サーバー**から更新できるかを確かめる（仕様書 11章）。
試験用ファイル（`ota_test_v1001.zip`）: `BarCodeReader02_v1000_step8.uf2`（書込み用）、`BarCodeReader02_v1001.bin`・`_proto.bin`（版数だけ 1001 にした同じ中身）、`version.json`。

1. `BarCodeReader02_v1000_step8.uf2` を書き込む（BOOTSEL）。起動画面の OTA 行は `NO REL`（まだ Release が無い）
2. PC（本体と同じ LAN）で zip を展開したフォルダに入り、簡易サーバーを動かす
   ```bash
   python -m http.server 8000
   ```
   Windows のファイアウォールで Python の受信を許可する
3. 本体のコンソール（USB か リモート）で
   ```
   set ota_url http://<PCのIP>:8000/
   ota check        … [ota] 新しい版 v1001（BarCodeReader02_v1001.bin, 717268 bytes）
   ota              … 結果欄 OTA D 5%→100% → OTA v1001 REBOOT → 再起動
   ```
   再起動後、ブートローダーが書き換えて（数秒）もう一度再起動する
4. 確かめること
   - 起動画面の題名が `v1001 step8-otatest`、OTA 行が `v1001 NEW`、シリアルに `[ota] 更新できました: v1000 -> v1001`
   - `show` で設定・`wifi list` が残っている（FS は消えない）。`ls` に `firmware.bin` が残っていない
   - もう一度 `ota` → `OTA LATEST v1001`（同じ版は入れない）
   - 失敗の確かめ: `version.json` の md5 を1文字変えて v1000 から `ota` → `OTA MD5 NG`（赤）で今の版のまま
5. 終わったら元に戻す
   - `set ota_url https://github.com/shoji4638/BarCodeReader02_picoOTA/releases/latest/download/`
   - **UF2（v1000）を書き込み直す**。試験版 v1001 のままだと、本番の v1001 が出ても「同じ版」なので更新されない

**本番の Release**: `Version.h` の FW_VERSION を上げてタグ `v<版>` を push すると GitHub Actions が作る（仕様書 11.2）。

## 3.1 リモートコンソール（Wi-Fi 越しの保守）の確認方法

USB のコンソールと同じコマンドを、PC から Wi-Fi 越しに使う（仕様書 5.4）。**暗号化されないので工場内 LAN だけで使う。**

1. USB コンソールで有効にする（最初の1回だけ。再起動は不要）
   ```
   set remote_password <4〜32文字>
   set remote_enable 1
   remote                    … LISTEN と 10.16.x.x:2323 が出れば待受け中
   ```
   情報ページ（SW2）の IP 行にも `R2323` が出る（接続中は `R2323*`）
2. PC からつなぐ（どれか）
   ```bash
   python tools/bcr_fs.py --host 10.16.x.x cmd show            # パスワードを聞かれる
   python tools/bcr_fs.py --host 10.16.x.x put BarCodeReader02/data/config.txt
   ```
   ```bash
   nc 10.16.x.x 2323
   ```
   Windows なら PuTTY（接続の種類「Telnet」か「Raw」、ポート 2323）でもよい。
   `password:` にパスワード → `OK` と `> ` が出たら、`help` `show` `set ...` `wifi status` などが使える。`exit` で切断
3. 確かめてほしいこと
   - リモートで `set process_code 45` → 画面がすぐ L45 になる。USB 側に `[remote] > set process_code 45` と出る
   - USB 側で打ったコマンドはリモートに `[usb] ...` と出る。バーコードを読むと `[scan]` `[send]` のログがリモートにも流れる
   - パスワードを3回まちがえる → 60秒 `LOCKED`。2台目からつなぐ → `BUSY`
   - `Set_REMOTE_OFF` を読む → 接続が切れて待受けも止まる
   - `show` / `cat /config.txt` で `remote_password` が `****` になっている

## 3.2 開発ステップ7（Bluetooth キーボード）の確認方法

1. 起動画面の `BT` 行に名前（例 `BCR_A1B2C3_42`）が出る。基板の LED（Pico 本体）が 1秒ごとに点滅＝接続待ち
2. PC の「設定 → Bluetooth とデバイス → デバイスの追加 → Bluetooth」で、その名前を選んでペアリング。
   LED が点灯、ステータス行が `BT●` になる
3. PC でブラウザを開いて手前に置く。**SW3** を押す（または `Set_BT_TEST` を読む / コンソール `bt test`）
   → アドレスバーに `http://10.16.200.15/line_detail.php?line=42`（工程 5x なら line_exit.php?line=4x）が打たれて開く
4. 製番を読む → サーバーの返信のあとに同じ画面が開き直される

| うまくいかないとき | 確かめること |
|---|---|
| 画面は更新されるが工程の画面が開かない（結果欄が黄 `BT F5`） | `bt_refresh_key` が `f5` になっている（step7 より前の版で作られた config.txt）。`Set_BT_KEY_URL` を読むか `set bt_refresh_key url`。工程が 4x / 5x 以外のときも F5 になる。理由はシリアルに出る |
| URL が `http;//...` や `line=detail` のように崩れる | PC のキーボード設定と `bt_kbd_layout`（jis / us）が合っているか |
| ひらがなが入る | IME がオンのまま。ブラウザで IME をオフにするか `set bt_refresh_key f5` |
| 別の画面が開く | アドレスバーの候補が残った。PC の閲覧履歴を消すか、ブラウザを開き直す |
| 何も起きない | ステータス行が `BT●` か（`bt` で状態）。ブラウザが手前にあるか |
| ペアリングし直したい | PC 側で削除し、`bt unpair yes`（本体側も消して再起動） |

コンソール `bt` で 名前・BT アドレス・開く URL・最後の結果 が分かる。

## 3.3 開発ステップ5（サーバー送信）の確認方法

本番サーバーの前に、PC の試験用サーバーで確かめる（DB には何も書かない）:

```bash
python tools/test_server.py
```

本体側: `set server_host <PC の IP>` と `set server_port 12345`（終わったら本番の値に戻す）。

| 確認 | やり方 | 期待する動き |
|---|---|---|
| 製番 | `10398538_0` を読む | `SENDING...`（LED3 青）→ 緑 `OK SEIBAN 25ms`。PC に `受信 '10398538_0_42' → 返信 '8'` |
| その他 | `123456_ABCD` を読む | 緑 `OK ..ms`（返信 9） |
| 受注なし | `--reply E2` で起動し直して読む | 黄 `NO ORDER` |
| サーバー異常 | `--reply E9` | 赤 `NG SERVER E9`、LED4（赤）3秒 |
| 返信が遅い | `--delay 3` | 3秒 `SENDING...` のあと緑。その間もボタン・画面は動く |
| 返信なし | `--delay 20` か `--no-reply` | 赤 `NG NO REPLY`（15秒 / すぐ） |
| サーバー停止 | test_server を止めて読む | 赤 `NG CONNECT`（すぐ。PC が無い IP なら最大 3秒） |
| Wi-Fi なし | AP を切って読む | 赤 `NG NO WIFI` |
| 連続読取 | `--delay 3` で 3件続けて読む | 1件ずつ順に送られる（取りこぼさない） |

情報ページ（SW2）の `Send n ok n ng n` で件数が分かる。

## 3.4 開発ステップ4（リーダー・設定コード）の確認方法

設定コードの印刷用シートを作る（A4 の PDF。工程・サーバー・Wi-Fi QR は必要なものを指定）:

```bash
pip install qrcode python-barcode pillow
python tools/make_setting_codes.py --process 42 45 --server 10.16.200.15:12345 --wifi "Factory-AP-1" "password1"
```

Wi-Fi の QR はスマホの「Wi-Fi を共有」で出る QR でもよい（同じ形式）。**QR を読むにはリーダーが 2次元コードに対応している必要がある。**

| 確認 | やり方 | 期待する動き |
|---|---|---|
| 通常のコード | 製番などを読む | コード欄に表示、LED2（黄）が短く点灯、結果欄 `READ (no send yet)`（送信はステップ5） |
| 工程の変更 | `Set_PROCESS_45` を読む | 結果欄 緑 `SET PROCESS=45`、左上が `L45`、3秒で `READY` |
| サーバーの変更 | `Set_SERVER_...` を読む | 緑 `SET SERVER`、下の欄の SV が変わる |
| Wi-Fi QR | QR を読む | 緑 `WIFI + <SSID>`、コード欄のパスワードは `****`。未接続ならすぐつなぎに行く |
| 不正なコード | `Set_PROCESS_4` や `Set_ABC` を読む（コンソールの `scan Set_ABC` でも可） | 赤 `SET ERROR` / `UNKNOWN SET`、LED4（赤）3秒、理由はシリアルに |
| 情報・再起動 | `Set_INFO` / `Set_REBOOT` | 情報ページ / 再起動 |
| 連続読取 | 続けて何回も読む | 取りこぼさない（`scan` だけ打つと受信件数・あふれ件数が出る） |
| リーダーなしで試す | コンソールで `scan 10398538_0` | リーダーで読んだときと同じ処理 |

`setting_code_enable=0` にすると、`Set_～` / `WIFI:` も通常のコードとして扱う（いたずら対策）。

## 3.5 開発ステップ3（Wi-Fi）の確認方法

先に AP を登録しておく（`wifi add <SSID> <パスワード>` か `bcr_fs.py put wifi.txt`）。

| 確認 | やり方 | 期待する動き |
|---|---|---|
| 起動時の接続 | 電源を入れる | 起動画面 `WiFi -55dBm`（緑）。運用画面の左上に電波の棒と RSSI、下の欄に `AP <SSID>`、LED1（緑）点灯 |
| 最良 AP の選択 | AP を2つ登録して `wifi scan` | 一覧の `*` の中で一番強い AP につながる（`wifi status` で確認） |
| 再接続 | AP の電源を切る → 1分ほどして入れる | 切断から1秒ほどで `AP retry 5s` → 10s → 30s → 60s と待ちながらやり直し、LED1 が点滅。AP が戻ればつながり直す |
| すぐやり直す | 待ち中に `wifi reconnect` | 待たずにスキャンする |
| 設定の反映 | `wifi add` で AP を追加 | 再起動しなくてもスキャンからやり直す |
| 間違ったパスワード | わざと違うパスワードで登録 | 5秒ほどで `NG`、`wifi status` の last error に理由 |
| 10分で再起動 | AP を切ったまま 10分 | 再起動する（AP 未登録のときは再起動しない） |

ステータス行の色: -50 より強い 緑 / -60 まで 青 / -70 まで 黄 / それより弱い 赤。接続中は `...`。
**join（AP への参加）の間は最大 5秒、画面とボタンが止まる**（arduino-pico の WiFi の仕様）。

## 4. 開発ステップ2（設定ファイル・コンソール・押しボタン）の確認方法

### 4.1 起動画面

LED・LCD の確認（ステップ1と同じ）のあと、起動画面に次の行が出る。

| 行 | 表示 | 意味 |
|---|---|---|
| FS | OK / **FORMAT** / NG | LittleFS をマウントできた / 初めてなので初期化した / 失敗（既定値で動く） |
| Config | OK / **NEW** / WARN n / NG(def) | 読めた / 無かったので既定値で作った / 不正な行が n 個（既定値を使用）/ FS が使えない |
| WiFi list | n AP / NONE | `/wifi.txt` の登録数 |

初めて書き込んだ基板では `FS FORMAT` → `Config NEW` → `WiFi list NONE` になるはず。2回目の起動からは `OK / OK`。

### 4.2 USB シリアル コンソール（115200bps）

Arduino IDE のシリアルモニタ（改行コードは「LF」か「CR+LF」）で、`> ` のあとにコマンドを打って Enter。

```
help                               … 一覧
show                               … 全設定（パスワードは ****）
set process_code 45                … 画面左上が L45 に変わる
set server_host 10.16.1.99         … 下の欄が SV 10.16.1.99:12345 に変わる
set server_port 99999              … NG: 範囲は 1〜65535（保存されない）
wifi add Factory-AP-1 password123  … 追加（空白を含む SSID は "My AP" のように囲む）
wifi list
cat /config.txt                    … 保存されたファイルの中身
cat /wifi.txt                      … パスワードは ****
reboot                             … 再起動しても上の設定が残っていれば OK
```

確かめてほしいこと:

1. `set` した値が画面にすぐ出る（工程コード・サーバー）
2. 不正な値（範囲外・知らないキー）は `NG:` が出て、保存されない
3. **再起動しても設定が残る**（起動画面が `Config OK` / `WiFi list 1 AP`）
4. `defaults yes` で既定値に戻る（Wi-Fi 一覧は残る）

### 4.3 押しボタン（基板 V1.00）

| ボタン | 押す | 長押し（1.5秒） |
|---|---|---|
| SW2 (GP21) | **情報ページ**を表示。もう一度押すと運用画面へ（20秒でも戻る） | — |
| SW3 (GP22) | BT 試験（ステップ7で実装。今は結果欄に `BT TEST: step7`） | — |
| SW4 (GP26) | **明るさ** 100 → 70 → 40 → 20 → 100 %。`/config.txt` に保存され、再起動後も同じ明るさ | — |
| SW5 (GP27) | 結果欄に `SW5 HOLD: REBOOT`（案内のみ） | **再起動** |

### 4.4 LED（基板 V1.00）

LED1 緑 = WIFI、LED2 黄 = CODE、LED3 青 = NET、LED4 赤 = ERROR（`led` コマンドで順に点灯）。

## 4.5 FS へのファイル転送（/config.txt・/wifi.txt）

サンプルは `fs_sample/config.txt`・`fs_sample/wifi.txt`。コピーして値を書き換え、次のどれかで本体へ送る。
**ファイルは UTF-8 で保存する**（メモ帳なら「UTF-8」。BOM 付きでも可）。

| 方法 | 向いている場面 | FS の他のファイル | 反映 |
|---|---|---|---|
| A. `tools/bcr_fs.py`（USB シリアル） | ふだんの設定変更・複数台への配布 | **残る**（指定したファイルだけ置き換え） | すぐ（再起動不要） |
| B. Arduino IDE の LittleFS Upload | 新品の基板にまとめて入れる | **全部消える**（`data/` の中身で FS を作り直す） | 書込み後に自動で再起動 |
| C. コンソールに貼り付け | ツールが使えない PC | 残る | すぐ |

### A. `tools/bcr_fs.py`（おすすめ）

準備（初回のみ）: Python 3 を入れて `pip install pyserial`。**Arduino IDE のシリアルモニタは閉じておく。**

```bash
cd tools
python bcr_fs.py ports                          # Pico が見えるか（例: COM5）
python bcr_fs.py put ../BarCodeReader02/data/config.txt
python bcr_fs.py put ../BarCodeReader02/data/wifi.txt
python bcr_fs.py putdir ../BarCodeReader02/data # config.txt と wifi.txt をまとめて
python bcr_fs.py cmd show                       # 反映されたか確認
python bcr_fs.py -p COM5 put config.txt         # Pico が複数つながっているときはポートを指定
python bcr_fs.py --host 10.16.x.x put config.txt # Wi-Fi 越し（3.1 のリモートコンソールを有効にしてから）
```

本体は受け取ったファイルを `.tmp` に書いてから置き換え、設定ファイルならすぐ読み直す。
不正な値があれば `WARN:` と内容が表示される（その値は既定値を使う）。

### B. Arduino IDE の LittleFS Upload

1. プラグイン **arduino-littlefs-upload**（Earle F. Philhower 作）の `.vsix` を
   https://github.com/earlephilhower/arduino-littlefs-upload/releases から取り、
   `C:\Users\<ユーザー>\.arduinoIDE\plugins\`（無ければ作る）に置いて IDE を再起動
2. スケッチのフォルダに `data/` を作り、`config.txt`・`wifi.txt` を入れる
   （`data/` は `.gitignore` 済み。本物のパスワードが GitHub に上がらない）
3. ツール → Flash Size が **4MB (Sketch: 2MB, FS: 2MB)** になっていることを確認（違うと FS の位置がずれる）
4. シリアルモニタを閉じ、`Ctrl+Shift+P` → **Upload LittleFS to Pico/ESP8266/ESP32**

### C. コンソールに貼り付け

シリアルモニタで `put config.txt` → `READY` が出たら中身を貼り付けて送信 → 最後に `.` だけの行を送る。
途中でやめるときは `.abort`。`.` で始まる行は `..` と書く（ツールは自動で行う）。

## 5. 開発ステップ1（骨組み・LCD・LED）の確認方法（参考）

電源を入れると、次の順に動けば OK。

| 順 | 動き | 確かめること |
|---|---|---|
| 1 | LED が 1個ずつ点灯（LED1 → LED2 → LED3 → LED4 → Pico の基板LED）→ 全点灯 → 全消灯 | 5個とも点く。順番が違えば知らせてください |
| 2 | バックライトが点き、LCD が 赤 → 緑 → 青 → 白 → 黒 | 色が正しい（赤と青が逆なら知らせてください）。上下が逆なら `Pins.h` の `LCD_ROTATION` を 3 に |
| 3 | 起動画面（題名・版数・LED OK / LCD OK / Board V1.00 …） | 文字が読める |

ステップ2から、運用画面のデモはコンソールで `demo on` と打ったときだけ動く（`demo off` で止める）。

| デモ | ステータス行 | コード欄 | 結果欄 | LED |
|---|---|---|---|---|
| 0 | WiFi 緑 -48 / BT● | 10398538_0 | 緑 OK SEIBAN | CODE・NET が短く点灯、WiFi・基板LED 点灯 |
| 1 | WiFi 青 -58 | 123456_ABCD | 緑 OK | CODE・NET が短く点灯 |
| 2 | WiFi 黄 -66 / BT○ | 10403230_0 | 黄 NO ORDER | 基板LED 点滅（1Hz） |
| 3 | WiFi ...（黄） | 019_Break_end | 赤 NG CONNECT | WiFi 点滅（2Hz）、ERROR 3秒点灯 |
| 4 | WiFi 赤 -75 / BT - | Set_PROCESS_42 | 紺 SET PROCESS=42 | WiFi 点灯、基板LED 消灯 |
| 5 | WiFi -- | 長いコード（3行で折返し、末尾 ~） | 赤 NG SERVER E9 (long text)（小さい文字） | ERROR 3秒点滅 |

## 6. ファイル構成

| ファイル | 内容 |
|---|---|
| `BarCodeReader02.ino` | setup()/loop()・状態遷移・押しボタンの動作・情報ページ・デモ表示 |
| `AppConfig.{h,cpp}` | `/config.txt`・`/wifi.txt` の読書き（検証・既定値・安全な保存） |
| `NetManager.{h,cpp}` | Wi-Fi（最良 AP の選択・再接続・RSSI・10分で再起動） |
| `Scanner.{h,cpp}` | リーダーの受信（Serial1, CR/LF か 50ms で区切る, 待ち行列 8件） |
| `SettingCode.{h,cpp}`, `WifiQr.h` | 設定コード（Set_～ / WIFI: QR）の解析と実行 |
| `Sender.{h,cpp}` | サーバーへの送信（接続・送信・返信待ちを止めずに行う） |
| `BtKeyboard.{h,cpp}`, `KeyLayout.h` | Bluetooth キーボード（ブラウザの画面を開き直す）・JIS/US の打ち分け |
| `Console.{h,cpp}` | 保守コンソール（1行ずつのコマンド・`put` でファイル受信。USB とリモートの両方から） |
| `ConOut.{h,cpp}` | 出力先 `Con`（USB シリアル ＋ ログイン中のリモートへ同じ内容を出す） |
| `Health.{h,cpp}` | 前回の終わり方（WDT か・どこで固まったか。scratch レジスタ）・loop の時間・空きメモリ・起動の履歴 |
| `OtaUpdater.{h,cpp}`, `OtaJson.h` | OTA（version.json を読み、新しい版を firmware.bin に保存して MD5 を確認 → 再起動で書換え） |
| `RemoteConsole.{h,cpp}` | Wi-Fi（TCP, 既定 2323）越しのコンソール。パスワード・1台だけ・止めない送信 |
| `fs_sample/` | `/config.txt`・`/wifi.txt` のサンプル（`data/` にコピーして使う） |
| `../tools/bcr_fs.py` | PC から FS へファイルを送る・コマンドを打つツール（USB シリアル / `--host` で Wi-Fi） |
| `../tools/test_server.py` | 試験用サーバー（本番と同じ返信、異常系も再現） |
| `../tools/longrun.py` | 連続運転試験（`stat raw` を一定間隔で CSV に記録、再起動の検出、まとめ） |
| `../tools/make_release.py` | OTA 用の `.bin` と `version.json` を作る（GitHub Actions からも使う） |
| `../.github/workflows/release.yml` | タグ `v<版>` の push でビルドして Release を作る |
| `../tools/make_setting_codes.py` | 設定バーコード / Wi-Fi QR の印刷用シート（PDF）を作る |
| `Version.h` | 版数（FW_VERSION = 1000〜） |
| `Pins.h` | ピン定義（基板 V1.00 / 試作を `BOARD_REV` で切替）・LCD の SPI 速度と向き |
| `Buttons.{h,cpp}` | 押しボタン SW2〜SW5（デバウンス 20ms、押した瞬間・長押しを1回だけ通知） |
| `Leds.{h,cpp}` | 状態 LED（点灯・点滅・一定時間点灯を millis() で管理） |
| `Ui.{h,cpp}` | LCD の画面（起動画面・運用画面・情報ページ。変わった欄だけ描き直す）・バックライト |


