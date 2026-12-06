#pragma once
#include <stdint.h>
extern uint32_t test_now_ms;
typedef uint32_t absolute_time_t;
static inline absolute_time_t get_absolute_time(void) { return test_now_ms; }
static inline uint32_t to_ms_since_boot(absolute_time_t t) { return t; }
static inline void* alarm_pool_create_with_unused_hardware_alarm(unsigned n) { (void)n; return 0; }
