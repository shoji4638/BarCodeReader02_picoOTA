// ============================================================
//  Health.cpp  ―  Health.h 参照
// ============================================================
#include "Health.h"
#include "ConOut.h"
#include "AppConfig.h"
#include "Version.h"
#include <LittleFS.h>
#include <hardware/structs/watchdog.h>
#include <pico/time.h>

namespace {

constexpr uint32_t MAGIC_ALIVE = 0xB0C0A11Eu;
constexpr uint32_t MAGIC_CLEAN = 0xB0C0C1EAu;
constexpr uint32_t CHECK_KEY   = 0x5A3C96E1u;
constexpr const char *BOOTLOG  = "/bootlog.txt";
constexpr const char *COUNTS   = "/health.txt";
constexpr uint8_t  BOOTLOG_KEEP = 30;

// 自分で再起動するときの理由（scratch には番号で残す）
const char *const REASONS[] = {
  "other", "console", "Set_REBOOT", "Set_BT_UNPAIR", "bt unpair", "SW5 long press", "OTA",
  "Wi-Fi 10分つながらない", "wdt test",
};
constexpr uint8_t REASON_N = sizeof(REASONS) / sizeof(REASONS[0]);

const char *const PHASES[] = {
  "-", "setup", "setup FS", "setup WiFi", "setup OTA", "setup BT",
  "Console", "Buttons", "Net", "Remote", "Scanner", "Bt", "Sender", "Ui", "Ota", "Idle",
};
static_assert(sizeof(PHASES) / sizeof(PHASES[0]) == (size_t)Phase::Count, "PHASES と Phase の数を合わせる");

String   s_last = "?";
bool     s_wdt = false;
uint32_t s_boot = 0, s_wdtCount = 0;
Phase    s_phase = Phase::None;
uint32_t s_phaseAt = 0;                     // micros()
uint32_t s_phaseMax[(uint8_t)Phase::Count] = {};
uint32_t s_loopAt = 0, s_loopMax = 0, s_winMax = 0;
bool     s_loopHadOta = false;
uint32_t s_secAt = 0;
uint32_t s_heap = 0, s_heapMin = 0xFFFFFFFF;

inline void writeScratch(uint32_t s0, uint32_t s1, uint32_t s2) {
  watchdog_hw->scratch[0] = s0;
  watchdog_hw->scratch[1] = s1;
  watchdog_hw->scratch[2] = s2;
  watchdog_hw->scratch[3] = s0 ^ s1 ^ s2 ^ CHECK_KEY;
}

void sampleHeap() {
  s_heap = (uint32_t)rp2040.getFreeHeap();
  if (s_heap < s_heapMin) s_heapMin = s_heap;
}

// /health.txt: "boots=12 wdt=1"
void readCounts(uint32_t &boots, uint32_t &wdt) {
  boots = wdt = 0;
  File f = LittleFS.open(COUNTS, "r");
  if (!f) return;
  const String l = f.readStringUntil('\n');
  f.close();
  const int b = l.indexOf("boots="), w = l.indexOf("wdt=");
  if (b >= 0) boots = (uint32_t)l.substring(b + 6).toInt();
  if (w >= 0) wdt = (uint32_t)l.substring(w + 4).toInt();
}

} // namespace

