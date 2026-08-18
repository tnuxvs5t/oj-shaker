#include "ojx/bundler.hpp"
#include "ojx/compile_database.hpp"
#include "ojx/slicer.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

template <class Function>
void require_throws(Function&& function, const std::string& message) {
    try {
        function();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error(message);
}

} // namespace

int main() {
    try {
        const std::vector<std::string> split = ojx::split_posix_command(
            "g++ -DNAME='hello world' \"two words.cpp\" -Ipath\\ with\\ spaces");
        require(split == std::vector<std::string>({
                    "g++", "-DNAME=hello world", "two words.cpp", "-Ipath with spaces"}),
                "POSIX command splitting changed argument boundaries");

        ojx::audit_bundle("#include <vector>\nint main() {}\n");
        require_throws(
            [] { ojx::audit_bundle("#include <bits/stdc++.h>\n"); },
            "audit accepted a compiler-private header");
        require_throws(
            [] { ojx::audit_bundle("#include \"project.hpp\"\n"); },
            "audit accepted an unresolved project header");

        const std::string raw_string =
            "const char* text = R\"tag(\n#include <not-a-header.hpp>\n)tag\";\n"
            "#include <array>\n";
        ojx::audit_bundle(raw_string);
        ojx::audit_bundle("const char* text = \"__builtin_popcount __int128\";\n");
        require_throws(
            [] { ojx::audit_bundle("int x = __builtin_popcount(7);\n"); },
            "audit accepted a compiler builtin");
        require_throws(
            [] { ojx::audit_bundle("__int128 value = 0;\n"); },
            "audit accepted a non-standard integer type");
        require_throws(
            [] { ojx::audit_bundle("__int128_t value = 0;\n"); },
            "audit accepted a typedef spelling of a non-standard integer type");
        const ojx::AuditResult profile_extensions = ojx::audit_bundle(
            "__int128 value = 0; __uint128_t other = 1;\n",
            ojx::PortabilityPolicy::compiler_profile);
        require(profile_extensions.compiler_extensions ==
                    std::vector<std::string>({"__int128", "__uint128_t"}),
                "profile audit did not preserve compiler-extension evidence");
        require_throws(
            [] { ojx::audit_bundle("const char* built = __DATE__;\n"); },
            "audit accepted a non-reproducible date macro");
        require_throws(
            [] {
                ojx::audit_bundle("const char* built = __DATE__;\n",
                                  ojx::PortabilityPolicy::compiler_profile);
            },
            "profile audit accepted a non-reproducible date macro");
        require_throws(
            [] { ojx::audit_bundle("#pragma GCC optimize(\"O3\")\n"); },
            "audit accepted a compiler pragma");
        const ojx::AuditResult profile_pragma = ojx::audit_bundle(
            "#pragma GCC optimize(\"O3\")\n",
            ojx::PortabilityPolicy::compiler_profile);
        require(profile_pragma.compiler_extensions ==
                    std::vector<std::string>({"#pragma"}),
                "profile audit did not preserve compiler-directive evidence");
        require_throws(
            [] { ojx::audit_bundle("#  pragma once\n"); },
            "audit accepted a spaced compiler pragma");

        ojx::ShakeOptions module_options;
        module_options.entry = "/nonexistent/main.cpp";
        ojx::CompileCommand module_command{
            "/nonexistent", module_options.entry,
            {"g++", "-std=c++23", "-fmodules-ts", "main.cpp"}
        };
        require_throws(
            [&] { (void)ojx::make_bundle(module_options, module_command); },
            "bundler accepted an unsupported module profile");

        const std::string sliced_input =
            "#include <iostream>\n"
            "#line 1 \"/tmp/ojx-slice-main.cpp\"\n"
            "using namespace std;\n"
            "template<class T> struct dead_box { T value; };\n"
            "int leaf() { return 7; }\n"
            "int used() { return leaf(); }\n"
            "int dead() { return 9; }\n"
            "int main() { const char* text = \"dead dead_box\"; return used() == 7 ? 0 : text[0]; }\n";
        const ojx::SliceResult sliced = ojx::slice_translation_unit(
            sliced_input, "/tmp/ojx-slice-main.cpp");
        require(sliced.text.find("int main") != std::string::npos,
                "slicer dropped the entry point");
        require(sliced.text.find("int used") != std::string::npos,
                "slicer dropped a reachable function");
        require(sliced.text.find("int leaf") != std::string::npos,
                "slicer dropped a transitive function dependency");
        require(sliced.text.find("int dead()") == std::string::npos,
                "slicer retained an unreachable function");
        require(sliced.text.find("struct dead_box") == std::string::npos,
                "identifiers inside a string literal created a false dependency");

        const std::string constrained_input =
            "#line 1 \"/tmp/ojx-constrained.cpp\"\n"
            "template<class V>\n"
            "requires requires(V& value) { value.inverse(value[0]); }\n"
            "constexpr int dead_constrained(V&) { return 9; }\n"
            "template<class A> constexpr int kept_template(A) { return 7; }\n"
            "int main() { return kept_template(0) == 7 ? 0 : 1; }\n";
        for (const ojx::DeclarationDependencyPolicy policy : {
                 ojx::DeclarationDependencyPolicy::semantic,
                 ojx::DeclarationDependencyPolicy::token}) {
            const ojx::SliceResult constrained = ojx::slice_translation_unit(
                constrained_input, "/tmp/ojx-constrained.cpp", {},
                ojx::StandardHeaderPolicy::inferred, policy);
            require(constrained.text.find("kept_template") != std::string::npos,
                    "slicer dropped a reachable template after a requires-expression");
            require(constrained.text.find("dead_constrained") == std::string::npos,
                    "slicer retained an unreachable constrained template");
            require(constrained.text.find("requires requires") == std::string::npos,
                    "slicer emitted an orphan requires-expression template head");
        }

        const std::string overload_input =
            "#line 1 \"/tmp/ojx-overload.cpp\"\n"
            "int pick(int x) { return x; }\n"
            "long pick(long x) { return x + 1; }\n"
            "int unused() { return 0; }\n"
            "int main() { return pick(3); }\n";
        const ojx::SliceResult overload = ojx::slice_translation_unit(
            overload_input, "/tmp/ojx-overload.cpp");
        require(overload.text.find("int pick") != std::string::npos,
                "slicer dropped the selected overload");
#ifdef OJX_TEST_HAS_LIBCLANG
        require(overload.semantic_backend.starts_with("libclang "),
                "configured libclang backend did not analyze a valid translation unit");
        require(overload.text.find("long pick") == std::string::npos,
                "semantic slicing retained an unselected overload");
#else
        require(overload.text.find("long pick") != std::string::npos,
                "token fallback stopped retaining the conservative overload set");
#endif
        require(overload.text.find("int unused") == std::string::npos,
                "slicer retained an unrelated overload fixture declaration");

        const std::string namespace_input =
            "#line 1 \"/tmp/ojx-namespace.cpp\"\n"
            "namespace api {\n"
            "int leaf() { return 4; }\n"
            "int used() { return leaf(); }\n"
            "int dead() { return 9; }\n"
            "}\n"
            "int main() { return api::used() == 4 ? 0 : 1; }\n";
        const ojx::SliceResult namespace_slice = ojx::slice_translation_unit(
            namespace_input, "/tmp/ojx-namespace.cpp");
        require(namespace_slice.text.find("namespace api") != std::string::npos,
                "slicer lost a required namespace wrapper");
        require(namespace_slice.text.find("int used") != std::string::npos &&
                    namespace_slice.text.find("int leaf") != std::string::npos,
                "slicer dropped a reachable declaration inside a namespace");
        require(namespace_slice.text.find("int dead") == std::string::npos,
                "slicer retained an unreachable declaration inside a namespace");

        const std::string shadow_input =
            "#line 1 \"/tmp/ojx-shadow.cpp\"\n"
            "int seed() { return 9; }\n"
            "struct box { int get(int seed) const { return seed; } };\n"
            "int main() { return box{}.get(0); }\n";
        const ojx::SliceResult shadow_slice = ojx::slice_translation_unit(
            shadow_input, "/tmp/ojx-shadow.cpp");
#ifdef OJX_TEST_HAS_LIBCLANG
        require(shadow_slice.text.find("int seed()") == std::string::npos,
                "a function parameter created a false global dependency");
#else
        require(shadow_slice.text.find("int seed()") != std::string::npos,
                "token fallback unexpectedly stopped being conservative");
#endif

        const std::string qualified_input =
            "#line 1 \"/tmp/ojx-qualified.cpp\"\n"
            "namespace left { int pick() { return 1; } }\n"
            "namespace right { int pick() { return 2; } }\n"
            "int main() { return left::pick() == 1 ? 0 : 1; }\n";
        const ojx::SliceResult qualified_slice = ojx::slice_translation_unit(
            qualified_input, "/tmp/ojx-qualified.cpp");
        require(qualified_slice.text.find("namespace left") != std::string::npos,
                "slicer dropped the explicitly qualified declaration");
#ifdef OJX_TEST_HAS_LIBCLANG
        require(qualified_slice.text.find("namespace right") == std::string::npos,
                "a qualified reference retained the same name in another namespace");
#else
        require(qualified_slice.text.find("namespace right") != std::string::npos,
                "token fallback unexpectedly stopped retaining same-name declarations");
#endif

        std::cout << "ojx unit tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "unit failure: " << error.what() << '\n';
        return 1;
    }
}
