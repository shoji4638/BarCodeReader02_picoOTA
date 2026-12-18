// ============================================================
//  BarCodeReader02.ino  ―  バーコードリーダー（Raspberry Pi Pico 2 W / Arduino 版）
// ------------------------------------------------------------
//  仕様書   : docs/SPEC_Arduino_BarCodeReader02.md
//  変更履歴 : CHANGELOG.md
//
//  【開発ステップ1】骨組み・LCD・LED
//  【開発ステップ2】LittleFS の設定ファイル（/config.txt, /wifi.txt）と USB シリアルコンソール
//    ・起動時に FS をマウントして設定を読む（無ければ既定値で作る）
//    ・USB シリアル（115200bps）のコンソールで設定を見る・変える（help で一覧）
//    ・押しボタン（基板 V1.00）
//        SW2=情報ページ（もう一度押すと戻る）  SW3=BT テスト（ステップ7で実装）
//        SW4=明るさ 100→70→40→20%（保存する）  SW5=長押し（1.5秒）で再起動
//  【開発ステップ3】Wi-Fi（NetManager）
//    ・登録済み AP の中で電波が一番強いものにつなぐ。切れたら 5→10→30→60秒の間隔でつなぎ直す
//    ・ステータス行に電波の強さ（5秒ごと）、LED1（緑）で接続状態、10分つながらなければ再起動
//  【開発ステップ4】バーコードリーダー（Serial1）と設定コード
//    ・リーダーから1件ずつ受け取り（CR/LF か 50ms の途切れで区切る）、コード欄に表示する
//    ・Set_～ / WIFI: は設定コードとして処理（サーバーへは送らない）。結果を緑/赤で3秒表示
//    ・通常のコードは表示だけ（サーバー送信はステップ5）。コンソールの scan <text> でも試せる
//  【開発ステップ5】サーバーへの送信（Sender, 仕様書 6章）
//    ・"<コード>_<工程>\n" を TCP で送り、返信 8/9/E2/E1/E9 を結果欄に色で表示
//    ・返信待ちの間も止まらない。次に読んだコードは待ち行列（8件）に入り、終わり次第送る
//  【開発ステップ7】Bluetooth キーボードで PC のブラウザを更新（BtKeyboard, 仕様書 10章）
//    ・名前 BCR_<BTアドレス下6桁>_<工程>。登録できたら（8/9/E2）工程の画面を開き直す
//      4x → line_detail.php?line=4x、5x → line_exit.php?line=4x（bt_refresh_key=url。f5 / ctrl_r も可）
//    ・SW3 / Set_BT_TEST で1回送る、Set_BT_UNPAIR でペアリング消去、基板 LED（Pico）で接続状態
//    ・デモ表示はコンソールの demo on で見られる
//
//  【ボード設定（Arduino IDE → ツール）】
//    ボード              : Raspberry Pi Pico 2W（arduino-pico / Earle F. Philhower 版）
//    Flash Size          : 4MB (Sketch: 2MB, FS: 2MB)
//    IP/Bluetooth Stack  : IPv4 + Bluetooth
//  【ライブラリ】Adafruit GFX Library, Adafruit ILI9341（Adafruit BusIO も一緒に入る）
// ============================================================
#include <LittleFS.h>
#include "Version.h"
#include "Pins.h"
#include "Leds.h"
#include "Ui.h"
#include "Buttons.h"
#include "AppConfig.h"
#include "Console.h"
#include "NetManager.h"
#include "Scanner.h"
#include "SettingCode.h"
#include "Sender.h"
#include "BtKeyboard.h"
#include "ConOut.h"
#include "RemoteConsole.h"
#include "OtaUpdater.h"
#include "Health.h"
#include <WiFi.h>

// ---- 状態遷移（仕様書 7.2）。ステップ2では Boot → LoadConfig → Ready を使う ----
enum class AppState : uint8_t { Boot, LoadConfig, NetConnect, OtaCheck, Updating, Ready, Process };
static AppState g_state = AppState::Boot;

static Leds    g_leds;
static Buttons g_btns;

// 関数宣言（Arduino IDE の自動生成に頼らず明示する。static 関数の自動生成は環境によって誤るため）
static void printBanner();
static void demoShow(uint8_t step);
static void handleButtons();
static void stepBacklight();
static void showInfoPage();
static void refreshMain();
static void refreshStatusOnly();
static void updateWifiLed();
static void applyConfig(uint8_t mask);
static bool appCommand(const String &cmd, const String &args);
static void rebootNow(const char *why);
static void processScan(const String &code);
static void demoStop();
static void handleSendDone();
static void btTest();
static void updateBtLed();
static void runOta(bool install, bool manual);

// ---- デモ表示（画面の確認用。コンソールの demo on/off/next で操作） ----
static bool     g_demo     = false;
static uint8_t  g_demoStep = 0;
static uint32_t g_demoAt   = 0;
constexpr uint8_t  DEMO_STEPS       = 6;
constexpr uint32_t DEMO_INTERVAL_MS = 3000;
constexpr uint32_t WDT_TIMEOUT_MS   = 8000;    // loop() が 8秒止まったら再起動（仕様書 7.4）
constexpr uint32_t INFO_PAGE_MS     = 20000;   // 情報ページは 20秒で運用画面へ戻る
constexpr uint32_t BOOT_WIFI_WAIT_MS = 30000;  // 起動時に Wi-Fi を待つ上限（仕様書 7.2）
constexpr uint32_t SET_RESULT_MS    = 3000;    // 設定コードの結果を表示する時間
static bool     g_readyPending = false;       // true：g_readyAt から SET_RESULT_MS 後に結果欄を READY に戻す
static uint32_t g_readyAt = 0;                // （millis() の桁あふれ 49.7日でも正しく動くよう、引き算で比べる）
static uint32_t g_pageAt = 0;
// OTA の依頼（設定コード・コンソールから）。送信中でないときに loop() で行う
enum class OtaReq : uint8_t { None, Check, Install };
static OtaReq   g_otaReq = OtaReq::None;

