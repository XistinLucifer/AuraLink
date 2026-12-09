#include "soil_util.h"

#include <assert.h>
#include <stdio.h>

int main(void) {
  assert(!soil_calibration_valid(-1, 1200));
  assert(!soil_calibration_valid(2000, -1));
  assert(!soil_calibration_valid(2000, 1900));
  assert(soil_calibration_valid(3000, 1200));
  assert(soil_calibration_valid(1200, 3000));

  // Higher counts when dry (the usual wiring) and the reverse.
  assert(soil_percent(3000, 3000, 1000) == 0);
  assert(soil_percent(2000, 3000, 1000) == 50);
  assert(soil_percent(1000, 3000, 1000) == 100);
  assert(soil_percent(3500, 3000, 1000) == 0);
  assert(soil_percent(500, 3000, 1000) == 100);
  assert(soil_percent(2000, 1000, 3000) == 50);

  assert(soil_reading_plausible(4000, 3000, 1000));
  assert(!soil_reading_plausible(4001, 3000, 1000));
  assert(!soil_reading_plausible(0, 2600, 1100));

  assert(soil_needs_water(false, 20, 20));
  assert(!soil_needs_water(false, 21, 20));
  assert(soil_needs_water(true, 29, 20));
  assert(!soil_needs_water(true, 30, 20));
  puts("Soil helper tests passed");
  return 0;
}
