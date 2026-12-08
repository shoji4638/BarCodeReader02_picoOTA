# BarCodeReader02 プログラム仕様書（現行 MicroPython 版 Ver.901 の解析）

| 項目 | 内容 |
|---|---|
| 対象 | `main.py` (Ver.901) / `ota.py` / `ili9341.py` / `xglcd_font.py` / `fonts/Unispace12x24.c` |
| 実行環境 | Raspberry Pi Pico 2 W + MicroPython |
| 目的 | Arduino IDE (C/C++) 版へ移植するための現行仕様の確定 |
| 作成日 | 2026-12-08 |
| ブランチ | `beta01` |

---

## 1. システム概要

シリアル（UART）接続のバーコード／QRコードリーダーで読み取ったコードに **工程コード** を付加し、
Wi-Fi 経由で社内サーバー（TCPソケット）へ送信する端末。

```
[バーコードリーダー] --UART 9600bps--> [Pico 2 W] --Wi-Fi / TCP:12345--> [管理PC 10.16.1.41]
                                          |
                                          +-- ILI9341 TFT 320x240 (状態表示)
                                          +-- 状態LED x4 + 基板LED
                                          +-- 起動時 GitHub から OTA 更新 (main.py 置換)
```

主な機能

1. 起動時、登録済みSSIDの中から **RSSIが最も強いAP** を自動選択
2. GitHub 上の `version.json` と比較し、新しければ `main.py` を **OTA更新** して再起動
3. Wi-Fi 接続後、UART受信割込みでバーコードを読み取り
4. `<コード>_<工程コード>` 形式でサーバーへ送信し、応答を受信
5. 特殊バーコード `Set_PROCESS_XX` により **工程コードを現場で変更**（Ver.900/901 で追加）
6. 運用中、10秒ごとに RSSI を画面表示（色分け）、Wi-Fi切断時は自動リセット

---

## 2. ハードウェア構成

### 2.1 ピンアサイン

| GPIO | 方向 | 機能 | 備考 |
|---|---|---|---|
| GP6  | OUT | SPI0 SCK  | ILI9341 |
| GP7  | OUT | SPI0 MOSI | ILI9341（MISO未使用） |
| GP13 | OUT | LCD CS    | |
| GP14 | OUT | LCD RST   | |
| GP15 | OUT | LCD D/C   | |
| GP16 | OUT | UART0 TX  | リーダーへ（実質未使用） |
| GP17 | IN  | UART0 RX  | リーダーから受信 |
| GP20 | OUT | LED_ERROR | エラー時点灯 |
| GP21 | OUT | LED_DB    | サーバー接続処理中に点灯 |
| GP22 | OUT | LED_CODE  | バーコード読取処理中に点灯 |
| GP26 | OUT | LED_WIFI  | Wi-Fi 接続中点滅／接続で点灯 |
| "LED"| OUT | 基板LED   | 初期化のみ（未使用） |
| GP8/10/11/12, GP0 | — | XPT2046 タッチ (SPI1) | **main.py では未使用**（`led_tutch.py`/`tuouch_dots.py` の試験用） |

### 2.2 周辺デバイス設定

| デバイス | 設定 |
|---|---|
| SPI0 (LCD) | 51.2 MHz 指定（※ILI9341 の規格上の書込み上限は約10MHz。実機では動作している） |
| ILI9341 | rotation=90（横向き）, width=320, height=240, BGR, カスタムガンマ, RGB565 |
| フォント | Unispace 12x24 固定幅（MikroElektronika GLCD形式）ASCII 0x20–0x7F のみ |
| UART0 | 9600bps, 8N1, 受信割込み `IRQ_RXIDLE`（受信アイドル検出＝1フレーム受信完了） |
| バーコードリーダー | 読取データの末尾に **CR(\r) 1文字** が付く前提 |

---

## 3. デバイス内ファイル（Flash上）

| ファイル | Git管理 | 形式 | 内容 |
|---|---|---|---|
| `main.py` | ○ | — | 本体（OTAで置換対象） |
| `version.json` | ○ | `{"version": 901}` | 現在のバージョン（整数） |
| `ssid_list.txt` | ×（*.txt を ignore） | CSV `SSID,PASSWORD` 1行1件 | 接続候補AP一覧 |
| `config.txt` | ×（*.txt を ignore） | CSV `process_code,XX` | 工程コード（2文字） |
| `ota.py`, `ili9341.py`, `xglcd_font.py`, `fonts/Unispace12x24.c` | ○ | — | ライブラリ（OTA対象外） |
| `WIFI_CONFIG.py` | **○（追跡されている）** | — | 旧版用。現行 main.py では未使用 |