static void printBanner() {
  Con.println();
  Con.println(F("========================================"));
  Con.printf("%s  Arduino v%d %s\n", FW_NAME, FW_VERSION, FW_STAGE);
  Con.printf("build: %s %s  board: %s\n", __DATE__, __TIME__, BOARD_REV == 100 ? "V1.00" : "PROTO");
  Con.println(F("========================================"));
}

// ---- 運用画面を「今の本当の状態」で描く ----------------------------
static StatusView realStatus() {
  StatusView st;
  st.process = g_cfg.processCode();
  switch (g_net.state()) {
    case NetState::NoConfig:  st.wifi = WifiView::Off; break;
    case NetState::Connected: st.wifi = WifiView::Connected; st.rssi = g_net.rssi(); break;
    default:                  st.wifi = WifiView::Connecting; break;
  }
  switch (g_bt.state()) {
    case BtState::Off:       st.bt = BtView::Off; break;
    case BtState::Waiting:   st.bt = BtView::Waiting; break;
    case BtState::Connected: st.bt = BtView::Connected; break;
  }
  return st;
}

static String infoLine1() { return "SV " + g_cfg.serverHost() + ":" + String(g_cfg.serverPort()); }
static String infoLine2() {
  switch (g_net.state()) {
    case NetState::NoConfig:  return "AP (no wifi)";
    case NetState::Connected: return "AP " + g_net.ssid();
    case NetState::Scanning:  return "AP scanning...";
    case NetState::Joining:
    case NetState::WaitIp:    return "AP > " + g_net.ssid();
    case NetState::Backoff:   return "AP retry " + String((g_net.backoffLeftMs() + 999) / 1000) + "s";
  }
  return "";
}

// LED1（緑）：消灯=未設定 / 点灯=接続済み / 点滅(2Hz)=接続中・再接続待ち
static void updateWifiLed() {
  static NetState last = NetState::Backoff;
  static bool first = true;
  if (!first && last == g_net.state()) return;
  first = false;
  last = g_net.state();
  if (g_demo) return;
  switch (last) {
    case NetState::NoConfig:  g_leds.set(LedId::Wifi, false); break;
    case NetState::Connected: g_leds.set(LedId::Wifi, true);  break;
    default:                  g_leds.blink(LedId::Wifi, 500); break;
  }
}

// 状態行と補助情報だけ更新（情報ページ表示中は内容だけ覚える）
static void refreshStatusOnly() {
  Ui::setStatus(realStatus());
  Ui::setInfo(infoLine1(), infoLine2());
}

static void refreshMain() {
  Ui::setStatus(realStatus());
  Ui::setInfo(infoLine1(), infoLine2());
  if (Ui::pageActive()) Ui::mainScreen();
}

// 設定が変わったときの反映（mask は CfgGroup のビット。Console からも呼ばれる）
static void applyConfig(uint8_t mask) {
  if (mask & CG_UI) Ui::setBacklight(g_cfg.lcdBacklight());
  if (mask & CG_REMOTE) RemoteConsole::applyConfig();
  if (g_demo) { if (mask & CG_WIFI) g_net.onListChanged(); return; }   // デモ中は画面を書き換えない（demo off で戻る）
  if (mask & CG_WIFI) g_net.onListChanged();   // AP 一覧が変わった
  // BT の名前（工程から作る）・有効/無効・方式は起動時に決まる
  if (g_bt.started() && !g_cfg.btName().length() && (mask & CG_UI) && BtKeyboard::autoName() != g_bt.name())
    Con.println("[bt] BT の名前は再起動後に " + BtKeyboard::autoName() + " になります");
  if ((mask & CG_BT) && (g_cfg.btEnable() != g_bt.started() || (g_bt.started() && g_cfg.btName().length() && g_cfg.btName() != g_bt.name())))
    Con.println(F("[bt] BT の有効/無効・名前・方式の変更は再起動後に反映されます"));
  if (mask & (CG_UI | CG_SERVER | CG_WIFI)) refreshMain();
}

