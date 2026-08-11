#include "lib/value.hpp"

#if ENABLE_EXTRA
#include "lib/extra.hpp"
#endif

int main() {
    return fixture_sum({1, 2, 3}) == 18 ? 0 : 1;
}

