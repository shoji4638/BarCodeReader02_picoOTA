// ============================================================
//  OtaJson.h  ―  version.json の小さな読み取り（OTA 用）
// ------------------------------------------------------------
//  {"version":1001,"bin":"BarCodeReader02_v1001.bin","size":585000,"md5":"..."} のような
//  1段だけの JSON から、キーを指定して数値・文字列を取り出す。
//  ArduinoJson を入れるほどではないので自前（PC でも試験できるよう std::string で書く）。
//  ・キーは "key" : の形を探す（値の中に同じ文字列があっても、直後が : でなければ飛ばす）
//  ・文字列の \" \\ \/ は戻す。\uXXXX は扱わない（版数・ファイル名・md5 には出てこない）
// ============================================================
#pragma once
#include <string>
#include <cstdint>
#include <cctype>

namespace OtaJson {

// "key" の直後（: の後の空白を飛ばした位置）を返す。見つからなければ npos
inline size_t findValue(const std::string &js, const std::string &key) {
  const std::string pat = "\"" + key + "\"";
  size_t p = 0;
  while ((p = js.find(pat, p)) != std::string::npos) {
    size_t q = p + pat.size();
    while (q < js.size() && isspace((unsigned char)js[q])) q++;
    if (q < js.size() && js[q] == ':') {
      q++;
      while (q < js.size() && isspace((unsigned char)js[q])) q++;
      return q;
    }
    p += pat.size();
  }
  return std::string::npos;
}

inline bool getInt(const std::string &js, const std::string &key, int32_t &out) {
  size_t q = findValue(js, key);
  if (q == std::string::npos || q >= js.size()) return false;
  bool quoted = false;
  if (js[q] == '"') { quoted = true; q++; }        // "1001" のように書いてあってもよい
  bool neg = false;
  if (q < js.size() && js[q] == '-') { neg = true; q++; }
  if (q >= js.size() || !isdigit((unsigned char)js[q])) return false;
  int64_t v = 0;
  while (q < js.size() && isdigit((unsigned char)js[q])) {
    v = v * 10 + (js[q] - '0');
    if (v > 0x7FFFFFFF) return false;
    q++;
  }
  if (quoted && (q >= js.size() || js[q] != '"')) return false;
  out = (int32_t)(neg ? -v : v);
  return true;
}

inline bool getStr(const std::string &js, const std::string &key, std::string &out) {
  size_t q = findValue(js, key);
  if (q == std::string::npos || q >= js.size() || js[q] != '"') return false;
  out.clear();
  for (q++; q < js.size(); q++) {
    const char c = js[q];
    if (c == '"') return true;
    if (c == '\\' && q + 1 < js.size()) {
      const char e = js[++q];
      if (e == '"' || e == '\\' || e == '/') out += e;
      else return false;
      continue;
    }
    out += c;
  }
  return false;                                       // 閉じ " がない
}

// md5 は16進32文字
inline bool isMd5(const std::string &s) {
  if (s.size() != 32) return false;
  for (char c : s) if (!isxdigit((unsigned char)c)) return false;
  return true;
}

// ファイル名: 英数字 . _ - のみ（URL にそのまま足すので）
inline bool isSafeName(const std::string &s) {
  if (s.empty() || s.size() > 64) return false;
  for (char c : s) if (!(isalnum((unsigned char)c) || c == '.' || c == '_' || c == '-')) return false;
  return s[0] != '.';
}

} // namespace OtaJson
