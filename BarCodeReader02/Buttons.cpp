// ============================================================
//  Buttons.cpp  ―  押しボタン（Buttons.h 参照）
// ============================================================
#include "Buttons.h"
#include "Pins.h"

void Buttons::begin(uint16_t longPressMs) {
  longMs_ = longPressMs;
  const uint8_t pins[(uint8_t)BtnId::Count] = {PIN_BTN1, PIN_BTN2, PIN_BTN3, PIN_BTN4};
  for (uint8_t i = 0; i < (uint8_t)BtnId::Count; i++) {
    slots_[i] = Slot{pins[i], false, false, 0, 0, false, false, false};
    if (pins[i] != PIN_NONE) pinMode(pins[i], INPUT_PULLUP);
  }
}

void Buttons::update() {
  const uint32_t now = millis();
  for (auto &s : slots_) {
    if (s.pin == PIN_NONE) continue;
    const bool raw = digitalRead(s.pin) == LOW;     // 押すと LOW
    if (raw != s.raw) { s.raw = raw; s.changedAt = now; }
    if (s.stable != s.raw && now - s.changedAt >= DEBOUNCE_MS) {
      s.stable = s.raw;
      if (s.stable) { s.pressEvt = true; s.downAt = now; s.longDone = false; }
    }
    if (s.stable && !s.longDone && now - s.downAt >= longMs_) {
      s.longEvt = true;
      s.longDone = true;
    }
  }
}

bool Buttons::isDown(BtnId id) const { return slots_[(uint8_t)id].stable; }

bool Buttons::wasPressed(BtnId id) {
  Slot &s = slots_[(uint8_t)id];
  const bool e = s.pressEvt;
  s.pressEvt = false;
  return e;
}

bool Buttons::wasLongPressed(BtnId id) {
  Slot &s = slots_[(uint8_t)id];
  const bool e = s.longEvt;
  s.longEvt = false;
  return e;
}

const char *Buttons::name(BtnId id) {
  static const char *names[] = {"SW2", "SW3", "SW4", "SW5"};
  return names[(uint8_t)id];
}
