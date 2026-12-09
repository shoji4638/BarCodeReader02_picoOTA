// ============================================================
//  Leds.h  ―  状態 LED
// ------------------------------------------------------------
//  点滅・一定時間だけ点灯（パルス）を millis() で管理し、
//  delay() で処理を止めない。loop() から毎回 update() を呼ぶこと。
//  仕様書: docs/SPEC_Arduino_BarCodeReader02.md 9章
// ============================================================
#pragma once
#include <Arduino.h>

enum class LedId : uint8_t {
  Wifi = 0,   // GP26  接続済み=点灯 / 接続中=点滅 2Hz
  Code,       // GP22  読取処理中
  Net,        // GP21  サーバー通信中
  Error,      // GP20  エラー
  Bt,         // 基板 LED  BT 接続済み=点灯 / 接続待ち=点滅 1Hz
  Count
};

class Leds {
public:
  void begin();
  void update();                                 // loop() から毎回呼ぶ

  void set(LedId id, bool on);                   // 点灯 / 消灯（点滅・パルスは解除）
  void blink(LedId id, uint16_t periodMs);       // 点滅（periodMs で1周期）
  void pulse(LedId id, uint16_t onMs);           // onMs だけ点灯して消える
  void blinkFor(LedId id, uint16_t periodMs, uint32_t durationMs);  // 一定時間だけ点滅して消える
  void allOff();

  // 起動時の自己診断：1個ずつ順に点灯（ブロッキング。setup() でのみ使う）
  void selfTest(uint16_t stepMs = 250);

private:
  enum class Mode : uint8_t { Off, On, Blink, Pulse, BlinkFor };
  struct Slot {
    uint8_t  pin;
    Mode     mode;
    bool     level;        // 今の出力
    uint16_t period;       // 点滅周期 [ms]
    uint32_t start;        // モード開始時刻
    uint32_t duration;     // Pulse / BlinkFor の長さ [ms]
  };
  Slot slots_[(uint8_t)LedId::Count];
  void write(Slot &s, bool on);
};
