// ============================================================
//  BarCodeReader02.ino  ―  バーコードリーダー（Raspberry Pi Pico 2 W / Arduino 版）
// ------------------------------------------------------------
//  仕様書   : docs/SPEC_Arduino_BarCodeReader02.md
//  変更履歴 : CHANGELOG.md
//
//  【開発ステップ1】骨組み・LCD・LED
//    ・起動時に LED を1個ずつ順に点灯 → LCD の色テスト → 起動画面 → 運用画面
//    ・まだ Wi-Fi・リーダー・BT はつながない。運用画面はデモ表示で確かめる
//    ・基板 V1.00 の押しボタンは、確認用に仮の動作を割り当てている（本来の役割は後のステップで決める）
//        SW2=デモを次へ  SW3=デモ ON/OFF  SW4=LED テスト  SW5=バックライト 100→50→20%
//        長押し（1.5秒）は補助情報欄に表示するだけ
//    ・USB シリアル（115200bps）で簡単なコマンドを受け付ける（h でヘルプ）
//
//  【ボード設定（Arduino IDE → ツール）】
//    ボード              : Raspberry Pi Pico 2W（arduino-pico / Earle F. Philhower 版）
//    Flash Size          : 4MB (Sketch: 2MB, FS: 2MB)
//    IP/Bluetooth Stack  : IPv4 + Bluetooth
//  【ライブラリ】Adafruit GFX Library, Adafruit ILI9341（Adafruit BusIO も一緒に入る）
// ============================================================
#include "Version.h"
#include "Pins.h"
#include "Leds.h"
#include "Ui.h"
#include "Buttons.h"

// ---- 状態遷移（仕様書 7.2）。ステップ1では Boot → Ready だけを使う ----
enum class AppState : uint8_t { Boot, LoadConfig, NetConnect, OtaCheck, Updating, Ready, Process };
static AppState g_state = AppState::Boot;

static Leds    g_leds;
static Buttons g_btns;
static uint8_t g_backlight = 100;   // バックライト [%]

// 関数宣言（Arduino IDE の自動生成に頼らず明示する。static 関数の自動生成は環境によって誤るため）
static void printBanner();
static void printHelp();
static void demoShow(uint8_t step);
static void handleConsole();
static void handleButtons();
static void cycleBacklight();

// ---- デモ表示（ステップ1の確認用。以降のステップで実処理に置き換える） ----
static bool     g_demo     = true;
static uint8_t  g_demoStep = 0;
static uint32_t g_demoAt   = 0;
constexpr uint32_t DEMO_INTERVAL_MS = 3000;
constexpr uint32_t WDT_TIMEOUT_MS   = 8000;   // loop() が 8秒止まったら再起動（仕様書 7.4）

static void printBanner() {
  Serial.println();
  Serial.println(F("========================================"));
  Serial.printf("%s  Arduino v%d %s\n", FW_NAME, FW_VERSION, FW_STAGE);
  Serial.printf("build: %s %s\n", __DATE__, __TIME__);
  Serial.println(F("========================================"));
}

static void printHelp() {
  Serial.println(F("commands:"));
  Serial.println(F("  h  ... help"));
  Serial.println(F("  d  ... demo on/off"));
  Serial.println(F("  n  ... demo next step"));
  Serial.println(F("  l  ... LED self test"));
  Serial.println(F("  c  ... LCD color test"));
  Serial.println(F("  b  ... backlight 100 -> 50 -> 20 %"));
  Serial.println(F("  r  ... reboot"));
}

// 運用画面のデモ：3秒ごとに表示を切り替え、結果の色・LED の動きを確かめる
static void demoShow(uint8_t step) {
  StatusView st;
  st.process = "42";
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
  Ui::setInfo("SV 10.16.1.41:12345", "AP (demo) step " + String(step));
  Serial.printf("demo step %u\n", step);
}

