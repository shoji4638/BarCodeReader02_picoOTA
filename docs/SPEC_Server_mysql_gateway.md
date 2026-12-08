# サーバー側プログラム解析書（mysql_gateway.py / copy_order_dennou2mysql.py）

| 項目 | 内容 |
|---|---|
| 対象 | `mysql_gateway.py`（TCPサーバー本体）, `copy_order_dennou2mysql.py`（Oracle→MariaDB 連携関数群） |
| 目的 | コードリーダー（Pico 2 W）との通信仕様の確定と、Arduino版移行に伴うサーバー側の変更点の整理 |
| 管理リポジトリ | `shoji4638/kadoma_seisan`（`work/mysql_gateway.py`, `work/copy_order_dennou2mysql.py`） |
| 実施状況 | **5.2 の 1〜5 を `barcode_v2` ブランチ（mysql_gateway.py v1.04 / copy_order_dennou2mysql.py v1.01）で実施済み**。変更履歴は同リポジトリの `_version.php`、詳細は `work/mysql_gateway_引継ぎ.md` |

> 注意: 本書の1〜4章は、いただいた `main` ブランチ版の解析。`kansou` ブランチ（v1.03）ではさらに、二重入力の無視（D-1）・取出の照合（工程5）・ロットまとめ・`#ORDER:` の受注取込が追加されている。改修はその `kansou` を土台にした。
| 作成日 | 2026-12-08 |

---

## 1. 全体構成

```
[Pico 2 W コードリーダー] x N台 (ライン41/42/43, 受入1X …)
        │ TCP :12345  1件ごとに 接続→送信→応答→切断
        ▼
[mysql_gateway.py]  0.0.0.0:12345 / listen 5 / 1スレッド逐次処理
        │                         │
        │ INSERT/UPDATE           │ SELECT（製番のときのみ）
        ▼                         ▼
[MariaDB production_kadoma]   [Oracle 電脳 (TDC_USER / TNK_USER)]
   task_file, order, coater_t, line_unit_m …
```

設定ファイル: `/home/emanak/work/config.txt`（`key=value` 形式）
`oracle_dsn / oracle_user / oracle_password / mariadb_host / mariadb_port / mariadb_user / mariadb_password / mariadb_db`

---

## 2. 受信データの解析（`parse_scan`）

受信データ（UTF-8）の前後の空白・改行を取り除き、右側から `_` で最大2回分割する。

| 種別 kind | 判定（先頭からの正規表現） | 例 | 意味 |
|---|---|---|---|
| `seiban` | `^\d{8}_` | `10398538_0_42` | 製番8桁 _ 口割れ番号 _ 工程ライン |
| `worker` | `^\d{6}_` | `123456_ABCD_42` | 作業者 |
| `work` | `^\d{3}_` | `019_Break_end_42` | 作業コード |
| `other` | それ以外 | | |

- 末尾が2桁の数字なら `line`（例 `42`）とし、その先頭1桁を `process`（例 `4`）とする
- **末尾の2桁は Pico 側の `process_code` が付けたもの**（`<バーコード>_<process_code>`）

| process（末尾2桁の先頭1桁） | 工程 | サーバーでの処理 |
|---|---|---|
| `1` | 受入 | `update_ukeire`：その製番_口割れの最新レコードの line を更新 |
| `4` | コーター | `update_coting`：コート回数・口割れ・ライン・工程・製番を更新 |
| その他 | — | 警告ログのみ |

---

## 3. 処理シーケンス（1件分）

```mermaid
sequenceDiagram
    participant P as Pico
    participant G as mysql_gateway
    participant M as MariaDB
    participant O as Oracle(電脳)
    P->>G: connect / send "10398538_0_42"
    G->>G: recv(1024) → strip → parse_scan
    G->>M: INSERT task_file(code_order, line, process)
    alt kind == seiban
        G->>O: init_oracle_client() / 受注情報 SELECT
        O-->>G: 受注データ
        G->>M: order に無ければ INSERT（put_maria_data）
        alt process == 4
            G->>M: update_coting（コート回数計算）
        else process == 1
            G->>M: update_ukeire
        end
        G-->>P: "8"
    else 製番以外
        G-->>P: "9"
    end
    G->>G: close
```

