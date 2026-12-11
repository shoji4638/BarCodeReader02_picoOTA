// ============================================================
//  BtKeyboard.h  ―  Bluetooth キーボード（PC のブラウザ更新）
// ------------------------------------------------------------
//  仕様書: docs/SPEC_Arduino_BarCodeReader02.md 10章
//
//  本体を「Bluetooth キーボード」として PC にペアリングしておき、サーバーへの登録後に
//  キー操作を送って、PC のブラウザの画面を新しくする。
//    bt_refresh_key=url   … 工程の画面を開き直す（既定）
//                            Ctrl+L（アドレスバー）→ URL を打つ → Delete（自動補完を消す）→ Enter
//                            4x → <web>/line_detail.php?line=4x、5x → <web>/line_exit.php?line=4x
//                            それ以外の工程は F5
//    bt_refresh_key=f5 / ctrl_r … 今の画面を更新（ページはそのまま）
//  ・名前は bt_name（空なら BCR_<BTアドレス下6桁>_<工程>）。名前は起動時に決まる（工程を変えたら再起動で反映）
//  ・キーは「HID のキー位置」で送るため、URL の記号は PC のキーボード設定（bt_kbd_layout）に合わせる
//  ・URL を打つ前に「英数」キー（IME オフ）を送る。日本語入力がオンでもローマ字にならないように
//  ・キー送出は1回で 1〜3 秒ほど止まる（BLE は1回の通信で1報告ずつ送るため）。ウォッチドッグは都度リセット
// ============================================================
#pragma once
#include <Arduino.h>

enum class BtState : uint8_t { Off, Waiting, Connected };

class BtKeyboard {
public:
  void begin();                     // bt_enable=1 のとき BLE / Classic の HID を始める（1回だけ）
  void update();                    // loop() から毎回。予約された更新を時刻が来たら送る
  BtState state() const;
  bool started() const { return started_; }
  const String &name() const { return name_; }
  String address() const;           // "AA:BB:CC:DD:EE:FF"

  // 更新キーを予約する（bt_refresh_delay_ms 後に送る）。now=true ならすぐ
  void requestRefresh(bool now = false);
  // 直前の送出結果（表示用）。"" = まだ / "SENT ..." / "BT OFF" など
  const String &lastResult() const { return lastResult_; }
  bool takeChanged() { const bool c = changed_; changed_ = false; return c; }

  bool unpairAll();                 // ペアリング情報を消す（呼んだ後は再起動する）

  static String autoName();         // BCR_<BTアドレス下6桁>_<工程>
  static String refreshUrl();       // url モードで開く URL（工程が対応しなければ ""）

private:
  bool     started_ = false;
  bool     classic_ = false;
  String   name_;
  bool     pending_ = false;
  uint32_t dueAt_ = 0, reqAt_ = 0;
  String   lastResult_;
  bool     changed_ = true;
  BtState  lastState_ = BtState::Off;

  bool sendKeys(uint8_t modifiers, uint8_t usage);   // 押して離す
  bool sendReport(uint8_t modifiers, uint8_t usage);
  bool typeText(const String &s);
  void doRefresh();
};

extern BtKeyboard g_bt;
