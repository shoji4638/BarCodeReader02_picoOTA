// ============================================================
//  OtaUpdater.cpp  ―  OtaUpdater.h 参照
// ============================================================
#include "OtaUpdater.h"
#include "OtaJson.h"
#include "ConOut.h"
#include "AppConfig.h"
#include "NetManager.h"
#include "Version.h"
#include "Pins.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Updater.h>
#include <LittleFS.h>

OtaUpdater g_ota;

namespace {

constexpr const char *FW_FILE    = "firmware.bin";   // Updater が書く名前（PicoOTA もこの名前で読む）
constexpr const char *STATE_FILE = "/ota_last.txt";  // 再起動前に「どの版へ更新したか」を残す
constexpr const char *SKIP_FILE  = "/ota_skip.txt";  // 自動では入れない版
constexpr const char *CMD_FILE   = "otacommand.bin"; // PicoOTA の書換え指示
constexpr size_t   JSON_MAX      = 2048;
constexpr uint32_t HTTP_TIMEOUT  = 10000;            // 1回の読み待ち [ms]
constexpr uint32_t STALL_MS      = 20000;            // ダウンロードが止まったら諦める
constexpr size_t   FS_MARGIN     = 32 * 1024;        // FS に残しておく空き
#if defined(PICO_RP2350)
constexpr uint32_t OTA_WDT_MS    = 16000;            // RP2350 のウォッチドッグの上限は約 16.7秒
#else
constexpr uint32_t OTA_WDT_MS    = 8000;             // RP2040 は約 8.3秒まで
#endif

// http:// も使える（社内の試験用サーバー）。https:// は証明書を検証しない
struct Conn {
  WiFiClient       plain;
  WiFiClientSecure tls;
  HTTPClient       http;
  bool begin(const String &url) {
    http.setReuse(false);
    http.useHTTP10(true);                       // chunked で来ないように
    http.setTimeout(HTTP_TIMEOUT);
    http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
    http.setUserAgent(String(FW_NAME) + "/" + FW_VERSION);
    if (url.startsWith("https://")) {
      tls.setInsecure();
      tls.setTimeout(HTTP_TIMEOUT);
      return http.begin(tls, url);
    }
    plain.setTimeout(HTTP_TIMEOUT);
    return http.begin(plain, url);
  }
};

// 前回入れても版が変わらなかった版（version.json の version と .bin の中身が食い違っているなど）。
// 自動の確認では入れない（入れる → 再起動 → また古い版 → また入れる、の繰り返しを防ぐ）
long readSkip() {
  File f = LittleFS.open(SKIP_FILE, "r");
  if (!f) return -1;
  const long v = f.readStringUntil('\n').toInt();
  f.close();
  return v;
}

} // namespace

// ============================================================
const char *OtaUpdater::resultName(Result r) {
  switch (r) {
    case Result::UpToDate:      return "LATEST";
    case Result::NewerFound:    return "NEW";
    case Result::Staged:        return "STAGED";
    case Result::Disabled:      return "OFF";
    case Result::NoWifi:        return "NO WIFI";
    case Result::NoRelease:     return "NO RELEASE";
    case Result::HttpError:     return "HTTP NG";
    case Result::BadJson:       return "JSON NG";
    case Result::NoBinForBoard: return "NO BIN";
    case Result::NoSpace:       return "NO SPACE";
    case Result::DownloadError: return "DL NG";
    case Result::VerifyError:   return "MD5 NG";
    case Result::Skipped:       return "SKIP";
  }
  return "?";
}

OtaUpdater::Result OtaUpdater::fail(Result r, const String &m) {
  msg_ = m;
  Con.printf("[ota] NG: %s\n", m.c_str());
  return r;
}

String OtaUpdater::bootCleanup() {
  if (!g_cfg.fsReady()) return "";
  if (LittleFS.exists(FW_FILE)) {                // 書換えが済んだ（か、途中で止めた）ファイル
    LittleFS.remove(FW_FILE);
    Con.println(F("[ota] firmware.bin を消しました"));
  }
  // 書換え指示のファイル（PicoOTA が書き、ブートローダーが済んだら中身を消す）。
  // アプリが動いている = 指示は済んでいる（または無効）ので、ファイルごと消してよい
  if (LittleFS.exists(CMD_FILE)) LittleFS.remove(CMD_FILE);
  String ret;
  File f = LittleFS.open(STATE_FILE, "r");
  if (f) {
    const String line = f.readStringUntil('\n');   // "1000 1001"（更新前 更新先）
    f.close();
    LittleFS.remove(STATE_FILE);
    const int sp = line.indexOf(' ');
    const long from = line.substring(0, sp).toInt(), to = line.substring(sp + 1).toInt();
    if (to == FW_VERSION) {
      ret = "v" + String(from) + " -> v" + String(to);
      Con.printf("[ota] 更新できました: %s\n", ret.c_str());
    } else {
      Con.printf("[ota] 更新されていません（v%ld のはずが v%d で起動）。v%ld は自動では入れません（手動は ota）\n", to, FW_VERSION, to);
      AppConfig::writeAtomic(SKIP_FILE, String(to) + "\n");
      ret = "!v" + String(to) + " NG";
    }
  }
  return ret;
}

