// Runs one of the preview sketches (-DSKETCH=...) and writes every frame it
// would show to the output file, 1024 bytes each, in SSD1306 page order.
#include "Arduino.h"
#include "Print.h"
#include "Wire.h"
#include "Adafruit_SSD1306.h"
#include SKETCH

int main(int, char **argv) {
#if defined(MODE_BOOT)
  bootAnimation();
#elif defined(MODE_PAIRED)
  devicePairedAnimation();
#elif defined(MODE_DINO)
  for (int i = 0; i < 400; i++) { updateScene(); drawScene(); }
#elif defined(MODE_HK)
  for (int i = 0; i < 800; i++) drawHomeKitCode(i);
#elif defined(MODE_RADIO)
  for (int i = 0; i < 400; i++) drawRadioConnecting(i);
#elif defined(MODE_SETUP)
  for (int i = 0; i < 400; i++) drawSetup(i);
#elif defined(MODE_STANDBY)
  for (int i = 0; i < 400; i++) drawStandby(i);
#elif defined(MODE_VOLUME)
  for (int v = 0; v <= 100; v++) { setVolume(v); drawVolumeScreen(); }
#endif
  FILE *f = fopen(argv[1], "wb");
  for (auto &fr : g_frames) fwrite(fr.data(), 1, fr.size(), f);
  fclose(f);
  return 0;
}
