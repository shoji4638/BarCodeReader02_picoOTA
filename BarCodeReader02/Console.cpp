// ============================================================
//  Console.cpp  ―  USB シリアルの保守コンソール（Console.h 参照）
// ============================================================
#include "Console.h"
#include "AppConfig.h"
#include "NetManager.h"
#include "Scanner.h"
#include "Version.h"
#include "ConOut.h"
#include "RemoteConsole.h"
#include <LittleFS.h>

namespace {

Console::AppHandler    s_app = nullptr;
Console::ChangeHandler s_onChange = nullptr;
// 入力元ごとの入力途中の行
struct LineState { String line; bool lastCR = false; };
LineState              s_ls[2];
Console::Src           s_cur = Console::Src::Usb;   // 実行中のコマンドの入力元
constexpr size_t       MAX_LINE = 200;

// ---- put（ファイル受信）の状態 ----
// 受信中は1行ずつ s_putBuf に貯め、「.」だけの行で終わり。
// 「.」で始まる行は送る側で「..」にする（SMTP のドット詰めと同じ）。「.abort」で中止
constexpr size_t   PUT_MAX_BYTES = 16 * 1024;
constexpr size_t   PUT_MAX_LINE  = 255;
constexpr uint32_t PUT_IDLE_MS   = 60000;   // 60秒何も来なければ中止
bool     s_put = false;
Console::Src s_putSrc = Console::Src::Usb;   // put を始めた入力元（その入力元の文字だけ受け取る）
String   s_putPath, s_putBuf, s_putLine;
uint16_t s_putLines = 0;
uint32_t s_putAt = 0;

void notify(uint8_t mask) {
  if (mask && s_onChange) s_onChange(mask);
}

void printHelp() {
  Con.println(F(
    "---- 設定 ----\n"
    "  show                   全設定を表示（パスワードは伏字）\n"
    "  keys                   設定キーの一覧と説明\n"
    "  get <key>              1つの値を表示\n"
    "  set <key> <value>      値を変更して保存（すぐ反映）\n"
    "  defaults yes           全設定を既定値に戻して保存（Wi-Fi 一覧は残す）\n"
    "---- Wi-Fi ----\n"
    "  wifi list              登録済み AP の一覧\n"
    "  wifi status            接続状態（SSID・RSSI・IP・再接続回数・最後のエラー）\n"
    "  wifi scan              周りの AP を表示（* = 登録済み）\n"
    "  wifi reconnect         待ち時間を飛ばしてすぐつなぎ直す\n"
    "  wifi add <ssid> <pass> 追加（同じ SSID は上書き）。空白を含むときは \"...\" で囲む\n"
    "  wifi del <n>           n 番目を削除（n は wifi list の番号）\n"
    "  wifi clear yes         すべて削除\n"
    "---- ファイル ----\n"
    "  ls / df                ファイル一覧 / 容量\n"
    "  cat <file>             表示（パスワードは伏字）\n"
    "  rm <file>              削除\n"
    "  put <file>             ファイルを受け取って保存（. だけの行で終わり。tools/bcr_fs.py から送る）\n"
    "  format yes             FS を初期化（全ファイルが消える）\n"
    "---- 本体 ----\n"
    "  info                   設定の要約を画面に表示（SW2 と同じ）\n"
    "  demo on|off|next       画面のデモ表示\n"
    "  led                    LED の順次点灯テスト\n"
    "  lcd                    LCD の色テスト\n"
    "  bl <10-100>            明るさを一時的に変更（保存は set lcd_backlight）\n"
    "  bt [test|unpair yes]   Bluetooth の状態 / 更新キーを1回送る / ペアリング消去\n"
    "  reboot                 再起動\n"
    "  stat [raw]             長時間運転の見張り（起動回数・前回の終わり方・メモリ・ループ時間）\n"
    "  wdt test yes           ウォッチドッグの試験（わざと固まって 8秒後に再起動）\n"
    "  scan <text>            リーダーで読んだときと同じ処理（scan だけなら受信件数）\n"
    "---- リモート（Wi-Fi の TCP） ----\n"
    "  remote                 状態（待受け・接続中の相手・ログイン回数）\n"
    "  remote kick            接続中のリモートを切る\n"
    "  exit / quit            （リモートから）切断する\n"
    "  ota [check|status]     OTA: 新しい版があれば入れて再起動 / 確認だけ / 前回の結果"));
}

void cmdShow() {
  Con.printf("%s v%d %s\n", FW_NAME, FW_VERSION, FW_STAGE);
  Con.println(F("---- /config.txt ----"));
  for (uint8_t i = 0; i < (uint8_t)CfgKey::Count; i++) {
    Con.printf("  %-20s = %s\n", AppConfig::keyName((CfgKey)i), g_cfg.shown((CfgKey)i).c_str());
  }
  Con.printf("---- /wifi.txt (%u/%u) ----\n", g_cfg.wifiCount(), AppConfig::MAX_WIFI);
  for (uint8_t i = 0; i < g_cfg.wifiCount(); i++) {
    Con.printf("  %u: %-32s %s\n", i + 1, g_cfg.wifi(i).ssid.c_str(), AppConfig::mask(g_cfg.wifi(i).pass).c_str());
  }
  if (g_cfg.wifiCount() == 0) Con.println(F("  (未登録)"));
}

void cmdKeys() {
  for (uint8_t i = 0; i < (uint8_t)CfgKey::Count; i++) {
    Con.printf("  %-20s %s\n", AppConfig::keyName((CfgKey)i), AppConfig::keyHelp((CfgKey)i));
  }
}

void cmdSet(const String &args) {
  // set <key> <value>  … value は key の後ろ全部（空白を含んでもよい）
  String a = args; a.trim();
  const int sp = a.indexOf(' ');
  const String key = sp < 0 ? a : a.substring(0, sp);
  String val = sp < 0 ? String("") : a.substring(sp + 1);
  val.trim();
  if (val.length() >= 2 && val[0] == '"' && val[val.length() - 1] == '"') val = val.substring(1, val.length() - 1);
  const int8_t k = AppConfig::findKey(key);
  if (k < 0) { Con.println("知らないキー: " + key + "（keys で一覧）"); return; }
  uint8_t mask = 0;
  const String err = g_cfg.set((CfgKey)k, val, &mask);
  if (err.length()) { Con.println("NG: " + err); return; }
  if (!mask) { Con.println(F("変更なし")); return; }
  if (!g_cfg.save()) { Con.println(F("NG: 保存できませんでした")); return; }
  Con.printf("OK: %s = %s\n", key.c_str(), AppConfig::isSecret((CfgKey)k) ? AppConfig::mask(val).c_str() : val.c_str());
  notify(mask);
}

void cmdWifi(const String &args) {
  String t[4];
  const uint8_t n = Console::split(args, t, 4);
  if (n == 0 || t[0] == "list") {
    if (g_cfg.wifiCount() == 0) { Con.println(F("(未登録)")); return; }
    for (uint8_t i = 0; i < g_cfg.wifiCount(); i++)
      Con.printf("  %u: %-32s %s\n", i + 1, g_cfg.wifi(i).ssid.c_str(), AppConfig::mask(g_cfg.wifi(i).pass).c_str());
    return;
  }
  if (t[0] == "status") { g_net.printStatus(); return; }
  if (t[0] == "scan")   { g_net.requestScanPrint(); return; }
  if (t[0] == "reconnect") { Con.println(F("つなぎ直します")); g_net.reconnectNow(); return; }
  if (t[0] == "add") {
    if (n < 2 || n > 3) { Con.println(F("使い方: wifi add <ssid> <pass>（空白を含むときは \"...\"）")); return; }
    const String err = g_cfg.wifiAdd(t[1], n == 3 ? t[2] : String(""));
    if (err.length()) { Con.println("NG: " + err); return; }
    if (!g_cfg.saveWifi()) { Con.println(F("NG: 保存できませんでした")); return; }
    Con.println("OK: 追加 " + t[1]);
    notify(CG_WIFI);
    return;
  }
  if (t[0] == "del") {
    const long i = t[1].toInt();
    if (n != 2 || i < 1 || !g_cfg.wifiRemove((uint8_t)(i - 1))) { Con.println(F("使い方: wifi del <n>（n は wifi list の番号）")); return; }
    g_cfg.saveWifi();
    Con.printf("OK: %ld 番を削除\n", i);
    notify(CG_WIFI);
    return;
  }
  if (t[0] == "clear") {
    if (t[1] != "yes") { Con.println(F("すべて消すときは: wifi clear yes")); return; }
    g_cfg.wifiClear();
    g_cfg.saveWifi();
    Con.println(F("OK: すべて削除"));
    notify(CG_WIFI);
    return;
  }
  Con.println(F("使い方: wifi list | status | scan | reconnect | add <ssid> <pass> | del <n> | clear yes"));
}

String normPath(const String &p) { return p.startsWith("/") ? p : "/" + p; }

void cmdLs() {
  Dir d = LittleFS.openDir("/");
  uint16_t n = 0;
  while (d.next()) {
    Con.printf("  %-24s %8u\n", d.fileName().c_str(), (unsigned)d.fileSize());
    n++;
  }
  if (!n) Con.println(F("  (ファイルなし)"));
}

void cmdDf() {
  FSInfo i;
  if (!LittleFS.info(i)) { Con.println(F("FS が使えません")); return; }
  Con.printf("LittleFS: %u / %u bytes used (%u%%)\n", (unsigned)i.usedBytes, (unsigned)i.totalBytes,
                (unsigned)(i.totalBytes ? i.usedBytes * 100 / i.totalBytes : 0));
}

void cmdCat(const String &arg) {
  const String path = normPath(arg);
  File f = LittleFS.open(path, "r");
  if (!f) { Con.println("ありません: " + path); return; }
  const bool isWifi = path == AppConfig::WIFI_PATH;
  const bool isCfg  = path == AppConfig::CONFIG_PATH;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    if (isWifi && line.length() && line[0] != '#') {       // パスワードは伏字
      const int c = line.indexOf(',');
      if (c > 0) line = line.substring(0, c + 1) + AppConfig::mask(line.substring(c + 1));
    }
    if (isCfg) {                                          // remote_password=... も伏字
      const int eq = line.indexOf('=');
      String k = eq > 0 ? line.substring(0, eq) : String("");
      k.trim();
      if (eq > 0 && AppConfig::isSecretKey(k)) {
        String v = line.substring(eq + 1);
        const int h = v.indexOf(" #");
        const String cm = h >= 0 ? v.substring(h) : String("");
        if (h >= 0) v = v.substring(0, h);
        v.trim();
        line = line.substring(0, eq + 1) + AppConfig::mask(v) + cm;
      }
    }
    Con.println(line);
  }
  f.close();
}

