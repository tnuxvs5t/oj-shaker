#pragma once

#include <algorithm>
#include <numeric>
#include <vector>

struct Statistics {
    long long minimum;
    long long maximum;
    long long sum;
    std::vector<long long> prefix;
};

inline Statistics calculate_statistics(const std::vector<long long>& values) {
    Statistics result{
        *std::min_element(values.begin(), values.end()),
        *std::max_element(values.begin(), values.end()),
        std::accumulate(values.begin(), values.end(), 0LL),
        std::vector<long long>(values.size())
    };
    std::partial_sum(values.begin(), values.end(), result.prefix.begin());
    return result;
}