### 応答コード（現状）

| 応答 | 条件 |
|---|---|
| `8` | 製番を受信した（Oracle/MariaDB の処理結果に関係なく返す） |
| `9` | 製番以外を受信した |
| なし | 受信データが空のとき（ソケットも閉じない） |

※ DB への登録に失敗しても `8` / `9` が返るため、**コードリーダー側では成功と失敗を区別できない**。

---

## 4. 問題点

| No | 重要度 | 箇所 | 内容 |
|---|---|---|---|
| S1 | 高 | `start_server` | `try` が `while True` の外側にあるため、**1件で例外が出るとサーバー全体が停止**する（たとえば受信データの UTF-8 デコード失敗や、送信中の切断） |
| S2 | 高 | 全体 | **1スレッドで逐次処理**している。製番は Oracle 問合せに数秒かかるため、その間は他のラインのリーダーが待たされる。ソケットにタイムアウトがなく、応答しないクライアントが1台あるだけで全体が止まる |
| S3 | 高 | `get_oracle_info` | SQL を `'%s' % val` の文字列連結で組み立てている。`^\d{8}_` を満たしていれば後ろに任意の文字列を入れられるため、**SQLインジェクションが可能**。バインド変数を使うべき |
| S4 | 中 | 応答 | 失敗を示す応答がない（3章のとおり） |
| S5 | 中 | 空データ | `client_socket` を閉じないためリークする |
| S6 | 中 | `oracledb.init_oracle_client()` | 製番を受けるたびに呼んでいる。起動時に1回だけ呼べばよい |
| S7 | 低 | `update_coting` | order が見つからないと `result[0]` で IndexError になる（ログに出るだけで処理はスキップ） |
| S8 | 低 | `recv(1024)` 1回のみ | TCP では1回の recv で全データが届く保証がない（短いデータなので実害は小さい） |

---

## 5. 変更提案（Arduino版の端末と組み合わせて導入）

### 5.1 通信の取り決め v2（現行端末とも互換）

| 方向 | 形式 | 備考 |
|---|---|---|
| 端末 → サーバー | `<バーコード>_<process_code>\n`（UTF-8, LF で終端） | 現行サーバーは strip しているので **LF を付けても互換** |
| サーバー → 端末 | `8` / `9` / `E<数字>` を1行で返す | |

| 応答 | 意味 | 端末の表示 |
|---|---|---|
| `8` | 製番を登録した | 緑「OK 製番」 |
| `9` | 製番以外を登録した | 緑「OK」 |
| `E1` | MariaDB への登録に失敗 | 赤「NG DB」 |
| `E2` | 電脳（Oracle）に受注データなし | 黄「受注なし」（task_file への登録は済み） |
| `E9` | その他のサーバー内エラー | 赤「NG SERVER」 |

※ 端末は `8`/`9` 以外を「要確認」として扱うので、サーバーより先に端末を更新しても問題ない。

### 5.2 サーバー改修項目

1. 受信1件ごとに `try/except/finally` で囲み、必ず応答を返して `close` する（S1, S5）
2. `socketserver.ThreadingTCPServer` 等で**接続ごとにスレッドを分ける**。`settimeout(10)` を設定する（S2）
3. Oracle の SQL を `WHERE 製番 = :seiban` のバインド変数に変える（S3）
4. `insert_and_fetch` の戻り値で `E1`、Oracle の結果が `-1` か0件のとき `E2` を返す（S4）
5. `init_oracle_client()` は起動時に1回だけ呼ぶ（S6）
6. LF までまとめて受信する（S8）→ **見送り**。MicroPython 版のリーダーと `#ORDER:`（PHP）は LF を付けないため、LF を待つと時間切れまで待ってしまう。データが短いので、1回の recv で足りている
7. ~~このリポジトリで管理~~ → サーバーは `kadoma_seisan` で管理されている（実施済み）