// ---- 情報ページ（SW2 / コンソール info） ----------------------------
static void showInfoPage() {
  FSInfo fi{};
  const bool fsOk = g_cfg.fsReady() && LittleFS.info(fi);
  const uint32_t up = (uint32_t)Health::uptimeSec();
  String l[11];
  uint8_t n = 0;
  l[n++] = String("FW   v") + FW_VERSION + " " + FW_STAGE;
  l[n++] = String("Board ") + (BOARD_REV == 100 ? "V1.00" : "PROTO") + "  L" + g_cfg.processCode();
  l[n++] = "SV   " + g_cfg.serverHost() + ":" + g_cfg.serverPort();
  l[n++] = "Send " + String(g_sender.sent()) + " ok " + String(g_sender.okCount()) + " ng " + String(g_sender.ngCount());
  l[n++] = "WiFi " + String(NetManager::stateName(g_net.state())) + " (" + g_cfg.wifiCount() + " AP)";
  if (g_net.connected())
    l[n++] = " " + g_net.ssid() + " " + g_net.rssi() + "dBm ch" + g_net.channel();
  else
    l[n++] = " " + (g_net.lastError().length() ? g_net.lastError() : String("-"));
  l[n++] = "IP   " + (g_net.connected() ? WiFi.localIP().toString() : String("-"))
           + (RemoteConsole::listening() ? " R" + String(RemoteConsole::port()) + (RemoteConsole::peer().length() ? "*" : "") : String(""));
  l[n++] = !g_bt.started() ? String("BT   off")
           : "BT   " + g_bt.name() + (g_bt.state() == BtState::Connected ? " CONN" : " WAIT");
  l[n++] = String("OTA ") + (g_cfg.otaEnable() ? "on" : "off")
           + (g_ota.latestVersion() >= 0 ? "(R" + String(g_ota.latestVersion()) + ")" : String(""))
           + " Set " + (g_cfg.settingCodeEnable() ? "on" : "off") + " LCD" + g_cfg.lcdBacklight() + "%";
  l[n++] = (fsOk ? "FS " + String((uint32_t)(fi.usedBytes / 1024)) + "/" + String((uint32_t)(fi.totalBytes / 1024)) + "K"
                 : String("FS NG"))
           + " Up " + String(up / 3600) + "h" + String(up / 60 % 60) + "m";
  l[n++] = "Scan " + String(g_scanner.received()) + " drop " + String(g_scanner.dropped())
           + "  Boot#" + String(Health::bootNo()) + " WDT" + String(Health::wdtCount());
  Ui::infoPage("INFO          SW2: back", l, n);
  g_pageAt = millis();
}

// ---- デモ表示：運用画面の色・LED の動きを確かめる -------------------
static void demoShow(uint8_t step) {
  StatusView st;
  st.process = g_cfg.processCode();
  switch (step) {
    case 0:   // 製番 OK
      st.wifi = WifiView::Connected; st.rssi = -48; st.bt = BtView::Connected;
      Ui::setCode("10398538_0");
      Ui::setResult(ResultKind::Ok, "OK SEIBAN 312ms");
      g_leds.set(LedId::Wifi, true);
      g_leds.pulse(LedId::Code, 300);
      g_leds.pulse(LedId::Net, 600);
      g_leds.set(LedId::Bt, true);
      break;
    case 1:   // 作業者 OK
      st.wifi = WifiView::Connected; st.rssi = -58; st.bt = BtView::Connected;
      Ui::setCode("123456_ABCD");
      Ui::setResult(ResultKind::Ok, "OK 128ms");
      g_leds.pulse(LedId::Code, 300);
      g_leds.pulse(LedId::Net, 400);
      break;
    case 2:   // 受注なし（E2）。BT は接続待ち
      st.wifi = WifiView::Connected; st.rssi = -66; st.bt = BtView::Waiting;
      Ui::setCode("10403230_0");
      Ui::setResult(ResultKind::Warn, "NO ORDER");
      g_leds.pulse(LedId::Code, 300);
      g_leds.pulse(LedId::Net, 1500);
      g_leds.blink(LedId::Bt, 1000);
      break;
    case 3:   // 接続失敗。Wi-Fi 再接続中
      st.wifi = WifiView::Connecting; st.bt = BtView::Waiting;
      Ui::setCode("019_Break_end");
      Ui::setResult(ResultKind::Ng, "NG CONNECT");
      g_leds.blink(LedId::Wifi, 500);
      g_leds.pulse(LedId::Error, 3000);
      break;
    case 4:   // 設定コード
      st.wifi = WifiView::Connected; st.rssi = -75; st.bt = BtView::Off;
      Ui::setCode("Set_PROCESS_42");
      Ui::setResult(ResultKind::Info, "SET PROCESS=42");
      g_leds.set(LedId::Wifi, true);
      g_leds.set(LedId::Bt, false);
      break;
    case 5:   // 長いコードの折返し（17文字 × 3行）と長い結果文字列
      st.wifi = WifiView::Off; st.bt = BtView::Off;
      Ui::setCode("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz");
      Ui::setResult(ResultKind::Ng, "NG SERVER E9 (long text)");
      g_leds.set(LedId::Wifi, false);
      g_leds.blinkFor(LedId::Error, 1000, 3000);
      break;
  }
  Ui::setStatus(st);
  Ui::setInfo(infoLine1(), "DEMO step " + String(step));
  Con.printf("demo step %u\n", step);
}

static void demoStop() {
  g_demo = false;
  for (uint8_t i = 0; i < (uint8_t)LedId::Count; i++) g_leds.set((LedId)i, false);
  if (g_net.connected()) g_leds.set(LedId::Wifi, true);
  else if (g_net.state() != NetState::NoConfig) g_leds.blink(LedId::Wifi, 500);
  Ui::setCode("");
  Ui::setResult(ResultKind::Info, "READY");
  refreshMain();
}

// ---- 本体側のコンソールコマンド（Console から呼ばれる） ---------------
static void printStat(bool machine);