CSV読込仕様（`read_csv_file`）: 1行ずつ読み、前後空白除去、`,` で分割し `{列0(bytes): 列1(str)}` の辞書にする。

---

## 4. 処理フロー

### 4.1 全体シーケンス

```mermaid
flowchart TD
    A[電源ON] --> B[I/O・LED・SPI・LCD初期化<br/>config.txt 読込]
    B --> C[ssid_list.txt 読込]
    C --> D[Wi-Fiスキャン<br/>登録SSIDのうち最大RSSIを選択]
    D --> E[OTA: AP接続→ version.json 取得]
    E -->|latest > current| F[main.py ダウンロード<br/>version.json 更新→ 再起動]
    E -->|最新| G[バージョン表示 10秒待ち]
    G --> H[Wi-Fi接続 / IP情報表示]
    H --> I[UART0 初期化・RXIDLE割込み登録<br/>Ready to read]
    I --> J{メインループ 10秒周期}
    J -->|接続中| K[スキャンしてRSSI表示]
    K --> J
    J -->|切断| L[LED_ERROR点灯 5秒後 リセット]
    I -.割込み.-> M[バーコード処理 4.3]
```

### 4.2 起動処理の詳細

| 手順 | 処理 | 画面表示 | 失敗時 |
|---|---|---|---|
| 1 | LED全OFF, SPI0/LCD/フォント初期化 | `BarCode Reader` / ` WiFi Scan.....` | LED_ERROR点灯, `sys.exit` |
| 2 | `config.txt` 読込 → `config_dic` | — | 同上 |
| 3 | LED_WIFI点灯, `ssid_list.txt` 読込 | — | 同上 |
| 4 | `scan_best_wifi`: スキャン結果と登録SSIDを突合、RSSI最大を選択 | `RSSI: SSID` 一覧 | `sys.exit` |
| 5 | 選択SSIDとPWを表示 | `Best WiFi SSID` / SSID / `Password` | — |
| 6 | `OTAUpdater` 生成（4.4） | `On_Ver:901->OTA:` + 最新版（同一=青, 差異=赤） | LED_ERROR, `sys.exit` |
| 7 | 10秒待機 | | |
| 8 | `wifi_connect`: 接続待ち（1秒周期、LED_WIFI点滅、`*` 表示） | `WiFi connected!` / SSID / IP / MASK / GW / DNS | LED_ERROR, `sys.exit` |
| 9 | UART0 初期化、RXIDLE割込み登録 | `BarCodeReader Ver:xxx` / ` Start IRQ StandBy` / ` Ready to read`(青) | 同上 |

### 4.3 バーコード受信処理（UART割込みハンドラ `show_received_message`）

```mermaid
sequenceDiagram
    participant R as Reader
    participant P as Pico
    participant S as Server(10.16.1.41:12345)
    R->>P: "ABC123\r" (UART)
    Note over P: LED_CODE ON, 画面クリア<br/>"BarCode Reader"
    P->>P: uart.read() → code_cheak()
    alt 先頭が "Set_PROCESS"
        P->>P: config.txt に process_code,XX を書込
    end
    Note over P: 画面: "ABC123_XX", LED_CODE OFF
    Note over P: LED_DB ON
    P->>S: TCP connect
    P->>S: sendall("ABC123_XX")
    S-->>P: 応答(最大4096byte, UTF-8)
    P->>S: close
    Note over P: LED_DB OFF, "SUCCESS!:nnnms"
```

1. 開始時刻取得（`ticks_ms`）、LED_CODE 点灯、画面クリア → `BarCode Reader`
2. `uart.read()` で受信バッファ全体を取得
3. `code_cheak()`
   - 受信が `bytes` なら **末尾1バイト（CR）を除去** し UTF-8 デコード
   - 先頭が `Set_PROCESS` なら `config_rewrite()`：
     文字列の **[12:14]**（`Set_PROCESS_` の直後2文字）を `config.txt` に `process_code,XX` として上書き
