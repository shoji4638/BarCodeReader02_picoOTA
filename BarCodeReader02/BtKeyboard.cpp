// ============================================================
//  BtKeyboard.cpp  ―  Bluetooth キーボード（BtKeyboard.h 参照）
// ============================================================
#include "BtKeyboard.h"
#include "ConOut.h"
#include "AppConfig.h"
#include "KeyLayout.h"
// ライブラリのヘッダが出す警告（HID_Keyboard::begin の隠蔽）は自分のコードではないので抑える
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Woverloaded-virtual"
#include <KeyboardBLE.h>
#include <KeyboardBT.h>
#include <HID_Bluetooth.h>
#include <PicoBluetoothBLEHID.h>
#include <PicoBluetoothHID.h>
#include <BluetoothLock.h>
#include <btstack.h>
#pragma GCC diagnostic pop
extern "C" void cyw43_hal_get_mac(int idx, uint8_t buf[6]);

BtKeyboard g_bt;

namespace {
// BT アドレス = Wi-Fi の MAC の最後の1バイトに +1（pico-sdk の btstack_hci_transport_cyw43.c と同じ決め方）
void btAddr(uint8_t a[6]) {
  cyw43_hal_get_mac(0, a);
  a[5]++;
}
} // namespace

String BtKeyboard::address() const {
  uint8_t a[6];
  btAddr(a);
  char b[18];
  snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]);
  return String(b);
}

String BtKeyboard::autoName() {
  uint8_t a[6];
  btAddr(a);
  char b[24];
  snprintf(b, sizeof b, "BCR_%02X%02X%02X_", a[3], a[4], a[5]);
  return String(b) + g_cfg.processCode();
}

String BtKeyboard::refreshUrl() {
  const String page = KeyLayout::pageForProcess(g_cfg.processCode());
  return page.length() ? g_cfg.webBaseUrl() + page : String("");
}

void BtKeyboard::begin() {
  if (started_ || !g_cfg.btEnable()) return;
  name_ = g_cfg.btName().length() ? g_cfg.btName() : autoName();
  classic_ = g_cfg.btClassic();
  // 文字の変換は自分で行う（KeyLayout）ので、ライブラリの配列はどれでもよい
  if (classic_) KeyboardBT.begin(name_.c_str(), name_.c_str());
  else          KeyboardBLE.begin(name_.c_str(), name_.c_str());
  started_ = true;
  changed_ = true;
  Con.printf("[bt] %s keyboard \"%s\" (%s) start\n", classic_ ? "Classic" : "BLE", name_.c_str(), address().c_str());
}

BtState BtKeyboard::state() const {
  if (!started_) return BtState::Off;
  const bool c = classic_ ? PicoBluetoothHID.connected() : PicoBluetoothBLEHID.connected();
  return c ? BtState::Connected : BtState::Waiting;
}

// HID のキーボード報告（8バイト: 修飾キー, 予約, キー×6）をそのまま送る。
// ライブラリの sendReport() は外から呼べないため、同じ手順で送る（KeyboardBLE.cpp / KeyboardBT.cpp と同じ）
bool BtKeyboard::sendReport(uint8_t modifiers, uint8_t usage) {
  hid_keyboard_report_t data{};
  data.modifier = modifiers;
  data.keycode[0] = usage;
  rp2040.wdt_reset();
  if (classic_) return PicoBluetoothHID.send(__BLEGetKeyboardReportID(), &data, sizeof(data));
  static uint8_t report[sizeof(hid_keyboard_report_t) + 1];   // 送り終わるまで残る場所に置く
  report[0] = __BLEGetKeyboardReportID();
  memcpy(&report[1], &data, sizeof(data));
  return PicoBluetoothBLEHID.send(report, sizeof(report));
}

bool BtKeyboard::sendKeys(uint8_t modifiers, uint8_t usage) {
  if (!sendReport(modifiers, usage)) return false;
  delay(5);
  return sendReport(0, 0);                 // 離す
}

bool BtKeyboard::typeText(const String &s) {
  const bool jis = g_cfg.btKbdJis();
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t u;
    bool shift;
    if (!KeyLayout::hidForChar(s[i], jis, u, shift)) {
      Con.printf("[bt] 打てない文字 '%c'\n", s[i]);
      return false;
    }
    if (!sendKeys(shift ? KeyLayout::HK_MOD_SHIFT : 0, u)) return false;
  }
  return true;
}

void BtKeyboard::requestRefresh(bool now) {
  if (!g_cfg.btEnable()) return;
  pending_ = true;
  reqAt_ = millis();
  dueAt_ = now ? 0 : g_cfg.btRefreshDelayMs();
}

void BtKeyboard::doRefresh() {
  const uint32_t t0 = millis();
  if (state() != BtState::Connected) {
    lastResult_ = "BT OFF";
    changed_ = true;
    Con.println(F("[bt] 未接続のため更新キーを送りません"));
    return;
  }
  bool ok;
  String what;
  const String url = g_cfg.btKeyUrl() ? refreshUrl() : String("");
  if (url.length()) {
    // IME オフ → アドレスバー → URL → 自動補完の残りを消す → 開く
    sendKeys(0, KeyLayout::HK_LANG2);
    ok = sendKeys(KeyLayout::HK_MOD_CTRL, KeyLayout::HK_L);
    delay(150);                              // アドレスバーが選択されるのを待つ
    ok = ok && typeText(url);
    ok = ok && sendKeys(0, KeyLayout::HK_DELETE);
    ok = ok && sendKeys(0, KeyLayout::HK_ENTER);
    what = "URL " + url;
  } else if (g_cfg.btKeyCtrlR()) {
    ok = sendKeys(KeyLayout::HK_MOD_CTRL, KeyLayout::HK_R);
    what = "Ctrl+R";
  } else {
    ok = sendKeys(0, KeyLayout::HK_F5);
    what = "F5";
  }
  // 結果欄に方法も出す（BT PAGE 42 = 画面を開き直した / BT F5 = 更新だけ）
  lastResult_ = !ok ? String("BT NG")
              : url.length() ? "BT PAGE " + g_cfg.processCode()
              : "BT " + what;
  changed_ = true;
  Con.printf("[bt] %s %s (%lu ms)\n", ok ? "送信" : "失敗", what.c_str(), (unsigned long)(millis() - t0));
}

void BtKeyboard::update() {
  const BtState s = state();
  if (s != lastState_) {
    lastState_ = s;
    changed_ = true;
    Con.printf("[bt] %s\n", s == BtState::Connected ? "接続" : s == BtState::Waiting ? "接続待ち" : "OFF");
  }
  if (pending_ && millis() - reqAt_ >= dueAt_) {
    pending_ = false;
    doRefresh();
  }
}

bool BtKeyboard::unpairAll() {
  BluetoothLock lock;
  int n = 0;
  for (int i = 0; i < le_device_db_max_count(); i++) {   // BLE のペアリング（ボンディング）情報
    int type;
    bd_addr_t addr;
    sm_key_t irk;
    le_device_db_info(i, &type, addr, irk);
    if (type != BD_ADDR_TYPE_UNKNOWN) { le_device_db_remove(i); n++; }
  }
  gap_delete_all_link_keys();                             // Classic のリンクキー
  Con.printf("[bt] ペアリング情報を消しました（BLE %d 件・Classic 全部）\n", n);
  return true;
}
