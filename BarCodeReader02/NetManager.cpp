// ============================================================
//  NetManager.cpp  ―  Wi-Fi の接続管理（NetManager.h 参照）
// ============================================================
#include "NetManager.h"
#include "ConOut.h"
#include "AppConfig.h"
#include <WiFi.h>
#include <pico/cyw43_arch.h>   // cyw43_wifi_link_status（切れた理由の診断用）

NetManager g_net;

namespace {
// 再接続までの待ち時間（失敗が続くほど延ばす。仕様書 7.4）
constexpr uint32_t BACKOFF_MS[] = {5000, 10000, 30000, 60000};
constexpr uint8_t  BACKOFF_N = sizeof(BACKOFF_MS) / sizeof(BACKOFF_MS[0]);

String macStr(const uint8_t *m) {
  char b[18];
  snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
  return String(b);
}
} // namespace

const char *NetManager::stateName(NetState s) {
  switch (s) {
    case NetState::NoConfig:  return "NO CONFIG";
    case NetState::Scanning:  return "SCANNING";
    case NetState::Joining:   return "JOINING";
    case NetState::WaitIp:    return "WAIT IP";
    case NetState::Connected: return "CONNECTED";
    case NetState::Backoff:   return "RETRY WAIT";
  }
  return "?";
}

void NetManager::setState(NetState s) {
  if (s != state_) Con.printf("[net] %s -> %s\n", stateName(state_), stateName(s));
  state_ = s;
  stateAt_ = millis();
  changed_ = true;
}

void NetManager::begin() {
  // DHCP のホスト名（ルーターの一覧で見分けやすいように）。例 bcr02-42
  WiFi.setHostname(("bcr02-" + g_cfg.processCode()).c_str());
  WiFi.setTimeout(JOIN_TIMEOUT_MS);
  restart();
}

void NetManager::restart() {
  if (WiFi.status() == WL_CONNECTED || state_ == NetState::Connected) WiFi.disconnect();
  backoffStep_ = 0;
  candN_ = candPos_ = 0;
  rssi_ = 0;
  if (g_cfg.wifiCount() == 0) {
    ssid_ = "";
    downSince_ = 0;               // 未設定のときは 10分で再起動しない
    setState(NetState::NoConfig);
    return;
  }
  if (downSince_ == 0) downSince_ = millis();
  startScan();
}

void NetManager::reconnectNow() {
  if (state_ == NetState::Backoff || state_ == NetState::Connected) {
    if (state_ == NetState::Connected) WiFi.disconnect();
    backoffStep_ = 0;
    startScan();
  } else if (state_ == NetState::NoConfig) {
    restart();
  }
}

void NetManager::onListChanged() {
  if (state_ == NetState::Connected) {
    for (uint8_t k = 0; k < g_cfg.wifiCount(); k++) {
      if (g_cfg.wifi(k).ssid == ssid_) { Con.println(F("[net] AP 一覧が変わったが、接続中の AP はそのまま")); return; }
    }
    Con.println(F("[net] 接続中の AP が一覧から消えたので、やり直します"));
  }
  if (state_ == NetState::Joining || state_ == NetState::WaitIp || state_ == NetState::Scanning) return;  // 進行中はそのまま
  restart();
}

void NetManager::requestScanPrint() {
  scanPrint_ = true;
  if (state_ == NetState::Scanning) return;               // いま走っているスキャンの結果を出す
  if (state_ == NetState::Joining || state_ == NetState::WaitIp) return;   // 次のスキャンで出す
  // つないでいる間・待ち時間中・未設定：表示だけのスキャンを走らせる
  // （接続中のスキャンは 2〜3秒ほど通信が遅くなるだけで、切れはしない）
  if (WiFi.scanNetworks(true) != -1) { Con.println(F("[net] scan start failed")); scanPrint_ = false; return; }
  Con.println(F("[net] scanning..."));
  if (state_ != NetState::Connected) setState(NetState::Scanning);
  else stateAt_ = millis();       // 接続中はそのまま（update で結果を拾う）
}

