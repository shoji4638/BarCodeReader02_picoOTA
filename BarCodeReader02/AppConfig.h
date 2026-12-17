// ============================================================
//  AppConfig.h  ―  設定ファイル（LittleFS）の読み書き
// ------------------------------------------------------------
//  /config.txt … 動作設定（key=value）
//  /wifi.txt   … 接続候補 AP（SSID,PASSWORD を1行に1件、最大8件）
//  仕様書: docs/SPEC_Arduino_BarCodeReader02.md 4章・5章
//
//  ・設定キーは下の表（AppConfig.cpp の KEYS）で一元管理する。
//    キーを足すときは enum CfgKey と KEYS の両方に1行足す
//  ・値はすべて文字列で持ち、型付きの取り出し関数（processCode() など）で使う
//  ・set() は値を検証してから入れる。保存は save() を呼んだとき
//  ・保存は「一時ファイルに書く → 名前を変えて置き換える」。書込み中に電源が切れても
//    元のファイルが残る（littlefs の rename は置き換えを1回の操作で行う）
//  ・どのグループが変わったか（CfgGroup のビット）を返すので、呼び出し側で該当機能だけ再初期化する
// ============================================================
#pragma once
#include <Arduino.h>

// ---- 設定キー（KEYS 表と同じ順） -----------------------------
enum class CfgKey : uint8_t {
  ProcessCode = 0,
  ServerHost, ServerPort, ConnectTimeoutMs, ReplyTimeoutMs,
  BtEnable, BtType, BtName, BtRefreshKey, BtRefreshOn, BtRefreshDelayMs,
  OtaEnable, OtaUrl,
  SettingCodeEnable,
  LcdBacklight,
  BtKbdLayout,
  WebBaseUrl,
  RemoteEnable, RemotePort, RemotePassword,
  ConfigVersion,
  Count
};

// ---- 変更の影響範囲（ビット） --------------------------------
enum CfgGroup : uint8_t {
  CG_NONE   = 0,
  CG_UI     = 1 << 0,   // 画面（工程コード・明るさ）
  CG_SERVER = 1 << 1,   // 送信先
  CG_BT     = 1 << 2,   // Bluetooth
  CG_OTA    = 1 << 3,
  CG_WIFI   = 1 << 4,   // Wi-Fi の AP 一覧
  CG_MISC   = 1 << 5,
  CG_REMOTE = 1 << 6,   // リモートコンソール
};

struct WifiEntry {
  String ssid;
  String pass;
};

class AppConfig {
public:
  static constexpr uint8_t MAX_WIFI = 8;
  static constexpr const char *CONFIG_PATH = "/config.txt";
  static constexpr const char *WIFI_PATH   = "/wifi.txt";

  // ---- FS ----
  enum class FsResult : uint8_t { Ok, Formatted, Failed };
  FsResult mountFs();                 // マウント。できなければフォーマットしてマウントし直す
  bool     fsReady() const { return fsOk_; }

  // ---- 読込・保存 ----
  enum class LoadResult : uint8_t { Ok, Created, Warning, Failed };
  LoadResult load();                  // config.txt と wifi.txt を読む（無ければ既定値で作る）
  bool       save();                  // config.txt を保存
  bool       saveWifi();              // wifi.txt を保存
  void       resetDefaults();         // 全キーを既定値に（保存は別）
  const String &warnings() const { return warnings_; }   // 読込時の警告（改行区切り）

  // ---- キー単位の操作（コンソール・設定コード用） ----
  static int8_t      findKey(const String &name);        // 見つからなければ -1
  static const char *keyName(CfgKey k);
  static const char *keyHelp(CfgKey k);
  const String      &get(CfgKey k) const { return vals_[(uint8_t)k]; }
  // 検証して入れる。成功なら空文字列、失敗ならエラーの説明。*changed に影響範囲を OR する
  String set(CfgKey k, const String &value, uint8_t *changed = nullptr);

  // ---- 型付きの取り出し ----
  const String &processCode() const   { return get(CfgKey::ProcessCode); }
  const String &serverHost() const    { return get(CfgKey::ServerHost); }
  uint16_t serverPort() const         { return (uint16_t)get(CfgKey::ServerPort).toInt(); }
  uint32_t connectTimeoutMs() const   { return (uint32_t)get(CfgKey::ConnectTimeoutMs).toInt(); }
  uint32_t replyTimeoutMs() const     { return (uint32_t)get(CfgKey::ReplyTimeoutMs).toInt(); }
  bool     btEnable() const           { return get(CfgKey::BtEnable) == "1"; }
  bool     btClassic() const          { return get(CfgKey::BtType) == "classic"; }
  const String &btName() const        { return get(CfgKey::BtName); }
  bool     btKeyCtrlR() const         { return get(CfgKey::BtRefreshKey) == "ctrl_r"; }
  bool     btKeyUrl() const           { return get(CfgKey::BtRefreshKey) == "url"; }
  bool     btKbdJis() const           { return get(CfgKey::BtKbdLayout) == "jis"; }
  bool     remoteEnable() const       { return get(CfgKey::RemoteEnable) == "1"; }
  uint16_t remotePort() const         { return (uint16_t)get(CfgKey::RemotePort).toInt(); }
  const String &remotePassword() const { return get(CfgKey::RemotePassword); }
  // 画面の URL の頭（空なら http://<server_host>/）
  String   webBaseUrl() const {
    const String &u = get(CfgKey::WebBaseUrl);
    return u.length() ? u : "http://" + serverHost() + "/";
  }
  bool     btRefreshAlways() const    { return get(CfgKey::BtRefreshOn) == "always"; }
  uint32_t btRefreshDelayMs() const   { return (uint32_t)get(CfgKey::BtRefreshDelayMs).toInt(); }
  bool     otaEnable() const          { return get(CfgKey::OtaEnable) == "1"; }
  const String &otaUrl() const        { return get(CfgKey::OtaUrl); }
  bool     settingCodeEnable() const  { return get(CfgKey::SettingCodeEnable) == "1"; }
  uint8_t  lcdBacklight() const       { return (uint8_t)get(CfgKey::LcdBacklight).toInt(); }

  // ---- Wi-Fi 一覧 ----
  uint8_t          wifiCount() const { return wifiN_; }
  const WifiEntry &wifi(uint8_t i) const { return wifi_[i]; }
  // 追加（同じ SSID があれば上書き）。成功なら空文字列、失敗ならエラーの説明
  String wifiAdd(const String &ssid, const String &pass);
  bool   wifiRemove(uint8_t index);
  void   wifiClear() { wifiN_ = 0; }

  // ---- 表示用 ----
  static String mask(const String &pass);
  // 表示してはいけないキー（remote_password）。show / get / cat では伏字にする
  static bool   isSecretKey(const String &name);
  static bool   isSecret(CfgKey k) { return k == CfgKey::RemotePassword; }
  String        shown(CfgKey k) const { return isSecret(k) ? mask(get(k)) : get(k); }
  // .tmp に書いてから rename で置き換える（書込み中の電源断でも元のファイルが残る）
  static bool writeAtomic(const char *path, const String &text);   // "****"（空なら "(none)"）

private:
  String    vals_[(uint8_t)CfgKey::Count];
  WifiEntry wifi_[MAX_WIFI];
  uint8_t   wifiN_ = 0;
  bool      fsOk_ = false;
  String    warnings_;

  void warn(const String &msg);
  bool loadConfig(bool *created);
  bool loadWifi();
  static String validate(CfgKey k, const String &value);
};

extern AppConfig g_cfg;