static bool appCommand(const String &cmd, const String &args) {
  if (cmd == "stat") { printStat(args == "raw"); return true; }
  if (cmd == "wdt") {
    if (args != "test yes") { Con.println(F("ウォッチドッグの試験（わざと固まって 8秒後に再起動）: wdt test yes")); return true; }
    Con.println(F("わざと固まります。8秒後にウォッチドッグで再起動 → 起動時に「WDT in Console」と出れば正常"));
    Con.flush();
    while (true) { __asm__ volatile("nop"); }       // wdt_reset を呼ばない（volatile なので最適化で消えない）
  }
  if (cmd == "ota") {
    if (args == "status") {
      Con.printf("本体 v%d  ota_enable=%d  url=%s\n", FW_VERSION, g_cfg.otaEnable() ? 1 : 0, g_cfg.otaUrl().c_str());
      if (g_ota.lastCheckAt())
        Con.printf("前回 %lus 前: %s\n", (unsigned long)((millis() - g_ota.lastCheckAt()) / 1000), g_ota.lastMessage().c_str());
      else
        Con.println(F("まだ確認していません（ota check）"));
      return true;
    }
    if (args.length() && args != "check") { Con.println(F("使い方: ota（入れて再起動） | ota check（確認だけ） | ota status")); return true; }
    g_otaReq = (args == "check") ? OtaReq::Check : OtaReq::Install;
    if (g_sender.busy()) Con.println(F("送信が終わったら行います"));
    return true;
  }
  if (cmd == "info") {
    showInfoPage();
    Con.println(F("情報ページを表示（SW2 か info でもう一度 → 戻る）"));
    return true;
  }
  if (cmd == "back") { refreshMain(); return true; }
  if (cmd == "demo") {
    if (args == "on" || args == "") {
      g_demo = true;
      if (Ui::pageActive()) Ui::mainScreen();
      demoShow(g_demoStep);
      g_demoAt = millis();
    } else if (args == "off") {
      demoStop();
    } else if (args == "next") {
      if (Ui::pageActive()) Ui::mainScreen();
      g_demoStep = (g_demoStep + 1) % DEMO_STEPS;
      demoShow(g_demoStep);
      g_demoAt = millis();
    } else {
      Con.println(F("使い方: demo on|off|next"));
    }
    Con.printf("demo %s\n", g_demo ? "on" : "off");
    return true;
  }
  if (cmd == "led") { rp2040.wdt_reset(); g_leds.selfTest(); return true; }
  if (cmd == "lcd") {
    rp2040.wdt_reset();
    Ui::colorTest();
    Ui::mainScreen();
    return true;
  }
  if (cmd == "bl") {
    const long v = args.toInt();
    if (v < 10 || v > 100) { Con.println(F("使い方: bl <10-100>（保存は set lcd_backlight）")); return true; }
    Ui::setBacklight((uint8_t)v);
    Con.printf("backlight %ld%%（一時的）\n", v);
    return true;
  }
  if (cmd == "reboot") { rebootNow("console"); return true; }
  if (cmd == "bt") {
    if (args == "test") { btTest(); Con.println(g_bt.lastResult()); return true; }
    if (args == "unpair yes") { g_bt.unpairAll(); rebootNow("bt unpair"); return true; }
    if (args == "unpair") { Con.println(F("ペアリング情報を消して再起動するときは: bt unpair yes")); return true; }
    Con.printf("state   : %s\n", !g_bt.started() ? "OFF (bt_enable=0)" : g_bt.state() == BtState::Connected ? "CONNECTED" : "WAITING (ペアリング待ち)");
    Con.printf("name    : %s（今の設定なら %s）\n", g_bt.started() ? g_bt.name().c_str() : "-",
                  (g_cfg.btName().length() ? g_cfg.btName() : BtKeyboard::autoName()).c_str());
    Con.printf("address : %s\n", g_bt.address().c_str());
    Con.printf("type    : %s  key=%s  layout=%s  on=%s  delay=%lums\n", g_cfg.btClassic() ? "classic" : "ble",
                  g_cfg.get(CfgKey::BtRefreshKey).c_str(), g_cfg.get(CfgKey::BtKbdLayout).c_str(),
                  g_cfg.get(CfgKey::BtRefreshOn).c_str(), (unsigned long)g_cfg.btRefreshDelayMs());
    const String url = BtKeyboard::refreshUrl();
    Con.printf("page    : %s\n", url.length() ? url.c_str() : "（この工程は画面なし → F5）");
    if (g_bt.lastResult().length()) Con.printf("last    : %s\n", g_bt.lastResult().c_str());
    Con.println(F("bt test … 1回送る / bt unpair yes … ペアリング消去して再起動"));
    return true;
  }
  return false;
}

static void rebootNow(const char *why) {
  Con.printf("reboot (%s)\n", why);
  Health::markReboot(why);                         // 「自分で再起動した」印（次の起動で WDT と区別する）
  Ui::mainScreen();
  Ui::setResult(ResultKind::Info, "REBOOT...");
  g_leds.allOff();
  Con.flush();
  RemoteConsole::close("再起動");
  // AP に「切断」を伝えてから再起動する。伝えないと AP は古い接続が残っていると思い、
  // 再起動後の最初の接続を DHCP の途中で切ることがある（OTA 後の起動で見られた link lost while DHCP）
  if (WiFi.status() == WL_CONNECTED) WiFi.disconnect();
  delay(300);
  rp2040.reboot();
}