uint32_t NetManager::backoffLeftMs() const {
  if (state_ != NetState::Backoff) return 0;
  const uint32_t el = millis() - stateAt_;
  return el >= backoffMs_ ? 0 : backoffMs_ - el;
}

bool NetManager::rebootDue() const {
  return state_ != NetState::Connected && state_ != NetState::NoConfig &&
         downSince_ != 0 && millis() - downSince_ >= REBOOT_AFTER_MS;
}

// ---- スキャン ------------------------------------------------------
void NetManager::startScan() {
  ssid_ = "";
  if (WiFi.scanNetworks(true) != -1) {
    fail("scan start failed");
    return;
  }
  setState(NetState::Scanning);
}

void NetManager::printScan(int n) const {
  Con.printf("---- scan: %d 件（* = 登録済み） ----\n", n);
  for (int i = 0; i < n; i++) {
    uint8_t b[6];
    WiFi.BSSID(i, b);
    bool reg = false;
    for (uint8_t k = 0; k < g_cfg.wifiCount(); k++) if (g_cfg.wifi(k).ssid == WiFi.SSID(i)) reg = true;
    Con.printf(" %c %4ld dBm  ch%-3u %s  %s\n", reg ? '*' : ' ', (long)WiFi.RSSI(i), WiFi.channel(i),
                  macStr(b).c_str(), WiFi.SSID(i));
  }
}

void NetManager::handleScanDone(int n) {
  if (scanPrint_) { printScan(n); scanPrint_ = false; }
  if (state_ == NetState::Connected) { WiFi.scanDelete(); return; }   // 表示だけのスキャン
  if (g_cfg.wifiCount() == 0) { WiFi.scanDelete(); setState(NetState::NoConfig); return; }

  // 登録済み SSID ごとに、一番強い BSSID を候補にする
  candN_ = 0;
  for (uint8_t k = 0; k < g_cfg.wifiCount() && candN_ < MAX_CAND; k++) {
    Candidate c{};
    c.cfgIndex = k;
    c.rssi = -999;
    for (int i = 0; i < n; i++) {
      if (g_cfg.wifi(k).ssid != WiFi.SSID(i)) continue;
      const int r = WiFi.RSSI(i);
      if (!c.seen || r > c.rssi) {
        c.seen = true;
        c.rssi = r;
        c.channel = WiFi.channel(i);
        WiFi.BSSID(i, c.bssid);
      }
    }
    cand_[candN_++] = c;
  }
  WiFi.scanDelete();
  // 強い順に並べる（見つからなかった SSID は後ろ）。件数が少ないので単純な挿入ソート
  for (uint8_t i = 1; i < candN_; i++) {
    Candidate t = cand_[i];
    int j = i - 1;
    while (j >= 0 && cand_[j].rssi < t.rssi) { cand_[j + 1] = cand_[j]; j--; }
    cand_[j + 1] = t;
  }
  uint8_t seen = 0;
  for (uint8_t i = 0; i < candN_; i++) if (cand_[i].seen) seen++;
  Con.printf("[net] scan %d AP, 登録済みが見つかった数 %u / %u\n", n, seen, candN_);
  // 見つからなかった SSID は、ステルス AP かもしれないので、見つかった候補が1つも無いときだけ試す
  if (seen) candN_ = seen;
  candPos_ = 0;
  tryNextCandidate();
}

// ---- 接続 ----------------------------------------------------------
void NetManager::tryNextCandidate() {
  if (candPos_ >= candN_) {
    scheduleBackoff();
    return;
  }
  tries_ = 0;
  rejoinPending_ = false;
  joinCurrent();
}

