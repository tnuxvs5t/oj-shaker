#pragma once

#include "all.hpp"

inline int aggregate_value() {
    static std::atomic<int> value{11};
    return value.load(std::memory_order_relaxed);
}
