#pragma once
#include <stdint.h>
#ifndef UINT_DEFINED
#define UINT_DEFINED
typedef unsigned int uint;
#endif
typedef volatile uint32_t spin_lock_t;

static spin_lock_t test_lock;
static inline int spin_lock_claim_unused(int required) { (void)required; return 0; }
static inline spin_lock_t* spin_lock_instance(uint n) { (void)n; return &test_lock; }
static inline uint32_t spin_lock_blocking(spin_lock_t* l) { (void)l; return 0; }
static inline void spin_unlock(spin_lock_t* l, uint32_t s) { (void)l; (void)s; }
