#!/usr/bin/env python3
# ============================================================
#  make_setting_codes.py  ―  設定バーコード / Wi-Fi QR の印刷用シートを作る
# ------------------------------------------------------------
#  Set_～ は Code128（1次元）、WIFI: は QR コード（2次元。リーダーが QR に対応している必要あり）。
#  仕様書 5.1 の設定コードをまとめて A4 の PDF にする。
#
#  必要なもの: pip install qrcode python-barcode pillow
#
#  使い方:
#    python make_setting_codes.py                                  … 基本のシート（工程 11〜59 は --process で）
#    python make_setting_codes.py --process 42 45 51               … Set_PROCESS_42 などを追加
#    python make_setting_codes.py --server 10.16.200.15:12345        … Set_SERVER_10.16.200.15_12345 を追加
#    python make_setting_codes.py --wifi "Factory-AP-1" "password1" … Wi-Fi QR を追加（何回でも）
#    python make_setting_codes.py -o codes.pdf
#
#  ※ Wi-Fi QR にはパスワードがそのまま入る。印刷したものの管理に注意し、PDF を GitHub に上げない
# ============================================================
import argparse
import io
import os
import sys

try:
    import qrcode
    import barcode
    from barcode.writer import ImageWriter
    from PIL import Image, ImageDraw, ImageFont
except ImportError:
    sys.exit("必要なライブラリがありません:  pip install qrcode python-barcode pillow")

DPI = 200
PAGE_W, PAGE_H = int(8.27 * DPI), int(11.69 * DPI)   # A4
MARGIN = int(0.5 * DPI)
COLS = 2
CELL_W = (PAGE_W - 2 * MARGIN) // COLS
CELL_H = int(1.75 * DPI)

FONT_CANDIDATES = [
    "C:/Windows/Fonts/meiryo.ttc", "C:/Windows/Fonts/msgothic.ttc", "C:/Windows/Fonts/YuGothM.ttc",
    "/System/Library/Fonts/ヒラギノ角ゴシック W3.ttc", "/System/Library/Fonts/Hiragino Sans GB.ttc",
    "/usr/share/fonts/opentype/ipafont-gothic/ipag.ttf", "/usr/share/fonts/truetype/fonts-japanese-gothic.ttf",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
]


def load_font(size):
    for f in FONT_CANDIDATES:
        if os.path.exists(f):
            try:
                return ImageFont.truetype(f, size)
            except OSError:
                pass
    return ImageFont.load_default()


FONT = load_font(28)
FONT_SMALL = load_font(22)
FONT_TITLE = load_font(40)


def qr_escape(s):
    for ch in ("\\", ";", ",", ":", '"'):
        s = s.replace(ch, "\\" + ch)
    return s


def code128(data):
    buf = io.BytesIO()
    barcode.get("code128", data, writer=ImageWriter()).write(
        buf, options={"module_width": 0.33, "module_height": 12.0, "quiet_zone": 6.0,
                      "write_text": False, "dpi": DPI})
    buf.seek(0)
    return Image.open(buf).convert("RGB")


def qr(data):
    q = qrcode.QRCode(error_correction=qrcode.constants.ERROR_CORRECT_M, box_size=6, border=4)
    q.add_data(data)
    q.make(fit=True)
    return q.make_image(fill_color="black", back_color="white").convert("RGB")


