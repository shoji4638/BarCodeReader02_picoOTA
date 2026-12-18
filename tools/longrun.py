#!/usr/bin/env python3
# ============================================================
#  longrun.py  ―  BarCodeReader02 の連続運転試験（ステップ9）
# ------------------------------------------------------------
#  本体のコンソール（USB シリアル か Wi-Fi のリモートコンソール）に一定間隔で "stat raw" を送り、
#  起動からの時間・空きメモリ・ループの最大時間・Wi-Fi・送信件数などを CSV に記録する。
#    ・up（起動からの秒数）が減った / boot が増えた → 再起動を検出し、"stat" で前回の終わり方（WDT か）を記録
#    ・つながらなくなったら（再起動・Wi-Fi 切断）10秒ごとにつなぎ直し、止まっていた時間を記録
#    ・--scan-every を付けると、"scan <code>" で読取りを模擬してサーバーへ送らせる（送信系も一緒に試す）
#      ※ BT キーボードがつながっていると、そのたびに PC にキー入力が送られる。
#         試験中は set bt_enable 0 → reboot にするか、PC 側で BT を切っておく
#  終わり（--hours 経過か Ctrl+C）にまとめを表示する。
#
#  使い方:
#    python longrun.py --host 10.250.200.182 --hours 24                 … Wi-Fi 越し（パスワードを聞かれる）
#    python longrun.py -p COM5 --hours 24 --scan-every 300               … USB。5分ごとに読取りを模擬
#    python longrun.py --host 10.250.200.182 --interval 30 --csv run1.csv
#  必要なもの: bcr_fs.py（同じフォルダ）。USB なら pyserial
# ============================================================
import argparse
import csv
import datetime
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bcr_fs  # noqa: E402

STAT_RE = re.compile(r"STAT (.+)")
FIELDS = ["time", "up", "boot", "wdt", "heap", "heapmin", "loopmax", "loopwin", "wifi", "rssi", "reconn",
          "scan", "drop", "sent", "ok", "ng", "bt", "remote", "ver", "event"]
DEFAULT_CODES = ["10403456", "10403456_A", "000161_Koshino"]


def now():
    return datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")


def log(msg):
    print(f"{now()}  {msg}", flush=True)


def parse_stat(raw):
    text = raw.decode("utf-8", errors="replace")
    m = None
    for m in STAT_RE.finditer(text):
        pass                                     # 一番最後の STAT 行
    if not m:
        return None
    d = {}
    for kv in m.group(1).split():
        if "=" in kv:
            k, v = kv.split("=", 1)
            d[k] = v
    return d


class Link:
    """USB か TCP。切れたらつなぎ直す"""
    def __init__(self, a):
        self.a = a
        self.ser = None
        self.password = a.password
        if a.host and self.password is None:
            self.password = os.environ.get("BCR_PASSWORD") or __import__("getpass").getpass("リモートのパスワード: ")

    def open(self):
        try:
            if self.a.host:
                self.ser = bcr_fs.open_tcp(self.a.host, self.password)
            else:
                self.ser = bcr_fs.open_port(self.a.port)
            bcr_fs.sync(self.ser)
            return True
        except SystemExit as e:                  # bcr_fs は失敗すると sys.exit する
            log(f"つながりません: {e}")
            self.ser = None
            return False
        except OSError as e:
            log(f"つながりません: {e}")
            self.ser = None
            return False

    def alive(self):
        return self.ser is not None and not getattr(self.ser, "closed", False)

    def cmd(self, c, timeout=4.0):
        try:
            raw = bcr_fs.run_cmd(self.ser, c, timeout)
        except Exception as e:                   # 切断（serial / socket）
            log(f"通信エラー: {e}")
            raw = b""
            self.close()
        if getattr(self.ser, "closed", False):
            self.close()
        return raw

    def close(self):
        if self.ser is not None:
            try:
                self.ser.close()
            except Exception:
                pass
        self.ser = None


