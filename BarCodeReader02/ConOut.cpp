// ============================================================
//  ConOut.cpp  ―  ConOut.h 参照
// ============================================================
#include "ConOut.h"
#include "RemoteConsole.h"

ConOut Con;

size_t ConOut::write(const uint8_t *buf, size_t len) {
  Serial.write(buf, len);
  RemoteConsole::mirror(buf, len);
  return len;
}

void ConOut::flush() {
  Serial.flush();
  RemoteConsole::flushOut(500);
}