void cmdRm(const String &arg) {
  const String path = normPath(arg);
  if (!LittleFS.exists(path)) { Con.println("ありません: " + path); return; }
  Con.println(LittleFS.remove(path) ? "OK: 削除 " + path : "NG: 削除できません " + path);
  if (path == AppConfig::CONFIG_PATH || path == AppConfig::WIFI_PATH) {
    Con.println(F("※ 設定ファイルを消しました。再起動すると既定値で作り直します"));
  }
}


bool validFileName(const String &path) {
  // "/" + 英数字 . _ - だけ、1〜31文字。フォルダは作らない
  if (path.length() < 2 || path.length() > 32 || path[0] != '/') return false;
  for (size_t i = 1; i < path.length(); i++) {
    const char c = path[i];
    if (!(isalnum((unsigned char)c) || c == '.' || c == '_' || c == '-')) return false;
  }
  return !path.endsWith(".tmp");
}

void putBegin(const String &arg) {
  const String path = normPath(arg);
  if (arg.length() == 0 || !validFileName(path)) {
    Con.println(F("使い方: put <file>（例 put config.txt。英数字 . _ - のみ、31文字まで）"));
    return;
  }
  if (!g_cfg.fsReady()) { Con.println(F("NG: FS が使えません")); return; }
  s_put = true;
  s_putSrc = s_cur;
  s_putPath = path;
  s_putBuf = "";
  s_putBuf.reserve(2048);
  s_putLine = "";
  s_putLines = 0;
  s_putAt = millis();
  Con.println("READY " + path + " : 内容を送ってください。最後に . だけの行（中止は .abort）");
}

