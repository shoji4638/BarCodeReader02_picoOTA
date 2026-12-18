# 変更履歴（BarCodeReader02 Arduino 版）

版数は `BarCodeReader02/Version.h` の `FW_VERSION`。新しいものを上に追加する。
MicroPython 版（〜Ver.901）の履歴は git log（main ブランチ）を参照。

## v1000 step9 — 2026-12-18（ブランチ ArduinoIDE）

開発ステップ9：ウォッチドッグ・連続運転試験（仕様書 12.1）。

- Health（新規）: **前回どう終わったか**をウォッチドッグの scratch レジスタ（WDT の再起動では消えない）で記録
  - 動作中は ALIVE・今の処理の区間・起動からの秒数を書き、自分で再起動するときだけ CLEAN＋理由にする。
    起動時に ALIVE が残っていれば WDT と判定し、**どの処理の途中で固まったか**（`WDT in Net` など）が分かる
  - 起動画面に `Last` 行、`/bootlog.txt`（起動ごとに1行, 直近 30行）、`/health.txt`（起動回数・WDT 回数の累計）
  - loop() の区間ごとの最大時間、loop 1回の最大（OTA を除く）、空きメモリ（最小）を記録
- コンソール `stat`（人向け）/ `stat raw`（1行の key=value）/ `wdt test yes`（わざと固まって WDT を試す）
- ウォッチドッグを setup() の最初から有効に（LCD・FS の初期化で固まっても再起動する）
- 情報ページの最後の行に起動回数と WDT 回数。動作時間は 64bit（49.7日で戻らない）
- tools/longrun.py（新規）: 連続運転試験。`stat raw` を一定間隔で CSV に記録、再起動の検出（前回の終わり方も）、
  切断時のつなぎ直し、`--scan-every` で読取りの模擬、終わりにまとめ。模擬の本体で試験（再起動の検出・件数の合計）
- tools/bcr_fs.py: TCP が切れたことを知らせる（longrun.py 用）
- 実機確認（2026-12-18）: `wdt test yes` → `WDT in Console (up 0h00m31s)`、/bootlog.txt に SOFT RESET（UF2 書込み）/ POWER ON / REBOOT console / WDT が正しく残る。
  運用中の区間の最大は Bt 1.7ms・Net 1.3ms・Ui 10ms（ウォッチドッグ 8秒に対し十分小さい）
- 修正: 「loop 1回の最大」に起動処理の時間（20.6秒）が入っていた → setup() の最後から測る。起動の前半（約 4.8秒）でもウォッチドッグを蹴る

## v1000 step8 修正 — 2026-12-18（ブランチ ArduinoIDE）

実機で OTA を試験（PC の HTTP サーバーから v1000 → v1001。717KB を 18秒、設定・Wi-Fi は残る）。その結果から:

- 再起動の前に Wi-Fi を切断する（`WiFi.disconnect()`）。OTA 後の起動で最初の接続が `link lost while DHCP` で切れていた
  （AP に古い接続が残っていたためと考えられる）。リモート接続も先に閉じる
- 更新後の起動で、書換え指示 `otacommand.bin`（中身はブートローダーが消し済み）もファイルごと消す
- GitHub のプレリリース v1001-test から HTTPS で更新できることも確認（717KB を 24秒。github.com → release-assets のリダイレクトに追従）
- 再起動前の切断を入れても、起動直後の最初の接続が `link lost while DHCP` になるのは変わらなかった（5秒後のやり直しでつながる）。
  原因を絞るため、ログに CYW43 のリンク状態・リンクが張れてから切れるまでの時間・起動からの秒数を出す
