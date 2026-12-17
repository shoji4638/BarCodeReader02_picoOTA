// ============================================================
//  Sender.cpp  ―  サーバーへの送信（Sender.h 参照）
// ============================================================
#include "Sender.h"
#include "ConOut.h"
#include "AppConfig.h"
#include "NetManager.h"

Sender g_sender;

const char *Sender::resultName(SendResult r) {
  switch (r) {
    case SendResult::None:        return "-";
    case SendResult::Seiban:      return "OK SEIBAN";
    case SendResult::Ok:          return "OK";
    case SendResult::NoOrder:     return "NO ORDER";
    case SendResult::ServerError: return "NG SERVER";
    case SendResult::NoWifi:      return "NG NO WIFI";
    case SendResult::ConnectFail: return "NG CONNECT";
    case SendResult::NoReply:     return "NG NO REPLY";
  }
  return "?";
}

String Sender::buildPayload(const String &code, const String &process) {
  bool eightDigits = code.length() == 8;
  for (size_t i = 0; eightDigits && i < code.length(); i++) eightDigits = isDigit(code[i]);
  return code + (eightDigits ? "_0_" : "_") + process;
}

SendResult Sender::classify(const String &r) {
  if (r == "8")  return SendResult::Seiban;
  if (r == "9")  return SendResult::Ok;
  if (r == "E2") return SendResult::NoOrder;
  return SendResult::ServerError;            // E1 / E9 / 知らない返信
}

void Sender::finish(SendResult r) {
  client_.stop();
  elapsed_ = millis() - t0_;
  result_ = r;
  busy_ = false;
  done_ = true;
  if (r != SendResult::NoWifi) nSent_++;
  if (isRegistered(r)) nOk_++; else nNg_++;
  Con.printf("[send] %s  reply=\"%s\"  %lu ms\n", resultName(r), reply_.c_str(), (unsigned long)elapsed_);
}

bool Sender::start(const String &code) {
  if (busy_) return false;
  busy_ = true;
  done_ = false;
  reply_ = "";
  payload_ = buildPayload(code, g_cfg.processCode());
  t0_ = millis();

  if (!g_net.connected()) { finish(SendResult::NoWifi); return true; }

  // 送り先。IP の形ならそのまま（DNS を引かない）、ホスト名なら DNS で引く
  IPAddress ip;
  const String &host = g_cfg.serverHost();
  const uint32_t tmo = min(g_cfg.connectTimeoutMs(), CONNECT_MAX_MS);
  rp2040.wdt_reset();
  if (!ip.fromString(host)) {
    if (!WiFi.hostByName(host.c_str(), ip, (int)tmo)) {
      Con.println("[send] DNS で引けません: " + host);
      finish(SendResult::ConnectFail);
      return true;
    }
    rp2040.wdt_reset();
  }
  Con.printf("[send] %s:%u <- \"%s\"\n", ip.toString().c_str(), g_cfg.serverPort(), payload_.c_str());

  client_.setTimeout(tmo);                    // connect() はこの時間まで止まる
  const int ok = client_.connect(ip, g_cfg.serverPort());
  rp2040.wdt_reset();
  if (!ok) { finish(SendResult::ConnectFail); return true; }
  client_.setNoDelay(true);                   // 1件が小さいので、すぐ送り出す（Nagle を切る）

  const String line = payload_ + "\n";
  if (client_.write((const uint8_t *)line.c_str(), line.length()) != line.length()) {
    Con.println(F("[send] 送信できませんでした"));
    finish(SendResult::ConnectFail);
    return true;
  }
  lastRxAt_ = 0;
  return true;                                // 返信は update() で待つ
}

void Sender::update() {
  if (!busy_) return;
  bool lineEnd = false;
  while (client_.available()) {
    const int c = client_.read();
    if (c < 0) break;
    lastRxAt_ = millis();
    if (c == '\n' || c == '\r') { if (reply_.length()) { lineEnd = true; break; } continue; }
    if (c >= 0x20 && c <= 0x7E && reply_.length() < REPLY_MAX) reply_ += (char)c;
  }
  const uint32_t now = millis();
  const bool closed = !client_.connected() && !client_.available();
  const bool idle = reply_.length() && lastRxAt_ && now - lastRxAt_ >= REPLY_IDLE_MS;
  if (lineEnd || (closed && reply_.length()) || idle) { reply_.trim(); finish(classify(reply_)); return; }
  if (closed) { finish(SendResult::NoReply); return; }          // 何も返さずに切られた
  if (now - t0_ >= g_cfg.replyTimeoutMs()) finish(SendResult::NoReply);
}
