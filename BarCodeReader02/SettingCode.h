// ============================================================
//  SettingCode.h  ―  設定バーコード / QR（Set_～, WIFI:）の解析と実行
// ------------------------------------------------------------
//  仕様書: docs/SPEC_Arduino_BarCodeReader02.md 5.1
//  設定コードはサーバーへ送らず、ブラウザ更新もしない。
//  設定の保存はここで行い、反映（画面・Wi-Fi のやり直し）は呼び出し側が mask を見て行う。
// ============================================================
#pragma once
#include <Arduino.h>

namespace SettingCode {
  // 本体にしてほしいこと（保存以外）
  enum class Action : uint8_t { None, ShowInfo, Reboot, BtTest, BtUnpair, OtaCheck };

  struct Result {
    bool    handled = false;   // 設定コードだった（false なら通常のデータとしてサーバーへ）
    bool    ok      = false;   // 成功（緑）/ 失敗（赤）
    String  message;           // 結果欄に出す短い英字（例 "SET PROCESS=42"）
    String  detail;            // シリアルに出す説明（日本語可）
    uint8_t mask    = 0;       // 変わった設定（CfgGroup のビット）
    Action  action  = Action::None;
  };

  bool   isSettingCode(const String &code);   // Set_ / WIFI: で始まる（setting_code_enable は見ない）
  Result handle(const String &code);          // setting_code_enable=0 なら handled=false で返す
  String maskForDisplay(const String &code);  // 画面・ログ用：WIFI: のパスワードを **** にする
}