- 診断ログ（link=-1 FAIL を 3.1秒後 / link=-2 NONET を 0.6秒後）と CYW43 ドライバのソースから原因が分かった:
  `beginNoBlock` は参加を「依頼」した直後に戻る（ドライバが依頼の時点で join_state=1 にし、arduino-pico は 1 を接続済みとみなす）。
  つまり「DHCP 中にリンクが切れた」のではなく、**参加そのものが失敗していた**（AP が見つからない / 失敗）
  - WAIT IP の失敗理由を正しく表示: `AP not found (NONET)` / `join failed (FAIL)` / `auth failed (password?)`
  - NONET / FAIL のときは、同じ AP を 1秒おいて 2回までやり直す（5秒待って全体をスキャンし直す前に）。BADAUTH はやり直さない
  - 実機で確認（step8d, 電源投入2回）: 1回目は2回とも `join failed (FAIL)`（依頼から 3101ms）→ 1秒後のやり直しで接続。
    起動から接続まで約 5秒短くなった（全体の再スキャン・5秒待ちが不要に）。起動直後の1回目だけ約3.1秒で失敗する原因は CYW43 / AP 側で未解明

## v1000 step8 — 2026-12-17（ブランチ ArduinoIDE）

開発ステップ8：OTA（GitHub Releases からの自動更新, 仕様書 11章）。

- OtaUpdater（新規）: `<ota_url>version.json` を読み、`version` > FW_VERSION なら `.bin` を LittleFS の `firmware.bin` に保存しながら
  大きさ・MD5 を確認 → 書換え指示（PicoOTA）→ 再起動。OTA ブートローダーが写して新しい版で起動する
  - HTTPS（証明書は検証しない。中身は md5 で確認）。GitHub の latest/download のリダイレクトに従う。`http://` も可（PC で試験）
  - 起動時（`ota_enable=1`）/ `Set_OTA` / コンソール `ota`・`ota check`・`ota status`。運用中は送信中でないときに行う
  - ダウンロード中だけウォッチドッグを 16秒にして蹴り続ける。20秒止まったら中止。失敗したら今の版のまま（firmware.bin も消す）
  - 基板ごとの .bin（V1.00: `bin`、試作: `bin_proto`）
  - 更新後の起動で結果を確認（`/ota_last.txt`）。入れても版が変わらなかった版は `/ota_skip.txt` に残し、自動では入れない（再起動の繰返し防止）
  - Release がまだ無い（404）ときは起動画面 `NO REL`（エラーにしない）
- OtaJson.h（新規）: version.json の読み取り。PC で試験（15項目）
- 起動画面に途中経過（`Ui::bootProgress`）。情報ページの OTA 行に Release の版
- tools/make_release.py（新規）: `.bin` から `version.json`（size・md5）を作る。UF2 を渡したら止める
- .github/workflows/release.yml（新規）: タグ `v<版>` の push で2基板分ビルド → Release（Latest）。タグと FW_VERSION が違えば止める
- ※ BearSSL（HTTPS）が入ったため、プログラムは約 108KB 増えて 693KB（33%）

## v1000 step7 + リモートコンソール — 2026-12-17（ブランチ ArduinoIDE）

USB シリアルで行っていたコマンド・設定変更を **Wi-Fi（TCP）越し**にもできるようにした（仕様書 5.4）。

- RemoteConsole（新規）: `remote_enable=1` と `remote_password`（4文字以上）で、ポート `remote_port`（既定 2323）に待ち受ける。
  telnet / nc / PuTTY / `bcr_fs.py --host` でつなぎ、パスワードを入れると USB と同じコマンドが使える（`put` も可）
  - 同時に1台。3回まちがえると 60秒 受付停止。30秒パスワードなし・10分操作なしで切る。`exit` / `quit`
  - ログイン中は本体のログも流れる。USB とリモートのどちらで打ったかを相手側に表示（パスワードは伏字）
  - 送信は 8KB のリングバッファから `loop()` で少しずつ（本体を止めない）。受け取らない相手の分は捨てて知らせる
- ConOut（新規）: 出力を `Con` にまとめた（`Serial.print` → `Con.print`。USB ＋ リモートへ）
- Console: 入力元（USB / リモート）ごとに行をためる。`remote`（状態）・`remote kick`・`exit` を追加
- 新しい設定 `remote_enable` / `remote_port` / `remote_password`（`show`・`get`・`cat` では伏字）。新しい設定コード `Set_REMOTE_OFF`
- 情報ページの IP 行に `R2323`（待受け中）/ `R2323*`（接続中）
- tools/bcr_fs.py: `--host IP[:port]` と `--password`（または環境変数 BCR_PASSWORD）で Wi-Fi 越しに `cmd` / `put` / `putdir`。
  Wi-Fi 越しだけなら pyserial は不要