4. 送信文字列 = `<受信コード>_<config_dic['process_code']>` を表示（白）
5. ソケット生成 → `Socket OK`(青) / `Socket NG`(赤)
6. `connect(10.16.1.41, 12345)` → 失敗時 `Connect NG`(赤), LED_ERROR, **`sys.exit`**
7. `sendall(送信文字列)` → `recv(4096)` → 応答をシリアルに出力（内容判定なし）
8. close、処理時間を `SUCCESS!:nnnms` 表示

### 4.4 OTA 更新（`ota.py` / `OTAUpdater`）

| 項目 | 内容 |
|---|---|
| ベースURL | `https://raw.githubusercontent.com/shoji4638/BarCodeReader02_picoOTA/` |
| バージョンURL | `<ベース>main/version.json` |
| ファームURL | `<ベース>main/main.py` |
| 判定 | `current_version < latest_version`（整数比較） |
| 更新手順 | ① AP接続（タイムアウトなし） ② version.json 取得 ③ 新版なら main.py 取得 → `latest_code.py` に保存 → `version.json` 更新 → `latest_code.py` を `main.py` にリネーム → `machine.reset()` |
| 対象 | **main.py のみ**（ライブラリ・フォントは更新されない） |
| version.json 不在時 | version=0 として作成 |

### 4.5 メインループ（10秒周期）

- `wlan.status()==3`（接続済み）の場合、スキャンして接続中SSIDのRSSIを画面最下行(y=216)に表示

| RSSI | 表示色 |
|---|---|
| > -50 dBm | 緑 |
| > -60 dBm | 青 |
| > -70 dBm | 黄 |
| それ以下 | 赤 |

- 未接続の場合：LED_ERROR点灯 → 5秒後 `machine.reset()`

---

## 5. 通信仕様（サーバー間）

| 項目 | 内容 |
|---|---|
| プロトコル | TCP（1件ごとに接続→送信→受信→切断） |
| 接続先 | `10.16.1.41:12345`（ハードコード） |
| 送信データ | `<コード>_<工程コード>` UTF-8、終端文字なし |
| 例 | `4901234567894_03` |
| 受信 | 最大4096byte を1回 `recv`。内容は表示のみで判定しない |
| タイムアウト | 設定なし（OS既定） |

---

## 6. 表示仕様（LCD 320x240 横向き、1行=24px、x_offset=10, y_offset=10）

| 行 (y) | 待機画面 | 読取時 |
|---|---|---|
| 0 (10) | — | `BarCode Reader` |
| 1 (34) | `BarCodeReader Ver:901` | `<コード>_<工程>` |
| 2 (58) | ` Start IRQ StandBy` | ` Socket OK/NG` → `SUCCESS!:nnnms` |
| 3 (82) | ` Ready to read`(青) | ` Connect NG`（失敗時） |
| 9 (216) | `<SSID>` + RSSI(色分け, x=228) | 同左 |

---

## 7. LED仕様

| LED | 点灯条件 | 消灯条件 |
|---|---|---|
| LED_WIFI (GP26) | 起動〜接続まで点灯、接続待ち中は1秒周期で点滅 | — |
| LED_CODE (GP22) | バーコード受信処理開始 | 受信データ正常処理後 |
| LED_DB (GP21) | ソケット処理開始 | サーバー接続成功時 |
| LED_ERROR (GP20) | 各種エラー / Wi-Fi切断 | Wi-Fi接続成功時のみ消灯 |

---

## 8. 現行コードの問題点（移植時に修正すべき事項）

