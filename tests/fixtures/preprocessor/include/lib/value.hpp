#ifndef OJX_FIXTURE_VALUE_HPP
#define OJX_FIXTURE_VALUE_HPP

#include <vector>

#define OJX_FIXTURE_SCALE 3

inline int fixture_sum(const std::vector<int>& values) {
    int result = 0;
    for (int value : values) {
        result += value * OJX_FIXTURE_SCALE;
    }
    return result;
}

#endif

