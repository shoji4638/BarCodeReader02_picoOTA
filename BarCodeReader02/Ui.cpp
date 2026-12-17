// ============================================================
//  Ui.cpp  ―  LCD の画面（Ui.h 参照）
// ============================================================
#include "Ui.h"
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include "Pins.h"
#include "Version.h"

namespace {

Adafruit_ILI9341 tft(&SPI, PIN_LCD_DC, PIN_LCD_CS, PIN_LCD_RST);

// ---- 画面の寸法 ------------------------------------------------
constexpr int16_t W = 320, H = 240;
constexpr int16_t STATUS_Y = 0,   STATUS_H = 26;
constexpr int16_t CODE_Y   = 26,  CODE_H   = 98;
constexpr int16_t RESULT_Y = 124, RESULT_H = 70;
constexpr int16_t INFO_Y   = 194, INFO_H   = 46;

// GFX 標準フォントは 1文字 6x8 ドット × 文字サイズ
constexpr int16_t CW = 6, CH = 8;

// ---- 色（RGB565） ----------------------------------------------
constexpr uint16_t C_BG       = ILI9341_BLACK;
constexpr uint16_t C_TEXT     = ILI9341_WHITE;
constexpr uint16_t C_DIM      = 0x7BEF;   // 灰
constexpr uint16_t C_BAR      = 0x2124;   // ステータス行の背景（濃い灰）
constexpr uint16_t C_LINE     = 0x4208;   // 区切り線
constexpr uint16_t C_OK       = 0x0640;   // 緑（少し暗め。白文字が読める）
constexpr uint16_t C_WARN     = ILI9341_YELLOW;
constexpr uint16_t C_NG       = ILI9341_RED;
constexpr uint16_t C_INFO     = ILI9341_NAVY;
constexpr uint16_t C_BT       = 0x3B7F;   // 明るい青

// ---- 今の表示内容（変わった欄だけ描き直すため） ----------------
StatusView  curStatus;
bool        statusValid = false;
String      curCode;
ResultKind  curKind = ResultKind::None;
String      curResult;
String      curInfo1, curInfo2;
int16_t     bootY = 0;
bool        pageShown = false;   // 情報ページ表示中は運用画面の欄を描かない（内容だけ覚える）

// 文字列を枠の中に描く（枠を背景色で塗ってから）
void textAt(int16_t x, int16_t y, const String &s, uint8_t size, uint16_t fg, uint16_t bg) {
  tft.setTextSize(size);
  tft.setTextColor(fg, bg);
  tft.setCursor(x, y);
  tft.print(s);
}

// 1行に収まらない文字列を折り返して描く（最大 maxLines 行。あふれた分は末尾を「~」にする）
void textWrapped(int16_t x, int16_t y, int16_t w, const String &s, uint8_t size,
                 uint8_t maxLines, uint16_t fg, uint16_t bg) {
  const int perLine = w / (CW * size);
  int pos = 0;
  for (uint8_t line = 0; line < maxLines && pos < (int)s.length(); line++) {
    String part = s.substring(pos, pos + perLine);
    pos += perLine;
    if (line == maxLines - 1 && pos < (int)s.length()) {
      part.setCharAt(part.length() - 1, '~');
    }
    textAt(x, y + line * (CH * size + 4), part, size, fg, bg);
  }
}

// 中央寄せで1行描く
void textCenter(int16_t y, int16_t h, const String &s, uint8_t size, uint16_t fg, uint16_t bg) {
  const int16_t tw = s.length() * CW * size;
  const int16_t x = tw < W ? (W - tw) / 2 : 0;
  textAt(x, y + (h - CH * size) / 2, s, size, fg, bg);
}

// Wi-Fi のアンテナ表示（棒3本。RSSI で本数を決める）
void drawWifiBars(int16_t x, int16_t yBottom, int rssi, uint16_t color) {
  const int bars = rssi > -60 ? 3 : rssi > -70 ? 2 : rssi > -80 ? 1 : 0;
  for (int i = 0; i < 3; i++) {
    const int16_t bh = 6 + i * 5;
    tft.fillRect(x + i * 6, yBottom - bh, 4, bh, i < bars ? color : C_LINE);
  }
}

void drawStatus(const StatusView &st) {
  tft.fillRect(0, STATUS_Y, W, STATUS_H, C_BAR);
  const int16_t ty = STATUS_Y + 5;

  // 工程コード
  textAt(4, ty, "L" + st.process, 2, C_TEXT, C_BAR);

  // Wi-Fi
  int16_t x = 58;
  switch (st.wifi) {
    case WifiView::Off:
      textAt(x, ty, "WiFi --", 2, C_DIM, C_BAR);
      break;
    case WifiView::Connecting:
      textAt(x, ty, "WiFi ...", 2, C_WARN, C_BAR);
      break;
    case WifiView::Connected: {
      const uint16_t c = Ui::rssiColor(st.rssi);
      textAt(x, ty, "WiFi", 2, C_TEXT, C_BAR);
      drawWifiBars(x + 52, STATUS_Y + 21, st.rssi, c);
      textAt(x + 74, ty, String(st.rssi), 2, c, C_BAR);
      break;
    }
  }

  // BT（● 接続中 / ○ 接続待ち / - 使わない）
  x = 200;
  const int16_t cy = STATUS_Y + STATUS_H / 2;
  switch (st.bt) {
    case BtView::Off:
      textAt(x, ty, "BT -", 2, C_DIM, C_BAR);
      break;
    case BtView::Waiting:
      textAt(x, ty, "BT", 2, C_TEXT, C_BAR);
      tft.drawCircle(x + 34, cy, 6, C_BT);
      break;
    case BtView::Connected:
      textAt(x, ty, "BT", 2, C_TEXT, C_BAR);
      tft.fillCircle(x + 34, cy, 6, C_BT);
      break;
  }

  // 版数（右寄せ）
  const String ver = "v" + String(FW_VERSION);
  textAt(W - ver.length() * CW * 2 - 4, ty, ver, 2, C_DIM, C_BAR);
}

void drawCode(const String &code) {
  tft.fillRect(0, CODE_Y, W, CODE_H, C_BG);
  textAt(6, CODE_Y + 4, "CODE", 1, C_DIM, C_BG);
  if (code.length()) {
    textWrapped(6, CODE_Y + 18, W - 12, code, 3, 3, C_TEXT, C_BG);
  } else {
    textAt(6, CODE_Y + 18, "-", 3, C_DIM, C_BG);
  }
}

void drawResult(ResultKind kind, const String &text) {
  uint16_t bg = C_BG, fg = C_TEXT;
  switch (kind) {
    case ResultKind::Ok:   bg = C_OK;   fg = ILI9341_WHITE; break;
    case ResultKind::Warn: bg = C_WARN; fg = ILI9341_BLACK; break;
    case ResultKind::Ng:   bg = C_NG;   fg = ILI9341_WHITE; break;
    case ResultKind::Info: bg = C_INFO; fg = ILI9341_WHITE; break;
    default: break;
  }
  tft.fillRect(0, RESULT_Y, W, RESULT_H, bg);
  // 17文字を超えるときは文字サイズ2に落とす（26文字まで）
  const uint8_t size = text.length() <= 17 ? 3 : 2;
  textCenter(RESULT_Y, RESULT_H, text, size, fg, bg);
}

void drawInfo(const String &l1, const String &l2) {
  tft.fillRect(0, INFO_Y, W, INFO_H, C_BG);
  tft.drawFastHLine(0, INFO_Y, W, C_LINE);
  textAt(6, INFO_Y + 6,  l1.substring(0, 26), 2, C_DIM, C_BG);
  textAt(6, INFO_Y + 26, l2.substring(0, 26), 2, C_DIM, C_BG);
}

} // namespace