// ---- 1件の読取処理（仕様書 7.3。ステップ4はサーバー送信なし） ----------
static void processScan(const String &code) {
  const String shown = SettingCode::maskForDisplay(code);   // WIFI: のパスワードは出さない
  Con.printf("[scan] %s (%u 文字)\n", shown.c_str(), (unsigned)code.length());
  if (g_demo) demoStop();
  if (Ui::pageActive()) Ui::mainScreen();
  g_state = AppState::Process;
  g_leds.pulse(LedId::Code, 300);
  Ui::setCode(shown);

  const SettingCode::Result r = SettingCode::handle(code);
  if (r.handled) {
    // ---- 設定コード：サーバーへは送らない ----
    Con.printf("[set] %s %s\n", r.ok ? "OK" : "NG", r.detail.c_str());
    if (!r.ok) g_leds.pulse(LedId::Error, 3000);
    if (r.mask) applyConfig(r.mask);
    String msg = r.message;
    ResultKind kind = r.ok ? ResultKind::Ok : ResultKind::Ng;
    switch (r.action) {
      case SettingCode::Action::ShowInfo: showInfoPage(); break;
      case SettingCode::Action::Reboot:   Ui::setResult(ResultKind::Ok, msg); delay(500); rebootNow("Set_REBOOT"); break;
      case SettingCode::Action::BtTest:   btTest(); msg = ""; break;
      case SettingCode::Action::BtUnpair:
        g_bt.unpairAll();
        Ui::setResult(ResultKind::Ok, msg);
        delay(500);
        rebootNow("Set_BT_UNPAIR");      // BT を作り直すため再起動
        break;
      case SettingCode::Action::OtaCheck: g_otaReq = OtaReq::Install; kind = ResultKind::Info; break;
      default: break;
    }
    if (msg.length()) Ui::setResult(kind, msg);
    g_readyAt = millis();
    g_readyPending = true;
  } else {
    // ---- 通常のコード：サーバーへ送る。返信は loop() で待つ ----
    g_readyPending = false;
    Ui::setResult(ResultKind::Info, "SENDING...");
    g_leds.set(LedId::Net, true);
    g_sender.start(code);
    if (g_sender.done()) handleSendDone();      // Wi-Fi なし・接続失敗はすぐ終わる
    return;                                     // AppState::Process のまま
  }
  g_state = AppState::Ready;
}

// 送信が終わったとき：結果を表示する（仕様書 6章「応答と表示」）
static void handleSendDone() {
  g_sender.clearDone();
  g_leds.set(LedId::Net, false);
  const SendResult r = g_sender.result();
  const String ms = " " + String(g_sender.elapsedMs()) + "ms";
  switch (r) {
    case SendResult::Seiban:  Ui::setResult(ResultKind::Ok,   "OK SEIBAN" + ms); break;
    case SendResult::Ok:      Ui::setResult(ResultKind::Ok,   "OK" + ms);        break;
    case SendResult::NoOrder: Ui::setResult(ResultKind::Warn, "NO ORDER");       break;
    case SendResult::ServerError: {
      String rep = g_sender.reply();
      if (rep.length() > 8) rep = rep.substring(0, 8) + "~";
      Ui::setResult(ResultKind::Ng, "NG SERVER " + (rep.length() ? rep : String("?")));
      break;
    }
    default:                  Ui::setResult(ResultKind::Ng, Sender::resultName(r)); break;
  }
  if (!Sender::isRegistered(r)) g_leds.pulse(LedId::Error, 3000);
  // ブラウザ更新（仕様書 6章）：登録できたとき（8/9/E2）。always なら サーバーの返信があれば毎回
  const bool refresh = Sender::isRegistered(r) || (g_cfg.btRefreshAlways() && r == SendResult::ServerError);
  if (refresh) g_bt.requestRefresh();
  g_state = AppState::Ready;
}

// BT テスト（SW3 / Set_BT_TEST / コンソール bt test）：更新キーをすぐ1回送る
static void btTest() {
  if (!g_bt.started()) { Ui::setResult(ResultKind::Warn, "BT DISABLED"); return; }
  if (g_bt.state() != BtState::Connected) { Ui::setResult(ResultKind::Warn, "BT NOT PAIRED"); return; }
  Ui::setResult(ResultKind::Info, "BT TEST...");
  g_bt.requestRefresh(true);
  g_bt.update();                      // すぐ送る（1〜3秒）
  const String &br = g_bt.lastResult();
  if (br == "BT NG") {
    Ui::setResult(ResultKind::Ng, br);
  } else if (br.startsWith("BT PAGE")) {
    Ui::setResult(ResultKind::Ok, br);
  } else {
    // F5 / Ctrl+R で更新しただけ。画面を開き直さなかった理由をシリアルに出す
    Ui::setResult(ResultKind::Warn, br);
    if (!g_cfg.btKeyUrl())
      Con.printf("[bt] bt_refresh_key=%s のため更新だけ。画面を開くには Set_BT_KEY_URL か set bt_refresh_key url\n",
                    g_cfg.get(CfgKey::BtRefreshKey).c_str());
    else
      Con.printf("[bt] 工程 %s には開く画面が無い（4x / 5x のみ）ため F5\n", g_cfg.processCode().c_str());
  }
  g_readyAt = millis();
  g_readyPending = true;
}

// 基板 LED（Pico 本体の LED）：消灯=BT 無効 / 点滅(1Hz)=接続待ち / 点灯=接続済み
static void updateBtLed() {
  static int last = -1;
  const int st = (int)g_bt.state();
  if (st == last || g_demo) return;
  last = st;
  switch (g_bt.state()) {
    case BtState::Off:       g_leds.set(LedId::Bt, false); break;
    case BtState::Waiting:   g_leds.blink(LedId::Bt, 1000); break;
    case BtState::Connected: g_leds.set(LedId::Bt, true);  break;
  }
}

// SW4：明るさを 100 → 70 → 40 → 20 → 100 … と変えて保存する
static void stepBacklight() {
  const uint8_t cur = g_cfg.lcdBacklight();
  const uint8_t next = cur > 70 ? 70 : cur > 40 ? 40 : cur > 20 ? 20 : 100;
  uint8_t mask = 0;
  g_cfg.set(CfgKey::LcdBacklight, String(next), &mask);
  const bool saved = g_cfg.save();
  Ui::setBacklight(next);
  Con.printf("backlight %u%% %s\n", next, saved ? "(saved)" : "(NOT saved)");
  if (!Ui::pageActive()) Ui::setInfo("LCD " + String(next) + "%" + (saved ? "" : " (not saved)"), infoLine2());
  g_pageAt = millis();
}

