// ============================================================
//  Health.h  ―  長時間運転の見張り（再起動の理由・固まった場所・ループ時間・空きメモリ）
// ------------------------------------------------------------
//  ■ 前回どう終わったか（ウォッチドッグの scratch レジスタを使う）
//    scratch[0..3] は「チップのリセット（電源投入・RUN ピン・ブラウンアウト）」では 0 に戻るが、
//    ウォッチドッグによる再起動では値が残る。これを使って、動いている間ずっと
//      s0 = ALIVE（動作中の印）, s1 = 今の区間（Phase）, s2 = 起動からの秒数, s3 = 検算
//    を書いておき、自分で再起動するとき（rebootNow）だけ s0 = CLEAN（理由つき）に書き換える。
//    起動したとき
//      ・ALIVE が残っている   → 自分で再起動していないのに再起動した = ウォッチドッグ（固まった）
//                               s1 で「どの処理の途中で固まったか」、s2 で「何秒動いていたか」が分かる
//      ・CLEAN が残っている   → 自分で再起動した（理由も分かる。OTA・reboot・Wi-Fi 10分 など）
//      ・どちらも無い（0 など）→ 電源投入 / RUN ピン（チップの記録 getResetReason() も見る）
//    s0〜s3 は pico-sdk が使わない（watchdog_reboot は scratch[4..7] を使う）
//
//  ■ 区間ごとの時間（phase()）
//    loop() の各処理の始めで phase(X) を呼ぶ。前の区間にかかった時間（µs）の最大値を残す。
//    固まる前に「どこが遅くなっていたか」も分かる
//
//  ■ 記録
//    /bootlog.txt … 起動ごとに1行（直近 30 行）   /health.txt … 起動回数・ウォッチドッグ回数の累計
//  仕様書: docs/SPEC_Arduino_BarCodeReader02.md 12.1
// ============================================================
#pragma once
#include <Arduino.h>

enum class Phase : uint8_t {
  None = 0,
  SetupEarly, SetupFs, SetupWifi, SetupOta, SetupBt,
  Console, Buttons, Net, Remote, Scanner, Bt, Sender, Ui, Ota, Idle,
  Count
};

namespace Health {
  void captureAtBoot();                 // setup() の最初に1回（scratch を読んでから ALIVE にする）
  void logBoot();                       // FS が使えるようになってから1回（/bootlog.txt・/health.txt）
  void phase(Phase p);                  // 区間の始まり
  void setupDone();                     // setup() の最後（loop の時間をここから測る）
  void loopEnd();                       // loop() の最後（1秒ごとに秒数・空きメモリを記録）
  void markReboot(const char *why);     // 自分で再起動する直前（CLEAN + 理由）

  const String &lastBoot();             // 前回の終わり方の説明（例 "WDT in Net (up 3h12m)"）
  bool     lastWasWdt();
  uint32_t bootNo();                    // 累計の起動回数（この起動を含む）
  uint32_t wdtCount();                  // 累計のウォッチドッグ再起動
  uint64_t uptimeSec();                 // 64bit なので 49.7日で戻らない
  uint32_t freeHeap();
  uint32_t minFreeHeap();
  uint32_t loopMaxUs();                 // 起動からの loop() 1回の最大（OTA の回は除く）
  uint32_t takeWindowMaxUs();           // 前回読んでからの最大（読むと 0 に戻る。長時間試験用）
  const char *phaseName(Phase p);
  uint32_t phaseMaxUs(Phase p);
  String   uptimeText(uint64_t sec);    // "3d04h12m" など
}