void putAbort(const char *why) {
  s_put = false;
  s_putBuf = "";
  s_putLine = "";
  Con.printf("NG: put 中止（%s）\n", why);
}

void putFinish() {
  s_put = false;
  const size_t bytes = s_putBuf.length();
  if (!AppConfig::writeAtomic(s_putPath.c_str(), s_putBuf)) {
    s_putBuf = "";
    Con.println("NG: 書込み失敗 " + s_putPath);
    return;
  }
  s_putBuf = "";
  Con.printf("OK: %s %u bytes, %u lines\n", s_putPath.c_str(), (unsigned)bytes, s_putLines);
  // 設定ファイルなら読み直して、すぐ反映する
  if (s_putPath == AppConfig::CONFIG_PATH || s_putPath == AppConfig::WIFI_PATH) {
    const AppConfig::LoadResult r = g_cfg.load();
    if (r == AppConfig::LoadResult::Warning) {
      Con.println(F("WARN: 読み直しで警告（該当の値は既定値を使用）:"));
      Con.println(g_cfg.warnings());
    } else if (r == AppConfig::LoadResult::Failed) {
      Con.println(F("NG: 読み直しに失敗"));
    } else {
      Con.printf("OK: 設定を読み直しました（Wi-Fi %u 件）\n", g_cfg.wifiCount());
    }
    notify(0xFF);
  }
}

