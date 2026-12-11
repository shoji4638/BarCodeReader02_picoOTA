// ============================================================
//  Scanner.h  ―  バーコードリーダー（Serial1 = UART0, GP16 TX / GP17 RX）の受信
// ------------------------------------------------------------
//  仕様書: docs/SPEC_Arduino_BarCodeReader02.md 7.3
//
//  ・1文字ずつ読み、CR か LF で1件とする。区切りが来なくても 50ms 受信が途切れたら1件とする
//    （リーダーの「後置文字なし」設定でも読めるように）
//  ・表示できない文字（0x20〜0x7E 以外）は捨て、前後の空白を除く。最大 128 文字（超えた分は捨てる）
//  ・読んだ件は待ち行列（最大 8件）に入れる。取り出すのは pop()。あふれたら新しい方を捨てて数える
//  ・inject() でコンソールの scan <text> からも同じ行列に入れられる（試験用）
// ============================================================
#pragma once
#include <Arduino.h>

class Scanner {
public:
  static constexpr size_t   MAX_LEN   = 128;
  static constexpr uint8_t  QUEUE_LEN = 8;
  static constexpr uint32_t IDLE_MS   = 50;

  void begin();
  void update();                       // loop() から毎回
  bool available() const { return count_ > 0; }
  bool pop(String &out);               // 1件取り出す（無ければ false）
  bool inject(const String &code);     // 試験用に1件入れる

  uint32_t received() const { return received_; }   // 受け付けた件数
  uint32_t dropped() const { return dropped_; }     // 待ち行列があふれて捨てた件数
  uint32_t truncated() const { return truncated_; } // 長すぎて切った件数

private:
  String   buf_;
  bool     over_ = false;
  uint32_t lastRxAt_ = 0;
  String   q_[QUEUE_LEN];
  uint8_t  head_ = 0, count_ = 0;
  uint32_t received_ = 0, dropped_ = 0, truncated_ = 0;

  void finishLine();
  bool push(const String &s);
};

extern Scanner g_scanner;