| No | 重要度 | 箇所 | 内容 |
|---|---|---|---|
| 1 | 高 | メインループ | `import machine` が無く `machine.reset()` が NameError → **自動リセットが機能しない**（例外ハンドラ内でも再発し停止） |
| 2 | 高 | 割込みハンドラ | 通信エラー時 `sys.exit(1)` で **プログラム全体が停止**。サーバー一時停止だけで端末が使用不能になる |
| 3 | 高 | `Set_PROCESS` | `config.txt` は書換わるがメモリ上の `config_dic` は未更新 → **再起動まで反映されない**。さらに設定用コード自体も通常データとしてサーバーへ送信される |
| 4 | 中 | 割込みハンドラ | 一般例外時に return せず送信処理へ進む（`received_str` 未定義）。`clinet` の綴り誤りで `client=None` が効いていない |
| 5 | 中 | `code_cheak` | 入力が bytes 以外（None）の場合、未定義変数を return → 例外 |
| 6 | 中 | `scan_best_wifi` | 登録SSIDが1件も見つからないと SSID が空 → `KeyError` で起動停止。リトライなし |
| 7 | 中 | OTA | `connect_wifi` にタイムアウトなし（無限待ち）。HTTPエラー（404以外）や JSON 異常を考慮せず。response を close していない |
| 8 | 中 | メインループ | 運用中10秒ごとの `wlan.scan()` はチャネル走査で通信が途切れ、読取と重なると送信遅延・失敗の原因 |
| 9 | 中 | セキュリティ | `WIFI_CONFIG.py`（SSID/パスワード平文）が .gitignore 記載前にコミットされ **リポジトリに残存**。シリアルにもパスワードを出力 |
| 10 | 低 | 表示 | `'Best　WiFi　SSID'` に全角スペースがあり、フォント範囲外のため描画が途中停止 |
| 11 | 低 | 通信 | 送信に終端文字なし・応答内容の判定なし（サーバー側でOK/NGを返しても端末は成功表示） |
| 12 | 低 | 末尾CR除去 | 末尾1byteを無条件に削除。リーダー設定がCRLFやサフィックス無しだと文字化け／欠落 |
| 13 | 低 | SPI | 51.2MHz はILI9341規格外（実際はRP2350のクロック分周で近い値に丸められる） |

---

## 9. Arduino IDE (C/C++) 移植方針（案）

### 9.1 開発環境

| 項目 | 選定 |
|---|---|
| ボードパッケージ | **arduino-pico**（Earle F. Philhower 版）→ ボード「Raspberry Pi Pico 2W」 |
| Wi-Fi | `WiFi.h`（CYW43）、`WiFiMulti` で複数SSID＋RSSI最大選択も可 |
| TCP | `WiFiClient` |
| LCD | `Adafruit_ILI9341` + `Adafruit_GFX`（または TFT_eSPI）。Unispace12x24 は GFX フォントへ変換 or 内蔵フォント size2 |
| ファイル | `LittleFS`（`ssid_list.txt`, `config.txt` を継承） |
| UART | `Serial1`（UART0）を `setTX(16)/setRX(17)` で割当、9600bps |
| OTA | `HTTPUpdate`（arduino-pico 内蔵）で **`.bin` ファームウェア** を取得し Flash 更新。`version.json` 比較方式は継承 |

### 9.2 構造変更点

| 現行(MicroPython) | 移植後(Arduino) |
|---|---|
| UART IRQ 内で全処理（表示・通信） | `loop()` で `Serial1` をポーリング、CR/LF を区切りとして1行受信 → 状態機械で処理（割込み内で重い処理をしない） |
| `main.py` テキストを OTA | コンパイル済み `firmware.bin` を OTA（GitHub Releases or raw）。HTTPS 証明書扱いを要検討 |
| `sys.exit` で停止 | エラー表示＋リトライ／ウォッチドッグ (`rp2040.wdt_begin`) で自己回復 |
| 定期 `wlan.scan()` | `WiFi.RSSI()` で接続中APのRSSI取得（スキャン不要） |
| 定数ハードコード | `config.txt` に `server_ip`, `server_port` 等も追加可能に |
| `Set_PROCESS_XX` | 即時メモリ反映＋保存、サーバーへは送信しない（仕様確認要） |

### 9.3 想定モジュール分割

```
BarCodeReader02/
├── BarCodeReader02.ino   … setup()/loop()・状態機械
├── config.h              … ピン定義・定数
├── AppConfig.{h,cpp}     … LittleFS: ssid_list.txt / config.txt 読書き
├── NetManager.{h,cpp}    … 最良AP選択・接続・再接続・RSSI
├── Display.{h,cpp}       … ILI9341 画面レイアウト
├── Leds.{h,cpp}          … 状態LED
├── Scanner.{h,cpp}       … UART受信・行区切り・コマンド判定
├── Sender.{h,cpp}        … TCP送受信（タイムアウト付き）
└── OtaUpdater.{h,cpp}    … version.json 比較・HTTPUpdate
```

### 9.4 確認したい事項（次工程の前に決定）

1. サーバーの応答形式（OK/NG の判定をしたいか、送信に終端 `\r\n` を付けてよいか）
2. `Set_PROCESS_XX` のコードはサーバーへも送るべきか
3. OTA を継続するか（`.bin` 方式でよいか、置き場所は GitHub Releases でよいか）
4. LCD フォント（現行と同じ見た目が必要か、Adafruit GFX 標準フォントでよいか）
5. サーバーIP/ポートを設定ファイル化するか
