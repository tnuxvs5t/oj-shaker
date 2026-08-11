#include "lib/statistics.hpp"

#include <iostream>

int main() {
    int count = 0;
    if (!(std::cin >> count) || count <= 0) return 1;
    std::vector<long long> values(static_cast<std::size_t>(count));
    for (long long& value : values) std::cin >> value;
    const Statistics result = calculate_statistics(values);
    std::cout << result.minimum << ' ' << result.maximum << ' ' << result.sum << '\n';
    for (std::size_t index = 0; index < result.prefix.size(); ++index) {
        if (index != 0) std::cout << ' ';
        std::cout << result.prefix[index];
    }
    std::cout << '\n';
}