- Modbus TCP・Bluetooth は見送り（理由は仕様書 5.4）

## v1000 step7 修正 — 2026-12-12（ブランチ ArduinoIDE）

- **SW3 で画面が更新されるだけで工程の画面が開かない**不具合の修正。
  原因: step2〜5 の版が作った `/config.txt` に当時の既定値 `bt_refresh_key=f5` が保存されており、
  UF2 を書き込んでも FS は消えないため、step7 でも F5 のままだった（URL を打つのは `url` のときだけ）
- 設定ファイルの版 `config_version`（新規, 2）を追加。版が無い / 1 のファイルを読んだら1回だけ移行する:
  当時の既定値のまま残っている `bt_refresh_key=f5` → `url`、`server_host=10.16.1.41` → `10.16.200.15`（自分で変えた値はそのまま）
- BT テストの結果欄に方法を出す: 緑 `BT PAGE 42`（画面を開き直した）/ 黄 `BT F5`（更新だけ。理由をシリアルに表示）
- README のうまくいかないときの表に追記

## v1000 step7 — 2026-12-11（ブランチ ArduinoIDE）

開発ステップ7：Bluetooth キーボードで PC のブラウザを更新。あわせて打合せの変更 ①〜③。

- ① サーバーの既定を **10.16.200.15:12345** に（`server_host` 既定値・サンプル・設定コードシートの既定 `Set_SERVER_10.16.200.15_12345`）。
  ※ すでに `/config.txt` がある本体は保存済みの値のまま。`Set_SERVER_10.16.200.15_12345` を読むか `set server_host 10.16.200.15`
- ② BT の名前を **`BCR_<BTアドレス下6桁>_<工程>`**（例 `BCR_A1B2C3_42`）に。`bt_name` を書けばその名前。工程を変えたら再起動で反映
- ③ BtKeyboard（新規）: 登録できたら（8/9/E2）**工程の画面を開き直す**（`bt_refresh_key=url`, 既定）
  - 4x → `line_detail.php?line=4x`、5x → `line_exit.php?line=4x`（52 → 42。line_exit.php はコーターのライン番号で開くことを kadoma_seisan で確認）、それ以外は F5
  - 英数（IME オフ）→ Ctrl+L → URL → Delete（自動補完を消す）→ Enter。`f5` / `ctrl_r` も選べる
  - KeyLayout.h（新規）: JIS / US 配列の打ち分け（`bt_kbd_layout`, 既定 jis）。PC で試験（URL の全文字・記号の位置・工程→画面）
  - ライブラリの `press()` では JIS の `_`(0x87)・英数(0x91) が送れないため、8バイトの報告を直接送る
  - BLE（既定）/ Classic。SW3・`Set_BT_TEST`・コンソール `bt test` で1回送る。`Set_BT_UNPAIR` / `bt unpair yes` で消去して再起動
  - ステータス行 BT●/○、基板 LED（点灯/点滅）、送れなかったときは補助欄に `BT OFF: page not updated`
- 新しい設定: `bt_kbd_layout`、`web_base_url`（空なら http://<server_host>/）。新しい設定コード `Set_BT_KEY_URL`
- 情報ページに BT の名前と接続状態。コンソール `bt`（状態・名前・アドレス・開く URL）
- 仕様書 10章を書き直し、5.1・4.1・13・14（未決事項1を決定）を更新
- 確認: BOARD_REV=100 / 0 の両方でビルド（プログラム 579KB = 27%）。警告は arduino-pico の HID ライブラリ自身のもののみ。**実機での確認はまだ**

## v1000 step5 修正 — 2026-12-11（ブランチ ArduinoIDE）

