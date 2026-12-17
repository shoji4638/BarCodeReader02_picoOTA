// ============================================================
//  RemoteConsole.cpp  ―  RemoteConsole.h 参照
// ============================================================
#include "RemoteConsole.h"
#include "ConOut.h"
#include "Console.h"
#include "AppConfig.h"
#include "NetManager.h"
#include "Version.h"
#include <WiFi.h>

namespace {

enum class St : uint8_t { Off, Listen, Auth, Session };

constexpr uint32_t AUTH_TIMEOUT_MS = 30000;        // パスワード入力の待ち
constexpr uint32_t IDLE_MS         = 10UL * 60000; // 操作なしで切る
constexpr uint32_t LOCK_MS         = 60000;        // まちがい続けたら受け付けない時間
constexpr uint8_t  MAX_FAILS       = 3;
constexpr size_t   MAX_PW_LINE     = 64;
constexpr size_t   RX_PER_UPDATE   = 512;          // 1回の update で読む最大バイト数
constexpr size_t   RING            = 8192;
constexpr uint32_t WAIT_SPACE_MS   = 300;          // 送信バッファが空くのを待つ最大時間
constexpr uint32_t STALL_MS        = 2000;         // 待っても空かなかったら、しばらく待たずに捨てる

WiFiServer *s_srv = nullptr;
WiFiClient  s_cli;
St       s_st = St::Off;
uint16_t s_port = 0;
String   s_peer;
String   s_pw;                 // 入力中のパスワード
uint32_t s_connAt = 0, s_lastRx = 0, s_lockAt = 0, s_stallAt = 0;
bool     s_locked = false, s_stalled = false;
uint8_t  s_fails = 0;
uint32_t s_logins = 0, s_rejects = 0;
bool     s_pwCR = false;

// telnet のオプション交渉（IAC ...）を読み飛ばす
enum class Iac : uint8_t { None, Cmd, Opt, Sb, SbIac };
Iac s_iac = Iac::None;

// 送信リングバッファ
uint8_t  s_ring[RING];
size_t   s_head = 0, s_len = 0;
uint32_t s_lost = 0;
bool     s_busy = false;       // 書き込み中に自分を呼ばないための印

bool clientUp() { return s_cli && s_cli.connected(); }

// リングから TCP へ送れるだけ送る（待たない）
void flushSome() {
  if (!s_len) return;
  if (!clientUp()) { s_len = 0; s_head = 0; return; }
  size_t room = (size_t)s_cli.availableForWrite();
  while (room && s_len) {
    const size_t tail = (s_head + RING - s_len) % RING;          // 一番古いデータの位置
    size_t n = min(min(s_len, RING - tail), room);
    const size_t w = s_cli.write(s_ring + tail, n);
    if (!w) break;
    s_len -= w;
    room -= w;
  }
  if (!s_len) s_head = 0;
}

void ringPush(const uint8_t *buf, size_t len) {
  while (len) {
    if (s_len == RING) {
      // いっぱい。相手が受け取るのを少しだけ待つ（ずっと受け取らない相手なら捨てる）
      if (s_stalled && millis() - s_stallAt < STALL_MS) { s_lost += len; return; }
      const uint32_t t0 = millis();
      while (s_len == RING && millis() - t0 < WAIT_SPACE_MS && clientUp()) {
        flushSome();
        if (s_len < RING) break;
        rp2040.wdt_reset();
        delay(2);
      }
      if (s_len == RING) { s_stalled = true; s_stallAt = millis(); s_lost += len; return; }
      s_stalled = false;
    }
    const size_t n = min(len, RING - s_len);
    for (size_t i = 0; i < n; i++) {
      s_ring[s_head] = buf[i];
      s_head = (s_head + 1) % RING;
    }
    s_len += n;
    buf += n;
    len -= n;
  }
}

void rawOut(const char *s) { ringPush((const uint8_t *)s, strlen(s)); }

void resetSession() {
  s_pw = "";
  s_pwCR = false;
  s_iac = Iac::None;
  s_len = 0;
  s_head = 0;
  s_lost = 0;
  s_stalled = false;
}

void stopListen() {
  if (s_cli) s_cli.stop();
  if (s_srv) { s_srv->close(); delete s_srv; s_srv = nullptr; }
  s_st = St::Off;
  resetSession();
}

bool wantListen() {
  return g_cfg.remoteEnable() && g_cfg.remotePassword().length() >= 4 && g_net.connected();
}

void startListen() {
  s_port = g_cfg.remotePort();
  s_srv = new WiFiServer(s_port);
  s_srv->begin();
  s_srv->setNoDelay(true);
  s_st = St::Listen;
  Con.printf("[remote] 待受け %s:%u\n", WiFi.localIP().toString().c_str(), s_port);
}

// 長さが同じなら最後まで比べる（どこで違ったかで時間が変わらないように）
bool samePw(const String &a, const String &b) {
  if (a.length() != b.length()) return false;
  uint8_t d = 0;
  for (size_t i = 0; i < a.length(); i++) d |= (uint8_t)(a[i] ^ b[i]);
  return d == 0;
}

// telnet の IAC 交渉なら true（その文字は捨てる）
bool eatIac(uint8_t c) {
  switch (s_iac) {
    case Iac::None:  if (c == 0xFF) { s_iac = Iac::Cmd; return true; } return false;
    case Iac::Cmd:
      if (c == 0xFF) { s_iac = Iac::None; return true; }                // IAC IAC = 0xFF（使わない）
      if (c >= 0xFB && c <= 0xFE) { s_iac = Iac::Opt; return true; }   // WILL/WONT/DO/DONT <opt>
      s_iac = (c == 0xFA) ? Iac::Sb : Iac::None;                       // SB ... IAC SE
      return true;
    case Iac::Opt:   s_iac = Iac::None; return true;
    case Iac::Sb:    if (c == 0xFF) s_iac = Iac::SbIac; return true;
    case Iac::SbIac: s_iac = (c == 0xF0) ? Iac::None : Iac::Sb; return true;
  }
  return false;
}

void acceptNew() {
  WiFiClient c = s_srv->accept();
  if (!c) return;
  const String ip = c.remoteIP().toString();
  if (s_locked && millis() - s_lockAt < LOCK_MS) {
    c.write((const uint8_t *)"LOCKED\r\n", 8);
    c.stop();
    return;
  }
  s_locked = false;
  if (s_st == St::Auth || s_st == St::Session) {
    if (clientUp()) {
      static const char busy[] = "BUSY: other client is connected\r\n";
      c.write((const uint8_t *)busy, sizeof(busy) - 1);
      c.stop();
      Con.printf("[remote] %s を断りました（%s が接続中）\n", ip.c_str(), s_peer.c_str());
      return;
    }
    s_cli.stop();                       // 前の相手は切れていた
  }
  resetSession();
  s_cli = c;
  s_cli.setNoDelay(true);
  s_cli.setSync(false);
  s_cli.setTimeout(100);
  s_peer = ip;
  s_connAt = s_lastRx = millis();
  s_st = St::Auth;
  Con.printf("[remote] 接続 %s\n", ip.c_str());
  char b[96];
  snprintf(b, sizeof(b), "\r\n%s v%d %s  L%s\r\npassword: ", FW_NAME, FW_VERSION, FW_STAGE, g_cfg.processCode().c_str());
  rawOut(b);
}

void authChar(uint8_t c) {
  if (c == '\n' && s_pwCR) { s_pwCR = false; return; }
  s_pwCR = (c == '\r');
  if (c != '\r' && c != '\n') {
    if (c >= 0x20 && c <= 0x7E && s_pw.length() < MAX_PW_LINE) s_pw += (char)c;
    return;
  }
  const bool ok = samePw(s_pw, g_cfg.remotePassword());
  s_pw = "";
  if (ok) {
    s_fails = 0;
    s_logins++;
    s_st = St::Session;
    rawOut("OK\r\n");
    Con.printf("[remote] ログイン %s（exit で切断。help でコマンド一覧）\n", s_peer.c_str());
    Console::printPrompt();
    return;
  }
  s_fails++;
  s_rejects++;
  Con.printf("[remote] パスワード違い %s（%u 回目）\n", s_peer.c_str(), s_fails);
  if (s_fails >= MAX_FAILS) {
    rawOut("NG: locked 60s\r\n");
    s_locked = true;
    s_lockAt = millis();
    s_fails = 0;
    RemoteConsole::close("パスワード違い 3回 → 60秒 受付停止");
    return;
  }
  rawOut("NG\r\npassword: ");
}

} // namespace