// 受信中の1文字。行がそろったら処理する
void putChar(char c) {
  s_putAt = millis();
  if (c == 0x03) { putAbort("Ctrl+C"); return; }
  if (c != '\n') {
    // タブと表示できる文字（UTF-8 の日本語コメントも含む）だけ受ける
    if ((uint8_t)c < 0x20 && c != '\t') return;
    if (s_putLine.length() >= PUT_MAX_LINE) { putAbort("1行が長すぎます"); return; }
    s_putLine += c;
    return;
  }
  String line = s_putLine;
  s_putLine = "";
  if (line == ".") { putFinish(); return; }
  if (line == ".abort") { putAbort("abort"); return; }
  if (line.startsWith(".")) line.remove(0, 1);          // ドット詰めを戻す
  if (s_putBuf.length() + line.length() + 1 > PUT_MAX_BYTES) { putAbort("16KB を超えました"); return; }
  s_putBuf += line;
  s_putBuf += '\n';
  s_putLines++;
}

} // namespace

// ============================================================
namespace Console {

void begin(AppHandler app, ChangeHandler onChange) {
  s_app = app;
  s_onChange = onChange;
  for (auto &l : s_ls) l.line.reserve(MAX_LINE);
}

void printPrompt() { Con.print(F("> ")); }

uint8_t split(const String &s, String out[], uint8_t max) {
  uint8_t n = 0;
  size_t i = 0;
  while (i < s.length() && n < max) {
    while (i < s.length() && s[i] == ' ') i++;
    if (i >= s.length()) break;
    String tok;
    if (s[i] == '"') {                     // "..." は1つにまとめる
      i++;
      while (i < s.length() && s[i] != '"') tok += s[i++];
      i++;                                 // 閉じ " を飛ばす
    } else {
      while (i < s.length() && s[i] != ' ') tok += s[i++];
    }
    out[n++] = tok;
  }
  return n;
}

void execute(const String &lineIn) {
  String line = lineIn;
  line.trim();
  if (line.length() == 0) return;
  const int sp = line.indexOf(' ');
  String cmd = sp < 0 ? line : line.substring(0, sp);
  String args = sp < 0 ? String("") : line.substring(sp + 1);
  cmd.toLowerCase();
  args.trim();

  if (cmd == "help" || cmd == "h" || cmd == "?") printHelp();
  else if (cmd == "show")     cmdShow();
  else if (cmd == "keys")     cmdKeys();
  else if (cmd == "get") {
    const int8_t k = AppConfig::findKey(args);
    if (k < 0) Con.println("知らないキー: " + args);
    else Con.printf("%s = %s\n", AppConfig::keyName((CfgKey)k), g_cfg.shown((CfgKey)k).c_str());
  }
  else if (cmd == "set")      cmdSet(args);
  else if (cmd == "defaults") {
    if (args != "yes") { Con.println(F("既定値に戻すときは: defaults yes")); }
    else {
      g_cfg.resetDefaults();
      Con.println(g_cfg.save() ? F("OK: 既定値に戻しました") : F("NG: 保存できませんでした"));
      notify(0xFF);
    }
  }
  else if (cmd == "wifi")     cmdWifi(args);
  else if (cmd == "ls")       cmdLs();
  else if (cmd == "df")       cmdDf();
  else if (cmd == "cat")      cmdCat(args);
  else if (cmd == "rm")       cmdRm(args);
  else if (cmd == "put")      putBegin(args);
  else if (cmd == "format") {
    if (args != "yes") { Con.println(F("全ファイルを消すときは: format yes")); }
    else {
      LittleFS.end();
      const bool ok = LittleFS.format() && LittleFS.begin();
      Con.println(ok ? F("OK: フォーマットしました。設定を作り直すには reboot") : F("NG: フォーマットできませんでした"));
    }
  }
  else if (cmd == "scan") {
    if (args.length() == 0) {
      Con.printf("reader: %lu 件受信, 待ち行列あふれ %lu 件, 長すぎ %lu 件\n", (unsigned long)g_scanner.received(),
                    (unsigned long)g_scanner.dropped(), (unsigned long)g_scanner.truncated());
      Con.println(F("使い方: scan <text>  … リーダーで読んだときと同じ処理をする（例 scan Set_PROCESS_45）"));
    } else {
      // コンソールは表示できる ASCII しか受け付けないので、そのまま入れられる
      Con.println(g_scanner.inject(args) ? F("OK: 読取として受け付けました") : F("NG: 待ち行列がいっぱいです"));
    }
  }
  else if (cmd == "exit" || cmd == "quit") {
    if (s_cur == Src::Net) RemoteConsole::close("exit");
    else Con.println(F("exit はリモートから使うコマンドです"));
  }
  else if (cmd == "remote") {
    if (args == "kick") {
      if (RemoteConsole::sessionActive() || RemoteConsole::peer().length()) RemoteConsole::close("remote kick");
      else Con.println(F("接続中のリモートはありません"));
    } else RemoteConsole::printStatus();
  }
  else if (s_app && s_app(cmd, args)) { /* 本体側で処理済み */ }
  else Con.println("知らないコマンド: " + cmd + "（help で一覧）");
}

Src current() { return s_cur; }

void sourceClosed(Src src) {
  if (s_put && s_putSrc == src) putAbort("リモート切断");
  s_ls[(uint8_t)src].line = "";
  s_ls[(uint8_t)src].lastCR = false;
}

// 他の入力元のログ用に、パスワードを伏せたコマンド行
static String auditLine(const String &line) {
  String t[3];
  const uint8_t n = split(line, t, 3);
  String c = n ? t[0] : String("");
  c.toLowerCase();
  if (c == "wifi" && n >= 2 && t[1] == "add") return "wifi add " + (n >= 3 ? t[2] : String("")) + " ****";
  if (c == "set" && n >= 2 && AppConfig::isSecretKey(t[1])) return "set " + t[1] + " ****";
  return line;
}

void feed(char c, Src src) {
  LineState &ls = s_ls[(uint8_t)src];
  const bool echo = (src == Src::Usb);     // リモートは相手側（telnet など）が表示する
  if (s_put) {
    if (src != s_putSrc) {                  // 他の入力元が put 中。行の区切りで断る
      if (c == '\r' || c == '\n') {
        static const char msg[] = "\r\n(put 受信中のため受け付けません)\r\n";
        if (echo) Serial.print(msg);
        else RemoteConsole::mirror((const uint8_t *)msg, sizeof(msg) - 1);
      }
      return;
    }
    // ファイル受信中（エコーしない）
    // 行末は LF / CR / CR+LF のどれでもよい（CR+LF の LF は1回分として捨てる）
    if (c == '\n' && ls.lastCR) { ls.lastCR = false; return; }
    ls.lastCR = (c == '\r');
    s_cur = src;
    putChar(c == '\r' ? '\n' : c);
    if (!s_put) printPrompt();
    return;
  }
  if (c == '\r' || c == '\n') {
    if (c == '\n' && ls.lastCR) { ls.lastCR = false; return; }   // CRLF の LF は無視
    ls.lastCR = (c == '\r');
    const String line = ls.line;
    ls.line = "";
    // どこから打ったコマンドかを、もう一方にも見せる
    String t = line; t.trim();
    if (src == Src::Usb) {
      Serial.println();
      if (t.length() && RemoteConsole::sessionActive()) {
        const String a = "[usb] " + auditLine(t) + "\r\n";
        RemoteConsole::mirror((const uint8_t *)a.c_str(), a.length());
      }
    } else {
      RemoteConsole::mirror((const uint8_t *)"\r\n", 2);
      if (t.length()) Serial.println("\n[remote] > " + auditLine(t));
    }
    s_cur = src;
    execute(line);
    if (src == Src::Net && !RemoteConsole::sessionActive()) { s_cur = Src::Usb; return; }   // exit で切れた
    printPrompt();
    s_cur = Src::Usb;
    return;
  }
  ls.lastCR = false;
  if (c == '\b' || c == 0x7F) {                     // BackSpace
    if (ls.line.length()) {
      ls.line.remove(ls.line.length() - 1);
      if (echo) Serial.print(F("\b \b"));
    }
    return;
  }
  if (c < 0x20 || c > 0x7E) return;                 // 制御文字・非 ASCII は捨てる
  if (ls.line.length() >= MAX_LINE) return;
  ls.line += c;
  if (echo) Serial.print(c);                        // エコー（USB だけ）
}

void poll() {
  if (s_put && millis() - s_putAt >= PUT_IDLE_MS) { putAbort("60秒 受信なし"); printPrompt(); }
  while (Serial.available()) feed((char)Serial.read(), Src::Usb);
}

} // namespace Console
