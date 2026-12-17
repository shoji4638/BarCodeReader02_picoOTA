// ============================================================
//  AppConfig.cpp  ―  設定ファイルの読み書き（AppConfig.h 参照）
// ============================================================
#include "AppConfig.h"
#include "ConOut.h"
#include <LittleFS.h>

AppConfig g_cfg;

namespace {

enum class VType : uint8_t { Int, Bool, Enum, Str };

struct KeyDef {
  const char *name;
  const char *def;       // 既定値
  VType       type;
  int32_t     min, max;  // Int: 範囲 / Str: 文字数の範囲
  const char *choices;   // Enum: "a|b|c"
  uint8_t     group;     // 変わったときの影響範囲
  const char *help;      // config.txt に書くコメント
};

// ---- 設定キーの表（enum CfgKey と同じ順に並べること） ----
const KeyDef KEYS[(uint8_t)CfgKey::Count] = {
  {"process_code",        "42",          VType::Str,  2, 2,     nullptr,          CG_UI,     "工程+ライン 2桁 (例: 1X=受入, 4X=コーター, 5X=取出)"},
  {"server_host",         "10.16.200.15",  VType::Str,  1, 63,    nullptr,          CG_SERVER, "サーバー IP またはホスト名"},
  {"server_port",         "12345",       VType::Int,  1, 65535, nullptr,          CG_SERVER, "サーバーのポート"},
  {"connect_timeout_ms",  "3000",        VType::Int,  500, 6000,  nullptr,        CG_SERVER, "TCP 接続のタイムアウト [ms] (500〜6000。接続中は止まるのでウォッチドッグ 8秒未満)"},
  {"reply_timeout_ms",    "15000",       VType::Int,  1000, 60000, nullptr,       CG_SERVER, "応答待ち [ms]（製番は電脳の問合せがあるため長め）"},
  {"bt_enable",           "1",           VType::Bool, 0, 1,     nullptr,          CG_BT,     "1: BT キーボードで PC のブラウザを更新する / 0: 使わない"},
  {"bt_type",             "ble",         VType::Enum, 0, 0,     "ble|classic",    CG_BT,     "ble | classic"},
  {"bt_name",             "",            VType::Str,  0, 24,    nullptr,          CG_BT,     "BT デバイス名（空なら BCR_<BTアドレス下6桁>_<工程> 例 BCR_A1B2C3_42）"},
  {"bt_refresh_key",      "url",         VType::Enum, 0, 0,     "url|f5|ctrl_r",  CG_BT,     "url: 工程の画面を開き直す（4x→line_detail, 5x→line_exit）/ f5 | ctrl_r: 今の画面を更新"},
  {"bt_refresh_on",       "ok",          VType::Enum, 0, 0,     "ok|always",      CG_BT,     "ok: 返信が 8/9/E2 のときだけ / always: 返信があれば毎回"},
  {"bt_refresh_delay_ms", "0",           VType::Int,  0, 5000,  nullptr,          CG_BT,     "返信を受けてから更新キーを送るまで [ms]"},
  {"ota_enable",          "1",           VType::Bool, 0, 1,     nullptr,          CG_OTA,    "1: 起動時に OTA 確認する"},
  {"ota_url",             "https://github.com/shoji4638/BarCodeReader02_picoOTA/releases/latest/download/",
                                         VType::Str,  10, 200,  nullptr,          CG_OTA,    "version.json と .bin の置き場所（/ で終わる）"},
  {"setting_code_enable", "1",           VType::Bool, 0, 1,     nullptr,          CG_MISC,   "0: 設定バーコード（Set_～ / WIFI:）を受け付けない"},
  {"lcd_backlight",       "100",         VType::Int,  10, 100,  nullptr,          CG_UI,     "LCD の明るさ [%] (10〜100)"},
  {"bt_kbd_layout",       "jis",         VType::Enum, 0, 0,     "jis|us",         CG_BT,     "PC のキーボード設定 jis（日本語 106/109）| us（英語 101/104）。URL の記号を打ち分ける"},
  {"web_base_url",        "",            VType::Str,  0, 100,   nullptr,          CG_BT,     "画面の URL の頭（空なら http://<server_host>/。例 http://10.16.200.15/）"},
  {"remote_enable",       "0",           VType::Bool, 0, 1,     nullptr,          CG_REMOTE, "1: Wi-Fi 越しの保守コンソール（TCP）を使う。remote_password が 4文字以上のときだけ"},
  {"remote_port",         "2323",        VType::Int,  1, 65535, nullptr,          CG_REMOTE, "リモートコンソールのポート（telnet / nc / bcr_fs.py --host でつなぐ）"},
  {"remote_password",     "",            VType::Str,  0, 32,    nullptr,          CG_REMOTE, "リモートコンソールのパスワード（4〜32文字。show などでは伏字）"},
  {"config_version",      "2",           VType::Int,  1, 99,    nullptr,          CG_MISC,   "設定ファイルの版（本体が使う。変えない）"},
};

bool isPrintableAscii(const String &s) {
  for (size_t i = 0; i < s.length(); i++) {
    const char c = s[i];
    if (c < 0x20 || c > 0x7E) return false;
  }
  return true;
}

bool isDigits(const String &s) {
  if (s.length() == 0) return false;
  for (size_t i = 0; i < s.length(); i++) if (!isDigit(s[i])) return false;
  return true;
}

// 行末のコメントを取る。# は「行頭」か「直前が空白」のときだけコメントとみなす（値に # を書けるように）
String stripComment(const String &line) {
  for (size_t i = 0; i < line.length(); i++) {
    if (line[i] == '#' && (i == 0 || line[i - 1] == ' ' || line[i - 1] == '\t')) {
      return line.substring(0, i);
    }
  }
  return line;
}

} // namespace

