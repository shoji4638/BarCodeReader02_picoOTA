// ============================================================
//  Scanner.cpp  ―  バーコードリーダーの受信（Scanner.h 参照）
// ============================================================
#include "Scanner.h"
#include "ConOut.h"
#include "Pins.h"

Scanner g_scanner;

void Scanner::begin() {
  buf_.reserve(MAX_LEN + 1);
  Serial1.setTX(PIN_SCAN_TX);
  Serial1.setRX(PIN_SCAN_RX);
  Serial1.setFIFOSize(256);          // 9600bps で約 0.27秒分。loop() が少し遅れても取りこぼさない
  Serial1.begin(SCAN_BAUD);
  while (Serial1.available()) Serial1.read();   // 電源投入時のごみを捨てる
}

bool Scanner::push(const String &s) {
  if (count_ >= QUEUE_LEN) {
    dropped_++;
    Con.println("[scan] 待ち行列があふれたので捨てました: " + s);
    return false;
  }
  q_[(head_ + count_) % QUEUE_LEN] = s;
  count_++;
  received_++;
  return true;
}

bool Scanner::pop(String &out) {
  if (count_ == 0) return false;
  out = q_[head_];
  q_[head_] = "";
  head_ = (head_ + 1) % QUEUE_LEN;
  count_--;
  return true;
}

bool Scanner::inject(const String &code) {
  String s = code;
  s.trim();
  if (s.length() == 0) return false;
  if (s.length() > MAX_LEN) s = s.substring(0, MAX_LEN);
  return push(s);
}

void Scanner::finishLine() {
  String s = buf_;
  buf_ = "";
  s.trim();
  if (over_) {
    truncated_++;
    Con.printf("[scan] %u 文字を超えた分を捨てました\n", (unsigned)MAX_LEN);
    over_ = false;
  }
  if (s.length()) push(s);
}

void Scanner::update() {
  while (Serial1.available()) {
    const int c = Serial1.read();
    if (c < 0) break;
    lastRxAt_ = millis();
    if (c == '\r' || c == '\n') {        // CR / LF / CR+LF のどれでも1件（空行は無視）
      finishLine();
      continue;
    }
    if (c < 0x20 || c > 0x7E) continue;  // 制御文字・非 ASCII（電源投入時のごみなど）は捨てる
    if (buf_.length() >= MAX_LEN) { over_ = true; continue; }
    buf_ += (char)c;
  }
  // 区切り文字が来なくても、受信が IDLE_MS 途切れたら1件とする
  if ((buf_.length() || over_) && millis() - lastRxAt_ >= IDLE_MS) finishLine();
}
