#include "lib/api.hpp"

int main() {
    return api::used() == 4 ? 0 : 1;
}