static void handleButtons() {
  g_btns.update();
  for (uint8_t i = 0; i < (uint8_t)BtnId::Count; i++) {
    const BtnId id = (BtnId)i;
    if (g_btns.wasPressed(id)) {
      Con.printf("%s pressed\n", Buttons::name(id));
      switch (id) {
        case BtnId::Btn1:   // SW2：情報ページ ⇔ 運用画面
          if (Ui::pageActive()) refreshMain(); else showInfoPage();
          break;
        case BtnId::Btn2:   // SW3：BT テスト（更新キーを1回送る）
          if (Ui::pageActive()) refreshMain();
          btTest();
          break;
        case BtnId::Btn3:   // SW4：明るさ
          stepBacklight();
          break;
        case BtnId::Btn4:   // SW5：短く押したときは案内だけ
          if (Ui::pageActive()) refreshMain();
          Ui::setResult(ResultKind::Info, "SW5 HOLD: REBOOT");
          break;
        default: break;
      }
    }
    if (g_btns.wasLongPressed(id)) {
      Con.printf("%s long press\n", Buttons::name(id));
      if (id == BtnId::Btn4) rebootNow("SW5 long press");
    }
  }
}

// ---- OTA（運用中: 設定コード Set_OTA・コンソール ota）------------------
// ダウンロード中（1分ほど）は読取りを受け付けない（リーダーの待ち行列 8件には残る）
static void runOta(bool install, bool manual) {
  if (g_demo) demoStop();
  if (Ui::pageActive()) refreshMain();
  g_state = AppState::Updating;
  Ui::setResult(ResultKind::Info, "OTA CHECK...");
  g_leds.set(LedId::Net, true);
  const OtaUpdater::Result r = g_ota.check(install, manual, [](const char *phase, int pct) {
    rp2040.wdt_reset();
    g_leds.update();
    if (pct >= 0) Ui::setResult(ResultKind::Info, String("OTA ") + phase[0] + " " + pct + "%");
  }, WDT_TIMEOUT_MS);
  g_leds.set(LedId::Net, false);
  ResultKind kind = ResultKind::Ng;
  String text = String("OTA ") + OtaUpdater::resultName(r);
  switch (r) {
    case OtaUpdater::Result::Staged:
      Ui::setResult(ResultKind::Ok, String("OTA v") + g_ota.latestVersion() + " REBOOT");
      delay(1000);
      rebootNow("OTA");
      return;
    case OtaUpdater::Result::UpToDate:   kind = ResultKind::Ok;   text = String("OTA LATEST v") + FW_VERSION; break;
    case OtaUpdater::Result::NewerFound: kind = ResultKind::Warn; text = String("OTA NEW v") + g_ota.latestVersion(); break;
    case OtaUpdater::Result::NoRelease:  kind = ResultKind::Warn; break;
    default: g_leds.pulse(LedId::Error, 3000); break;
  }
  Ui::setResult(kind, text);
  g_state = AppState::Ready;
  g_readyAt = millis();
  g_readyPending = true;
}

// ---- 長時間運転の見張り（コンソール stat / stat raw）--------------------------
// stat raw は1行の key=value（tools/longrun.py が読む）。ループの最大時間 loopwin は読むたびに 0 に戻る
static void printStat(bool machine) {
  const uint64_t up = Health::uptimeSec();
  const char *bt = !g_bt.started() ? "off" : g_bt.state() == BtState::Connected ? "conn" : "wait";
  if (machine) {
    Con.printf("STAT up=%lu boot=%lu wdt=%lu heap=%lu heapmin=%lu loopmax=%lu loopwin=%lu "
               "wifi=%s rssi=%d reconn=%u scan=%lu drop=%lu sent=%lu ok=%lu ng=%lu bt=%s remote=%d ver=%d\n",
               (unsigned long)up, (unsigned long)Health::bootNo(), (unsigned long)Health::wdtCount(),
               (unsigned long)Health::freeHeap(), (unsigned long)Health::minFreeHeap(),
               (unsigned long)Health::loopMaxUs(), (unsigned long)Health::takeWindowMaxUs(),
               NetManager::stateName(g_net.state()), g_net.rssi(), g_net.reconnects(),
               (unsigned long)g_scanner.received(), (unsigned long)g_scanner.dropped(),
               (unsigned long)g_sender.sent(), (unsigned long)g_sender.okCount(), (unsigned long)g_sender.ngCount(),
               bt, RemoteConsole::peer().length() ? 1 : 0, FW_VERSION);
    return;
  }
  Con.printf("起動 #%lu  動作 %s  前回の終わり方: %s\n", (unsigned long)Health::bootNo(),
             Health::uptimeText(up).c_str(), Health::lastBoot().c_str());
  Con.printf("WDT 累計 %lu 回（履歴: cat /bootlog.txt）\n", (unsigned long)Health::wdtCount());
  Con.printf("メモリ 空き %lu bytes（最小 %lu）\n", (unsigned long)Health::freeHeap(), (unsigned long)Health::minFreeHeap());
  Con.printf("loop 1回の最大 %lu us（OTA を除く。ウォッチドッグは %lu ms）\n", (unsigned long)Health::loopMaxUs(),
             (unsigned long)WDT_TIMEOUT_MS);
  Con.print(F("区間ごとの最大 [us]:"));
  for (uint8_t i = 1; i < (uint8_t)Phase::Count; i++) {
    const uint32_t v = Health::phaseMaxUs((Phase)i);
    if (v) Con.printf(" %s=%lu", Health::phaseName((Phase)i), (unsigned long)v);
  }
  Con.println();
  Con.printf("Wi-Fi %s  %d dBm  再接続 %u 回 / 読取 %lu（あふれ %lu）/ 送信 %lu ok %lu ng %lu / BT %s\n",
             NetManager::stateName(g_net.state()), g_net.rssi(), g_net.reconnects(),
             (unsigned long)g_scanner.received(), (unsigned long)g_scanner.dropped(),
             (unsigned long)g_sender.sent(), (unsigned long)g_sender.okCount(), (unsigned long)g_sender.ngCount(), bt);
}

