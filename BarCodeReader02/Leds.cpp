// ============================================================
//  Leds.cpp  ―  状態 LED（Leds.h 参照）
// ============================================================
#include "Leds.h"
#include "Pins.h"

void Leds::begin() {
  const uint8_t pins[(uint8_t)LedId::Count] = {
    PIN_LED_WIFI, PIN_LED_CODE, PIN_LED_NET, PIN_LED_ERROR, LED_BUILTIN
  };
  for (uint8_t i = 0; i < (uint8_t)LedId::Count; i++) {
    slots_[i] = Slot{pins[i], Mode::Off, true, 0, 0, 0};
    pinMode(pins[i], OUTPUT);
    write(slots_[i], false);   // level=true からの書込みで必ず Low を出す
  }
}

void Leds::write(Slot &s, bool on) {
  if (s.level == on) return;   // 同じ値なら書かない（基板 LED は無線チップ経由で遅いため）
  s.level = on;
  digitalWrite(s.pin, on ? HIGH : LOW);
}

void Leds::set(LedId id, bool on) {
  Slot &s = slots_[(uint8_t)id];
  s.mode = on ? Mode::On : Mode::Off;
  write(s, on);
}

void Leds::blink(LedId id, uint16_t periodMs) {
  Slot &s = slots_[(uint8_t)id];
  if (s.mode == Mode::Blink && s.period == periodMs) return;   // 同じ点滅なら位相を崩さない
  s.mode = Mode::Blink;
  s.period = periodMs ? periodMs : 1;
  s.start = millis();
  write(s, true);
}

void Leds::pulse(LedId id, uint16_t onMs) {
  Slot &s = slots_[(uint8_t)id];
  s.mode = Mode::Pulse;
  s.start = millis();
  s.duration = onMs;
  write(s, true);
}

void Leds::blinkFor(LedId id, uint16_t periodMs, uint32_t durationMs) {
  Slot &s = slots_[(uint8_t)id];
  s.mode = Mode::BlinkFor;
  s.period = periodMs ? periodMs : 1;
  s.start = millis();
  s.duration = durationMs;
  write(s, true);
}

void Leds::allOff() {
  for (uint8_t i = 0; i < (uint8_t)LedId::Count; i++) set((LedId)i, false);
}

void Leds::update() {
  const uint32_t now = millis();
  for (auto &s : slots_) {
    const uint32_t el = now - s.start;          // millis() の桁あふれ（約49日）でも正しく引き算できる
    switch (s.mode) {
      case Mode::Blink:
        write(s, (el % s.period) < (s.period / 2));
        break;
      case Mode::Pulse:
        if (el >= s.duration) { s.mode = Mode::Off; write(s, false); }
        break;
      case Mode::BlinkFor:
        if (el >= s.duration) { s.mode = Mode::Off; write(s, false); }
        else write(s, (el % s.period) < (s.period / 2));
        break;
      default:
        break;
    }
  }
}

void Leds::selfTest(uint16_t stepMs) {
  allOff();
  for (uint8_t i = 0; i < (uint8_t)LedId::Count; i++) {
    set((LedId)i, true);
    delay(stepMs);
    set((LedId)i, false);
  }
  // 最後に全点灯 → 全消灯（LED の付け忘れ・逆挿しの確認）
  for (uint8_t i = 0; i < (uint8_t)LedId::Count; i++) set((LedId)i, true);
  delay(stepMs * 2);
  allOff();
}
