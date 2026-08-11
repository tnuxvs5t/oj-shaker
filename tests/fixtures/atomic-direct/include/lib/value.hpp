#pragma once

#include <atomic>

inline int direct_value() {
    static std::atomic<int> value{7};
    return value.load(std::memory_order_relaxed);
}
