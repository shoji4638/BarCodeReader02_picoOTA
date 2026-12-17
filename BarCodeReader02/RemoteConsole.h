// ============================================================
//  RemoteConsole.h  ―  Wi-Fi（TCP）越しの保守コンソール
// ------------------------------------------------------------
//  USB シリアルのコンソールと同じコマンド（show / set / wifi / put / reboot …）を
//  ネットワークから使えるようにする。PC からは telnet / nc / PuTTY(Raw) /
//  tools/bcr_fs.py --host でつなぐ。
//
//  ・remote_enable=1 で、remote_password が 4文字以上のときだけ待ち受ける
//  ・ポートは remote_port（既定 2323）。同時に1台だけ（2台目は BUSY で切る）
//  ・つないだらまずパスワード。3回まちがえると 60秒 受け付けない
//  ・ログイン中は本体のログ（[scan] [send] など）も流れてくる
//  ・10分 何も送らなければ切る。exit / quit で切断
//  ・送信はリングバッファ（8KB）にためて loop() で少しずつ送る。相手が受け取らないときは
//    少しだけ待って、それでも空かなければ捨てる（本体の動作を止めないため）
//
//  ※ 通信は暗号化されない（telnet と同じ）。工場内 LAN だけで使うこと
//  仕様書: docs/SPEC_Arduino_BarCodeReader02.md 5.4
// ============================================================
#pragma once
#include <Arduino.h>

namespace RemoteConsole {
  void begin();
  void update();                                 // loop() から毎回呼ぶ
  void applyConfig();                            // remote_* が変わったとき
  void mirror(const uint8_t *buf, size_t len);   // ConOut から。ログイン中だけ送る
  void flushOut(uint32_t maxWaitMs);             // 送信待ちを出し切る（再起動の前）
  void close(const char *why);                   // 今の接続を切る
  bool sessionActive();                          // ログイン中か
  bool listening();
  uint16_t port();
  String   peer();                               // 相手の IP（つながっていなければ ""）
  void printStatus();
}
