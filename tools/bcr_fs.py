#!/usr/bin/env python3
# ============================================================
#  bcr_fs.py  ―  BarCodeReader02（Arduino 版）の FS へ USB シリアル / Wi-Fi でファイルを送る
# ------------------------------------------------------------
#  本体のコンソールの put コマンドを使う。FS 全体は消さず、指定したファイルだけを
#  置き換える（Arduino IDE の LittleFS Upload は FS 全体を書き換える）。
#  config.txt / wifi.txt を送ると、本体はすぐ読み直して反映する（再起動不要）。
#
#  必要なもの: Python 3.8 以上と pyserial（pip install pyserial）
#  ※ Arduino IDE のシリアルモニタは閉じてから使う（ポートを取り合うため）
#
#  使い方:
#    python bcr_fs.py ports                      … 接続中の Pico を探す
#    python bcr_fs.py put config.txt             … /config.txt へ送る（ポートは自動で探す）
#    python bcr_fs.py put wifi.txt               … /wifi.txt へ送る
#    python bcr_fs.py put my_wifi.txt /wifi.txt  … 送り先の名前を指定
#    python bcr_fs.py putdir ../BarCodeReader02/data … フォルダ内の config.txt / wifi.txt を送る
#    python bcr_fs.py cmd show                   … コンソールのコマンドを実行して結果を表示
#    python bcr_fs.py cmd "cat /config.txt"
#    python bcr_fs.py -p COM5 put config.txt     … ポートを指定（Linux/Mac は /dev/ttyACM0 など）
#
#  Wi-Fi 越し（リモートコンソール。本体で remote_enable=1 と remote_password を設定しておく）:
#    python bcr_fs.py --host 10.16.200.123 cmd show          … パスワードは聞かれる
#    python bcr_fs.py --host 10.16.200.123:2323 put config.txt
#    （パスワードは --password か 環境変数 BCR_PASSWORD でも渡せる）
#    ※ Wi-Fi 越しに wifi.txt を送ると、本体はすぐつなぎ直すことがある（今の AP が消えたとき）
#
#  送り方（本体側の取り決め, Console.cpp）:
#    "put /name" → 本体が "READY" → 1行ずつ送る → "." だけの行で終わり → "OK: ..." / "NG: ..."
#    "." で始まる行は先頭に "." を足して送る（ドット詰め）。最大 16KB, 1行 255 バイト
# ============================================================
import argparse
import os
import sys
import time

import getpass
import socket

try:
    import serial
    from serial.tools import list_ports
except ImportError:          # Wi-Fi 越し（--host）だけなら pyserial は要らない
    serial = None
    list_ports = None

RPI_VID = 0x2E8A          # Raspberry Pi（Pico / Pico 2 W）の USB ベンダー ID
MAX_BYTES = 16 * 1024
MAX_LINE = 255
PROMPT = b"\n> "
SEND_FILES = ("config.txt", "wifi.txt")


def need_serial():
    if serial is None:
        sys.exit("pyserial がありません:  pip install pyserial（Wi-Fi 越しなら --host）")


class TcpPort:
    """リモートコンソール（TCP）を pyserial と同じ使い方にする"""
    def __init__(self, host, port, password):
        try:
            self.s = socket.create_connection((host, port), timeout=5)
        except OSError as e:
            sys.exit(f"{host}:{port} につながりません（remote_enable=1 ですか？ Wi-Fi は？）: {e}")
        self.s.settimeout(0.1)
        self.pending = b""
        self.closed = False
        print(f"[tcp] {host}:{port}")
        raw = read_until(self, [b"password: ", b"BUSY", b"LOCKED"], 5.0)
        if b"password: " not in raw:
            show(raw)
            sys.exit("ログインできません（他の端末が接続中 / パスワード違いで 60秒 停止中）")
        self.write(password.encode("utf-8") + b"\r\n")
        raw = read_until(self, [b"OK", b"NG"], 5.0)
        if b"OK" not in raw:
            sys.exit("パスワードが違います")
        read_until(self, [PROMPT], 2.0)        # ログインのあいさつとプロンプトを読み捨てる

    def read(self, n):
        if self.pending:
            b, self.pending = self.pending[:n], self.pending[n:]
            return b
        try:
            b = self.s.recv(n)
        except socket.timeout:
            return b""
        except OSError:
            return b""
        if not b:                              # 相手が切った
            self.closed = True
            time.sleep(0.1)
        return b

    def write(self, data):
        self.s.sendall(data)

    def flush(self):
        pass

    def reset_input_buffer(self):
        self.pending = b""
        end = time.time() + 0.2
        while time.time() < end and self.read(4096):
            pass

    def close(self):
        try:
            self.write(b"exit\r\n")
            time.sleep(0.2)
        except OSError:
            pass
        self.s.close()


def open_tcp(spec, password):
    host, _, port = spec.partition(":")
    port = int(port) if port else 2323
    if password is None:
        password = os.environ.get("BCR_PASSWORD") or getpass.getpass(f"{host} のパスワード: ")
    return TcpPort(host, port, password)


def find_ports():
    need_serial()
    return [p for p in list_ports.comports() if p.vid == RPI_VID]


def open_port(name):
    need_serial()
    if not name:
        ports = find_ports()
        if not ports:
            sys.exit("Pico が見つかりません。USB をつなぐか、-p でポートを指定してください")
        if len(ports) > 1:
            sys.exit("Pico が複数あります。-p で指定してください: " + ", ".join(p.device for p in ports))
        name = ports[0].device
    try:
        ser = serial.Serial(name, 115200, timeout=0.1)
    except serial.SerialException as e:
        sys.exit(f"{name} を開けません（シリアルモニタを閉じましたか？）: {e}")
    try:
        ser.dtr = True        # arduino-pico は DTR で「つながった」と判断する（pyserial の既定でも True）
    except (OSError, serial.SerialException):
        pass
    print(f"[port] {name}")
    return ser


