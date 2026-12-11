// ============================================================
//  Sender.h  ―  サーバーへの送信（v2 の取り決め, 仕様書 6章）
// ------------------------------------------------------------
//  1件ごとに  接続 → "<コード>_<工程>\n" を送る → 1行の返信を待つ → 切断
//
//  ・接続（connect）は arduino-pico の WiFiClient が「つながるか時間切れまで止まる」作りのため、
//    ウォッチドッグ（8秒）に掛からないよう上限を CONNECT_MAX_MS にしている
//  ・返信待ち（最大 reply_timeout_ms = 既定 15秒）は止めずに update() で少しずつ見る。
//    その間も LCD・LED・ボタン・リーダーの受信は動く（読んだコードは待ち行列に入る）
//  ・返信の終わり: 改行 / サーバーが切断 / 文字が来てから REPLY_IDLE_MS 途切れた、のどれか
//    （現行サーバーは改行を付けずに送って切断する）
//  ・再送はしない（サーバーが受信時刻を記録するため。作業者に読み直してもらう）
// ============================================================
#pragma once
#include <Arduino.h>
#include <WiFi.h>

enum class SendResult : uint8_t {
  None,
  Seiban,      // "8"  製番として登録
  Ok,          // "9"  その他として登録
  NoOrder,     // "E2" 登録したが受注が見つからない
  ServerError, // "E1" / "E9" / 知らない返信
  NoWifi,      // Wi-Fi につながっていない
  ConnectFail, // 接続できない（サーバー停止・ポート違い・時間切れ）
  NoReply,     // 返信が来ない
};

class Sender {
public:
  static constexpr uint32_t CONNECT_MAX_MS = 6000;   // ウォッチドッグ 8秒未満
  static constexpr uint32_t REPLY_IDLE_MS  = 300;
  static constexpr size_t   REPLY_MAX      = 32;

  bool start(const String &code);     // 送信を始める（接続まではここで行う）。false なら busy
  void update();                      // loop() から毎回。終わったら done() が true
  bool busy() const { return busy_; }
  bool done() const { return done_; }
  void clearDone() { done_ = false; }

  SendResult result() const { return result_; }
  const String &reply() const { return reply_; }      // サーバーの返信（そのまま）
  uint32_t elapsedMs() const { return elapsed_; }     // 接続〜返信まで
  const String &payload() const { return payload_; }

  // 統計（情報ページ・コンソール用）
  uint32_t sent() const { return nSent_; }
  uint32_t okCount() const { return nOk_; }
  uint32_t ngCount() const { return nNg_; }

  static const char *resultName(SendResult r);
  // 送る文字列を作る（仕様書 6章）
  //   数字8桁だけ（枝番なしの製番）  → "<8桁>_0_<工程>"   例 10403371 → 10403371_0_53
  //   それ以外（10403371_1 / _A / _Z, 作業者・作業コードなど） → "<コード>_<工程>"
  //   サーバーは製番を「製番_枝番_工程」の3つに分けて使うため、枝番 0 を補う
  static String buildPayload(const String &code, const String &process);

  static bool isRegistered(SendResult r) {   // サーバーに登録された（8 / 9 / E2）
    return r == SendResult::Seiban || r == SendResult::Ok || r == SendResult::NoOrder;
  }

private:
  WiFiClient client_;
  bool       busy_ = false, done_ = false;
  SendResult result_ = SendResult::None;
  String     payload_, reply_;
  uint32_t   t0_ = 0, lastRxAt_ = 0, elapsed_ = 0;
  uint32_t   nSent_ = 0, nOk_ = 0, nNg_ = 0;

  void finish(SendResult r);
  static SendResult classify(const String &reply);
};

extern Sender g_sender;
