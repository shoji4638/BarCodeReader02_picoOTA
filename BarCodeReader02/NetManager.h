// ============================================================
//  NetManager.h  ―  Wi-Fi の接続管理（最良 AP の選択・再接続・RSSI）
// ------------------------------------------------------------
//  仕様書: docs/SPEC_Arduino_BarCodeReader02.md 7.4
//
//  状態の流れ（update() を loop() から毎回呼ぶ。止めずに少しずつ進める）
//
//    NoConfig ─(AP 登録)→ Scanning ─(結果)→ Joining ─(リンク)→ WaitIp ─(DHCP)→ Connected
//        ↑                    ↑                 │失敗                │失敗          │切断
//        │                    └── Backoff ←─────┴────────────────────┴──────────────┘
//        │                        (5→10→30→60秒)
//
//  ・スキャンは非同期（scanNetworks(true)）。登録済み SSID の中で RSSI が最大の AP を選び、
//    その BSSID を指定してつなぐ（同じ SSID の AP が複数あっても一番強いものにつながる）
//  ・つないでいる間はスキャンしない（通信が途切れないように）。1秒ごとに状態、5秒ごとに RSSI を見る
//  ・WiFi.beginNoBlock() は「参加の依頼」を出した直後に戻る（実機ログと CYW43 ドライバで確認）。
//    ドライバは依頼を出した時点で join_state を ACTIVE(=1) にし、arduino-pico は「1 なら接続済み」と
//    みなすため。本当の認証・鍵交換はその後に進む。そのため WaitIp は「参加の完了 ＋ DHCP」を待つ状態。
//    失敗は CYW43 のリンク状態で分かる: NONET（AP が見つからない）/ FAIL / BADAUTH（パスワード）
//  ・NONET / FAIL は一時的なことが多い（起動直後に多い）ので、同じ AP を 1秒おいて最大 JOIN_RETRIES 回やり直す。
//    BADAUTH はやり直さず次の候補へ
//  ・10分つながらなければ rebootDue() が true になる（.ino が再起動する）
// ============================================================
#pragma once
#include <Arduino.h>

enum class NetState : uint8_t { NoConfig, Scanning, Joining, WaitIp, Connected, Backoff };

class NetManager {
public:
  static constexpr uint32_t JOIN_TIMEOUT_MS   = 5000;    // arduino-pico の join の上限（実際はすぐ戻る。上の説明）
  static constexpr uint8_t  JOIN_RETRIES      = 2;       // 同じ AP をやり直す回数（NONET / FAIL のとき）
  static constexpr uint32_t REJOIN_DELAY_MS   = 1000;    // やり直すまでの間
  static constexpr uint32_t DHCP_TIMEOUT_MS   = 10000;   // IP をもらうまでの上限
  static constexpr uint32_t SCAN_TIMEOUT_MS   = 8000;
  static constexpr uint32_t CHECK_MS          = 1000;    // 接続状態を見る間隔
  static constexpr uint32_t RSSI_MS           = 5000;    // RSSI を読む間隔
  static constexpr uint32_t REBOOT_AFTER_MS   = 10UL * 60 * 1000;   // 10分つながらなければ再起動

  void begin();                 // 設定（g_cfg の Wi-Fi 一覧）で開始
  void update();                // loop() から毎回
  void restart();               // 設定が変わったとき：切ってスキャンからやり直す
  void reconnectNow();          // 待ち時間を飛ばしてすぐスキャン
  // AP 一覧が変わったとき：つながっている AP がまだ一覧にあればそのまま、無ければやり直す。
  // つながっていなければ、待ち時間を飛ばしてすぐスキャン（Wi-Fi QR を読んだ直後など）
  void onListChanged();

  NetState state() const { return state_; }
  bool     connected() const { return state_ == NetState::Connected; }
  const String &ssid() const { return ssid_; }     // つないでいる / つなごうとしている SSID
  int      rssi() const { return rssi_; }
  uint8_t  channel() const { return channel_; }
  uint32_t backoffLeftMs() const;
  uint16_t reconnects() const { return reconnects_; }
  const String &lastError() const { return lastError_; }
  bool     rebootDue() const;

  // 表示が変わったら true（読むと false に戻る）。状態・SSID・RSSI の変化
  bool takeChanged() { const bool c = changed_; changed_ = false; return c; }

  // コンソールの wifi scan：非同期でスキャンし、終わったら一覧を Serial に出す
  void requestScanPrint();
  void printStatus() const;

  static const char *stateName(NetState s);

private:
  struct Candidate { uint8_t cfgIndex; int rssi; uint8_t bssid[6]; uint8_t channel; bool seen; };
  static constexpr uint8_t MAX_CAND = 8;

  NetState  state_ = NetState::NoConfig;
  uint32_t  stateAt_ = 0;
  uint32_t  checkAt_ = 0, rssiAt_ = 0;
  uint32_t  backoffMs_ = 0;
  uint8_t   backoffStep_ = 0;
  uint32_t  downSince_ = 0;          // 最後につながっていた時刻（10分監視用）。0 = 監視しない
  Candidate cand_[MAX_CAND];
  uint8_t   candN_ = 0, candPos_ = 0;
  String    ssid_;
  int       rssi_ = 0;
  uint8_t   channel_ = 0;
  uint16_t  reconnects_ = 0;
  bool      everConnected_ = false;
  bool      changed_ = true;
  bool      scanPrint_ = false;      // 次のスキャン結果を表示する
  uint8_t   tries_ = 0;              // 今の候補をやり直した回数
  bool      rejoinPending_ = false;  // true: Joining の中で REJOIN_DELAY_MS 待ってから参加し直す
  String    lastError_;

  void setState(NetState s);
  void startScan();
  void handleScanDone(int n);
  void tryNextCandidate();
  void joinCurrent();                // 今の候補に参加の依頼を出す
  void fail(const String &why);      // 今の候補を諦めて次へ（無ければ Backoff）
  void scheduleBackoff();
  void onConnected();
  void printScan(int n) const;
};

extern NetManager g_net;
