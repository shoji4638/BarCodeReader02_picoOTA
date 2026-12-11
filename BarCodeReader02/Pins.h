// ============================================================
//  Pins.h  ―  ピン定義（Raspberry Pi Pico 2 W）
// ------------------------------------------------------------
//  基板: BarCodeReader_ILI9341_2.4/2.8inch  Rev V1.00（2026-01-20, EMANAK）
//        回路図 hardware/BarCode_Reader_V100.pdf / .kicad_sch
//  仕様書: docs/SPEC_Arduino_BarCodeReader02.md 3章
//
//  BOARD_REV で配線を切り替える。
//    100 … 基板 V1.00（既定）
//      0 … ブレッドボード試作（MicroPython 版 main.py Ver.901 の配線）
// ============================================================
#pragma once
#include <Arduino.h>

#ifndef BOARD_REV
#define BOARD_REV 100
#endif

constexpr uint8_t PIN_NONE = 0xFF;   // 配線なし

#if BOARD_REV == 100
// ================== 基板 V1.00 ===============================
//  GP | 機能                 GP | 機能
//  ---+--------------------  ---+---------------------------
//   0 | T_IRQ   (タッチ)     16 | TX_OUT  UART0 TX → Q1 → J1
//   1 | LED1                 17 | RX_IN   UART0 RX ← Q2 ← J1
//   2 | LED2                 18 | TP5（空き）
//   3 | LED3                 19 | TP6（空き）
//   4 | LED4                 20 | TP7（空き）
//   5 | SD_CS                21 | SW2
//   6 | LCD_SCK  SPI0 SCK    22 | SW3
//   7 | LCD_SDI  SPI0 TX     26 | SW4
//   8 | T_DO     SPI1 RX     27 | SW5
//   9 | LCD_LED (バックライト)  28 | 未接続
//  10 | T_CLK    SPI1 SCK
//  11 | T_DIN    SPI1 TX
//  12 | T_CS
//  13 | LCD_CS
//  14 | LCD_RESET
//  15 | LCD_DC
//  ※ LCD の MISO（SDO）は未接続。SD カードはタッチと SPI1 を共用（SD_SCK=T_CLK, SD_MOSI=T_DIN, SD_MISO=T_DO）

// ---- LCD  ILI9341 (SPI0) -----------------------------------
constexpr uint8_t PIN_LCD_SCK  = 6;
constexpr uint8_t PIN_LCD_MOSI = 7;
constexpr uint8_t PIN_LCD_MISO = PIN_NONE;   // 未接続（SPI0 の RX は割り当てない）
constexpr uint8_t PIN_LCD_CS   = 13;
constexpr uint8_t PIN_LCD_RST  = 14;
constexpr uint8_t PIN_LCD_DC   = 15;
constexpr uint8_t PIN_LCD_BL   = 9;          // バックライト（High=点灯, PWM で明るさ調整）

// ---- タッチ XPT2046 ＋ SD カード (SPI1)：v1.0 では使わない（予約） --
constexpr uint8_t PIN_T_SCK    = 10;
constexpr uint8_t PIN_T_MOSI   = 11;
constexpr uint8_t PIN_T_MISO   = 8;
constexpr uint8_t PIN_T_CS     = 12;
constexpr uint8_t PIN_T_IRQ    = 0;
constexpr uint8_t PIN_SD_CS    = 5;

// ---- バーコードリーダー  UART0 = Serial1（BSS138 でレベル変換, JP1/JP2 で J1 の 3/4 番を入替） --
constexpr uint8_t PIN_SCAN_TX  = 16;
constexpr uint8_t PIN_SCAN_RX  = 17;

// ---- 状態 LED（High で点灯。GPIO → 1kΩ → LED → GND） ---------
constexpr uint8_t PIN_LED_WIFI  = 1;   // LED1 (D1) 緑
constexpr uint8_t PIN_LED_CODE  = 2;   // LED2 (D2) 黄
constexpr uint8_t PIN_LED_NET   = 3;   // LED3 (D3) 青
constexpr uint8_t PIN_LED_ERROR = 4;   // LED4 (D4) 赤

// ---- 押しボタン（押すと GND。内部プルアップを使う） -----------
constexpr uint8_t PIN_BTN1 = 21;       // SW2
constexpr uint8_t PIN_BTN2 = 22;       // SW3
constexpr uint8_t PIN_BTN3 = 26;       // SW4
constexpr uint8_t PIN_BTN4 = 27;       // SW5

#elif BOARD_REV == 0
// ================== ブレッドボード試作（MicroPython 版） ========
constexpr uint8_t PIN_LCD_SCK  = 6;
constexpr uint8_t PIN_LCD_MOSI = 7;
constexpr uint8_t PIN_LCD_MISO = PIN_NONE;
constexpr uint8_t PIN_LCD_CS   = 13;
constexpr uint8_t PIN_LCD_RST  = 14;
constexpr uint8_t PIN_LCD_DC   = 15;
constexpr uint8_t PIN_LCD_BL   = PIN_NONE;   // 常時点灯（3.3V 直結）

constexpr uint8_t PIN_T_SCK    = 10;
constexpr uint8_t PIN_T_MOSI   = 11;
constexpr uint8_t PIN_T_MISO   = 8;
constexpr uint8_t PIN_T_CS     = 12;
constexpr uint8_t PIN_T_IRQ    = 0;
constexpr uint8_t PIN_SD_CS    = PIN_NONE;

constexpr uint8_t PIN_SCAN_TX  = 16;
constexpr uint8_t PIN_SCAN_RX  = 17;

constexpr uint8_t PIN_LED_WIFI  = 26;
constexpr uint8_t PIN_LED_CODE  = 22;
constexpr uint8_t PIN_LED_NET   = 21;
constexpr uint8_t PIN_LED_ERROR = 20;

constexpr uint8_t PIN_BTN1 = PIN_NONE;
constexpr uint8_t PIN_BTN2 = PIN_NONE;
constexpr uint8_t PIN_BTN3 = PIN_NONE;
constexpr uint8_t PIN_BTN4 = PIN_NONE;

#else
#error "BOARD_REV は 100（基板 V1.00）または 0（試作）"
#endif

// ---- 共通 ----------------------------------------------------
constexpr uint32_t LCD_SPI_HZ   = 40000000;  // 40MHz（MicroPython 版の 51.2MHz は ILI9341 の規格外）
                                             //  画面にノイズが出るときは 20000000 に下げる
constexpr uint8_t  LCD_ROTATION = 1;         // 1 = 横向き 320x240。上下が逆なら 3 にする
constexpr uint32_t SCAN_BAUD    = 9600;
//  基板 LED（LED_BUILTIN）は Pico 2 W では無線チップ CYW43439 側にあり、BT 状態の表示に使う