// ============================================================
namespace RemoteConsole {

void begin() {
  s_st = St::Off;
  if (!g_cfg.remoteEnable()) return;
  if (g_cfg.remotePassword().length() < 4)
    Con.println(F("[remote] remote_password が 4文字未満のため使いません（set remote_password ...）"));
}

void applyConfig() {
  const bool want = wantListen();
  if (s_st != St::Off && (!want || g_cfg.remotePort() != s_port)) {
    if (sessionActive() || s_st == St::Auth) close("設定が変わった");
    stopListen();
    Con.println(F("[remote] 待受けを止めました"));
  }
  if (!want && g_cfg.remoteEnable() && g_cfg.remotePassword().length() < 4)
    Con.println(F("[remote] remote_password が 4文字未満のため使いません"));
  // 待受けの開始は update() で（Wi-Fi がつながっていれば次の loop で始まる）
}

void update() {
  if (s_st == St::Off) {
    if (wantListen()) startListen();
    return;
  }
  if (!g_net.connected()) {
    if (s_st == St::Auth || s_st == St::Session) close("Wi-Fi 切断");
    stopListen();
    return;
  }
  if (s_srv->hasClient()) acceptNew();
  if (s_st == St::Listen) return;

  // ---- つながっている（Auth / Session） ----
  if (!clientUp() && !s_cli.available()) { close("相手が切断"); return; }
  size_t n = 0;
  while (n < RX_PER_UPDATE && s_cli.available()) {
    const int r = s_cli.read();
    if (r < 0) break;
    n++;
    s_lastRx = millis();
    const uint8_t c = (uint8_t)r;
    if (eatIac(c)) continue;
    if (s_st == St::Auth) authChar(c);
    else Console::feed((char)c, Console::Src::Net);
    if (s_st != St::Auth && s_st != St::Session) return;   // 途中で切れた（exit / ロック）
  }
  if (s_st == St::Auth && millis() - s_connAt >= AUTH_TIMEOUT_MS) { close("パスワード待ち 30秒"); return; }
  if (s_st == St::Session && millis() - s_lastRx >= IDLE_MS) { close("10分 操作なし"); return; }

  if (s_lost && s_len + 48 < RING) {             // 捨てた分を知らせる
    char b[48];
    snprintf(b, sizeof(b), "\r\n[... %lu bytes lost ...]\r\n", (unsigned long)s_lost);
    s_lost = 0;
    rawOut(b);
  }
  flushSome();
}

void mirror(const uint8_t *buf, size_t len) {
  if (s_st != St::Session || s_busy) return;
  s_busy = true;
  ringPush(buf, len);
  flushSome();
  s_busy = false;
}

void flushOut(uint32_t maxWaitMs) {
  const uint32_t t0 = millis();
  while (s_len && clientUp() && millis() - t0 < maxWaitMs) {
    flushSome();
    if (!s_len) break;
    rp2040.wdt_reset();
    delay(2);
  }
}

void close(const char *why) {
  if (s_st != St::Auth && s_st != St::Session) return;
  const bool wasSession = (s_st == St::Session);
  s_st = St::Listen;                    // 先に状態を変える（下の Con 出力をリモートへ送らない）
  if (wasSession) Console::sourceClosed(Console::Src::Net);
  if (clientUp()) {
    char b[80];
    snprintf(b, sizeof(b), "\r\nbye\r\n");
    rawOut(b);
    flushOut(200);
  }
  s_cli.stop();
  resetSession();
  Con.printf("[remote] 切断 %s（%s）\n", s_peer.c_str(), why);
  s_peer = "";
  if (!s_srv) s_st = St::Off;
}

bool sessionActive() { return s_st == St::Session; }
bool listening() { return s_st != St::Off; }
uint16_t port() { return s_port; }
String peer() { return (s_st == St::Auth || s_st == St::Session) ? s_peer : String(""); }

void printStatus() {
  const char *st = s_st == St::Off ? "OFF" : s_st == St::Listen ? "LISTEN" : s_st == St::Auth ? "AUTH" : "SESSION";
  Con.printf("remote  : %s  enable=%d  port=%u  password=%s\n", st, g_cfg.remoteEnable() ? 1 : 0, g_cfg.remotePort(),
             g_cfg.remotePassword().length() >= 4 ? "設定済み" : "未設定（4文字以上が必要）");
  if (s_st == St::Off && g_cfg.remoteEnable() && !g_net.connected()) Con.println(F("          Wi-Fi がつながると待ち受けます"));
  if (s_st == St::Listen || s_st == St::Auth || s_st == St::Session)
    Con.printf("          %s:%u で待受け中\n", WiFi.localIP().toString().c_str(), s_port);
  if (s_st == St::Auth || s_st == St::Session)
    Con.printf("peer    : %s  %lus 前から\n", s_peer.c_str(), (unsigned long)((millis() - s_connAt) / 1000));
  if (s_locked && millis() - s_lockAt < LOCK_MS)
    Con.printf("lock    : あと %lus\n", (unsigned long)((LOCK_MS - (millis() - s_lockAt)) / 1000));
  Con.printf("count   : ログイン %lu 回 / パスワード違い %lu 回\n", (unsigned long)s_logins, (unsigned long)s_rejects);
}

} // namespace RemoteConsole