def items_from_args(a):
    items = []   # (見出し, 説明, データ, 種類)
    for p in a.process:
        if len(p) != 2 or not p.isdigit():
            sys.exit(f"--process は数字2桁: {p}")
        items.append((f"工程 {p}", "工程コードを変更", f"Set_PROCESS_{p}", "bar"))
    if a.server and a.server != "none":
        host, _, port = a.server.rpartition(":")
        if not host or not port.isdigit():
            sys.exit("--server は ip:port の形で")
        items.append(("サーバー", f"{host}:{port}", f"Set_SERVER_{host}_{port}", "bar"))
    for ssid, pw in a.wifi:
        data = f"WIFI:T:{'WPA' if pw else 'nopass'};S:{qr_escape(ssid)};P:{qr_escape(pw)};;"
        items.append(("Wi-Fi 追加", ssid, data, "qr"))
    items += [
        ("情報表示", "設定を画面に出す", "Set_INFO", "bar"),
        ("BT 使う", "ブラウザ更新 ON", "Set_BT_ON", "bar"),
        ("更新：工程の画面", "4x→line_detail 5x→line_exit", "Set_BT_KEY_URL", "bar"),
        ("BT 使わない", "ブラウザ更新 OFF", "Set_BT_OFF", "bar"),
        ("更新キー F5", "", "Set_BT_KEY_F5", "bar"),
        ("更新キー Ctrl+R", "", "Set_BT_KEY_CTRLR", "bar"),
        ("BT テスト", "更新キーを1回送る", "Set_BT_TEST", "bar"),
        ("BT ペアリング消去", "", "Set_BT_UNPAIR", "bar"),
        ("OTA 確認", "", "Set_OTA", "bar"),
        ("Wi-Fi 全削除", "注意：全部消える", "Set_WIFI_CLEAR", "bar"),
        ("再起動", "", "Set_REBOOT", "bar"),
        ("リモート停止", "Wi-Fi 越しのコンソールを止める", "Set_REMOTE_OFF", "bar"),
    ]
    return items


def render(items, title):
    pages, page, y, col = [], None, 0, 0

    def new_page():
        p = Image.new("RGB", (PAGE_W, PAGE_H), "white")
        d = ImageDraw.Draw(p)
        d.text((MARGIN, MARGIN // 2), title, font=FONT_TITLE, fill="black")
        return p

    for head, desc, data, kind in items:
        if page is None or y + CELL_H > PAGE_H - MARGIN:
            if page is not None:
                pages.append(page)
            page, y, col = new_page(), MARGIN + 50, 0
        x = MARGIN + col * CELL_W
        d = ImageDraw.Draw(page)
        d.rectangle([x + 4, y + 4, x + CELL_W - 4, y + CELL_H - 4], outline="#bbbbbb", width=2)
        d.text((x + 20, y + 14), head, font=FONT, fill="black")
        if desc:
            d.text((x + 20, y + 50), desc, font=FONT_SMALL, fill="#444444")
        img = code128(data) if kind == "bar" else qr(data)
        maxw, maxh = CELL_W - 40, CELL_H - 130
        img.thumbnail((maxw, maxh))
        page.paste(img, (x + (CELL_W - img.width) // 2, y + 84))
        shown = data if kind == "bar" else "WIFI:S:" + desc + ";P:****"
        d.text((x + 20, y + CELL_H - 40), shown, font=FONT_SMALL, fill="black")
        col += 1
        if col == COLS:
            col, y = 0, y + CELL_H
    if page is not None:
        pages.append(page)
    return pages


def main():
    ap = argparse.ArgumentParser(description="設定バーコード / Wi-Fi QR のシートを作る")
    ap.add_argument("--process", nargs="*", default=[], help="Set_PROCESS_XX を作る工程コード（2桁）")
    ap.add_argument("--server", default="10.16.200.15:12345", help="ip:port（既定 10.16.200.15:12345。none で作らない）")
    ap.add_argument("--wifi", nargs=2, action="append", default=[], metavar=("SSID", "PASS"),
                    help="Wi-Fi QR（暗号化なしはパスワードに \"\"）")
    ap.add_argument("-o", "--out", default="setting_codes.pdf")
    a = ap.parse_args()
    pages = render(items_from_args(a), "BarCodeReader02 設定コード")
    pages[0].save(a.out, save_all=True, append_images=pages[1:], resolution=DPI)
    print(f"{a.out}: {len(pages)} ページ")
    if a.wifi:
        print("※ Wi-Fi のパスワードが QR に入っています。取扱いに注意してください")


if __name__ == "__main__":
    main()
