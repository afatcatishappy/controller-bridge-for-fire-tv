#pragma once
#ifndef UINT_DEFINED
#define UINT_DEFINED
typedef unsigned int uint;
#endif
static inline int dma_claim_unused_channel(int r) { (void)r; return 3; }
static inline void dma_channel_unclaim(unsigned c) { (void)c; }
