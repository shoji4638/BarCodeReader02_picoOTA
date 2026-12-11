// ============================================================
//  KeyLayout.h  ―  文字 → USB HID キーコード（US 配列 / JIS 配列）
// ------------------------------------------------------------
//  BT キーボードで URL を打つときに使う。PC は「キーの位置」を受け取り、PC 側のキーボード設定
//  （日本語 106/109 = JIS, 英語 101/104 = US）で文字に直す。記号の位置が配列で違うので、
//  PC の設定に合わせた表で送る（例 ':' は US では Shift+;、JIS では : キー単独）。
//  URL に使う文字だけ対応する。対応しない文字は false。
//  Arduino に依存しないので PC で試験できる。
// ============================================================
#pragma once
#include <stdint.h>

namespace KeyLayout {

// HID の特別なキー（Usage ID, HID Usage Tables 10章）
constexpr uint8_t HK_ENTER  = 0x28;
constexpr uint8_t HK_DELETE = 0x4C;   // 選択中の文字を消す（アドレスバーの自動補完を消す）
constexpr uint8_t HK_F5     = 0x3E;
constexpr uint8_t HK_R      = 0x15;
constexpr uint8_t HK_L      = 0x0F;
constexpr uint8_t HK_LANG2  = 0x91;   // 「英数」= IME オフ（Windows 10 以降・Mac の JIS キーボード）
constexpr uint8_t HK_MOD_CTRL   = 0x01;
constexpr uint8_t HK_MOD_SHIFT  = 0x02;

inline bool hidForChar(char c, bool jis, uint8_t &usage, bool &shift) {
  shift = false;
  if (c >= 'a' && c <= 'z') { usage = 0x04 + (c - 'a'); return true; }
  if (c >= 'A' && c <= 'Z') { usage = 0x04 + (c - 'A'); shift = true; return true; }
  if (c >= '1' && c <= '9') { usage = 0x1E + (c - '1'); return true; }
  if (c == '0') { usage = 0x27; return true; }
  switch (c) {   // どちらの配列でも同じ位置
    case '.': usage = 0x37; return true;
    case '/': usage = 0x38; return true;
    case '?': usage = 0x38; shift = true; return true;
    case '-': usage = 0x2D; return true;
    case '%': usage = 0x22; shift = true; return true;
    case '#': usage = 0x20; shift = true; return true;
    case ';': usage = 0x33; return true;
    default: break;
  }
  if (jis) {
    switch (c) {
      case ':': usage = 0x34; return true;                 // : キー
      case '=': usage = 0x2D; shift = true; return true;   // Shift + -
      case '_': usage = 0x87; shift = true; return true;   // Shift + ろ（International1）
      case '&': usage = 0x23; shift = true; return true;   // Shift + 6
      case '~': usage = 0x2E; shift = true; return true;   // Shift + ^
      case '@': usage = 0x2F; return true;                 // @ キー
      default: return false;
    }
  }
  switch (c) {
    case ':': usage = 0x33; shift = true; return true;     // Shift + ;
    case '=': usage = 0x2E; return true;
    case '_': usage = 0x2D; shift = true; return true;     // Shift + -
    case '&': usage = 0x24; shift = true; return true;     // Shift + 7
    case '~': usage = 0x35; shift = true; return true;     // Shift + `
    case '@': usage = 0x1F; shift = true; return true;     // Shift + 2
    default: return false;
  }
}

// 工程コード → 更新する画面（web_base_url の後ろに付ける部分）。対応しない工程は ""（F5 で更新）
//   4x（コーター）      → line_detail.php?line=4x
//   5x（乾燥炉 取出し） → line_exit.php?line=4x   （line_exit.php はコーターのライン番号で開く。52 → 42）
template <class Str>
Str pageForProcess(const Str &process) {
  if (process.length() != 2) return Str("");
  if (process[0] == '4') return Str("line_detail.php?line=") + process;
  if (process[0] == '5') { Str s("line_exit.php?line=4"); s += process[1]; return s; }
  return Str("");
}

} // namespace KeyLayout