void setup() {
  Serial.begin(115200);
  const uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 1500) { }   // USB シリアルを最大1.5秒だけ待つ（つながっていなくても起動する）
  Health::captureAtBoot();                      // 前回の終わり方（ウォッチドッグか・どこで固まったか）を読む
  rp2040.wdt_begin(WDT_TIMEOUT_MS);             // 起動処理の途中で固まっても再起動する
  printBanner();

  // ---- LED ----
  g_leds.begin();
  Con.println(F("LED self test"));
  g_leds.selfTest();
  rp2040.wdt_reset();

  g_btns.begin();

  // ---- LCD ----
  Con.println(F("LCD init"));
  Ui::begin();
  Ui::colorTest();
  rp2040.wdt_reset();
  Ui::bootScreen();

  Ui::bootStep("LED");    Ui::bootResult(ResultKind::Ok,   "OK");
  Ui::bootStep("LCD");    Ui::bootResult(ResultKind::Ok,   "OK");
  Ui::bootStep("Board");  Ui::bootResult(ResultKind::Info, BOARD_REV == 100 ? "V1.00" : "PROTO");

  // ---- FS と設定（ステップ2） ----
  g_state = AppState::LoadConfig;
  rp2040.wdt_reset();
  Health::phase(Phase::SetupFs);
  Ui::bootStep("FS");
  switch (g_cfg.mountFs()) {
    case AppConfig::FsResult::Ok:        Ui::bootResult(ResultKind::Ok,   "OK");     break;
    case AppConfig::FsResult::Formatted: Ui::bootResult(ResultKind::Warn, "FORMAT"); break;
    default:                             Ui::bootResult(ResultKind::Ng,   "NG");     break;
  }
  Ui::bootStep("Config");
  switch (g_cfg.load()) {
    case AppConfig::LoadResult::Ok:      Ui::bootResult(ResultKind::Ok,   "OK");  break;
    case AppConfig::LoadResult::Created: Ui::bootResult(ResultKind::Warn, "NEW"); break;
    case AppConfig::LoadResult::Warning: {
      uint8_t n = 1;
      for (char c : g_cfg.warnings()) if (c == '\n') n++;
      Ui::bootResult(ResultKind::Warn, ("WARN " + String(n)).c_str());
      break;
    }
    default:                             Ui::bootResult(ResultKind::Ng,   "NG(def)"); break;
  }
  Ui::setBacklight(g_cfg.lcdBacklight());
  // ---- 前回の終わり方（ステップ9）----
  Health::logBoot();
  Ui::bootStep("Last");
  {
    String t = Health::lastBoot();
    const int p = t.indexOf(" (");
    if (p > 0) t = t.substring(0, p);                 // 画面には "WDT in Net" などの短い形
    t.replace("REBOOT ", "");
    if (t.length() > 13) t = t.substring(0, 13);
    Ui::bootResult(Health::lastWasWdt() ? ResultKind::Ng : ResultKind::Info, t.c_str());
    if (Health::lastWasWdt()) g_leds.pulse(LedId::Error, 3000);
  }
  Ui::bootStep("WiFi list");
  if (g_cfg.wifiCount()) Ui::bootResult(ResultKind::Ok, (String(g_cfg.wifiCount()) + " AP").c_str());
  else                   Ui::bootResult(ResultKind::Warn, "NONE");

  // ---- Wi-Fi（ステップ3）。最大 30秒待つ。つながらなくても先へ進み、裏でつなぎ直す ----
  rp2040.wdt_begin(WDT_TIMEOUT_MS);   // ここから先が止まったら再起動（join は最大5秒止まる）
  g_state = AppState::NetConnect;
  Health::phase(Phase::SetupWifi);
  Ui::bootStep("WiFi");
  g_net.begin();
  if (g_net.state() == NetState::NoConfig) {
    Ui::bootResult(ResultKind::Warn, "NO AP");
  } else {
    const uint32_t w0 = millis();
    while (millis() - w0 < BOOT_WIFI_WAIT_MS) {
      rp2040.wdt_reset();
      g_leds.update();
      g_net.update();
      if (g_net.connected() || g_net.state() == NetState::Backoff) break;   // つながった / 候補を一巡した
      delay(10);
    }
    if (g_net.connected()) Ui::bootResult(ResultKind::Ok, (String(g_net.rssi()) + "dBm").c_str());
    else                   Ui::bootResult(ResultKind::Ng, "NG (retry)");
  }
  updateWifiLed();

  // ---- バーコードリーダー（ステップ4） ----
  Ui::bootStep("Reader");
  g_scanner.begin();
  Ui::bootResult(ResultKind::Ok, (String(SCAN_BAUD) + "bps").c_str());

  // 以降のステップで実装する項目
  // ---- OTA（ステップ8）: 新しい版があれば入れて再起動 ----
  Health::phase(Phase::SetupOta);
  Ui::bootStep("OTA");
  {
    const String done = g_ota.bootCleanup();
    if (done.startsWith("!")) {                       // 入れたのに版が変わらなかった
      Ui::bootResult(ResultKind::Ng, done.substring(1).c_str());
      g_leds.pulse(LedId::Error, 3000);
    } else if (done.length()) {
      Ui::bootResult(ResultKind::Ok, (String("v") + FW_VERSION + " NEW").c_str());
    } else if (!g_cfg.otaEnable()) {
      Ui::bootResult(ResultKind::Info, "OFF");
    } else if (!g_net.connected()) {
      Ui::bootResult(ResultKind::Info, "NO WIFI");
    } else {
      const OtaUpdater::Result r = g_ota.check(true, false, [](const char *phase, int pct) {
        rp2040.wdt_reset();
        g_leds.update();
        Ui::bootProgress(pct < 0 ? phase : (String(pct) + "%").c_str());
      }, WDT_TIMEOUT_MS);
      if (r == OtaUpdater::Result::Staged) {
        Ui::bootResult(ResultKind::Ok, (String("v") + g_ota.latestVersion() + " OK").c_str());
        delay(800);
        rebootNow("OTA");
      } else if (r == OtaUpdater::Result::UpToDate) {
        Ui::bootResult(ResultKind::Ok, (String("v") + FW_VERSION + " OK").c_str());
      } else if (r == OtaUpdater::Result::NoRelease) {
        Ui::bootResult(ResultKind::Info, "NO REL");
      } else {
        Ui::bootResult(ResultKind::Ng, OtaUpdater::resultName(r));   // 今の版で運用を続ける
        g_leds.pulse(LedId::Error, 3000);
      }
    }
  }
  // ---- Bluetooth キーボード（ステップ7） ----
  Health::phase(Phase::SetupBt);
  Ui::bootStep("BT");
  if (g_cfg.btEnable()) {
    g_bt.begin();
    Ui::bootResult(ResultKind::Ok, g_bt.name().c_str());
  } else {
    Ui::bootResult(ResultKind::Info, "OFF");
  }
  delay(1500);

  // ---- 運用画面 ----
  Ui::mainScreen();
  Ui::setResult(ResultKind::Info, "READY");
  refreshMain();
  g_state = AppState::Ready;

  Console::begin(appCommand, applyConfig);
  RemoteConsole::begin();
  Con.println(F("ready.  help でコマンド一覧"));
  if (g_cfg.wifiCount() == 0) Con.println(F("※ Wi-Fi が未登録です:  wifi add <ssid> <pass>"));
  Console::printPrompt();
  Health::setupDone();
}