namespace Health {

String uptimeText(uint64_t sec) {
  const uint32_t d = (uint32_t)(sec / 86400), h = (uint32_t)(sec / 3600 % 24), m = (uint32_t)(sec / 60 % 60);
  char b[24];
  if (d) snprintf(b, sizeof(b), "%lud%02luh%02lum", (unsigned long)d, (unsigned long)h, (unsigned long)m);
  else   snprintf(b, sizeof(b), "%luh%02lum%02lus", (unsigned long)h, (unsigned long)m, (unsigned long)(sec % 60));
  return String(b);
}

void captureAtBoot() {
  const uint32_t s0 = watchdog_hw->scratch[0], s1 = watchdog_hw->scratch[1],
                 s2 = watchdog_hw->scratch[2], s3 = watchdog_hw->scratch[3];
  const bool valid = (s3 == (s0 ^ s1 ^ s2 ^ CHECK_KEY));
  const RP2040::resetReason_t rr = rp2040.getResetReason();
  if (valid && s0 == MAGIC_ALIVE) {
    // 自分で再起動していない。ウォッチドッグ（または固まって外から止められた）
    const char *ph = s1 < (uint32_t)Phase::Count ? PHASES[s1] : "?";
    // チップの記録（getResetReason, RP2350 では「未検証」とされている）が WDT でなくても、
    // ALIVE が残るのはウォッチドッグかデバッガによる再起動だけなので WDT として数える
    s_wdt = true;
    s_last = String("WDT in ") + ph + " (up " + uptimeText(s2) + (rr == RP2040::WDT_RESET ? ")" : ", chip=" + String((int)rr) + ")");
  } else if (valid && s0 == MAGIC_CLEAN) {
    s_last = String("REBOOT ") + (s1 < REASON_N ? REASONS[s1] : "other") + " (up " + uptimeText(s2) + ")";
  } else {
    switch (rr) {
      case RP2040::PWRON_RESET:    s_last = "POWER ON"; break;
      case RP2040::RUN_PIN_RESET:  s_last = "RUN PIN";  break;
      case RP2040::BROWNOUT_RESET: s_last = "BROWNOUT"; break;
      case RP2040::GLITCH_RESET:   s_last = "GLITCH";   break;
      case RP2040::WDT_RESET:      s_last = "WDT (no record)"; s_wdt = true; break;
      case RP2040::SOFT_RESET:     s_last = "SOFT RESET"; break;
      case RP2040::DEBUG_RESET:    s_last = "DEBUG";    break;
      default:                     s_last = "UNKNOWN";  break;
    }
  }
  writeScratch(MAGIC_ALIVE, (uint32_t)Phase::SetupEarly, 0);
  s_phase = Phase::SetupEarly;
  s_phaseAt = s_loopAt = micros();
  sampleHeap();
}

void logBoot() {
  if (!g_cfg.fsReady()) { Con.printf("[health] 前回: %s（FS なしのため記録しない）\n", s_last.c_str()); return; }
  uint32_t boots, wdt;
  readCounts(boots, wdt);
  s_boot = boots + 1;
  s_wdtCount = wdt + (s_wdt ? 1 : 0);
  AppConfig::writeAtomic(COUNTS, "boots=" + String(s_boot) + " wdt=" + String(s_wdtCount) + "\n");

  // 直近 BOOTLOG_KEEP 行だけ残す
  String lines[BOOTLOG_KEEP];
  uint8_t n = 0;
  File f = LittleFS.open(BOOTLOG, "r");
  if (f) {
    while (f.available()) {
      String l = f.readStringUntil('\n');
      if (!l.length()) continue;
      if (n == BOOTLOG_KEEP) { for (uint8_t i = 1; i < BOOTLOG_KEEP; i++) lines[i - 1] = lines[i]; n--; }
      lines[n++] = l;
    }
    f.close();
  }
  if (n == BOOTLOG_KEEP) { for (uint8_t i = 1; i < BOOTLOG_KEEP; i++) lines[i - 1] = lines[i]; n--; }
  lines[n++] = "#" + String(s_boot) + " v" + String(FW_VERSION) + " " + s_last;
  String out;
  for (uint8_t i = 0; i < n; i++) out += lines[i] + "\n";
  AppConfig::writeAtomic(BOOTLOG, out);
  Con.printf("[health] 起動 #%lu  前回: %s  （累計 WDT %lu 回。履歴は cat /bootlog.txt）\n",
             (unsigned long)s_boot, s_last.c_str(), (unsigned long)s_wdtCount);
}

void phase(Phase p) {
  const uint32_t now = micros();
  const uint32_t el = now - s_phaseAt;
  if (el > s_phaseMax[(uint8_t)s_phase]) s_phaseMax[(uint8_t)s_phase] = el;
  if (p == Phase::Ota) s_loopHadOta = true;
  s_phase = p;
  s_phaseAt = now;
  watchdog_hw->scratch[1] = (uint32_t)p;
  watchdog_hw->scratch[3] = watchdog_hw->scratch[0] ^ (uint32_t)p ^ watchdog_hw->scratch[2] ^ CHECK_KEY;
}

void setupDone() {
  phase(Phase::Idle);
  s_loopAt = micros();          // 1回目の loop に起動処理の時間を含めない
}

void loopEnd() {
  phase(Phase::Idle);
  const uint32_t now = micros();
  const uint32_t el = now - s_loopAt;
  s_loopAt = now;
  if (!s_loopHadOta) {
    if (el > s_loopMax) s_loopMax = el;
    if (el > s_winMax) s_winMax = el;
  }
  s_loopHadOta = false;
  if (millis() - s_secAt >= 1000) {
    s_secAt = millis();
    writeScratch(MAGIC_ALIVE, (uint32_t)Phase::Idle, (uint32_t)uptimeSec());
    sampleHeap();
  }
}

void markReboot(const char *why) {
  uint8_t code = 0;
  for (uint8_t i = 1; i < REASON_N; i++) if (!strcmp(why, REASONS[i])) { code = i; break; }
  writeScratch(MAGIC_CLEAN, code, (uint32_t)uptimeSec());
}

const String &lastBoot() { return s_last; }
bool     lastWasWdt() { return s_wdt; }
uint32_t bootNo() { return s_boot; }
uint32_t wdtCount() { return s_wdtCount; }
uint64_t uptimeSec() { return time_us_64() / 1000000ULL; }
uint32_t freeHeap() { return s_heap; }
uint32_t minFreeHeap() { return s_heapMin; }
uint32_t loopMaxUs() { return s_loopMax; }
uint32_t takeWindowMaxUs() { const uint32_t v = s_winMax; s_winMax = 0; return v; }
const char *phaseName(Phase p) { return (uint8_t)p < (uint8_t)Phase::Count ? PHASES[(uint8_t)p] : "?"; }
uint32_t phaseMaxUs(Phase p) { return (uint8_t)p < (uint8_t)Phase::Count ? s_phaseMax[(uint8_t)p] : 0; }

} // namespace Health
