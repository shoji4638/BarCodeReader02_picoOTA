// ============================================================
//  OtaUpdater.h  ―  GitHub Releases からのファームウェア更新（OTA）
// ------------------------------------------------------------
//  仕組み（arduino-pico の OTA）:
//    1. <ota_url>version.json を読む（HTTPS。GitHub の latest/download は別のホストへ
//       リダイレクトされるので、それに従う）
//    2. version > FW_VERSION なら .bin を LittleFS の firmware.bin に保存しながら MD5 を計算
//       （Updater ライブラリ）。大きさ・MD5 が合えば「書換え指示」を FS に書く（PicoOTA）
//    3. 再起動 → フラッシュ先頭の OTA ブートローダー（12KB）が指示を見つけ、
//       firmware.bin を本体のフラッシュへ写して、もう一度再起動 → 新しい版で起動
//    ・書換え中に電源が切れても、次の起動で最初から写し直す（ブートローダーの仕様）
//    ・失敗したら何も書き換えず、今の版で運用を続ける
//
//  ・ダウンロード中は loop() が止まる（1分ほど）。ウォッチドッグはその間だけ 16秒にして蹴り続ける
//  ・証明書は検証しない（setInsecure）。改ざんは version.json の md5 で見つける
//    （version.json ごと差し替えられると防げない。将来ルート CA を組み込む → 仕様書 11.1）
//  ・基板の種類ごとに別の .bin：V1.00 は bin/size/md5、試作は bin_proto/size_proto/md5_proto
//  仕様書: docs/SPEC_Arduino_BarCodeReader02.md 11章
// ============================================================
#pragma once
#include <Arduino.h>

class OtaUpdater {
public:
  // 進み具合の知らせ（phase: "CHECK" / "DOWNLOAD" など, pct: 0〜100, -1 は不明）
  using Progress = void (*)(const char *phase, int pct);

  enum class Result : uint8_t {
    UpToDate,      // 最新（更新なし）
    NewerFound,    // 新しい版がある（install=false のとき）
    Staged,        // 新しい版を FS に保存した → 呼び出し側で再起動する
    Disabled,      // ota_enable=0
    NoWifi,
    NoRelease,     // version.json が無い（404。Release をまだ作っていない）
    HttpError,     // version.json / .bin を取れない
    BadJson,       // version.json の中身がおかしい
    NoBinForBoard, // この基板用の .bin が version.json にない
    NoSpace,       // FS の空きが足りない
    DownloadError, // 途中で切れた・大きさが違う
    VerifyError,   // MD5 が合わない
    Skipped,       // 前回入れても版が変わらなかった版（自動では入れない。起動の繰返しを防ぐ）
  };

  // 起動時に1回: 前回の OTA の後始末（firmware.bin を消す）と結果の確認
  // 戻り値: 更新後の初めての起動なら "v1000 -> v1001" のような文字列、それ以外は ""
  String bootCleanup();

  // 確認する。install=true なら新しい版をダウンロードして保存する（再起動はしない）
  // manual=true（コンソール・設定コードから）なら ota_enable=0 でも行い、
  // 「前回入れたのに版が変わらなかった版」（/ota_skip.txt）も入れ直す
  Result check(bool install, bool manual, Progress cb, uint32_t normalWdtMs);

  static const char *resultName(Result r);
  const String &lastMessage() const { return msg_; }   // シリアル向けの説明
  int32_t latestVersion() const { return latest_; }    // 最後に読んだ version.json の版（-1: 未確認）
  uint32_t lastCheckAt() const { return checkedAt_; }  // millis()。0 なら未確認

private:
  Result fail(Result r, const String &m);
  String  msg_;
  int32_t latest_ = -1;
  uint32_t checkedAt_ = 0;
};

extern OtaUpdater g_ota;