// ============================================================
namespace Ui {

void begin() {
  // SPI1 を共用するタッチ・SD カードの CS を High（非選択）にしておく。
  // 浮いていると、将来 SPI1 を使ったときに両方が応答してぶつかる
  if (PIN_T_CS  != PIN_NONE) { pinMode(PIN_T_CS,  OUTPUT); digitalWrite(PIN_T_CS,  HIGH); }
  if (PIN_SD_CS != PIN_NONE) { pinMode(PIN_SD_CS, OUTPUT); digitalWrite(PIN_SD_CS, HIGH); }

  // 初期化中のちらつき（白画面・砂嵐）を見せないよう、バックライトは消しておく
  setBacklight(0);

  SPI.setSCK(PIN_LCD_SCK);
  SPI.setTX(PIN_LCD_MOSI);
  SPI.setRX(PIN_LCD_MISO == PIN_NONE ? NOPIN : PIN_LCD_MISO);   // 基板 V1.00 は MISO 未接続 → 割り当てない
  tft.begin(LCD_SPI_HZ);
  tft.setRotation(LCD_ROTATION);
  tft.setTextWrap(false);
  tft.fillScreen(C_BG);
  // この基板は LCD の MISO を配線していないので、LCD から読み返して確かめることはできない。
  // 表示できたかどうかは colorTest() を目で見て確かめる。

  setBacklight(100);
}

void setBacklight(uint8_t percent) {
  if (PIN_LCD_BL == PIN_NONE) return;          // 試作は常時点灯
  if (percent > 100) percent = 100;
  if (percent == 0) {
    pinMode(PIN_LCD_BL, OUTPUT);
    digitalWrite(PIN_LCD_BL, LOW);
  } else if (percent == 100) {
    pinMode(PIN_LCD_BL, OUTPUT);
    digitalWrite(PIN_LCD_BL, HIGH);
  } else {
    analogWriteFreq(20000);                    // 20kHz（耳に聞こえない・カメラで縞が出にくい）
    analogWriteRange(100);
    analogWrite(PIN_LCD_BL, percent);
  }
}

void colorTest(uint16_t stepMs) {
  const uint16_t cols[] = {ILI9341_RED, ILI9341_GREEN, ILI9341_BLUE, ILI9341_WHITE, ILI9341_BLACK};
  const char *names[]   = {"RED", "GREEN", "BLUE", "WHITE", ""};
  for (uint8_t i = 0; i < 5; i++) {
    tft.fillScreen(cols[i]);
    if (names[i][0]) {
      const uint16_t fg = (cols[i] == ILI9341_WHITE || cols[i] == ILI9341_GREEN) ? ILI9341_BLACK : ILI9341_WHITE;
      textCenter(0, H, names[i], 4, fg, cols[i]);
    }
    delay(stepMs);
  }
}

void bootScreen() {
  tft.fillScreen(C_BG);
  textAt(10, 10, FW_NAME, 3, C_TEXT, C_BG);
  String sub = "Arduino v" + String(FW_VERSION);
  if (FW_STAGE[0]) sub += String(" (") + FW_STAGE + ")";
  textAt(10, 42, sub, 2, C_DIM, C_BG);
  tft.drawFastHLine(0, 66, W, C_LINE);
  bootY = 74;
}

void bootStep(const char *label) {
  if (bootY > H - 20) {             // 画面の下まで来たら、題名の下から描き直す
    tft.fillRect(0, 74, W, H - 74, C_BG);
    bootY = 74;
  }
  textAt(10, bootY, String(label) + " ...", 2, C_TEXT, C_BG);
}

void bootResult(ResultKind kind, const char *text) {
  uint16_t c = C_TEXT;
  switch (kind) {
    case ResultKind::Ok:   c = ILI9341_GREEN;  break;
    case ResultKind::Warn: c = ILI9341_YELLOW; break;
    case ResultKind::Ng:   c = ILI9341_RED;    break;
    case ResultKind::Info: c = C_DIM;          break;
    default: break;
  }
  String s(text);
  while (s.length() < 10) s = " " + s;   // bootProgress の表示を消す
  textAt(W - s.length() * CW * 2 - 10, bootY, s, 2, c, C_BG);
  bootY += 20;
}

void bootProgress(const char *text) {
  String s(text);
  while (s.length() < 10) s = " " + s;   // 右寄せ・幅を固定して前の表示を消す
  textAt(W - s.length() * CW * 2 - 10, bootY, s, 2, C_DIM, C_BG);
}

void mainScreen() {
  pageShown = false;
  tft.fillScreen(C_BG);
  drawStatus(curStatus);
  statusValid = true;
  drawCode(curCode);
  drawResult(curKind, curResult);
  drawInfo(curInfo1, curInfo2);
}

void setStatus(const StatusView &st) {
  if (statusValid && st == curStatus) return;
  curStatus = st;
  statusValid = true;
  if (!pageShown) drawStatus(st);
}

void setCode(const String &code) {
  if (code == curCode) return;
  curCode = code;
  if (!pageShown) drawCode(code);
}

void setResult(ResultKind kind, const String &text) {
  if (kind == curKind && text == curResult) return;
  curKind = kind;
  curResult = text;
  if (!pageShown) drawResult(kind, text);
}

void setInfo(const String &line1, const String &line2) {
  if (line1 == curInfo1 && line2 == curInfo2) return;
  curInfo1 = line1;
  curInfo2 = line2;
  if (!pageShown) drawInfo(line1, line2);
}

void infoPage(const String &title, const String lines[], uint8_t n) {
  pageShown = true;
  tft.fillScreen(C_BG);
  tft.fillRect(0, STATUS_Y, W, STATUS_H, C_INFO);
  textAt(4, 5, title, 2, C_TEXT, C_INFO);
  constexpr uint8_t MAX_LINES = 11, MAX_CHARS = 26;
  for (uint8_t i = 0; i < n && i < MAX_LINES; i++) {
    String s = lines[i];
    if (s.length() > MAX_CHARS) s = s.substring(0, MAX_CHARS - 1) + "~";
    textAt(4, STATUS_H + 4 + i * 19, s, 2, C_TEXT, C_BG);
  }
}

bool pageActive() { return pageShown; }

uint16_t rssiColor(int rssi) {
  if (rssi > -50) return ILI9341_GREEN;
  if (rssi > -60) return C_BT;            // 青（濃い青は暗い背景で読めないので明るめ）
  if (rssi > -70) return ILI9341_YELLOW;
  return ILI9341_RED;
}

} // namespace Ui
