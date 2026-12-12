// Host stand-in: a clock the test sets by hand.
#pragma once
#include <stdint.h>
extern int64_t stub_time_us;
static inline int64_t esp_timer_get_time(void) {
  return stub_time_us;
}