- **数字8桁だけの製番（枝番なし）を読んだときは `_0` を補って `<8桁>_0_<工程>` を送る**（例 `10403371` → `10403371_0_53`）。
  枝番付き（`_1` / `_A` / `_Z` など）や作業者・作業コードは従来どおり `_<工程>` だけ。
  実機試験で `10403371_53` が送られていたのを修正（サーバーは 製番_枝番_工程 の3つに分けて受入・コーター処理を行う）。
  MicroPython 版でも `_0` を付ける行はコメントになっていた
- tools/test_server.py: 枝番なしの製番を受けたら ※ を表示
- 仕様書 6章に送信文字列の規則を追記

## v1000 step5 — 2026-12-11（ブランチ ArduinoIDE）

開発ステップ5：サーバーへの送信。

- Sender（新規）: 1件ごとに接続 → `<コード>_<工程>\n` → 返信 → 切断。返信 8 / 9 / E2 / E1・E9・その他 を判定
  - 接続は arduino-pico の仕様で止まるため、`connect_timeout_ms` の範囲を 500〜6000 にした（ウォッチドッグ 8秒未満）
  - 返信待ち（既定 15秒）は止めない。待ちの間に読んだコードは待ち行列から順に送る
  - 返信の終わり = 改行 / 切断 / 300ms 途切れ（本番 gateway は改行なしで送って切断する。kadoma_seisan barcode_v2 で確認）
  - IP ならDNSを引かない、Nagle 無効。再送はしない
- .ino: 結果欄（緑 OK SEIBAN / OK、黄 NO ORDER、赤 NG SERVER / CONNECT / NO REPLY / NO WIFI と経過 ms）、
  LED3（青）送信中、LED4（赤）失敗 3秒。ブラウザ更新の条件判定（キー送出はステップ7）。情報ページに送信件数
- tools/test_server.py（新規）: 試験用サーバー。本番と同じ返信、`--reply` / `--delay` / `--no-reply` / `--newline`。PC で動作確認済み
- fs_sample/config.txt・仕様書 4.1/6/13・README を更新
- 確認: BOARD_REV=100 / 0 の両方で警告なしでビルド（プログラム 488KB = 23%）。**実機での確認はまだ**

## v1000 step4 — 2026-12-11（ブランチ ArduinoIDE）

開発ステップ4：バーコードリーダーと設定コード。

- Scanner（新規）: Serial1（UART0, GP16/GP17, 9600bps, FIFO 256）。CR/LF か 50ms の途切れで1件、
  表示できない文字を捨て前後の空白を除く、最大 128 文字、待ち行列 8件（あふれ・切捨ては数える）
- SettingCode（新規）: Set_PROCESS_XX / SERVER_<host>_<port> / BT_ON・OFF / BT_KEY_F5・CTRLR / WIFI_CLEAR /
  INFO / REBOOT を実行して保存。BT_TEST・BT_UNPAIR・OTA は受け付けてステップ7/8の案内を表示。
  `setting_code_enable=0` なら通常のコード扱い
- WifiQr.h（新規）: Wi-Fi 共有 QR（ZXing 形式）の解析。項目順自由、`\` エスケープ、"..." 外し、nopass、WEP は不可。
  PC で 12 通りの試験に合格（エスケープ・引用符・終端なし・不正形式など）
- .ino: 1件の処理（コード表示・LED2・設定コードは緑/赤で3秒・通常コードは表示のみ）。起動画面に Reader。
  情報ページに受信件数。WIFI: のパスワードは画面・ログで `****`
- NetManager: `onListChanged()`。AP 追加で、つながっている AP が一覧に残っていれば切らない
- Console: `scan <text>`（リーダーと同じ処理）、`scan`（受信件数）
- tools/make_setting_codes.py（新規）: 設定コードの印刷用 PDF（Code128 / QR）。生成した全 16 コードを zbar で読めることを確認
- 確認: BOARD_REV=100 / 0 の両方で警告なしでビルド（プログラム 481KB = 23%）。**実機での確認はまだ**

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