void NetManager::joinCurrent() {
  const Candidate &c = cand_[candPos_];
  const WifiEntry &e = g_cfg.wifi(c.cfgIndex);
  ssid_ = e.ssid;
  rssi_ = c.seen ? c.rssi : 0;
  channel_ = c.channel;
  setState(NetState::Joining);
  if (c.seen) Con.printf("[net] join %s (%d dBm, ch%u, %s)\n", e.ssid.c_str(), c.rssi, c.channel, macStr(c.bssid).c_str());
  else        Con.printf("[net] join %s (スキャンで見えず。ステルス AP として試す)\n", e.ssid.c_str());
  rp2040.wdt_reset();             // join は最大 JOIN_TIMEOUT_MS 止まる
  // 暗号化なしの AP はパスワード nullptr で（空文字だと WPA2 で参加しようとして失敗する）
  const char *pass = e.pass.length() ? e.pass.c_str() : nullptr;
  WiFi.beginNoBlock(e.ssid.c_str(), pass, c.seen ? c.bssid : nullptr);
  rp2040.wdt_reset();
  // join の結果は update() で見る（リンクが張れていれば DHCP 待ちへ）
}

void NetManager::fail(const String &why) {
  lastError_ = (ssid_.length() ? ssid_ + ": " : String("")) + why;
  Con.println("[net] NG " + lastError_);
  candPos_++;
  if (candPos_ < candN_) tryNextCandidate();
  else scheduleBackoff();
}

void NetManager::scheduleBackoff() {
  backoffMs_ = BACKOFF_MS[backoffStep_ < BACKOFF_N ? backoffStep_ : BACKOFF_N - 1];
  if (backoffStep_ < BACKOFF_N - 1) backoffStep_++;
  rssi_ = 0;
  Con.printf("[net] %lu 秒後にやり直します\n", (unsigned long)(backoffMs_ / 1000));
  setState(NetState::Backoff);
}

void NetManager::onConnected() {
  if (everConnected_) reconnects_++;
  everConnected_ = true;
  backoffStep_ = 0;
  downSince_ = 0;
  lastError_ = "";
  rssi_ = WiFi.RSSI();
  channel_ = (uint8_t)WiFi.channel();
  checkAt_ = rssiAt_ = millis();
  Con.printf("[net] OK %s  IP %s  GW %s  %d dBm  ch%u\n", ssid_.c_str(), WiFi.localIP().toString().c_str(),
                WiFi.gatewayIP().toString().c_str(), rssi_, channel_);
  setState(NetState::Connected);
}

