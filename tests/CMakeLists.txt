add_test(NAME ojx_version COMMAND ojx --version)
set_tests_properties(ojx_version PROPERTIES
    PASS_REGULAR_EXPRESSION "oj-shaker-X 0.3.0-dev"
)

add_test(NAME ojx_help COMMAND ojx --help)
set_tests_properties(ojx_help PROPERTIES
    PASS_REGULAR_EXPRESSION "ojx explain"
)

add_executable(ojx_unit unit.cpp)
target_link_libraries(ojx_unit PRIVATE ojx_core)
if(OJX_HAVE_LIBCLANG)
    target_compile_definitions(ojx_unit PRIVATE OJX_TEST_HAS_LIBCLANG=1)
endif()
target_compile_options(ojx_unit PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall;-Wextra;-Wpedantic>
)
add_test(NAME ojx_unit COMMAND ojx_unit)

function(add_atomic_regression NAME EXPECTED_POLICY)
    set(FIXTURE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/${NAME}")
    set(BUNDLE "${CMAKE_CURRENT_BINARY_DIR}/${NAME}-submission.h")
    set(EXECUTABLE "${CMAKE_CURRENT_BINARY_DIR}/${NAME}-submission")

    add_test(NAME ojx_bundle_${NAME}
        COMMAND ojx shake
            --entry "${FIXTURE_DIR}/main.cpp"
            --compdb "${FIXTURE_DIR}/compile_commands.json"
            --output "${BUNDLE}"
            --vendor-root "${FIXTURE_DIR}/include"
    )
    set_tests_properties(ojx_bundle_${NAME} PROPERTIES
        PASS_REGULAR_EXPRESSION "verified"
        FIXTURES_SETUP ojx_${NAME}_bundle
    )

    add_test(NAME ojx_headers_${NAME} COMMAND "${CMAKE_COMMAND}" -E cat "${BUNDLE}")
    set_tests_properties(ojx_headers_${NAME} PROPERTIES
        FIXTURES_REQUIRED ojx_${NAME}_bundle
        PASS_REGULAR_EXPRESSION "#include <atomic>"
    )

    add_test(NAME ojx_policy_${NAME}
        COMMAND "${CMAKE_COMMAND}" -E cat "${BUNDLE}.map.json")
    set_tests_properties(ojx_policy_${NAME} PROPERTIES
        FIXTURES_REQUIRED ojx_${NAME}_bundle
        PASS_REGULAR_EXPRESSION
            "\"standard_header_policy\": \"${EXPECTED_POLICY}\""
    )

    add_test(NAME ojx_compile_${NAME}
        COMMAND "${CMAKE_CXX_COMPILER}" -std=c++23 -pedantic-errors -x c++
            "${BUNDLE}" -o "${EXECUTABLE}"
    )
    set_tests_properties(ojx_compile_${NAME} PROPERTIES
        FIXTURES_REQUIRED ojx_${NAME}_bundle
        FIXTURES_SETUP ojx_${NAME}_executable
    )

    add_test(NAME ojx_run_${NAME} COMMAND "${EXECUTABLE}")
    set_tests_properties(ojx_run_${NAME} PROPERTIES
        FIXTURES_REQUIRED ojx_${NAME}_executable
    )
endfunction()

add_atomic_regression(atomic-direct inferred)
add_atomic_regression(atomic-aggregate preserve-active-fallback)

add_executable(ojx_differential_runner differential_runner.cpp)
target_link_libraries(ojx_differential_runner PRIVATE ojx_core)

set(OJX_FIXTURE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/preprocessor")
set(OJX_FIXTURE_HEADER "${CMAKE_CURRENT_BINARY_DIR}/fixture-submission.h")
set(OJX_FIXTURE_EXE "${CMAKE_CURRENT_BINARY_DIR}/fixture-submission")

add_test(NAME ojx_bundle_fixture
    COMMAND ojx shake
        --entry "${OJX_FIXTURE_DIR}/main.cpp"
        --compdb "${OJX_FIXTURE_DIR}/compile_commands.json"
        --output "${OJX_FIXTURE_HEADER}"
        --vendor-root "${OJX_FIXTURE_DIR}/include"
)
set_tests_properties(ojx_bundle_fixture PROPERTIES
    PASS_REGULAR_EXPRESSION "verified"
    FIXTURES_SETUP ojx_fixture_bundle
)

add_test(NAME ojx_failed_publish_preserves_bundle
    COMMAND ojx shake
        --entry "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/verification-failure/main.cpp"
        --output "${OJX_FIXTURE_HEADER}"
)
set_tests_properties(ojx_failed_publish_preserves_bundle PROPERTIES
    DEPENDS ojx_bundle_fixture
    FIXTURES_REQUIRED ojx_fixture_bundle
    WILL_FAIL TRUE
)

add_test(NAME ojx_fixture_provenance
    COMMAND "${CMAKE_COMMAND}" -E cat "${OJX_FIXTURE_HEADER}.map.json"
)

add_test(NAME ojx_audit_fixture COMMAND ojx audit "${OJX_FIXTURE_HEADER}")
set_tests_properties(ojx_audit_fixture PROPERTIES
    FIXTURES_REQUIRED ojx_fixture_bundle
    PASS_REGULAR_EXPRESSION "audit passed"
)

add_test(NAME ojx_explain_fixture
    COMMAND ojx explain
        --entry "${OJX_FIXTURE_DIR}/main.cpp"
        --compdb "${OJX_FIXTURE_DIR}/compile_commands.json"
        --vendor-root "${OJX_FIXTURE_DIR}/include"
        --why vector
)
set_tests_properties(ojx_explain_fixture PROPERTIES
    PASS_REGULAR_EXPRESSION "vector =>"
)
set_tests_properties(ojx_fixture_provenance PROPERTIES
    FIXTURES_REQUIRED ojx_fixture_bundle
    PASS_REGULAR_EXPRESSION "LICENSE.txt"
)

add_test(NAME ojx_compile_fixture
    COMMAND "${CMAKE_CXX_COMPILER}" -std=c++23 -x c++
        "${OJX_FIXTURE_HEADER}" -o "${OJX_FIXTURE_EXE}"
)
set_tests_properties(ojx_compile_fixture PROPERTIES
    DEPENDS ojx_failed_publish_preserves_bundle
    FIXTURES_REQUIRED ojx_fixture_bundle
    FIXTURES_SETUP ojx_fixture_executable
)

add_test(NAME ojx_run_fixture COMMAND "${OJX_FIXTURE_EXE}")
set_tests_properties(ojx_run_fixture PROPERTIES
    FIXTURES_REQUIRED ojx_fixture_executable
)

set(OJX_ADVANCED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/advanced")
set(OJX_ADVANCED_HEADER "${CMAKE_CURRENT_BINARY_DIR}/advanced-submission.h")
set(OJX_ADVANCED_EXE "${CMAKE_CURRENT_BINARY_DIR}/advanced-submission")

add_test(NAME ojx_bundle_advanced
    COMMAND ojx shake
        --entry "${OJX_ADVANCED_DIR}/main.cpp"
        --compdb "${OJX_ADVANCED_DIR}/compile_commands.json"
        --output "${OJX_ADVANCED_HEADER}"
        --vendor-root "${OJX_ADVANCED_DIR}/include"
)
set_tests_properties(ojx_bundle_advanced PROPERTIES
    PASS_REGULAR_EXPRESSION "verified"
    FIXTURES_SETUP ojx_advanced_bundle
)

add_test(NAME ojx_requires_vendor_root_for_system_dependency
    COMMAND ojx shake
        --entry "${OJX_ADVANCED_DIR}/main.cpp"
        --compdb "${OJX_ADVANCED_DIR}/compile_commands.json"
        --output "${CMAKE_CURRENT_BINARY_DIR}/advanced-without-vendor-root.h"
)
set_tests_properties(ojx_requires_vendor_root_for_system_dependency PROPERTIES
    WILL_FAIL TRUE
)

add_test(NAME ojx_compile_advanced
    COMMAND "${CMAKE_CXX_COMPILER}" -std=c++23 -x c++
        "${OJX_ADVANCED_HEADER}" -o "${OJX_ADVANCED_EXE}"
)
set_tests_properties(ojx_compile_advanced PROPERTIES
    FIXTURES_REQUIRED ojx_advanced_bundle
    FIXTURES_SETUP ojx_advanced_executable
)

add_test(NAME ojx_run_advanced COMMAND "${OJX_ADVANCED_EXE}")
set_tests_properties(ojx_run_advanced PROPERTIES
    FIXTURES_REQUIRED ojx_advanced_executable
)

set(OJX_NAMESPACE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/namespace")
set(OJX_NAMESPACE_HEADER "${CMAKE_CURRENT_BINARY_DIR}/namespace-submission.h")
set(OJX_NAMESPACE_EXE "${CMAKE_CURRENT_BINARY_DIR}/namespace-submission")

add_test(NAME ojx_bundle_namespace_slice
    COMMAND ojx shake
        --entry "${OJX_NAMESPACE_DIR}/main.cpp"
        --compdb "${OJX_NAMESPACE_DIR}/compile_commands.json"
        --output "${OJX_NAMESPACE_HEADER}"
        --vendor-root "${OJX_NAMESPACE_DIR}/include"
)
set_tests_properties(ojx_bundle_namespace_slice PROPERTIES
    PASS_REGULAR_EXPRESSION "verified"
    FIXTURES_SETUP ojx_namespace_bundle
)

add_test(NAME ojx_audit_namespace_slice
    COMMAND "${CMAKE_COMMAND}" -DBUNDLE=${OJX_NAMESPACE_HEADER}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/assert_namespace_slice.cmake"
)
set_tests_properties(ojx_audit_namespace_slice PROPERTIES
    FIXTURES_REQUIRED ojx_namespace_bundle
)

add_test(NAME ojx_compile_namespace_slice
    COMMAND "${CMAKE_CXX_COMPILER}" -std=c++23 -pedantic-errors -x c++
        "${OJX_NAMESPACE_HEADER}" -o "${OJX_NAMESPACE_EXE}"
)
set_tests_properties(ojx_compile_namespace_slice PROPERTIES
    FIXTURES_REQUIRED ojx_namespace_bundle
    FIXTURES_SETUP ojx_namespace_executable
)

add_test(NAME ojx_run_namespace_slice COMMAND "${OJX_NAMESPACE_EXE}")
set_tests_properties(ojx_run_namespace_slice PROPERTIES
    FIXTURES_REQUIRED ojx_namespace_executable
)

set(OJX_REQUIRES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/requires-expression")
set(OJX_REQUIRES_HEADER "${CMAKE_CURRENT_BINARY_DIR}/requires-expression-submission.h")
set(OJX_REQUIRES_EXE "${CMAKE_CURRENT_BINARY_DIR}/requires-expression-submission")

add_test(NAME ojx_bundle_requires_expression
    COMMAND ojx shake
        --entry "${OJX_REQUIRES_DIR}/main.cpp"
        --compdb "${OJX_REQUIRES_DIR}/compile_commands.json"
        --output "${OJX_REQUIRES_HEADER}"
)
set_tests_properties(ojx_bundle_requires_expression PROPERTIES
    PASS_REGULAR_EXPRESSION "verified"
    FIXTURES_SETUP ojx_requires_expression_bundle
)

add_test(NAME ojx_audit_requires_expression
    COMMAND "${CMAKE_COMMAND}" -DBUNDLE=${OJX_REQUIRES_HEADER}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/assert_requires_expression.cmake"
)
set_tests_properties(ojx_audit_requires_expression PROPERTIES
    FIXTURES_REQUIRED ojx_requires_expression_bundle
)

add_test(NAME ojx_compile_requires_expression
    COMMAND "${CMAKE_CXX_COMPILER}" -std=c++23 -pedantic-errors -x c++
        "${OJX_REQUIRES_HEADER}" -o "${OJX_REQUIRES_EXE}"
)
set_tests_properties(ojx_compile_requires_expression PROPERTIES
    FIXTURES_REQUIRED ojx_requires_expression_bundle
    FIXTURES_SETUP ojx_requires_expression_executable
)

add_test(NAME ojx_run_requires_expression COMMAND "${OJX_REQUIRES_EXE}")
set_tests_properties(ojx_run_requires_expression PROPERTIES
    FIXTURES_REQUIRED ojx_requires_expression_executable
)

find_program(OJX_CLANG_TIDY_EXECUTABLE
    NAMES clang-tidy
    HINTS "$ENV{HOME}/Qt/Tools/QtCreator/libexec/qtcreator/clang/bin"
)
if(OJX_CLANG_TIDY_EXECUTABLE)
    add_test(NAME ojx_clang_frontend_advanced
        COMMAND "${OJX_CLANG_TIDY_EXECUTABLE}" "${OJX_ADVANCED_HEADER}"
            -- -x c++ -std=c++23
    )
    set_tests_properties(ojx_clang_frontend_advanced PROPERTIES
        FIXTURES_REQUIRED ojx_advanced_bundle
    )
endif()

add_test(NAME ojx_reject_system_header
    COMMAND ojx shake
        --entry "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unsupported/main.cpp"
        --output "${CMAKE_CURRENT_BINARY_DIR}/unsupported-submission.h"
)
set_tests_properties(ojx_reject_system_header PROPERTIES
    WILL_FAIL TRUE
)

add_test(NAME ojx_reject_compiler_extension
    COMMAND ojx shake
        --entry "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unsupported-extension/main.cpp"
        --output "${CMAKE_CURRENT_BINARY_DIR}/extension-submission.h"
)
set_tests_properties(ojx_reject_compiler_extension PROPERTIES
    WILL_FAIL TRUE
)

set(OJX_PROFILE_EXTENSION_BUNDLE
    "${CMAKE_CURRENT_BINARY_DIR}/profile-extension-submission.cpp")
add_test(NAME ojx_bundle_profile_compiler_extension
    COMMAND ojx shake
        --entry "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unsupported-extension/main.cpp"
        --output "${OJX_PROFILE_EXTENSION_BUNDLE}"
        --portability profile
)
set_tests_properties(ojx_bundle_profile_compiler_extension PROPERTIES
    FIXTURES_SETUP ojx_profile_extension_bundle
)
add_test(NAME ojx_assert_profile_compiler_extension
    COMMAND "${CMAKE_COMMAND}"
        -DBUNDLE=${OJX_PROFILE_EXTENSION_BUNDLE}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/assert_profile_extension.cmake"
)
set_tests_properties(ojx_assert_profile_compiler_extension PROPERTIES
    FIXTURES_REQUIRED ojx_profile_extension_bundle
)

add_test(NAME ojx_reject_binary_dependency
    COMMAND ojx shake
        --entry "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/binary-dependency/main.cpp"
        --output "${CMAKE_CURRENT_BINARY_DIR}/binary-dependency-submission.h"
)
set_tests_properties(ojx_reject_binary_dependency PROPERTIES
    WILL_FAIL TRUE
)

set(OJX_FORCED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/forced")
set(OJX_FORCED_HEADER "${CMAKE_CURRENT_BINARY_DIR}/forced-submission.h")
set(OJX_FORCED_EXE "${CMAKE_CURRENT_BINARY_DIR}/forced-submission")

add_test(NAME ojx_bundle_forced
    COMMAND ojx shake
        --entry "${OJX_FORCED_DIR}/main.cpp"
        --compdb "${OJX_FORCED_DIR}/compile_commands.json"
        --output "${OJX_FORCED_HEADER}"
        --vendor-root "${OJX_FORCED_DIR}/include"
)
set_tests_properties(ojx_bundle_forced PROPERTIES
    PASS_REGULAR_EXPRESSION "verified"
    FIXTURES_SETUP ojx_forced_bundle
)

add_test(NAME ojx_compile_forced
    COMMAND "${CMAKE_CXX_COMPILER}" -std=c++23 -x c++
        "${OJX_FORCED_HEADER}" -o "${OJX_FORCED_EXE}"
)
set_tests_properties(ojx_compile_forced PROPERTIES
    FIXTURES_REQUIRED ojx_forced_bundle
    FIXTURES_SETUP ojx_forced_executable
)

add_test(NAME ojx_run_forced COMMAND "${OJX_FORCED_EXE}")
set_tests_properties(ojx_run_forced PROPERTIES
    FIXTURES_REQUIRED ojx_forced_executable
)

set(OJX_DIFFERENTIAL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/differential")
set(OJX_DIFFERENTIAL_HEADER "${CMAKE_CURRENT_BINARY_DIR}/differential-submission.h")
set(OJX_DIFFERENTIAL_ORIGINAL "${CMAKE_CURRENT_BINARY_DIR}/differential-original")
set(OJX_DIFFERENTIAL_BUNDLE "${CMAKE_CURRENT_BINARY_DIR}/differential-bundle")

add_test(NAME ojx_bundle_differential
    COMMAND ojx shake
        --entry "${OJX_DIFFERENTIAL_DIR}/main.cpp"
        --compdb "${OJX_DIFFERENTIAL_DIR}/compile_commands.json"
        --output "${OJX_DIFFERENTIAL_HEADER}"
        --vendor-root "${OJX_DIFFERENTIAL_DIR}/include"
)
set_tests_properties(ojx_bundle_differential PROPERTIES
    FIXTURES_SETUP ojx_differential_header
)

add_test(NAME ojx_compile_differential_original
    COMMAND "${CMAKE_CXX_COMPILER}" -std=c++23
        -I "${OJX_DIFFERENTIAL_DIR}/include"
        "${OJX_DIFFERENTIAL_DIR}/main.cpp"
        -o "${OJX_DIFFERENTIAL_ORIGINAL}"
)
set_tests_properties(ojx_compile_differential_original PROPERTIES
    FIXTURES_SETUP ojx_differential_original
)

add_test(NAME ojx_compile_differential_bundle
    COMMAND "${CMAKE_CXX_COMPILER}" -std=c++23 -x c++
        "${OJX_DIFFERENTIAL_HEADER}" -o "${OJX_DIFFERENTIAL_BUNDLE}"
)
set_tests_properties(ojx_compile_differential_bundle PROPERTIES
    FIXTURES_REQUIRED ojx_differential_header
    FIXTURES_SETUP ojx_differential_bundle
)

add_test(NAME ojx_compare_differential
    COMMAND ojx_differential_runner
        "${OJX_DIFFERENTIAL_ORIGINAL}"
        "${OJX_DIFFERENTIAL_BUNDLE}"
        "${OJX_DIFFERENTIAL_DIR}/case1.in"
        "${OJX_DIFFERENTIAL_DIR}/case2.in"
        "${OJX_DIFFERENTIAL_DIR}/case3.in"
)
set_tests_properties(ojx_compare_differential PROPERTIES
    FIXTURES_REQUIRED "ojx_differential_original;ojx_differential_bundle"
    PASS_REGULAR_EXPRESSION "differential outputs match"
)

set(OJX_NITORI_V3_ROOT "/home/tnuzy/NitoriSTL")
if(EXISTS "${OJX_NITORI_V3_ROOT}/src-v3/view.hpp")
    set(OJX_NITORI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/nitori-v3")
    set(OJX_NITORI_HEADER "${CMAKE_CURRENT_BINARY_DIR}/nitori-v3-submission.h")
    set(OJX_NITORI_EXE "${CMAKE_CURRENT_BINARY_DIR}/nitori-v3-submission")

    add_test(NAME ojx_bundle_nitori_v3_slice
        COMMAND ojx shake
            --entry "${OJX_NITORI_DIR}/main.cpp"
            --compdb "${OJX_NITORI_DIR}/compile_commands.json"
            --output "${OJX_NITORI_HEADER}"
            --vendor-root "${OJX_NITORI_V3_ROOT}"
    )
    set_tests_properties(ojx_bundle_nitori_v3_slice PROPERTIES
        PASS_REGULAR_EXPRESSION "declaration segments.*verified"
        FIXTURES_SETUP ojx_nitori_v3_bundle
    )

    add_test(NAME ojx_audit_nitori_v3_slice
        COMMAND "${CMAKE_COMMAND}"
            -DBUNDLE=${OJX_NITORI_HEADER}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/assert_nitori_slice.cmake"
    )
    set_tests_properties(ojx_audit_nitori_v3_slice PROPERTIES
        FIXTURES_REQUIRED ojx_nitori_v3_bundle
    )

    add_test(NAME ojx_explain_nitori_v3_slice
        COMMAND ojx explain
            --entry "${OJX_NITORI_DIR}/main.cpp"
            --compdb "${OJX_NITORI_DIR}/compile_commands.json"
            --vendor-root "${OJX_NITORI_V3_ROOT}"
            --why nrange
    )
    set_tests_properties(ojx_explain_nitori_v3_slice PROPERTIES
        PASS_REGULAR_EXPRESSION
            "declaration dependency: nrange;main.*entry point main;nrange.*referenced symbol nrange"
    )

    add_test(NAME ojx_compile_nitori_v3_slice
        COMMAND "${CMAKE_CXX_COMPILER}" -std=c++23 -pedantic-errors -x c++
            "${OJX_NITORI_HEADER}" -o "${OJX_NITORI_EXE}"
    )
    set_tests_properties(ojx_compile_nitori_v3_slice PROPERTIES
        FIXTURES_REQUIRED ojx_nitori_v3_bundle
        FIXTURES_SETUP ojx_nitori_v3_executable
    )

    add_test(NAME ojx_run_nitori_v3_slice COMMAND "${OJX_NITORI_EXE}")
    set_tests_properties(ojx_run_nitori_v3_slice PROPERTIES
        FIXTURES_REQUIRED ojx_nitori_v3_executable
    )
endif()
