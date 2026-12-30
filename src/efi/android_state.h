#pragma once
#include "policy.h"

// Extracted inputs only. This code never owns or commits a slot transition.
typedef struct {
    uint64_t boot[2], abl[2];
    uint8_t command[32], virtual_ab[64];
    uint8_t active, ordinary;
} StateSample;

enum StockState android_state(const StateSample *sample);
