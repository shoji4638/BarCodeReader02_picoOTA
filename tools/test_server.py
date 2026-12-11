#!/usr/bin/env python3
# ============================================================
#  test_server.py  ―  BarCodeReader02 の試験用サーバー（本番 mysql_gateway の代わり）
# ------------------------------------------------------------
#  本番と同じ取り決め（仕様書 6章）で返信する。DB には何も書かない。
#    受信: "<コード>_<工程>\n"
#    返信: "8"（製番: 先頭が数字8桁＋_）/ "9"（それ以外）を改行なしで送って切断（本番と同じ）
#
#  使い方（PC の IP を本体の server_host に、ポートを server_port に設定する）:
#    python test_server.py                    … ポート 12345 で待つ
#    python test_server.py --port 23456
#    python test_server.py --reply E2         … 毎回 E2（受注なし）を返す。E1 / E9 / 任意の文字も可
#    python test_server.py --delay 3          … 3秒待ってから返す（返信待ちの表示の確認）
#    python test_server.py --delay 20         … reply_timeout_ms(15秒) を超える → 本体は NG NO REPLY
#    python test_server.py --no-reply         … 何も返さずに切断 → NG NO REPLY
#    python test_server.py --newline          … 返信の後ろに改行を付ける（どちらでも読めることの確認）
#  Windows ではファイアウォールの許可を求められたら「プライベート ネットワーク」を許可する。
# ============================================================
import argparse
import datetime
import re
import socket
import threading
import time

SEIBAN = re.compile(r"^\d{8}_")
NO_BRANCH = re.compile(r"^\d{8}_\d{2}$")   # 製番_工程（枝番なし）: 本番では工程の処理がずれる


def handle(conn, addr, a, n):
    with conn:
        conn.settimeout(30)
        data = b""
        try:
            while b"\n" not in data:
                chunk = conn.recv(1024)
                if not chunk:
                    break
                data += chunk
        except socket.timeout:
            pass
        text = data.decode("utf-8", errors="replace").strip()
        now = datetime.datetime.now().strftime("%H:%M:%S.%f")[:-3]
        if not text:
            print(f"{now} #{n} {addr[0]} (空の接続)")
            return
        reply = a.reply or ("8" if SEIBAN.match(text) else "9")
        if a.delay:
            time.sleep(a.delay)
        if a.no_reply:
            print(f"{now} #{n} {addr[0]} 受信 {text!r} → 返信なしで切断")
            return
        try:
            conn.sendall((reply + ("\n" if a.newline else "")).encode())
            warn = "  ※ 枝番なし（製番_枝番_工程 になっていない）" if NO_BRANCH.match(text) else ""
            print(f"{now} #{n} {addr[0]} 受信 {text!r} → 返信 {reply!r}{warn}")
        except OSError as e:
            print(f"{now} #{n} {addr[0]} 受信 {text!r} → 返信できず（{e}。本体が先に切った）")


def main():
    ap = argparse.ArgumentParser(description="BarCodeReader02 の試験用サーバー")
    ap.add_argument("--port", type=int, default=12345)
    ap.add_argument("--reply", help="毎回この返信にする（8 / 9 / E1 / E2 / E9 …）")
    ap.add_argument("--delay", type=float, default=0, help="返信までの秒数")
    ap.add_argument("--no-reply", action="store_true", help="返信せずに切断")
    ap.add_argument("--newline", action="store_true", help="返信に改行を付ける")
    a = ap.parse_args()
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("0.0.0.0", a.port))
    s.listen(16)
    ips = sorted({i[4][0] for i in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET)})
    print(f"待受け ポート {a.port}（この PC の IP: {', '.join(ips)}）。Ctrl+C で終了")
    n = 0
    try:
        while True:
            conn, addr = s.accept()
            n += 1
            threading.Thread(target=handle, args=(conn, addr, a, n), daemon=True).start()
    except KeyboardInterrupt:
        print("終了")


if __name__ == "__main__":
    main()
