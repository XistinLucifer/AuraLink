// Just enough of the Arduino core to build Adafruit_GFX and the preview
// sketches on a desktop. Test scaffolding only; not part of the firmware.
#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <array>
#include <string>
#include <vector>

#define PROGMEM
#define PSTR(s) (s)
#define DEG_TO_RAD 0.017453292519943295769236907684886
#define RAD_TO_DEG 57.295779513082320876798154814105
#define PI 3.1415926535897932384626433832795
#define HALF_PI 1.5707963267948966192313216916398
#define TWO_PI 6.283185307179586476925286766559
#define radians(deg) ((deg) * DEG_TO_RAD)
#define degrees(rad) ((rad) * RAD_TO_DEG)
#define constrain(amt, low, high) ((amt) < (low) ? (low) : ((amt) > (high) ? (high) : (amt)))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))

class __FlashStringHelper;
#define F(s) (reinterpret_cast<const __FlashStringHelper *>(s))

typedef uint8_t byte;

class String {
public:
  String() {}
  String(const char *s) : s_(s) {}
  String(int v) : s_(std::to_string(v)) {}
  String(const std::string &s) : s_(s) {}
  String operator+(const char *o) const { return String(s_ + o); }
  const char *c_str() const { return s_.c_str(); }
  unsigned int length() const { return (unsigned int)s_.size(); }
  bool operator==(const char *o) const { return s_ == o; }
private:
  std::string s_;
};

static inline long map(long x, long in_min, long in_max, long out_min, long out_max) {
  return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

// Deterministic: the port is fed the same value.
static inline long random(long lo, long hi) { return lo + 17 % (hi - lo); }
static inline void randomSeed(unsigned long) {}
static inline unsigned long millis() { return 0; }
static inline unsigned long micros() { return 0; }
static inline void delay(unsigned long) {}

struct SerialStub {
  void begin(int) {}
  void println(const char *) {}
  void println(const __FlashStringHelper *) {}
  int available() { return 0; }
  int read() { return -1; }
};
static SerialStub Serial;