def main():
    ap = argparse.ArgumentParser(description="BarCodeReader02 の連続運転試験（stat raw を記録）")
    ap.add_argument("-p", "--port", help="USB シリアルのポート（省略時は自動）")
    ap.add_argument("--host", help="リモートコンソール IP[:ポート]")
    ap.add_argument("--password", help="リモートのパスワード（省略時は BCR_PASSWORD か入力）")
    ap.add_argument("--hours", type=float, default=24.0, help="試験時間（既定 24）")
    ap.add_argument("--interval", type=int, default=60, help="stat を取る間隔 [秒]（既定 60。リモートは 10分で切れるので 600 未満）")
    ap.add_argument("--scan-every", type=int, default=0, help="読取りを模擬する間隔 [秒]（0 = しない）")
    ap.add_argument("--codes", nargs="+", default=DEFAULT_CODES, help="模擬する読取りデータ（順に使う）")
    ap.add_argument("--csv", help="記録ファイル（既定 longrun_<日時>.csv）")
    a = ap.parse_args()
    if a.host and a.interval >= 600:
        sys.exit("--interval は 600 秒未満にしてください（リモートは 10分 操作がないと切れる）")

    path = a.csv or datetime.datetime.now().strftime("longrun_%Y%m%d_%H%M.csv")
    f = open(path, "w", newline="", encoding="utf-8")
    w = csv.DictWriter(f, fieldnames=FIELDS, extrasaction="ignore")
    w.writeheader()
    log(f"記録: {path}  試験時間 {a.hours} 時間  stat {a.interval} 秒ごと"
        + (f"  読取り模擬 {a.scan_every} 秒ごと" if a.scan_every else ""))

    link = Link(a)
    t_end = time.time() + a.hours * 3600
    t_stat = 0.0
    t_scan = time.time() + (a.scan_every or 0)
    code_i = 0
    first = last = None
    seg_first = None                          # 今の起動の最初の記録（件数は起動ごとに 0 から数え直すので区間で足す）
    totals = {"reconn": 0, "scan": 0, "sent": 0, "ok": 0, "ng": 0}
    reboots = []
    down_since = None
    downtime = 0.0
    samples = 0
    heapmin = None
    loopwin_max = 0

    try:
        while time.time() < t_end:
            if not link.alive():
                if down_since is None:
                    down_since = time.time()
                    if samples:
                        log("接続が切れました。10秒ごとにつなぎ直します")
                if not link.open():
                    time.sleep(10)
                    continue
                gap = time.time() - down_since
                if samples:
                    downtime += gap
                    log(f"つながりました（{gap:.0f} 秒止まっていた）")
                down_since = None
                t_stat = 0.0                         # すぐ stat を取る

            if a.scan_every and time.time() >= t_scan:
                t_scan = time.time() + a.scan_every
                code = a.codes[code_i % len(a.codes)]
                code_i += 1
                link.cmd(f"scan {code}", 2.0)

            if time.time() >= t_stat:
                t_stat = time.time() + a.interval
                d = parse_stat(link.cmd("stat raw"))
                if d is None:
                    if link.alive():
                        log("stat raw の応答がありません（step9 より前の版？）")
                    continue
                samples += 1
                event = ""
                if last is not None and (int(d["up"]) < int(last["up"]) or d["boot"] != last["boot"]):
                    human = link.cmd("stat").decode("utf-8", errors="replace")
                    mm = re.search(r"前回の終わり方: (.+)", human)
                    why = mm.group(1).strip() if mm else "?"
                    event = f"REBOOT #{last['boot']}->#{d['boot']} {why}"
                    reboots.append(f"{now()} {event}")
                    log("★ 再起動を検出: " + event)
                    for k in totals:
                        totals[k] += int(last[k]) - int(seg_first[k])
                    seg_first = d
                d["time"] = now()
                d["event"] = event
                w.writerow(d)
                f.flush()
                if first is None:
                    first = d
                if seg_first is None:
                    seg_first = d
                last = d
                hm = int(d.get("heapmin", 0))
                heapmin = hm if heapmin is None else min(heapmin, hm)
                loopwin_max = max(loopwin_max, int(d.get("loopwin", 0)))
                log(f"up {int(d['up'])//3600}h{int(d['up'])//60%60:02d}m  heap {d['heap']}（最小 {d['heapmin']}）"
                    f"  loop {d['loopwin']}us  {d['wifi']} {d['rssi']}dBm  送信 {d['sent']} ok {d['ok']} ng {d['ng']}")
            time.sleep(0.5)
    except KeyboardInterrupt:
        log("中止しました（Ctrl+C）")
    finally:
        link.close()
        f.close()

    print("\n==== まとめ ====")
    print(f"記録: {path}（{samples} 件）")
    if first and last:
        for k in totals:
            totals[k] += int(last[k]) - int(seg_first[k])
        print(f"版 v{last.get('ver')}  起動 #{first['boot']} → #{last['boot']}  WDT 累計 {first['wdt']} → {last['wdt']}")
        print(f"空きメモリ 最初 {first['heap']} / 最後 {last['heap']} / 期間中の最小 {heapmin}"
              "（最後が最初より大きく減っていればメモリリークの疑い）")
        print(f"loop 1回の最大 {loopwin_max} us（ウォッチドッグは 8000000 us）")
        print(f"Wi-Fi 再接続 {totals['reconn']} 回 / 読取 {totals['scan']} / 送信 {totals['sent']} ok {totals['ok']} ng {totals['ng']}")
    print(f"止まっていた時間（つながらなかった合計）{downtime:.0f} 秒")
    print(f"再起動 {len(reboots)} 回" + ("" if not reboots else ":"))
    for r in reboots:
        print("  " + r)


if __name__ == "__main__":
    main()