OtaUpdater::Result OtaUpdater::check(bool install, bool manual, Progress cb, uint32_t normalWdtMs) {
  msg_ = "";
  if (!manual && !g_cfg.otaEnable()) return fail(Result::Disabled, "ota_enable=0");
  if (!g_net.connected()) return fail(Result::NoWifi, "Wi-Fi がつながっていません");

  String base = g_cfg.otaUrl();
  if (!base.endsWith("/")) base += "/";
  const String jsonUrl = base + "version.json";
  Con.printf("[ota] 確認: %s（今 v%d）\n", jsonUrl.c_str(), FW_VERSION);
  if (cb) cb("CHECK", -1);

  // TLS の接続は止まる（数秒）ので、その間だけウォッチドッグを長くする
  rp2040.wdt_begin(OTA_WDT_MS);
  struct WdtRestore {                              // どこで return しても元に戻す
    uint32_t ms;
    ~WdtRestore() { rp2040.wdt_begin(ms); }
  } restore{normalWdtMs};

  // ---- 1. version.json ----
  std::string js;
  {
    Conn c;
    if (!c.begin(jsonUrl)) return fail(Result::HttpError, "URL が不正: " + jsonUrl);
    const uint32_t t0 = millis();
    const int code = c.http.GET();
    rp2040.wdt_reset();
    if (code != 200) {
      const String e = code < 0 ? c.http.errorToString(code) : "HTTP " + String(code);
      c.http.end();
      if (code == 404) return fail(Result::NoRelease, "version.json がありません（404。Release を作って version.json を添付してください）");
      return fail(Result::HttpError, "version.json を取れません（" + e + "）");
    }
    const String body = c.http.getString();
    c.http.end();
    if (body.length() == 0 || body.length() > JSON_MAX) return fail(Result::BadJson, "version.json の大きさが不正（" + String(body.length()) + " bytes）");
    js = body.c_str();
    Con.printf("[ota] version.json %u bytes（%lu ms）\n", (unsigned)body.length(), (unsigned long)(millis() - t0));
  }

  int32_t ver = 0;
  if (!OtaJson::getInt(js, "version", ver)) return fail(Result::BadJson, "version.json に version（整数）がありません");
  latest_ = ver;
  checkedAt_ = millis() | 1;
  if (ver <= FW_VERSION) {
    msg_ = "最新です（Release v" + String(ver) + " / 本体 v" + String(FW_VERSION) + "）";
    Con.printf("[ota] %s\n", msg_.c_str());
    return Result::UpToDate;
  }

  if (!manual && readSkip() == ver)
    return fail(Result::Skipped, "v" + String(ver) + " は前回入れても版が変わらなかったため自動では入れません（Release を確かめて、手動は ota）");

  // 基板ごとの .bin
  const std::string sfx = (BOARD_REV == 100) ? "" : "_proto";
  std::string bin, md5;
  int32_t size = 0;
  if (!OtaJson::getStr(js, "bin" + sfx, bin))
    return fail(Result::NoBinForBoard, String("version.json にこの基板用の bin") + sfx.c_str() + " がありません");
  if (!OtaJson::isSafeName(bin)) return fail(Result::BadJson, String("bin の名前が不正: ") + bin.c_str());
  if (!OtaJson::getInt(js, "size" + sfx, size) || size < 64 * 1024 || size > 4 * 1024 * 1024)
    return fail(Result::BadJson, String("size") + sfx.c_str() + " が不正");
  if (!OtaJson::getStr(js, "md5" + sfx, md5) || !OtaJson::isMd5(md5))
    return fail(Result::BadJson, String("md5") + sfx.c_str() + " が不正（16進32文字）");

  msg_ = "新しい版 v" + String(ver) + "（" + bin.c_str() + ", " + String(size) + " bytes）";
  Con.printf("[ota] %s\n", msg_.c_str());
  if (!install) return Result::NewerFound;

  // ---- 2. 空き容量（古い firmware.bin があれば消してから測る）----
  if (LittleFS.exists(FW_FILE)) LittleFS.remove(FW_FILE);
  FSInfo fi{};
  if (!LittleFS.info(fi)) return fail(Result::NoSpace, "FS が使えません");
  const size_t freeB = fi.totalBytes - fi.usedBytes;
  if ((size_t)size + FS_MARGIN > freeB)
    return fail(Result::NoSpace, "FS の空きが足りません（空き " + String((uint32_t)freeB) + " / 必要 " + String((uint32_t)(size + FS_MARGIN)) + "）");

  // ---- 3. ダウンロードしながら firmware.bin に書く ----
  const String binUrl = base + bin.c_str();
  Con.printf("[ota] ダウンロード: %s\n", binUrl.c_str());
  if (cb) cb("DOWNLOAD", 0);
  Conn c;
  if (!c.begin(binUrl)) return fail(Result::HttpError, "URL が不正: " + binUrl);
  const int code = c.http.GET();
  rp2040.wdt_reset();
  if (code != 200) {
    const String e = code < 0 ? c.http.errorToString(code) : "HTTP " + String(code);
    c.http.end();
    return fail(Result::HttpError, bin.c_str() + String(" を取れません（") + e + "）");
  }
  const int len = c.http.getSize();
  Con.printf("[ota] HTTP %d  Content-Length %d\n", code, len);
  if (len != size) {
    c.http.end();
    return fail(Result::DownloadError, "大きさが version.json と違います（" + String(len) + " / " + String(size) + "）");
  }
  if (!Update.begin(size, U_FLASH)) {
    c.http.end();
    return fail(Result::NoSpace, "Update.begin 失敗（エラー " + String(Update.getError()) + "）");
  }
  Update.setMD5(md5.c_str());
  Con.println(F("[ota] firmware.bin に書き込み開始"));

  WiFiClient *s = c.http.getStreamPtr();
  static uint8_t buf[2048];
  int32_t got = 0;
  int lastPct = -1;
  uint32_t lastData = millis(), lastLog = millis();
  uint32_t tRead = 0, tWrite = 0;                 // 受信・書込みにかかった時間（遅いときの切分け用）
  const uint32_t t0 = millis();
  while (got < size) {
    rp2040.wdt_reset();
    const int av = s ? s->available() : 0;
    if (av > 0) {
      const size_t want = min((size_t)av, min(sizeof(buf), (size_t)(size - got)));
      uint32_t t = millis();
      const int n = s->read(buf, want);           // まとめて読む（readBytes は1文字ずつ読む）
      tRead += millis() - t;
      if (n <= 0) { delay(1); continue; }
      t = millis();
      const size_t w = Update.write(buf, (size_t)n);
      tWrite += millis() - t;
      if (w != (size_t)n) {
        Update.end(true);
        c.http.end();
        LittleFS.remove(FW_FILE);
        return fail(Result::DownloadError, "firmware.bin への書込み失敗（エラー " + String(Update.getError()) + "）");
      }
      got += n;
      lastData = millis();
      const int pct = (int)((int64_t)got * 100 / size);
      if (pct / 5 != lastPct / 5) {               // 5% ごとに知らせる
        lastPct = pct;
        if (cb) cb("DOWNLOAD", pct);
      }
    } else {
      if (!s || (!s->connected() && s->available() <= 0) || millis() - lastData > STALL_MS) {
        Update.end(true);
        c.http.end();
        LittleFS.remove(FW_FILE);
        return fail(Result::DownloadError, "途中で切れました（" + String(got) + " / " + String(size) + " bytes, "
                    + (s && s->connected() ? "20秒 受信なし" : "相手が切断") + "）");
      }
      delay(2);
    }
    if (millis() - lastLog >= 3000) {             // 3秒ごとに進み具合（止まったときの切分け用）
      lastLog = millis();
      Con.printf("[ota] %ld / %ld bytes (%d%%)  受信 %lums 書込 %lums\n", (long)got, (long)size,
                 (int)((int64_t)got * 100 / size), (unsigned long)tRead, (unsigned long)tWrite);
    }
  }
  c.http.end();
  Con.printf("[ota] 受信 %ld bytes（%lu 秒。受信 %lums 書込 %lums）\n", (long)got, (unsigned long)((millis() - t0) / 1000),
             (unsigned long)tRead, (unsigned long)tWrite);

  // ---- 4. MD5 を確かめて、書換え指示を書く ----
  if (cb) cb("VERIFY", 100);
  if (!Update.end()) {
    const uint8_t e = Update.getError();
    LittleFS.remove(FW_FILE);
    if (e == UPDATE_ERROR_MD5) return fail(Result::VerifyError, "MD5 が合いません（ダウンロードが壊れた / version.json の md5 違い）");
    return fail(Result::VerifyError, "Update.end 失敗（エラー " + String(e) + "）");
  }
  AppConfig::writeAtomic(STATE_FILE, String(FW_VERSION) + " " + String(ver) + "\n");
  if (LittleFS.exists(SKIP_FILE)) LittleFS.remove(SKIP_FILE);
  msg_ = "v" + String(ver) + " を保存しました。再起動で書き換えます";
  Con.printf("[ota] %s\n", msg_.c_str());
  return Result::Staged;
}