def read_until(ser, marks, timeout):
    """marks のどれかが出るか timeout 秒たつまで読む。読んだ bytes を返す"""
    buf = b""
    end = time.time() + timeout
    while time.time() < end:
        chunk = ser.read(256)
        if chunk:
            buf += chunk
            if any(m in buf for m in marks):
                # 続きの行（警告など）も拾うため少しだけ待つ
                time.sleep(0.1)
                buf += ser.read(4096)
                break
    return buf


def show(raw):
    text = raw.decode("utf-8", errors="replace").replace("\r", "")
    for line in text.split("\n"):
        if line.strip() in ("", ">"):
            continue
        print("  | " + line)


def sync(ser):
    """受信中の put があれば中止させ、入力途中の行を捨てて、プロンプトを待つ"""
    ser.reset_input_buffer()
    ser.write(b"\x03\n")
    read_until(ser, [PROMPT], 1.0)
    ser.reset_input_buffer()


def run_cmd(ser, command, timeout=3.0):
    ser.write(command.encode("utf-8") + b"\n")
    raw = read_until(ser, [PROMPT], timeout)
    # 先頭はエコーされたコマンド行なので除く
    text = raw.split(b"\n", 1)[1] if b"\n" in raw else raw
    return text


def load_lines(path):
    with open(path, "rb") as f:
        data = f.read()
    if data.startswith(b"\xef\xbb\xbf"):            # メモ帳の BOM を除く
        data = data[3:]
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError:
        sys.exit(f"{path}: UTF-8 で保存してください（Shift_JIS は不可）")
    text = text.replace("\r\n", "\n").replace("\r", "\n")
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    size = sum(len(l.encode("utf-8")) + 1 for l in lines)
    if size > MAX_BYTES:
        sys.exit(f"{path}: {size} バイトは大きすぎます（最大 {MAX_BYTES}）")
    for i, l in enumerate(lines, 1):
        if len(l.encode("utf-8")) + (1 if l.startswith(".") else 0) > MAX_LINE:
            sys.exit(f"{path}: {i} 行目が長すぎます（最大 {MAX_LINE} バイト）")
    return lines


def put_file(ser, local, remote=None):
    if not os.path.isfile(local):
        sys.exit(f"{local} がありません")
    remote = remote or "/" + os.path.basename(local)
    if not remote.startswith("/"):
        remote = "/" + remote
    lines = load_lines(local)
    print(f"[put] {local} -> {remote}  ({len(lines)} 行)")
    sync(ser)
    ser.write(f"put {remote}\n".encode("utf-8"))
    raw = read_until(ser, [b"READY", b"NG:", b"\xe4\xbd\xbf\xe3\x81\x84\xe6\x96\xb9"], 3.0)  # 最後は「使い方」
    if b"READY" not in raw:
        show(raw)
        sys.exit("本体が受付けませんでした（put に対応した版を書き込んでいますか？）")
    for l in lines:
        if l.startswith("."):
            l = "." + l                              # ドット詰め
        ser.write(l.encode("utf-8") + b"\n")
        ser.flush()
    ser.write(b".\n")
    raw = read_until(ser, [PROMPT], 10.0)
    show(raw)
    ok = b"OK:" in raw and b"NG:" not in raw
    print("[put] " + ("完了" if ok else "失敗"))
    return ok


def main():
    ap = argparse.ArgumentParser(description="BarCodeReader02 の FS へファイルを送る")
    ap.add_argument("-p", "--port", help="シリアルポート（省略時は Pico を自動で探す）")
    ap.add_argument("--host", help="Wi-Fi 越しにつなぐ: IP[:ポート]（ポート省略時 2323）")
    ap.add_argument("--password", help="リモートのパスワード（省略時は BCR_PASSWORD か入力）")
    sub = ap.add_subparsers(dest="op", required=True)
    sub.add_parser("ports", help="接続中の Pico を表示")
    p = sub.add_parser("put", help="1ファイル送る")
    p.add_argument("local")
    p.add_argument("remote", nargs="?")
    p = sub.add_parser("putdir", help="フォルダ内の config.txt / wifi.txt を送る")
    p.add_argument("folder")
    p = sub.add_parser("cmd", help="コンソールのコマンドを実行")
    p.add_argument("command", nargs="+")
    a = ap.parse_args()

    if a.op == "ports":
        ports = find_ports()
        for pt in ports:
            print(f"{pt.device}  {pt.description}")
        if not ports:
            print("見つかりません")
        return

    ser = open_tcp(a.host, a.password) if a.host else open_port(a.port)
    try:
        if a.op == "put":
            sys.exit(0 if put_file(ser, a.local, a.remote) else 1)
        if a.op == "putdir":
            files = [os.path.join(a.folder, n) for n in SEND_FILES if os.path.isfile(os.path.join(a.folder, n))]
            if not files:
                sys.exit(f"{a.folder} に {' / '.join(SEND_FILES)} がありません")
            ok = all([put_file(ser, f) for f in files])
            sys.exit(0 if ok else 1)
        if a.op == "cmd":
            sync(ser)
            show(run_cmd(ser, " ".join(a.command)))
    finally:
        ser.close()


if __name__ == "__main__":
    main()