// ============================================================
//  FS
// ============================================================
AppConfig::FsResult AppConfig::mountFs() {
  LittleFSConfig c(false);            // 自動フォーマットはしない（フォーマットしたことを画面に出したいので自分で行う）
  LittleFS.setConfig(c);
  if (LittleFS.begin()) { fsOk_ = true; return FsResult::Ok; }
  Con.println(F("[cfg] LittleFS mount failed -> format"));
  if (LittleFS.format() && LittleFS.begin()) { fsOk_ = true; return FsResult::Formatted; }
  fsOk_ = false;
  return FsResult::Failed;
}

// ============================================================
//  検証
// ============================================================
String AppConfig::validate(CfgKey k, const String &v) {
  const KeyDef &d = KEYS[(uint8_t)k];
  switch (d.type) {
    case VType::Int: {
      if (!isDigits(v) || v.length() > 6) return "数値で指定してください";
      const long n = v.toInt();
      if (n < d.min || n > d.max) return "範囲は " + String(d.min) + "〜" + String(d.max);
      return "";
    }
    case VType::Bool:
      return (v == "0" || v == "1") ? "" : "0 か 1 で指定してください";
    case VType::Enum: {
      const String choices(d.choices);
      int from = 0;
      while (from <= (int)choices.length()) {
        int bar = choices.indexOf('|', from);
        if (bar < 0) bar = choices.length();
        if (choices.substring(from, bar) == v) return "";
        from = bar + 1;
      }
      return String("次のどれかで指定してください: ") + d.choices;
    }
    case VType::Str:
      if ((int)v.length() < d.min || (int)v.length() > d.max)
        return "文字数は " + String(d.min) + "〜" + String(d.max);
      if (!isPrintableAscii(v)) return "半角英数記号で指定してください";
      break;
  }
  // キーごとの追加の検証
  switch (k) {
    case CfgKey::ProcessCode:
      if (!isDigits(v)) return "数字2桁で指定してください（例 42）";
      break;
    case CfgKey::ServerHost:
      if (v.indexOf(' ') >= 0) return "空白は使えません";
      break;
    case CfgKey::BtName:
      break;
    case CfgKey::WebBaseUrl:
      if (v.length() == 0) break;
      if (!(v.startsWith("https://") || v.startsWith("http://"))) return "http:// で始めてください";
      if (!v.endsWith("/")) return "/ で終えてください";
      break;
    case CfgKey::OtaUrl:
      if (!(v.startsWith("https://") || v.startsWith("http://"))) return "https:// で始めてください";
      if (!v.endsWith("/")) return "/ で終えてください";
      break;
    default: break;
  }
  return "";
}

// ============================================================
//  キー単位の操作
// ============================================================
int8_t AppConfig::findKey(const String &name) {
  for (uint8_t i = 0; i < (uint8_t)CfgKey::Count; i++) {
    if (name.equalsIgnoreCase(KEYS[i].name)) return (int8_t)i;
  }
  return -1;
}

