#pragma once

#include <cstdint>

// const std::size_t DTS_MAX_THREADS = 8;
// TODO: Increase this again
const std::size_t DTS_MAX_THREADS = 1;

using ThreadId = uint8_t;
const ThreadId THREAD_ID_MAX = UINT8_MAX;
const ThreadId MANAGER_THREAD_ID = THREAD_ID_MAX - 1;
