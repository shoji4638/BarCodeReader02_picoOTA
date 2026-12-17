#!/usr/bin/env python3
# ============================================================
#  make_release.py  ―  OTA 用のリリースファイル（.bin と version.json）を作る
# ------------------------------------------------------------
#  本体は <ota_url>version.json を読み、version が自分の FW_VERSION より大きければ
#  bin のファイルをダウンロードして、size と md5 を確かめてから書き換える（仕様書 11章）。
#
#  使い方:
#    python make_release.py --bin out100/BarCodeReader02.ino.bin [--bin-proto out0/BarCodeReader02.ino.bin] [-o release]
#      → release/BarCodeReader02_v1001.bin（基板 V1.00 用）
#        release/BarCodeReader02_v1001_proto.bin（試作基板用。--bin-proto を付けたとき）
#        release/version.json
#    版数は BarCodeReader02/Version.h の FW_VERSION から読む（--version で指定もできる）
#
#  できたファイルを GitHub の Release（タグ v1001）に添付し「Latest」にすると、各本体が
#  次の起動時（または Set_OTA / コンソールの ota）に更新する。
#  ふつうは GitHub Actions（.github/workflows/release.yml）がタグの push で自動で行う。
# ============================================================
import argparse
import hashlib
import json
import os
import re
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
VERSION_H = os.path.join(HERE, "..", "BarCodeReader02", "Version.h")
MIN_SIZE = 64 * 1024
MAX_SIZE = 4 * 1024 * 1024


def fw_version():
    with open(VERSION_H, encoding="utf-8") as f:
        m = re.search(r"#define\s+FW_VERSION\s+(\d+)", f.read())
    if not m:
        sys.exit(f"{VERSION_H} に FW_VERSION がありません")
    return int(m.group(1))


def entry(path, name, outdir):
    if not os.path.isfile(path):
        sys.exit(f"{path} がありません")
    data = open(path, "rb").read()
    if not MIN_SIZE <= len(data) <= MAX_SIZE:
        sys.exit(f"{path}: 大きさ {len(data)} が不正（.uf2 ではなく .bin を指定してください）")
    if data[:4] == b"UF2\n":
        sys.exit(f"{path}: UF2 です。.bin を指定してください")
    shutil.copyfile(path, os.path.join(outdir, name))
    return len(data), hashlib.md5(data).hexdigest()


def main():
    ap = argparse.ArgumentParser(description="OTA 用の .bin と version.json を作る")
    ap.add_argument("--bin", required=True, help="基板 V1.00 用（BOARD_REV=100）の .bin")
    ap.add_argument("--bin-proto", help="試作基板用（BOARD_REV=0）の .bin（省略可）")
    ap.add_argument("--version", type=int, help="版数（省略時は Version.h の FW_VERSION）")
    ap.add_argument("-o", "--out", default="release", help="出力フォルダ（既定 release）")
    a = ap.parse_args()

    ver = a.version or fw_version()
    if a.version and a.version != fw_version():
        sys.exit(f"--version {a.version} と Version.h の FW_VERSION {fw_version()} が違います")
    os.makedirs(a.out, exist_ok=True)

    info = {"version": ver}
    name = f"BarCodeReader02_v{ver}.bin"
    size, md5 = entry(a.bin, name, a.out)
    info.update({"bin": name, "size": size, "md5": md5})
    if a.bin_proto:
        name_p = f"BarCodeReader02_v{ver}_proto.bin"
        size_p, md5_p = entry(a.bin_proto, name_p, a.out)
        info.update({"bin_proto": name_p, "size_proto": size_p, "md5_proto": md5_p})

    with open(os.path.join(a.out, "version.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(info, f, indent=1)
        f.write("\n")
    print(json.dumps(info, indent=1))
    print(f"→ {a.out}/ の version.json と .bin を Release（タグ v{ver}）に添付してください")


if __name__ == "__main__":
    main()
