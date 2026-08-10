#define OJX_SELECTED_HEADER "lib/selected.hpp"
#include OJX_SELECTED_HEADER

#include "lib/guarded.hpp"
#include "lib/guarded.hpp"
#include "lib/cycle_a.hpp"
#include "lib/logical_location.hpp"

#define OJX_FUNCTION_NAME first_repeated_value
#define OJX_FUNCTION_VALUE 11
#include "lib/repeat.inc"
#undef OJX_FUNCTION_NAME
#undef OJX_FUNCTION_VALUE

#define OJX_FUNCTION_NAME second_repeated_value
#define OJX_FUNCTION_VALUE 13
#include "lib/repeat.inc"
#undef OJX_FUNCTION_NAME
#undef OJX_FUNCTION_VALUE

const char* raw_text = R"ojx(
#include <this-is-raw-text.hpp>
)ojx";

#if ENABLE_ADVANCED
int main() {
    return selected_value() + guarded_value() + first_repeated_value() +
                   second_repeated_value() + cycle_a_value() ==
               38 && logical_line_value() == 700 &&
               logical_file_value()[0] == 'v' && raw_text[0] == '\n'
        ? 0
        : 1;
}
#else
#include "missing-in-inactive-branch.hpp"
#endif
