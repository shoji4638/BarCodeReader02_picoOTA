// ============================================================
//  Pins.h  ―  ピン定義（Raspberry Pi Pico 2 W）
// ------------------------------------------------------------
//  配線は MicroPython 版（main.py Ver.901）をそのまま引き継ぐ。
//  仕様書: docs/SPEC_Arduino_BarCodeReader02.md 3章
// ============================================================
#pragma once
#include <Arduino.h>

// ---- LCD  ILI9341 (SPI0) -----------------------------------
constexpr uint8_t PIN_LCD_SCK  = 6;    // SPI0 SCK
constexpr uint8_t PIN_LCD_MOSI = 7;    // SPI0 TX
constexpr uint8_t PIN_LCD_MISO = 4;    // SPI0 RX（LCD からは読まない。
                                       //  既定の GP16 は UART0 TX と重なるので、空いている GP4 に逃がす）
constexpr uint8_t PIN_LCD_CS   = 13;
constexpr uint8_t PIN_LCD_RST  = 14;
constexpr uint8_t PIN_LCD_DC   = 15;
constexpr uint32_t LCD_SPI_HZ  = 40000000;   // 40MHz（MicroPython 版の 51.2MHz は ILI9341 の規格外）
                                             //  画面にノイズが出るときは 20000000 に下げる
constexpr uint8_t LCD_ROTATION = 1;          // 1 = 横向き 320x240。上下が逆なら 3 にする

// ---- バーコードリーダー  UART0 = Serial1 --------------------
constexpr uint8_t PIN_SCAN_TX  = 16;   // UART0 TX（リーダーへ。実質未使用）
constexpr uint8_t PIN_SCAN_RX  = 17;   // UART0 RX（リーダーから）
constexpr uint32_t SCAN_BAUD   = 9600;

// ---- 状態 LED（High で点灯） --------------------------------
constexpr uint8_t PIN_LED_ERROR = 20;  // エラー
constexpr uint8_t PIN_LED_NET   = 21;  // サーバー通信中（旧 LED_DB）
constexpr uint8_t PIN_LED_CODE  = 22;  // 読取処理中
constexpr uint8_t PIN_LED_WIFI  = 26;  // Wi-Fi 状態
//  基板 LED（LED_BUILTIN）は Pico 2 W では無線チップ CYW43439 側にあり、BT 状態の表示に使う

// ---- タッチパネル XPT2046 (SPI1)：v1.0 では使わない（予約） --
//  GP8=T_DO  GP10=T_CLK  GP11=T_DIN  GP12=T_CS  GP0=T_IRQ
