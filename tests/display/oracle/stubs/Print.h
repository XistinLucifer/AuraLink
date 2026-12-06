#pragma once
#include "Arduino.h"

class Print {
public:
  virtual ~Print() {}
  virtual size_t write(uint8_t) = 0;
  virtual size_t write(const uint8_t *b, size_t n) {
    size_t c = 0;
    while (n--) c += write(*b++);
    return c;
  }
  size_t print(const char *s) { return write((const uint8_t *)s, strlen(s)); }
  size_t print(char c) { return write((uint8_t)c); }
  size_t print(const String &s) { return print(s.c_str()); }
  size_t print(const __FlashStringHelper *s) { return print((const char *)s); }
  size_t print(int v) { return print(String(v)); }
};
