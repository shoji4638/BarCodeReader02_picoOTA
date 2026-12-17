// ============================================================
//  ConOut.h  ―  保守コンソールとログの出力先（USB シリアル ＋ リモート）
// ------------------------------------------------------------
//  Serial.print の代わりに Con.print を使う。書いた内容は
//    ・USB シリアル（いつも）
//    ・リモートコンソール（Wi-Fi の TCP。ログイン中だけ）
//  の両方へ出る。Print を継承しているので print / println / printf がそのまま使える。
//  仕様書: docs/SPEC_Arduino_BarCodeReader02.md 5.4
// ============================================================
#pragma once
#include <Arduino.h>

class ConOut : public Print {
public:
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t *buf, size_t len) override;
  void   flush() override;           // USB とリモートの送信待ちを出し切る（再起動の前など）
};

extern ConOut Con;
