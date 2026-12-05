#include "homekit_util.h"

#include <assert.h>

int main(void) {
  assert(hk_brightness_to_raw(0) == 0);
  assert(hk_brightness_to_raw(100) == 255);
  assert(hk_brightness_to_raw(-5) == 0 && hk_brightness_to_raw(500) == 255);
  assert(hk_brightness_to_percent(255) == 100);
  // A value written by HomeKit must read back unchanged, or it would echo.
  for (int p = 0; p <= 100; p++) {
    assert(hk_brightness_to_percent(hk_brightness_to_raw(p)) == p);
  }

  assert(!hk_identifier_valid(0, 3));
  assert(hk_identifier_valid(1, 3) && hk_identifier_valid(3, 3));
  assert(!hk_identifier_valid(4, 3));
  assert(!hk_identifier_valid(1, 0));

  char code[11];
  assert(hk_format_setup_code(3, code) && strcmp(code, "000-00-003") == 0);
  assert(hk_format_setup_code(10148005, code));
  assert(strcmp(code, "101-48-005") == 0);
  for (uint32_t i = 0; i <= 9; i++) {
    assert(!hk_format_setup_code(i * 11111111U, code));
  }
  assert(!hk_format_setup_code(12345678, code));
  assert(!hk_format_setup_code(87654321, code));
  assert(!hk_format_setup_code(100000000, code));

  char version[32];
  hk_numeric_version("0.1.0-gabc123-dirty", version, sizeof(version));
  assert(strcmp(version, "0.1.0") == 0);
  hk_numeric_version("2.", version, sizeof(version));
  assert(strcmp(version, "2") == 0);
  hk_numeric_version("beta", version, sizeof(version));
  assert(strcmp(version, "1.0.0") == 0);

  // Order and boundaries both matter.
  assert(hk_hash(hk_hash(HK_HASH_SEED, "ab"), "c") !=
         hk_hash(hk_hash(HK_HASH_SEED, "a"), "bc"));
  puts("HomeKit helper tests passed");
  return 0;
}