const char *AppConfig::keyName(CfgKey k) { return KEYS[(uint8_t)k].name; }
const char *AppConfig::keyHelp(CfgKey k) { return KEYS[(uint8_t)k].help; }

String AppConfig::set(CfgKey k, const String &value, uint8_t *changed) {
  const String err = validate(k, value);
  if (err.length()) return err;
  String &cur = vals_[(uint8_t)k];
  if (cur != value) {
    cur = value;
    if (changed) *changed |= KEYS[(uint8_t)k].group;
  }
  return "";
}

void AppConfig::resetDefaults() {
  for (uint8_t i = 0; i < (uint8_t)CfgKey::Count; i++) vals_[i] = KEYS[i].def;
}

void AppConfig::warn(const String &msg) {
  Con.println("[cfg] WARN " + msg);
  if (warnings_.length()) warnings_ += '\n';
  warnings_ += msg;
}

// ============================================================
//  読込
// ============================================================
AppConfig::LoadResult AppConfig::load() {
  warnings_ = "";
  resetDefaults();
  wifiN_ = 0;
  if (!fsOk_) { warn("FS が使えないため既定値で動きます"); return LoadResult::Failed; }

  bool created = false;
  const bool okCfg  = loadConfig(&created);
  const bool okWifi = loadWifi();
  if (!okCfg || !okWifi) return LoadResult::Failed;
  if (warnings_.length()) return LoadResult::Warning;
  return created ? LoadResult::Created : LoadResult::Ok;
}

bool AppConfig::loadConfig(bool *created) {
  File f = LittleFS.open(CONFIG_PATH, "r");
  if (!f) {
    Con.println(F("[cfg] /config.txt not found -> create with defaults"));
    *created = true;
    return save();
  }
  bool seen[(uint8_t)CfgKey::Count] = {};
  uint16_t lineNo = 0;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    lineNo++;
    line = stripComment(line);
    line.trim();
    if (line.length() == 0) continue;
    const int eq = line.indexOf('=');
    if (eq <= 0) { warn("config.txt " + String(lineNo) + "行目: '=' がありません"); continue; }
    String key = line.substring(0, eq);   key.trim();
    String val = line.substring(eq + 1);  val.trim();
    const int8_t idx = findKey(key);
    if (idx < 0) { warn("config.txt " + String(lineNo) + "行目: 知らないキー " + key); continue; }
    const String err = validate((CfgKey)idx, val);
    if (err.length()) {
      warn("config.txt " + key + "=" + val + " は不正（" + err + "）→ 既定値 " + KEYS[idx].def);
      continue;
    }
    vals_[idx] = val;
    seen[idx] = true;
  }
  f.close();
  // ---- 古い版の config.txt からの移行（UF2 の書込みでは FS が消えないため）----
  // config_version が無い / 1 = 版2（2026-12-12）より前に作られたファイル。
  // そのころの既定値のまま残っている値だけを今の既定値に置き換える（自分で変えた値はそのまま）
  const bool oldFile = !seen[(uint8_t)CfgKey::ConfigVersion] || vals_[(uint8_t)CfgKey::ConfigVersion].toInt() < 2;
  if (oldFile) {
    vals_[(uint8_t)CfgKey::ConfigVersion] = KEYS[(uint8_t)CfgKey::ConfigVersion].def;
    seen[(uint8_t)CfgKey::ConfigVersion] = false;   // 下の「足りないキー」と同じく保存させる
    if (vals_[(uint8_t)CfgKey::BtRefreshKey] == "f5") {
      vals_[(uint8_t)CfgKey::BtRefreshKey] = "url";
      Con.println(F("[cfg] 移行: bt_refresh_key f5 -> url（工程の画面を開き直す）"));
    }
    if (vals_[(uint8_t)CfgKey::ServerHost] == "10.16.1.41") {
      vals_[(uint8_t)CfgKey::ServerHost] = KEYS[(uint8_t)CfgKey::ServerHost].def;
      Con.printf("[cfg] 移行: server_host 10.16.1.41 -> %s\n", KEYS[(uint8_t)CfgKey::ServerHost].def);
    }
  }
  // 版が上がってキーが増えたとき：足りないキーは既定値のまま。ファイルにも書き足しておく（移行した値も保存される）
  bool missing = false;
  for (uint8_t i = 0; i < (uint8_t)CfgKey::Count; i++) if (!seen[i]) missing = true;
  if (missing) {
    Con.println(F("[cfg] add missing keys to /config.txt"));
    save();
  }
  return true;
}

