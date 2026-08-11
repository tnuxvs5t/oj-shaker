#include "nitorix.hpp"

int main() {
    auto values = nreverse(nrange(4));
    int encoded = 0;
    for (int value : values) encoded = encoded * 10 + value;
    return encoded == 3210 ? 0 : 1;
}
