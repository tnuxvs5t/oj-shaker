#include "ojx/bundler.hpp"
#include "ojx/compile_database.hpp"
#include "ojx/model.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <unistd.h>

namespace {

namespace fs = std::filesystem;

constexpr std::string_view usage_text =
    "usage:\n"
    "  ojx shake --entry FILE [--compdb FILE|DIR] --output FILE\n"
    "            [--vendor-root DIR ...] [--portability iso|profile]\n"
    "  ojx explain --entry FILE [--compdb FILE|DIR]\n"
    "              [--vendor-root DIR ...] [--portability iso|profile] --why NAME\n"
    "  ojx audit FILE\n"
    "  ojx --help\n"
    "  ojx --version\n";

[[noreturn]] void usage_error(const std::string& message) {
    throw std::runtime_error(message + "\n" + std::string(usage_text));
}

ojx::PortabilityPolicy parse_portability(std::string_view value) {
    if (value == "iso") return ojx::PortabilityPolicy::iso;
    if (value == "profile") return ojx::PortabilityPolicy::compiler_profile;
    usage_error("unknown portability policy: " + std::string(value));
}

fs::path absolute_normalized(const fs::path& path) {
    std::error_code error;
    fs::path absolute = fs::absolute(path, error);
    if (error) absolute = path;
    fs::path canonical = fs::weakly_canonical(absolute, error);
    return error ? absolute.lexically_normal() : canonical;
}

std::string read_file(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("cannot open file: " + path.string());
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

void rename_checked(const fs::path& from, const fs::path& to,
                    const std::string& action) {
    std::error_code error;
    fs::rename(from, to, error);
    if (error) {
        throw std::runtime_error(action + ": " + error.message());
    }
}

void transactional_publish(const fs::path& temporary_bundle,
                           const fs::path& bundle,
                           const fs::path& temporary_map,
                           const fs::path& map) {
    const std::string suffix = ".ojx-backup-" + std::to_string(::getpid());
    const fs::path bundle_backup = bundle.string() + suffix;
    const fs::path map_backup = map.string() + suffix;
    bool bundle_backed_up = false;
    bool map_backed_up = false;
    bool bundle_published = false;
    bool map_published = false;

    try {
        if (fs::exists(bundle)) {
            rename_checked(bundle, bundle_backup, "cannot stage old bundle");
            bundle_backed_up = true;
        }
        if (fs::exists(map)) {
            rename_checked(map, map_backup, "cannot stage old source map");
            map_backed_up = true;
        }
        rename_checked(temporary_bundle, bundle, "cannot publish bundle");
        bundle_published = true;
        rename_checked(temporary_map, map, "cannot publish source map");
        map_published = true;

        std::error_code ignored;
        if (bundle_backed_up) fs::remove(bundle_backup, ignored);
        if (map_backed_up) fs::remove(map_backup, ignored);
    } catch (...) {
        std::error_code ignored;
        if (map_published) fs::remove(map, ignored);
        if (bundle_published) fs::remove(bundle, ignored);
        if (map_backed_up) fs::rename(map_backup, map, ignored);
        if (bundle_backed_up) fs::rename(bundle_backup, bundle, ignored);
        fs::remove(temporary_bundle, ignored);
        fs::remove(temporary_map, ignored);
        throw;
    }
}

ojx::ShakeOptions parse_shake(int argc, char** argv) {
    ojx::ShakeOptions options;
    for (int index = 2; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        auto take_path = [&]() -> fs::path {
            if (++index >= argc) usage_error(std::string(argument) + " needs a path");
            return fs::path(argv[index]);
        };
        if (argument == "--entry") options.entry = take_path();
        else if (argument == "--compdb") options.compilation_database = take_path();
        else if (argument == "--output") options.output = take_path();
        else if (argument == "--vendor-root") options.vendor_roots.push_back(take_path());
        else if (argument == "--portability") {
            if (++index >= argc) usage_error("--portability needs iso or profile");
            options.portability_policy = parse_portability(argv[index]);
        }
        else usage_error("unknown shake option: " + std::string(argument));
    }
    if (options.entry.empty()) usage_error("shake requires --entry");
    if (options.output.empty()) usage_error("shake requires --output");
    options.entry = absolute_normalized(options.entry);
    options.output = fs::absolute(options.output).lexically_normal();
    if (!fs::exists(options.entry)) {
        throw std::runtime_error("entry does not exist: " + options.entry.string());
    }
    if (!options.compilation_database.empty()) {
        options.compilation_database = absolute_normalized(options.compilation_database);
    }
    for (fs::path& root : options.vendor_roots) root = absolute_normalized(root);
    return options;
}

ojx::CompileCommand compile_command_for(const ojx::ShakeOptions& options) {
    if (!options.compilation_database.empty()) {
        return ojx::load_compile_command(options.compilation_database, options.entry);
    }
    return ojx::CompileCommand{
        options.entry.parent_path(), options.entry,
        {"c++", "-std=c++23", "-c", options.entry.string()}
    };
}

int run_shake(int argc, char** argv) {
    ojx::ShakeOptions options = parse_shake(argc, argv);
    const ojx::CompileCommand command = compile_command_for(options);
    ojx::BundleResult bundle = ojx::make_bundle(options, command);
    if (!bundle.preprocess_stderr.empty()) {
        std::cerr << "ojx: preprocessor diagnostics:\n" << bundle.preprocess_stderr;
        if (bundle.preprocess_stderr.back() != '\n') std::cerr << '\n';
    }

    std::error_code error;
    fs::create_directories(options.output.parent_path(), error);
    if (error) {
        throw std::runtime_error("cannot create output directory: " + error.message());
    }
    const std::string temporary_suffix = ".ojx-tmp-" + std::to_string(::getpid());
    const fs::path temporary = options.output.string() + temporary_suffix;
    const fs::path source_map = options.output.string() + ".map.json";
    const fs::path temporary_map = source_map.string() + temporary_suffix;
    auto stage = [&] {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            throw std::runtime_error("cannot write temporary bundle: " + temporary.string());
        }
        output << bundle.text;
        output.close();
        ojx::write_source_map(temporary_map, bundle, command);
    };

    try {
        stage();
        try {
            ojx::verify_bundle(options, command, temporary);
        } catch (const ojx::BundleVerificationError& primary) {
            options.standard_header_policy = ojx::StandardHeaderPolicy::preserve_active;
            bundle = ojx::make_bundle(options, command);
            bundle.diagnostics.push_back(
                "inferred standard-header candidate failed verification; "
                "preserved all active public standard includes");
            stage();
            try {
                ojx::verify_bundle(options, command, temporary);
            } catch (const ojx::BundleVerificationError& header_fallback) {
                options.declaration_dependency_policy =
                    ojx::DeclarationDependencyPolicy::token;
                bundle = ojx::make_bundle(options, command);
                bundle.diagnostics.push_back(
                    "semantic declaration candidate failed verification; "
                    "used conservative token dependencies and active standard includes");
                stage();
                try {
                    ojx::verify_bundle(options, command, temporary);
                } catch (const ojx::BundleVerificationError& token_fallback) {
                    throw std::runtime_error(
                        std::string(primary.what()) +
                        "\nojx: active standard-header fallback also failed\n" +
                        header_fallback.what() +
                        "\nojx: conservative token fallback also failed\n" +
                        token_fallback.what());
                }
            }
        }
        transactional_publish(temporary, options.output, temporary_map, source_map);
    } catch (...) {
        fs::remove(temporary, error);
        fs::remove(temporary_map, error);
        throw;
    }

    std::cout << "ojx: retained " << bundle.retained_declarations << '/'
              << bundle.declaration_slices.size() << " declaration segments from "
              << bundle.retained_macros << '/' << bundle.macro_slices.size()
              << " macro directives across "
              << bundle.embedded_files.size() << " scanned files and "
              << bundle.standard_headers.size() << " standard headers into "
              << options.output << " (verified, portability="
              << bundle.portability_policy << ", compiler extensions="
              << bundle.compiler_extensions.size() << ")\n";
    return 0;
}

int run_explain(int argc, char** argv) {
    ojx::ShakeOptions options;
    std::string needle;
    for (int index = 2; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        auto take_value = [&]() -> std::string {
            if (++index >= argc) usage_error(std::string(argument) + " needs a value");
            return argv[index];
        };
        if (argument == "--entry") options.entry = take_value();
        else if (argument == "--compdb") options.compilation_database = take_value();
        else if (argument == "--vendor-root") options.vendor_roots.emplace_back(take_value());
        else if (argument == "--portability") {
            options.portability_policy = parse_portability(take_value());
        }
        else if (argument == "--why") needle = take_value();
        else usage_error("unknown explain option: " + std::string(argument));
    }
    if (options.entry.empty()) usage_error("explain requires --entry");
    if (needle.empty()) usage_error("explain requires --why");
    options.entry = absolute_normalized(options.entry);
    if (!options.compilation_database.empty()) {
        options.compilation_database = absolute_normalized(options.compilation_database);
    }
    for (fs::path& root : options.vendor_roots) root = absolute_normalized(root);
    const ojx::CompileCommand command = compile_command_for(options);
    const ojx::BundleResult bundle = ojx::make_bundle(options, command);
    std::cout << ojx::explain_dependency(bundle, options.entry, needle);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--version") {
            std::cout << "oj-shaker-X 0.3.0-dev\n";
            return 0;
        }
        if (argc == 2 && (std::string_view(argv[1]) == "--help" ||
                          std::string_view(argv[1]) == "help")) {
            std::cout << usage_text;
            return 0;
        }
        if (argc >= 2 && std::string_view(argv[1]) == "shake") {
            return run_shake(argc, argv);
        }
        if (argc >= 2 && std::string_view(argv[1]) == "explain") {
            return run_explain(argc, argv);
        }
        if (argc == 3 && std::string_view(argv[1]) == "audit") {
            ojx::audit_bundle(read_file(argv[2]));
            std::cout << "ojx: standard-only include audit passed\n";
            return 0;
        }
        usage_error(argc < 2 ? "missing command" : "unknown command");
    } catch (const std::exception& error) {
        std::cerr << "ojx: " << error.what() << '\n';
        return 2;
    }
}
