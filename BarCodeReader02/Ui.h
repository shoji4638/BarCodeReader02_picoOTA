// ============================================================
//  Ui.h  ―  LCD（ILI9341 320x240 横向き）の画面
// ------------------------------------------------------------
//  仕様書: docs/SPEC_Arduino_BarCodeReader02.md 8章
//
//   y   0 ┌──────────────────────────────┐
//         │ L42  WiFi▂▄▆ -55   BT●  v1000│ ステータス行（文字サイズ2）
//   y  26 ├──────────────────────────────┤
//         │ 10398538_0                   │ 最後に読んだコード（文字サイズ3, 17文字×3行）
//   y 124 ├──────────────────────────────┤
//         │      OK SEIBAN  312ms        │ 結果欄（背景色で結果を示す, 文字サイズ3）
//   y 194 ├──────────────────────────────┤
//         │ SV 10.16.200.15:12345          │ 補助情報（文字サイズ2, 2行）
//         │ AP Factory-AP-1              │
//   y 240 └──────────────────────────────┘
//
//  文字は Adafruit GFX 標準フォント（ASCII のみ）。
//  表示内容を覚えておき、変わった欄だけ描き直す（ちらつき防止・SPI の節約）。
// ============================================================
#pragma once
#include <Arduino.h>

enum class WifiView : uint8_t { Off, Connecting, Connected };
enum class BtView   : uint8_t { Off, Waiting, Connected };
enum class ResultKind : uint8_t { None, Ok, Warn, Ng, Info };

struct StatusView {
  String   process = "--";             // 工程コード 2桁
  WifiView wifi    = WifiView::Off;
  int      rssi    = 0;                // dBm（Connected のときだけ表示）
  BtView   bt      = BtView::Off;
  bool operator==(const StatusView &o) const {
    return process == o.process && wifi == o.wifi && rssi == o.rssi && bt == o.bt;
  }
};

namespace Ui {
  void begin();                         // SPI・LCD 初期化（バックライトも点灯）
  void setBacklight(uint8_t percent);   // バックライト 0〜100%（基板 V1.00 の GP9。試作では何もしない）
  void colorTest(uint16_t stepMs = 300);  // 赤→緑→青→白→黒（色の並び BGR/RGB の確認）

  // ---- 起動画面 ------------------------------------------------
  void bootScreen();                    // 題名と版数
  void bootStep(const char *label);     // 「label ...」を1行追加
  void bootResult(ResultKind kind, const char *text);  // 直前の行の右端に結果
  void bootProgress(const char *text);  // 今の行の右端に途中経過（bootResult で上書きして次の行へ）

  // ---- 運用画面 ------------------------------------------------
  void mainScreen();                    // 枠を描き、全欄を描き直す
  void setStatus(const StatusView &st);
  void setCode(const String &code);
  void setResult(ResultKind kind, const String &text);
  void setInfo(const String &line1, const String &line2);

  // ---- 情報ページ（SW2 / コンソール info）--------------------------
  // 題名＋最大11行（文字サイズ2, 26文字）。表示中も set〜 は内容だけ覚え、
  // mainScreen() で運用画面へ戻すときにまとめて描く
  void infoPage(const String &title, const String lines[], uint8_t n);
  bool pageActive();

  // RSSI → 表示色（> -50 緑, > -60 青, > -70 黄, それ以下 赤。MicroPython 版と同じ）
  uint16_t rssiColor(int rssi);
}