void loop() {
  rp2040.wdt_reset();
  // Health::phase(X) … いまどの処理をしているかの印（固まったときに、どこで固まったかが分かる。Health.h）
  Health::phase(Phase::Ui);
  g_leds.update();
  Health::phase(Phase::Console);
  Console::poll();
  Health::phase(Phase::Buttons);
  handleButtons();

  // ---- Wi-Fi ----
  Health::phase(Phase::Net);
  g_net.update();
  Health::phase(Phase::Remote);
  RemoteConsole::update();
  Health::phase(Phase::Ui);
  updateWifiLed();
  {
    // 状態・RSSI が変わったとき、再接続待ちの残り秒数が変わったときに表示を更新
    static uint32_t lastSec = 0;
    const uint32_t sec = (g_net.backoffLeftMs() + 999) / 1000;
    if ((g_net.takeChanged() || sec != lastSec) && !g_demo) refreshStatusOnly();
    lastSec = sec;
  }
  if (g_net.rebootDue()) rebootNow("Wi-Fi 10分つながらない");

  // ---- バーコードリーダー ----
  Health::phase(Phase::Scanner);
  g_scanner.update();
  String code;
  if (g_state == AppState::Ready && g_scanner.pop(code)) processScan(code);

  // ---- Bluetooth キーボード ----
  Health::phase(Phase::Bt);
  g_bt.update();
  updateBtLed();
  if (g_bt.takeChanged() && !g_demo) {
    refreshStatusOnly();
    const String &br = g_bt.lastResult();
    if (br == "BT OFF" || br == "BT NG") Ui::setInfo(infoLine1(), br + ": page not updated");
  }

  // ---- サーバー送信（返信待ち） ----
  Health::phase(Phase::Sender);
  g_sender.update();
  if (g_sender.done()) handleSendDone();
  if (g_readyPending && millis() - g_readyAt >= SET_RESULT_MS) {   // 設定コードの結果表示を戻す
    g_readyPending = false;
    Ui::setResult(ResultKind::Info, "READY");
  }

  if (g_otaReq != OtaReq::None && g_state == AppState::Ready && !g_sender.busy()) {
    const bool install = (g_otaReq == OtaReq::Install);
    g_otaReq = OtaReq::None;
    Health::phase(Phase::Ota);
    runOta(install, true);
  }

  Health::phase(Phase::Ui);
  if (Ui::pageActive() && millis() - g_pageAt >= INFO_PAGE_MS) refreshMain();

  if (g_state == AppState::Ready && g_demo && !Ui::pageActive() && millis() - g_demoAt >= DEMO_INTERVAL_MS) {
    g_demoAt = millis();
    g_demoStep = (g_demoStep + 1) % DEMO_STEPS;
    demoShow(g_demoStep);
  }
  Health::loopEnd();
}
