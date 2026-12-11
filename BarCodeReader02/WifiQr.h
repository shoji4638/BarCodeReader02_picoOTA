// ============================================================
//  WifiQr.h  ―  Wi-Fi 共有 QR コード（WIFI:S:<ssid>;T:WPA;P:<pass>;;）の解析
// ------------------------------------------------------------
//  スマホの「Wi-Fi を共有」や QR 作成サイトが作る標準の形式（ZXing の書式）。
//    WIFI:T:WPA;S:Factory-AP-1;P:pass\;word;H:false;;
//  ・項目の順は自由。区切りは ;、最後は ;;（最後の ; は無くてもよい）
//  ・\ の次の1文字はそのまま（\; \, \: \\ \"）
//  ・値全体が "..." で囲まれていれば外す
//  ・T: WPA / WPA2 / WPA3 / SAE / nopass / 空。WEP は使えない（arduino-pico が対応していない）
//  ・H:（ステルス）, R:/I:/E: など他の項目は読み飛ばす
//
//  String は Arduino の String（+= char, length(), operator[] だけ使う）。
//  PC での試験では std::string に置き換えて同じコードを使う。
// ============================================================
#pragma once

template <class Str>
bool parseWifiQr(const char *in, Str &ssid, Str &pass, Str &err) {
  ssid = ""; pass = ""; err = "";
  const char *p = in;
  const char *pre = "WIFI:";
  for (int i = 0; pre[i]; i++, p++) {
    if (*p != pre[i]) { err = "WIFI: で始まっていません"; return false; }
  }
  Str type;
  bool hasS = false, hasP = false;
  while (*p) {
    if (*p == ';') break;                       // ";;" の2つ目 = 終わり
    // 項目名（: まで）
    Str key;
    while (*p && *p != ':' && *p != ';') key += *p++;
    if (*p != ':') { err = "項目の形が不正です"; return false; }
    p++;                                        // ':' を飛ばす
    // 値（エスケープされていない ; まで）
    Str val;
    while (*p && *p != ';') {
      if (*p == '\\' && p[1]) { p++; }
      val += *p++;
    }
    if (*p == ';') p++;
    // "..." で囲まれていれば外す
    if (val.length() >= 2 && val[0] == '"' && val[val.length() - 1] == '"') {
      Str t;
      for (size_t i = 1; i + 1 < val.length(); i++) t += val[i];
      val = t;
    }
    if (key == "S") { ssid = val; hasS = true; }
    else if (key == "P") { pass = val; hasP = true; }
    else if (key == "T") { type = val; }
    // それ以外の項目は読み飛ばす
  }
  if (!hasS || ssid.length() == 0) { err = "SSID（S:）がありません"; return false; }
  if (type == "WEP") { err = "WEP には対応していません"; return false; }
  if (type == "nopass") pass = "";
  else if (!hasP && type.length() && type != "nopass") { err = "パスワード（P:）がありません"; return false; }
  return true;
}