// ---- 毎回 ----------------------------------------------------------
void NetManager::update() {
  const uint32_t now = millis();
  switch (state_) {
    case NetState::NoConfig:
      break;

    case NetState::Scanning: {
      const int n = WiFi.scanComplete();
      if (n >= 0) handleScanDone(n);
      else if (now - stateAt_ >= SCAN_TIMEOUT_MS) { scanPrint_ = false; fail("scan timeout"); }
      break;
    }

    case NetState::Joining: {
      if (rejoinPending_) {                         // 同じ AP をやり直す前の待ち
        if (now - stateAt_ >= REJOIN_DELAY_MS) { rejoinPending_ = false; joinCurrent(); }
        break;
      }
      // beginNoBlock は依頼を出してすぐ戻る。失敗が即わかったときだけここで落ちる。
      // それ以外は WaitIp で「参加の完了 ＋ DHCP」を待つ
      const uint8_t st = WiFi.status();
      if (st == WL_CONNECTED) { onConnected(); break; }
      if (st == WL_DISCONNECTED) { setState(NetState::WaitIp); break; }   // リンクあり・IP 待ち
      fail(st == WL_CONNECT_FAILED ? "join failed (password / AP)" : "join failed");
      break;
    }

    case NetState::WaitIp: {
      const uint8_t st = WiFi.status();
      if (st == WL_CONNECTED) onConnected();
      else if (st != WL_DISCONNECTED) {
        // 参加に失敗した（DHCP の前）。CYW43 のリンク状態で理由を分ける
        const int link = cyw43_wifi_link_status(&cyw43_state, CYW43_ITF_STA);
        const char *why = link == CYW43_LINK_NONET   ? "AP not found (NONET)"
                        : link == CYW43_LINK_BADAUTH ? "auth failed (password?)"
                        : link == CYW43_LINK_FAIL    ? "join failed (FAIL)"
                        : link == CYW43_LINK_DOWN    ? "link down"
                                                     : "join failed";
        char msg[96];
        snprintf(msg, sizeof(msg), "%s, %lums after join request, boot+%lus", why,
                 (unsigned long)(now - stateAt_), (unsigned long)(now / 1000));
        if (link != CYW43_LINK_BADAUTH && tries_ < JOIN_RETRIES) {
          tries_++;
          Con.printf("[net] %s: %s → 1秒後にもう一度 (%u/%u)\n", ssid_.c_str(), msg, tries_, JOIN_RETRIES);
          WiFi.disconnect();
          rejoinPending_ = true;
          setState(NetState::Joining);
          break;
        }
        fail(msg);
      }
      else if (now - stateAt_ >= DHCP_TIMEOUT_MS) { WiFi.disconnect(); fail("DHCP timeout"); }
      break;
    }

    case NetState::Connected:
      if (scanPrint_) {                             // 表示だけのスキャンの結果
        const int n = WiFi.scanComplete();
        if (n >= 0) handleScanDone(n);
        else if (now - stateAt_ >= SCAN_TIMEOUT_MS) scanPrint_ = false;
      }
      if (now - checkAt_ >= CHECK_MS) {
        checkAt_ = now;
        if (WiFi.status() != WL_CONNECTED) {
          lastError_ = ssid_ + ": connection lost";
          Con.println("[net] 切断 " + ssid_);
          downSince_ = now;
          rssi_ = 0;
          WiFi.disconnect();
          scheduleBackoff();                        // 最初は 5秒待ってからスキャン（AP の再起動中など）
          break;
        }
      }
      if (now - rssiAt_ >= RSSI_MS) {
        rssiAt_ = now;
        const int r = WiFi.RSSI();
        if (r != rssi_) { rssi_ = r; changed_ = true; }
      }
      break;

    case NetState::Backoff:
      if (now - stateAt_ >= backoffMs_) startScan();
      break;
  }
}

void NetManager::printStatus() const {
  Con.printf("state     : %s\n", stateName(state_));
  Con.printf("ssid      : %s\n", ssid_.length() ? ssid_.c_str() : "-");
  if (state_ == NetState::Connected) {
    uint8_t b[6];
    WiFi.BSSID(b);
    Con.printf("bssid     : %s  ch%u\n", macStr(b).c_str(), channel_);
    Con.printf("rssi      : %d dBm\n", rssi_);
    Con.printf("ip        : %s / %s\n", WiFi.localIP().toString().c_str(), WiFi.subnetMask().toString().c_str());
    Con.printf("gateway   : %s  dns %s\n", WiFi.gatewayIP().toString().c_str(), WiFi.dnsIP().toString().c_str());
  }
  if (state_ == NetState::Backoff) Con.printf("retry in  : %lu s\n", (unsigned long)(backoffLeftMs() / 1000));
  uint8_t mac[6];
  WiFi.macAddress(mac);
  Con.printf("mac       : %s\n", macStr(mac).c_str());
  Con.printf("reconnects: %u\n", reconnects_);
  if (lastError_.length()) Con.printf("last error: %s\n", lastError_.c_str());
  if (downSince_ && state_ != NetState::Connected && state_ != NetState::NoConfig) {
    const uint32_t down = (millis() - downSince_) / 1000;
    Con.printf("down      : %lu s（%lu 秒で再起動）\n", (unsigned long)down, (unsigned long)(REBOOT_AFTER_MS / 1000));
  }
}
