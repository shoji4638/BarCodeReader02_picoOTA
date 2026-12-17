// ============================================================
//  Version.h  ―  ファームウェア版数
// ------------------------------------------------------------
//  OTA は GitHub Releases の version.json の "version" と
//  この FW_VERSION を整数で比べ、大きければ更新する。
//  MicroPython 版の最終版 901 より大きい 1000 から始める。
//  リリースのたびに +1 し、CHANGELOG.md に1件追加すること。
// ============================================================
#pragma once

#define FW_VERSION      1000
#define FW_NAME         "BarCodeReader02"
#define FW_STAGE   "step7r"    // 開発ステップ（仕様書 13章）。正式リリース時は "" にする
