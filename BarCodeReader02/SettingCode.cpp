// ============================================================
//  SettingCode.cpp  ―  設定コード（SettingCode.h 参照）
// ============================================================
#include "SettingCode.h"
#include "AppConfig.h"
#include "WifiQr.h"

namespace {

using SettingCode::Result;
using SettingCode::Action;

Result ng(const String &msg, const String &detail) {
  Result r;
  r.handled = true;
  r.ok = false;
  r.message = msg;
  r.detail = detail;
  return r;
}

Result okr(const String &msg, const String &detail, uint8_t mask = 0, Action a = Action::None) {
  Result r;
  r.handled = true;
  r.ok = true;
  r.message = msg;
  r.detail = detail;
  r.mask = mask;
  r.action = a;
  return r;
}

// 1つのキーを変えて保存する
Result setKey(CfgKey k, const String &value, const String &msg) {
  uint8_t mask = 0;
  const String err = g_cfg.set(k, value, &mask);
  if (err.length()) return ng("SET ERROR", String(AppConfig::keyName(k)) + ": " + err);
  if (mask && !g_cfg.save()) return ng("SAVE ERROR", "config.txt に保存できません");
  return okr(msg, String(AppConfig::keyName(k)) + " = " + value + (mask ? "" : "（変更なし）"), mask);
}

Result handleWifiQr(const String &code) {
  String ssid, pass, err;
  if (!parseWifiQr(code.c_str(), ssid, pass, err)) return ng("WIFI QR ERROR", err);
  const String e2 = g_cfg.wifiAdd(ssid, pass);
  if (e2.length()) return ng("WIFI QR ERROR", e2);
  if (!g_cfg.saveWifi()) return ng("SAVE ERROR", "wifi.txt に保存できません");
  String shown = ssid.length() > 12 ? ssid.substring(0, 11) + "~" : ssid;
  return okr("WIFI + " + shown, "Wi-Fi を追加 / 更新: " + ssid + "（" + g_cfg.wifiCount() + " 件）", CG_WIFI);
}

} // namespace

namespace SettingCode {

bool isSettingCode(const String &code) {
  return code.startsWith("Set_") || code.startsWith("WIFI:");
}

String maskForDisplay(const String &code) {
  if (!code.startsWith("WIFI:")) return code;
  String ssid, pass, err;
  if (parseWifiQr(code.c_str(), ssid, pass, err)) return "WIFI:S:" + ssid + ";P:****";
  return "WIFI:(****)";              // 解析できなくてもパスワードらしきものを出さない
}

Result handle(const String &code) {
  Result r;
  if (!isSettingCode(code) || !g_cfg.settingCodeEnable()) return r;   // 通常のデータ

  if (code.startsWith("WIFI:")) return handleWifiQr(code);

  const String c = code.substring(4);   // "Set_" の後ろ
  // ---- 工程 ----
  if (c.startsWith("PROCESS_")) {
    const String v = c.substring(8);
    if (v.length() != 2 || !isDigit(v[0]) || !isDigit(v[1])) return ng("SET ERROR", "Set_PROCESS_XX の XX は数字2桁");
    return setKey(CfgKey::ProcessCode, v, "SET PROCESS=" + v);
  }
  // ---- サーバー：Set_SERVER_<host>_<port>（最後の _ で分ける）----
  if (c.startsWith("SERVER_")) {
    const String v = c.substring(7);
    const int us = v.lastIndexOf('_');
    if (us <= 0) return ng("SET ERROR", "Set_SERVER_<ip>_<port> の形にしてください");
    const String host = v.substring(0, us), port = v.substring(us + 1);
    // 2つとも検証してから保存する（片方だけ変わるのを防ぐ）
    uint8_t m = 0;
    const String oldHost = g_cfg.serverHost(), oldPort = String(g_cfg.serverPort());
    String err = g_cfg.set(CfgKey::ServerHost, host, &m);
    if (!err.length()) err = g_cfg.set(CfgKey::ServerPort, port, &m);
    if (err.length()) {
      g_cfg.set(CfgKey::ServerHost, oldHost);
      g_cfg.set(CfgKey::ServerPort, oldPort);
      return ng("SET ERROR", "server: " + err);
    }
    if (m && !g_cfg.save()) return ng("SAVE ERROR", "config.txt に保存できません");
    return okr("SET SERVER", "server = " + host + ":" + port, m);
  }
  // ---- Bluetooth ----
  if (c == "BT_ON")        return setKey(CfgKey::BtEnable, "1", "SET BT ON");
  if (c == "BT_OFF")       return setKey(CfgKey::BtEnable, "0", "SET BT OFF");
  if (c == "BT_KEY_F5")    return setKey(CfgKey::BtRefreshKey, "f5", "SET BT KEY F5");
  if (c == "BT_KEY_CTRLR") return setKey(CfgKey::BtRefreshKey, "ctrl_r", "SET BT KEY CTRL+R");
  if (c == "BT_KEY_URL")   return setKey(CfgKey::BtRefreshKey, "url", "SET BT KEY URL");
  if (c == "BT_TEST")      return okr("BT TEST", "BT 更新キーを1回送る", 0, Action::BtTest);
  if (c == "BT_UNPAIR")    return okr("BT UNPAIR", "BT のペアリング情報を消す", 0, Action::BtUnpair);
  // ---- Wi-Fi ----
  if (c == "WIFI_CLEAR") {
    g_cfg.wifiClear();
    if (!g_cfg.saveWifi()) return ng("SAVE ERROR", "wifi.txt に保存できません");
    return okr("WIFI CLEARED", "Wi-Fi 設定をすべて削除", CG_WIFI);
  }
  // ---- その他 ----
  if (c == "OTA")    return okr("OTA CHECK", "OTA 確認", 0, Action::OtaCheck);
  if (c == "INFO")   return okr("INFO", "情報ページを表示", 0, Action::ShowInfo);
  if (c == "REBOOT") return okr("REBOOT", "再起動", 0, Action::Reboot);
  // ---- リモートコンソールを止める（現場ですぐ止めたいとき用。入れるのはコンソールか config.txt で）----
  if (c == "REMOTE_OFF") return setKey(CfgKey::RemoteEnable, "0", "REMOTE OFF");

  return ng("UNKNOWN SET", "知らない設定コード: " + code);
}

} // namespace SettingCode