static void handleConsole() {
  while (Serial.available()) {
    const char c = Serial.read();
    switch (c) {
      case 'h': printHelp(); break;
      case 'd':
        g_demo = !g_demo;
        Serial.printf("demo %s\n", g_demo ? "on" : "off");
        break;
      case 'n':
        g_demoStep = (g_demoStep + 1) % 6;
        demoShow(g_demoStep);
        g_demoAt = millis();
        break;
      case 'l':
        rp2040.wdt_reset();
        g_leds.selfTest();
        break;
      case 'c':
        rp2040.wdt_reset();
        Ui::colorTest();
        Ui::mainScreen();
        break;
      case 'b': cycleBacklight(); break;
      case 'r':
        Serial.println(F("reboot"));
        delay(100);
        rp2040.reboot();
        break;
      default: break;   // 改行などは無視
    }
  }
}

static void cycleBacklight() {
  g_backlight = g_backlight == 100 ? 50 : g_backlight == 50 ? 20 : 100;
  Ui::setBacklight(g_backlight);
  Serial.printf("backlight %u%%\n", g_backlight);
}

static void handleButtons() {
  g_btns.update();
  for (uint8_t i = 0; i < (uint8_t)BtnId::Count; i++) {
    const BtnId id = (BtnId)i;
    if (g_btns.wasPressed(id)) {
      Serial.printf("%s pressed\n", Buttons::name(id));
      switch (id) {
        case BtnId::Btn1:   // SW2：デモを次へ
          g_demoStep = (g_demoStep + 1) % 6;
          demoShow(g_demoStep);
          g_demoAt = millis();
          break;
        case BtnId::Btn2:   // SW3：デモ ON/OFF
          g_demo = !g_demo;
          Ui::setInfo(String("SW3 demo ") + (g_demo ? "ON" : "OFF"), "");
          break;
        case BtnId::Btn3:   // SW4：LED テスト
          rp2040.wdt_reset();
          g_leds.selfTest();
          break;
        case BtnId::Btn4:   // SW5：バックライト
          cycleBacklight();
          Ui::setInfo("SW5 backlight " + String(g_backlight) + "%", "");
          break;
        default: break;
      }
    }
    if (g_btns.wasLongPressed(id)) {
      Serial.printf("%s long press\n", Buttons::name(id));
      Ui::setInfo(String(Buttons::name(id)) + " long press", "");
    }
  }
}

void setup() {
  Serial.begin(115200);
  const uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 1500) { }   // USB シリアルを最大1.5秒だけ待つ（つながっていなくても起動する）
  printBanner();

  // ---- LED ----
  g_leds.begin();
  Serial.println(F("LED self test"));
  g_leds.selfTest();

  g_btns.begin();

  // ---- LCD ----
  Serial.println(F("LCD init"));
  Ui::begin();
  Ui::colorTest();
  Ui::bootScreen();

  Ui::bootStep("LED");       Ui::bootResult(ResultKind::Ok,   "OK");
  Ui::bootStep("LCD");       Ui::bootResult(ResultKind::Ok,   "OK");
  Ui::bootStep("Board");     Ui::bootResult(ResultKind::Info, BOARD_REV == 100 ? "V1.00" : "PROTO");
  // 以降のステップで実装する項目（起動手順の見た目を確かめるため、今は SKIP と表示）
  Ui::bootStep("FS config"); Ui::bootResult(ResultKind::Info, "SKIP");
  Ui::bootStep("WiFi");      Ui::bootResult(ResultKind::Info, "SKIP");
  Ui::bootStep("OTA");       Ui::bootResult(ResultKind::Info, "SKIP");
  Ui::bootStep("Reader");    Ui::bootResult(ResultKind::Info, "SKIP");
  Ui::bootStep("BT");        Ui::bootResult(ResultKind::Info, "SKIP");
  delay(1500);

  // ---- 運用画面 ----
  Ui::mainScreen();
  Ui::setInfo("SV (not set)", "AP (not set)");
  g_state = AppState::Ready;
  demoShow(g_demoStep);
  g_demoAt = millis();

  rp2040.wdt_begin(WDT_TIMEOUT_MS);
  printHelp();
  Serial.println(F("ready"));
}

void loop() {
  rp2040.wdt_reset();
  g_leds.update();
  handleConsole();
  handleButtons();

  if (g_state == AppState::Ready && g_demo && millis() - g_demoAt >= DEMO_INTERVAL_MS) {
    g_demoAt = millis();
    g_demoStep = (g_demoStep + 1) % 6;
    demoShow(g_demoStep);
  }
}