bool AppConfig::loadWifi() {
  File f = LittleFS.open(WIFI_PATH, "r");
  if (!f) return true;               // 無いのは正常（未設定）
  uint16_t lineNo = 0;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    lineNo++;
    line.replace("\r", "");
    if (line.length() == 0 || line[0] == '#') continue;
    const int comma = line.indexOf(',');          // 最初の , で分ける（パスワードには , を含めてよい）
    if (comma <= 0) { warn("wifi.txt " + String(lineNo) + "行目: 'SSID,PASSWORD' の形ではありません"); continue; }
    const String err = wifiAdd(line.substring(0, comma), line.substring(comma + 1));
    if (err.length()) warn("wifi.txt " + String(lineNo) + "行目: " + err);
  }
  f.close();
  return true;
}

// ============================================================
//  保存
// ============================================================
bool AppConfig::writeAtomic(const char *path, const String &text) {
  const String tmp = String(path) + ".tmp";
  File f = LittleFS.open(tmp, "w");
  if (!f) return false;
  const size_t n = f.print(text);
  f.close();
  if (n != text.length()) { LittleFS.remove(tmp); return false; }
  return LittleFS.rename(tmp, path);          // 既存のファイルを1回の操作で置き換える
}

bool AppConfig::save() {
  if (!fsOk_) return false;
  String t;
  t.reserve(1600);
  t += "# BarCodeReader02 設定ファイル（# から行末はコメント）\n";
  t += "# 書式は key=value。変更はコンソールの set コマンドか設定バーコードで行う\n";
  for (uint8_t i = 0; i < (uint8_t)CfgKey::Count; i++) {
    t += "\n# ";
    t += KEYS[i].help;
    t += "\n";
    t += KEYS[i].name;
    t += "=";
    t += vals_[i];
    t += "\n";
  }
  const bool ok = writeAtomic(CONFIG_PATH, t);
  Con.printf("[cfg] save %s %s\n", CONFIG_PATH, ok ? "OK" : "FAILED");
  return ok;
}

bool AppConfig::saveWifi() {
  if (!fsOk_) return false;
  String t = "# SSID,PASSWORD（最初の , で分ける。1行に1件、最大8件）\n";
  for (uint8_t i = 0; i < wifiN_; i++) t += wifi_[i].ssid + "," + wifi_[i].pass + "\n";
  const bool ok = writeAtomic(WIFI_PATH, t);
  Con.printf("[cfg] save %s %s (%u AP)\n", WIFI_PATH, ok ? "OK" : "FAILED", wifiN_);
  return ok;
}

// ============================================================
//  Wi-Fi 一覧
// ============================================================
String AppConfig::wifiAdd(const String &ssid, const String &pass) {
  if (ssid.length() < 1 || ssid.length() > 32) return "SSID は 1〜32 文字";
  if (ssid.indexOf(',') >= 0) return "SSID に , は使えません";
  if (!isPrintableAscii(ssid)) return "SSID は半角英数記号のみ";
  if (pass.length() != 0 && (pass.length() < 8 || pass.length() > 63)) return "パスワードは 8〜63 文字（暗号化なしの AP は空）";
  if (!isPrintableAscii(pass)) return "パスワードは半角英数記号のみ";
  for (uint8_t i = 0; i < wifiN_; i++) {
    if (wifi_[i].ssid == ssid) { wifi_[i].pass = pass; return ""; }   // 同じ SSID は上書き
  }
  if (wifiN_ >= MAX_WIFI) return "登録は " + String(MAX_WIFI) + " 件までです";
  wifi_[wifiN_++] = WifiEntry{ssid, pass};
  return "";
}

bool AppConfig::wifiRemove(uint8_t index) {
  if (index >= wifiN_) return false;
  for (uint8_t i = index; i + 1 < wifiN_; i++) wifi_[i] = wifi_[i + 1];
  wifiN_--;
  return true;
}

String AppConfig::mask(const String &pass) {
  return pass.length() ? String("****") : String("(none)");
}

bool AppConfig::isSecretKey(const String &name) {
  const int8_t k = findKey(name);
  return k >= 0 && isSecret((CfgKey)k);
}
