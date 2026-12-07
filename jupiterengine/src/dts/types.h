#pragma once

#include <cstdint>

constexpr uint8_t DTS_MAX_THREADS = 2;
// Need at least one to do anything, and at most 63 so they fit as offsets in a uint64_t 
static_assert(DTS_MAX_THREADS > 0 && DTS_MAX_THREADS < 64);

using ThreadId = uint8_t;
constexpr ThreadId THREAD_ID_MAX = UINT8_MAX;
constexpr ThreadId MANAGER_THREAD_ID = THREAD_ID_MAX - 1;

constexpr uint8_t MAX_SPLITS_PER_THREAD = 4;
constexpr uint8_t MAX_SPLIT_BLOCKS = MAX_SPLITS_PER_THREAD * DTS_MAX_THREADS;

using SplitBlockId = uint8_t;
constexpr SplitBlockId SPLIT_BLOCK_ID_MAX = UINT8_MAX;
