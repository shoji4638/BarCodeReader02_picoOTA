// ============================================================
//  Console.h  ―  USB シリアルの保守コンソール（115200bps）
// ------------------------------------------------------------
//  1行ずつ受け取ってコマンドを実行する（Enter で実行、BackSpace で1文字消す）。
//  設定・ファイルのコマンドはここで処理し、画面やデモなど本体側のコマンドは
//  AppHandler（.ino で用意する関数）に渡す。
//  仕様書: docs/SPEC_Arduino_BarCodeReader02.md 5.2
//
//  空白を含む SSID などは "..." で囲む（例: wifi add "My AP" password123）
// ============================================================
#pragma once
#include <Arduino.h>

namespace Console {
  // 本体側のコマンド。処理したら true を返す（知らないコマンドなら false）
  using AppHandler = bool (*)(const String &cmd, const String &args);
  // 設定が変わったときに呼ばれる（mask は CfgGroup のビット）
  using ChangeHandler = void (*)(uint8_t mask);

  void begin(AppHandler app, ChangeHandler onChange);
  void poll();                       // loop() から毎回呼ぶ
  void printPrompt();
  void execute(const String &line);  // 1行を実行（試験用に外からも呼べる）

  // 文字列を空白で区切る（"..." で囲んだ部分は1つにまとめる）。最大 max 個
  uint8_t split(const String &s, String out[], uint8_t max);
}
