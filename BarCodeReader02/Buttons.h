// ============================================================
//  Buttons.h  ―  押しボタン SW2〜SW5（基板 V1.00）
// ------------------------------------------------------------
//  押すと GND に落ちる配線。内部プルアップを使い、
//  チャタリングを 20ms のデバウンスで取り除く。
//  loop() から毎回 update() を呼び、wasPressed() で「押された」を1回だけ受け取る。
//  長押し（既定 1.5秒）も wasLongPressed() で1回だけ受け取れる。
//  試作（BOARD_REV=0）にはボタンが無いので、何も起きない。
// ============================================================
#pragma once
#include <Arduino.h>

enum class BtnId : uint8_t { Btn1 = 0, Btn2, Btn3, Btn4, Count };   // SW2, SW3, SW4, SW5

class Buttons {
public:
  void begin(uint16_t longPressMs = 1500);
  void update();                       // loop() から毎回呼ぶ
  bool isDown(BtnId id) const;         // 今押されているか（デバウンス後）
  bool wasPressed(BtnId id);           // 押された瞬間（1回だけ true）
  bool wasLongPressed(BtnId id);       // 長押しになった瞬間（1回だけ true）
  static const char *name(BtnId id);   // "SW2" など（回路図の部品番号）

private:
  struct Slot {
    uint8_t  pin;
    bool     raw;          // 最後に読んだ生の値（true=押されている）
    bool     stable;       // デバウンス後の値
    uint32_t changedAt;    // raw が変わった時刻
    uint32_t downAt;       // 押された時刻
    bool     pressEvt;
    bool     longEvt;
    bool     longDone;
  };
  Slot     slots_[(uint8_t)BtnId::Count];
  uint16_t longMs_ = 1500;
  static constexpr uint16_t DEBOUNCE_MS = 20;
};
