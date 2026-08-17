#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace ojx {

namespace fs = std::filesystem;

struct CompileCommand {
    fs::path directory;
    fs::path file;
    std::vector<std::string> arguments;
};

enum class StandardHeaderPolicy {
    inferred,
    preserve_active
};

enum class DeclarationDependencyPolicy {
    semantic,
    token
};

enum class PortabilityPolicy {
    iso,
    compiler_profile
};

struct ShakeOptions {
    fs::path entry;
    fs::path compilation_database;
    fs::path output;
    std::vector<fs::path> vendor_roots;
    StandardHeaderPolicy standard_header_policy = StandardHeaderPolicy::inferred;
    DeclarationDependencyPolicy declaration_dependency_policy =
        DeclarationDependencyPolicy::semantic;
    PortabilityPolicy portability_policy = PortabilityPolicy::iso;
};

struct SourceSpan {
    fs::path source;
    std::size_t output_begin = 0;
    std::size_t output_end = 0;
};

struct DependencyEdge {
    fs::path from;
    fs::path to;
    std::string spelling;
    bool standard = false;
};

struct DeclarationSlice {
    fs::path source;
    std::size_t source_begin_line = 0;
    std::size_t source_end_line = 0;
    std::vector<std::string> definitions;
    std::vector<std::string> references;
    bool retained = false;
    std::string reason;
};

struct MacroSlice {
    fs::path source;
    std::size_t source_line = 0;
    std::string name;
    std::vector<std::string> references;
    bool definition = false;
    bool undefinition = false;
    bool retained = false;
    std::string reason;
};

struct BundleResult {
    std::string text;
    std::vector<SourceSpan> spans;
    std::vector<fs::path> embedded_files;
    std::vector<fs::path> retained_files;
    std::vector<fs::path> license_files;
    std::vector<std::string> standard_headers;
    std::string standard_header_policy = "inferred";
    std::string declaration_dependency_policy = "semantic";
    std::string semantic_backend;
    std::string portability_policy = "iso";
    std::vector<std::string> compiler_extensions;
    std::vector<DependencyEdge> dependencies;
    std::vector<std::string> diagnostics;
    std::vector<std::string> preprocess_arguments;
    std::string preprocess_stderr;
    std::vector<DeclarationSlice> declaration_slices;
    std::size_t retained_declarations = 0;
    std::vector<MacroSlice> macro_slices;
    std::size_t retained_macros = 0;
};

} // namespace ojx
