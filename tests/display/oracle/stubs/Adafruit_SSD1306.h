// A 128x64 frame buffer with the layout and the drawing behaviour of
// Adafruit_SSD1306, recording every frame that display() / invertDisplay()
// would put on the panel.
#pragma once
#include <vector>
#include <array>
#include "Adafruit_GFX.h"
#include "Wire.h"

#define SSD1306_BLACK 0
#define SSD1306_WHITE 1
#define SSD1306_INVERSE 2
#define SSD1306_SWITCHCAPVCC 0x02

typedef std::array<uint8_t, 1024> OracleFrame;
static std::vector<OracleFrame> g_frames;

class Adafruit_SSD1306 : public Adafruit_GFX {
public:
  Adafruit_SSD1306(uint8_t w, uint8_t h, TwoWire *, int8_t) : Adafruit_GFX(w, h) { buf_.fill(0); }
  bool begin(uint8_t = 0, uint8_t = 0) { return true; }
  void clearDisplay() { buf_.fill(0); }
  void display() { g_frames.push_back(buf_); }
  void invertDisplay(bool i) {
    OracleFrame f = buf_;
    if (i) for (auto &b : f) b ^= 0xFF;
    g_frames.push_back(f);
  }
  void drawPixel(int16_t x, int16_t y, uint16_t color) override {
    if (x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT) return;
    uint8_t &b = buf_[x + (y / 8) * WIDTH];
    const uint8_t m = 1 << (y & 7);
    switch (color) {
    case SSD1306_WHITE: b |= m; break;
    case SSD1306_BLACK: b &= ~m; break;
    case SSD1306_INVERSE: b ^= m; break;
    }
  }
private:
  OracleFrame buf_;
};
