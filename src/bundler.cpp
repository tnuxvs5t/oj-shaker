#include "ojx/bundler.hpp"
#include "ojx/slicer.hpp"

#include "ojx/process.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <unordered_set>

namespace ojx {
namespace {

const std::unordered_set<std::string>& standard_headers() {
    static const std::unordered_set<std::string> headers = {
        "algorithm", "any", "array", "atomic", "barrier", "bit",
        "bitset", "cassert", "cctype", "cerrno", "cfenv", "cfloat",
        "charconv", "chrono", "cinttypes", "ciso646", "climits",
        "clocale", "cmath", "codecvt", "compare", "complex", "concepts",
        "condition_variable", "coroutine", "csetjmp", "csignal",
        "cstdalign", "cstdarg", "cstdbool", "cstddef", "cstdint",
        "cstdio", "cstdlib", "cstring", "ctgmath", "ctime", "cuchar",
        "cwchar", "cwctype", "deque", "exception", "execution",
        "expected", "filesystem", "flat_map", "flat_set", "format",
        "forward_list", "fstream", "functional", "future", "generator",
        "initializer_list", "iomanip", "ios", "iosfwd", "iostream",
        "istream", "iterator", "latch", "limits", "list", "locale",
        "map", "mdspan", "memory", "memory_resource", "mutex", "new",
        "numbers", "numeric", "optional", "ostream", "print", "queue",
        "random", "ranges", "ratio", "regex", "scoped_allocator",
        "semaphore", "set", "shared_mutex", "source_location", "span",
        "spanstream", "sstream", "stack", "stacktrace", "stdexcept",
        "stdfloat", "stop_token", "streambuf", "string", "string_view",
        "strstream", "syncstream", "system_error", "thread", "tuple",
        "type_traits", "typeindex", "typeinfo", "unordered_map",
        "unordered_set", "utility", "valarray", "variant", "vector",
        "version",
        "assert.h", "ctype.h", "errno.h", "fenv.h", "float.h",
        "inttypes.h", "iso646.h", "limits.h", "locale.h", "math.h",
        "setjmp.h", "signal.h", "stdalign.h", "stdarg.h", "stdatomic.h",
        "stdbool.h", "stddef.h", "stdint.h", "stdio.h", "stdlib.h",
        "string.h", "tgmath.h", "time.h", "uchar.h",
        "wchar.h", "wctype.h"
    };
    return headers;
}

bool is_standard_header(std::string_view name) {
    return standard_headers().contains(std::string(name));
}

bool non_reproducible_token(std::string_view token) {
    static const std::unordered_set<std::string> exact = {
        "__BASE_FILE__", "__COUNTER__", "__DATE__", "__FILE_NAME__",
        "__INCLUDE_LEVEL__", "__TIMESTAMP__", "__TIME__"
    };
    return exact.contains(std::string(token));
}

bool compiler_extension_token(std::string_view token) {
    static const std::unordered_set<std::string> exact = {
        "__asm", "__asm__", "asm", "__attribute", "__attribute__",
        "__declspec", "__extension__", "__float128", "__int128",
        "__int128_t", "__uint128_t",
        "__restrict", "__restrict__", "__typeof", "__typeof__",
        "__vector", "_Float128", "typeof"
    };
    return exact.contains(std::string(token)) || token.starts_with("__builtin_");
}

void record_unique(std::vector<std::string>& values, std::string value) {
    if (std::find(values.begin(), values.end(), value) == values.end()) {
        values.push_back(std::move(value));
    }
}

std::string trim(std::string_view value) {
    std::size_t begin = 0;
    while (begin < value.size() &&
           std::isspace(static_cast<unsigned char>(value[begin])) != 0) {
        ++begin;
    }
    std::size_t end = value.size();
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(value[end - 1])) != 0) {
        --end;
    }
    return std::string(value.substr(begin, end - begin));
}

fs::path normalized(const fs::path& path) {
    std::error_code error;
    fs::path result = fs::weakly_canonical(path, error);
    return error ? path.lexically_normal() : result;
}

bool path_within(const fs::path& child, const fs::path& root) {
    const fs::path normalized_child = normalized(child);
    const fs::path normalized_root = normalized(root);
    auto child_part = normalized_child.begin();
    auto root_part = normalized_root.begin();
    for (; root_part != normalized_root.end(); ++root_part, ++child_part) {
        if (child_part == normalized_child.end() || *child_part != *root_part) {
            return false;
        }
    }
    return true;
}

struct IncludeDirective {
    std::string name;
    bool angled = false;
    bool include_next = false;
};

std::optional<IncludeDirective> parse_include(std::string_view line) {
    std::size_t position = 0;
    while (position < line.size() &&
           std::isspace(static_cast<unsigned char>(line[position])) != 0) {
        ++position;
    }
    if (position >= line.size() || line[position++] != '#') {
        return std::nullopt;
    }
    while (position < line.size() &&
           std::isspace(static_cast<unsigned char>(line[position])) != 0) {
        ++position;
    }
    const std::size_t word_begin = position;
    while (position < line.size() &&
           (std::isalnum(static_cast<unsigned char>(line[position])) != 0 ||
            line[position] == '_')) {
        ++position;
    }
    const std::string_view word = line.substr(word_begin, position - word_begin);
    if (word != "include" && word != "include_next") {
        return std::nullopt;
    }
    while (position < line.size() &&
           std::isspace(static_cast<unsigned char>(line[position])) != 0) {
        ++position;
    }
    if (position >= line.size()) {
        return IncludeDirective{"", false, word == "include_next"};
    }
    const char opening = line[position++];
    const char closing = opening == '<' ? '>' : opening == '"' ? '"' : '\0';
    if (closing == '\0') {
        return IncludeDirective{trim(line.substr(position - 1)), false,
                                word == "include_next"};
    }
    const std::size_t name_begin = position;
    while (position < line.size() && line[position] != closing) {
        ++position;
    }
    if (position >= line.size()) {
        return IncludeDirective{"", opening == '<', word == "include_next"};
    }
    return IncludeDirective{std::string(line.substr(name_begin, position - name_begin)),
                            opening == '<', word == "include_next"};
}

std::string_view directive_word(std::string_view line) {
    std::size_t position = 0;
    while (position < line.size() &&
           std::isspace(static_cast<unsigned char>(line[position])) != 0) {
        ++position;
    }
    if (position >= line.size() || line[position++] != '#') return {};
    while (position < line.size() &&
           std::isspace(static_cast<unsigned char>(line[position])) != 0) {
        ++position;
    }
    const std::size_t begin = position;
    while (position < line.size() &&
           (std::isalnum(static_cast<unsigned char>(line[position])) != 0 ||
            line[position] == '_')) {
        ++position;
    }
    return line.substr(begin, position - begin);
}

struct LineMarker {
    std::size_t line = 0;
    std::string file;
    std::vector<int> flags;
};

std::optional<LineMarker> parse_line_marker(std::string_view line) {
    std::size_t position = 0;
    if (position >= line.size() || line[position++] != '#') {
        return std::nullopt;
    }
    while (position < line.size() && line[position] == ' ') ++position;
    if (position >= line.size() ||
        std::isdigit(static_cast<unsigned char>(line[position])) == 0) {
        return std::nullopt;
    }
    std::size_t line_number = 0;
    while (position < line.size() &&
           std::isdigit(static_cast<unsigned char>(line[position])) != 0) {
        line_number = line_number * 10 +
                      static_cast<std::size_t>(line[position++] - '0');
    }
    while (position < line.size() && line[position] == ' ') ++position;
    if (position >= line.size() || line[position++] != '"') {
        return std::nullopt;
    }

    std::string file;
    while (position < line.size()) {
        const char ch = line[position++];
        if (ch == '"') break;
        if (ch == '\\' && position < line.size()) {
            file.push_back(line[position++]);
        } else {
            file.push_back(ch);
        }
    }

    std::vector<int> flags;
    while (position < line.size()) {
        while (position < line.size() && line[position] == ' ') ++position;
        if (position >= line.size() ||
            std::isdigit(static_cast<unsigned char>(line[position])) == 0) {
            break;
        }
        int value = 0;
        while (position < line.size() &&
               std::isdigit(static_cast<unsigned char>(line[position])) != 0) {
            value = value * 10 + (line[position++] - '0');
        }
        flags.push_back(value);
    }
    return LineMarker{line_number, std::move(file), std::move(flags)};
}

bool has_flag(const LineMarker& marker, int wanted) {
    return std::find(marker.flags.begin(), marker.flags.end(), wanted) !=
           marker.flags.end();
}

class LexicalState {
public:
    [[nodiscard]] bool directive_possible() const {
        return !block_comment_ && raw_delimiter_.empty();
    }

    void observe(std::string_view line) {
        std::size_t position = 0;
        while (position < line.size()) {
            if (!raw_delimiter_.empty()) {
                const std::string closing = ")" + raw_delimiter_ + "\"";
                const std::size_t found = line.find(closing, position);
                if (found == std::string_view::npos) return;
                position = found + closing.size();
                raw_delimiter_.clear();
                continue;
            }
            if (block_comment_) {
                const std::size_t found = line.find("*/", position);
                if (found == std::string_view::npos) return;
                position = found + 2;
                block_comment_ = false;
                continue;
            }
            if (position + 1 < line.size() && line[position] == '/' &&
                line[position + 1] == '/') {
                return;
            }
            if (position + 1 < line.size() && line[position] == '/' &&
                line[position + 1] == '*') {
                block_comment_ = true;
                position += 2;
                continue;
            }
            if (position + 1 < line.size() && line[position] == 'R' &&
                line[position + 1] == '"') {
                const std::size_t delimiter_begin = position + 2;
                const std::size_t opening = line.find('(', delimiter_begin);
                if (opening != std::string_view::npos &&
                    opening - delimiter_begin <= 16) {
                    raw_delimiter_ = std::string(line.substr(
                        delimiter_begin, opening - delimiter_begin));
                    position = opening + 1;
                    continue;
                }
            }
            if (line[position] == '"' || line[position] == '\'') {
                const char quote = line[position++];
                while (position < line.size()) {
                    if (line[position] == '\\') {
                        position += std::min<std::size_t>(2, line.size() - position);
                    } else if (line[position++] == quote) {
                        break;
                    }
                }
                continue;
            }
            ++position;
        }
    }

private:
    bool block_comment_ = false;
    std::string raw_delimiter_;
};

std::vector<std::string> preprocess_arguments(const CompileCommand& command,
                                              const fs::path& entry) {
    const std::string extension = entry.extension().string();
    if (extension == ".cppm" || extension == ".ixx" || extension == ".mpp") {
        throw std::runtime_error("C++ module entries are outside the supported boundary");
    }
    for (std::size_t index = 0; index < command.arguments.size(); ++index) {
        const std::string& argument = command.arguments[index];
        const bool module_flag = argument == "-fmodules-ts" ||
            argument == "-fcxx-modules" || argument == "-fimplicit-modules" ||
            argument.starts_with("-fmodule-") || argument.starts_with("-fmodules") ||
            argument.starts_with("-fprebuilt-module-path") ||
            argument.starts_with("/interface");
        const bool pch_flag = argument == "-include-pch" ||
            argument == "-fpch-preprocess" || argument.starts_with("/Yu") ||
            argument.starts_with("/Fp") ||
            (argument == "-x" && index + 1 < command.arguments.size() &&
             command.arguments[index + 1].find("header") != std::string::npos);
        if (module_flag) {
            throw std::runtime_error("C++ modules are unsupported by the concrete-profile backend: " +
                                     argument);
        }
        if (pch_flag) {
            throw std::runtime_error("precompiled headers are unsupported by the concrete-profile backend: " +
                                     argument);
        }
    }
    const std::unordered_set<std::string> remove_flags = {
        "-c", "-S", "-E", "-M", "-MM", "-MD", "-MMD", "-MP", "-MG",
        "-fsyntax-only"
    };
    const std::unordered_set<std::string> remove_with_value = {
        "-o", "-MF", "-MT", "-MQ", "-MJ", "--serialize-diagnostics", "-x"
    };
    std::vector<std::string> result;
    result.reserve(command.arguments.size() + 5);
    const fs::path normalized_entry = normalized(entry);
    std::string input_spelling = normalized_entry.string();

    for (std::size_t index = 0; index < command.arguments.size(); ++index) {
        const std::string& argument = command.arguments[index];
        if (remove_flags.contains(argument)) continue;
        if (remove_with_value.contains(argument)) {
            if (index + 1 < command.arguments.size()) ++index;
            continue;
        }
        if ((argument.starts_with("-o") && argument.size() > 2) ||
            (argument.starts_with("-MF") && argument.size() > 3) ||
            (argument.starts_with("-MT") && argument.size() > 3) ||
            (argument.starts_with("-MQ") && argument.size() > 3) ||
            (argument.starts_with("-MJ") && argument.size() > 3) ||
            argument.starts_with("-Wp,-M")) {
            continue;
        }
        if (!argument.empty() && argument[0] != '-') {
            fs::path possible = argument;
            if (possible.is_relative()) possible = command.directory / possible;
            if (normalized(possible) == normalized_entry) {
                input_spelling = argument;
                continue;
            }
        }
        result.push_back(argument);
    }
    result.push_back("-E");
    result.push_back("-fdirectives-only");
    result.push_back("-dI");
    result.push_back("-x");
    result.push_back("c++");
    result.push_back(input_spelling);
    return result;
}

std::vector<std::string> verification_arguments(const CompileCommand& command,
                                                const fs::path& entry,
                                                const fs::path& bundle,
                                                const fs::path& executable,
                                                PortabilityPolicy portability_policy) {
    const std::unordered_set<std::string> remove_flags = {
        "-c", "-S", "-E", "-M", "-MM", "-MD", "-MMD", "-MP", "-MG",
        "-fsyntax-only"
    };
    const std::unordered_set<std::string> remove_with_value = {
        "-o", "-MF", "-MT", "-MQ", "-MJ", "--serialize-diagnostics", "-x",
        "-I", "-isystem", "-iquote", "-idirafter", "-include", "-imacros",
        "-D", "-U", "-L", "-Xlinker"
    };
    std::vector<std::string> result;
    const fs::path normalized_entry = normalized(entry);
    for (std::size_t index = 0; index < command.arguments.size(); ++index) {
        const std::string& argument = command.arguments[index];
        if (remove_flags.contains(argument)) continue;
        if (remove_with_value.contains(argument)) {
            if (index + 1 < command.arguments.size()) ++index;
            continue;
        }
        if ((argument.starts_with("-o") && argument.size() > 2) ||
            (argument.starts_with("-MF") && argument.size() > 3) ||
            (argument.starts_with("-MT") && argument.size() > 3) ||
            (argument.starts_with("-MQ") && argument.size() > 3) ||
            (argument.starts_with("-MJ") && argument.size() > 3) ||
            (argument.starts_with("-I") && argument.size() > 2) ||
            argument.starts_with("-isystem") || argument.starts_with("-iquote") ||
            argument.starts_with("-idirafter") || argument.starts_with("-include") ||
            argument.starts_with("-imacros") ||
            (argument.starts_with("-D") && argument.size() > 2) ||
            (argument.starts_with("-U") && argument.size() > 2) ||
            (argument.starts_with("-L") && argument.size() > 2) ||
            (argument.starts_with("-l") && argument.size() > 2) ||
            argument.starts_with("-Wl,") ||
            argument.starts_with("-Wp,-M")) {
            continue;
        }
        if (!argument.empty() && argument[0] != '-') {
            fs::path possible = argument;
            if (possible.is_relative()) possible = command.directory / possible;
            if (normalized(possible) == normalized_entry) continue;
            const std::string extension = possible.extension().string();
            if (extension == ".o" || extension == ".obj" || extension == ".a" ||
                extension == ".so" || extension == ".dylib" || extension == ".lib") {
                continue;
            }
        }
        result.push_back(argument);
    }
    if (portability_policy == PortabilityPolicy::iso) {
        result.push_back("-pedantic-errors");
    }
    result.push_back("-x");
    result.push_back("c++");
    result.push_back(normalized(bundle).string());
    result.push_back("-o");
    result.push_back(normalized(executable).string());
    return result;
}

std::string macro_preamble(const std::vector<std::string>& arguments) {
    std::ostringstream output;
    for (std::size_t index = 0; index < arguments.size(); ++index) {
        std::string operation;
        bool define = false;
        if (arguments[index] == "-D" || arguments[index] == "-U") {
            define = arguments[index] == "-D";
            if (index + 1 >= arguments.size()) {
                throw std::runtime_error(arguments[index] + " has no value");
            }
            operation = arguments[++index];
        } else if (arguments[index].starts_with("-D") && arguments[index].size() > 2) {
            define = true;
            operation = arguments[index].substr(2);
        } else if (arguments[index].starts_with("-U") && arguments[index].size() > 2) {
            operation = arguments[index].substr(2);
        } else {
            continue;
        }
        if (operation.find_first_of("\r\n") != std::string::npos) {
            throw std::runtime_error("multiline command-line macro is unsupported");
        }
        if (define) {
            const std::size_t equals = operation.find('=');
            if (equals == std::string::npos) output << "#define " << operation << " 1\n";
            else output << "#define " << operation.substr(0, equals) << ' '
                        << operation.substr(equals + 1) << '\n';
        } else {
            output << "#undef " << operation << '\n';
        }
    }
    return output.str();
}

std::uint64_t fnv1a(std::string_view text) {
    std::uint64_t value = 14695981039346656037ULL;
    for (const unsigned char ch : text) {
        value ^= ch;
        value *= 1099511628211ULL;
    }
    return value;
}

AuditResult audit_portability_tokens(std::string_view text,
                                     PortabilityPolicy portability_policy) {
    AuditResult result;
    bool block_comment = false;
    std::string raw_delimiter;
    std::size_t line = 1;
    std::size_t position = 0;
    while (position < text.size()) {
        if (!raw_delimiter.empty()) {
            const std::string closing = ")" + raw_delimiter + "\"";
            const std::size_t found = text.find(closing, position);
            if (found == std::string_view::npos) return result;
            line += static_cast<std::size_t>(std::count(
                text.begin() + static_cast<std::ptrdiff_t>(position),
                text.begin() + static_cast<std::ptrdiff_t>(found + closing.size()), '\n'));
            position = found + closing.size();
            raw_delimiter.clear();
            continue;
        }
        if (block_comment) {
            const std::size_t found = text.find("*/", position);
            if (found == std::string_view::npos) return result;
            line += static_cast<std::size_t>(std::count(
                text.begin() + static_cast<std::ptrdiff_t>(position),
                text.begin() + static_cast<std::ptrdiff_t>(found + 2), '\n'));
            position = found + 2;
            block_comment = false;
            continue;
        }
        if (position + 1 < text.size() && text[position] == '/' &&
            text[position + 1] == '/') {
            const std::size_t newline = text.find('\n', position + 2);
            if (newline == std::string_view::npos) return result;
            position = newline;
            continue;
        }
        if (position + 1 < text.size() && text[position] == '/' &&
            text[position + 1] == '*') {
            block_comment = true;
            position += 2;
            continue;
        }
        if (position + 1 < text.size() && text[position] == 'R' &&
            text[position + 1] == '"') {
            const std::size_t delimiter_begin = position + 2;
            const std::size_t opening = text.find('(', delimiter_begin);
            if (opening != std::string_view::npos && opening - delimiter_begin <= 16) {
                raw_delimiter = std::string(text.substr(
                    delimiter_begin, opening - delimiter_begin));
                position = opening + 1;
                continue;
            }
        }
        if (text[position] == '"' || text[position] == '\'') {
            const char quote = text[position++];
            while (position < text.size()) {
                if (text[position] == '\n') ++line;
                if (text[position] == '\\') {
                    position += std::min<std::size_t>(2, text.size() - position);
                } else if (text[position++] == quote) {
                    break;
                }
            }
            continue;
        }
        if (text[position] == '\n') {
            ++line;
            ++position;
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(text[position])) != 0 ||
            text[position] == '_') {
            const std::size_t begin = position++;
            while (position < text.size() &&
                   (std::isalnum(static_cast<unsigned char>(text[position])) != 0 ||
                    text[position] == '_')) {
                ++position;
            }
            const std::string_view token = text.substr(begin, position - begin);
            if (non_reproducible_token(token)) {
                throw std::runtime_error(
                    "reproducibility audit rejected token '" +
                    std::string(token) + "' at output line " + std::to_string(line));
            }
            if (compiler_extension_token(token)) {
                if (portability_policy == PortabilityPolicy::iso) {
                    throw std::runtime_error(
                        "ISO portability audit rejected compiler-extension token '" +
                        std::string(token) + "' at output line " +
                        std::to_string(line) +
                        "; use --portability profile only when the target compiler profile is authoritative");
                }
                record_unique(result.compiler_extensions, std::string(token));
            }
            continue;
        }
        ++position;
    }
    return result;
}

std::string json_escape(std::string_view value) {
    std::ostringstream output;
    for (const unsigned char ch : value) {
        switch (ch) {
        case '"': output << "\\\""; break;
        case '\\': output << "\\\\"; break;
        case '\b': output << "\\b"; break;
        case '\f': output << "\\f"; break;
        case '\n': output << "\\n"; break;
        case '\r': output << "\\r"; break;
        case '\t': output << "\\t"; break;
        default:
            if (ch < 0x20U) {
                constexpr char hex[] = "0123456789abcdef";
                output << "\\u00" << hex[ch >> 4U] << hex[ch & 0x0fU];
            } else {
                output << static_cast<char>(ch);
            }
        }
    }
    return output.str();
}

class PreprocessedFilter {
public:
    PreprocessedFilter(const CompileCommand& command,
                       const ShakeOptions& options,
                       BundleResult& result)
        : command_(command), options_(options), result_(result) {
        entry_ = normalized(options.entry);
        for (const fs::path& root : options.vendor_roots) {
            vendor_roots_.push_back(normalized(root));
        }
        for (std::size_t index = 0; index < command.arguments.size(); ++index) {
            const std::string& argument = command.arguments[index];
            if (argument == "-include" && index + 1 < command.arguments.size()) {
                forced_includes_.push_back(ForcedInclude{command.arguments[++index], false});
            } else if (argument.starts_with("-include") &&
                       !argument.starts_with("-include-") && argument.size() > 8) {
                forced_includes_.push_back(ForcedInclude{argument.substr(8), false});
            }
        }
        collect_include_paths(command.arguments);
    }

    void run(std::string_view input) {
        append_raw("// oj-shaker-X concrete preprocessing stage.\n");
        append_raw("// Do not change the selected configuration profile.\n");
        append_raw(macro_preamble(command_.arguments));
        append_raw("\n");

        std::size_t begin = 0;
        while (begin <= input.size()) {
            const std::size_t newline = input.find('\n', begin);
            const std::size_t end = newline == std::string_view::npos ? input.size() : newline;
            process_line(input.substr(begin, end - begin));
            if (newline == std::string_view::npos) break;
            begin = newline + 1;
        }
        flush_pending_without_child();
        if (!result_.diagnostics.empty()) {
            std::ostringstream message;
            message << "bundle classification failed:";
            for (const std::string& diagnostic : result_.diagnostics) {
                message << "\n  - " << diagnostic;
            }
            throw std::runtime_error(message.str());
        }
    }

private:
    enum class FileKind { pseudo, embedded, system };

    struct PendingInclude {
        IncludeDirective directive;
        fs::path source;
    };

    struct ForcedInclude {
        std::string spelling;
        bool handled = false;
    };

    struct Resolution {
        fs::path path;
        bool standard = false;
    };

    void collect_include_paths(const std::vector<std::string>& arguments) {
        auto add_path = [&](std::vector<fs::path>& paths, const std::string& value) {
            if (value.empty() || value == "-") return;
            fs::path path(value);
            if (path.is_relative()) path = command_.directory / path;
            paths.push_back(normalized(path));
        };
        for (std::size_t index = 0; index < arguments.size(); ++index) {
            const std::string& argument = arguments[index];
            if ((argument == "-I" || argument == "-iquote" ||
                 argument == "-isystem" || argument == "-idirafter") &&
                index + 1 < arguments.size()) {
                const std::string value = arguments[++index];
                if (argument == "-I") add_path(include_paths_, value);
                else if (argument == "-iquote") add_path(quote_paths_, value);
                else add_path(system_paths_, value);
            } else if (argument.starts_with("-I") && argument.size() > 2) {
                add_path(include_paths_, argument.substr(2));
            } else if (argument.starts_with("-iquote") && argument.size() > 7) {
                add_path(quote_paths_, argument.substr(7));
            } else if (argument.starts_with("-isystem") && argument.size() > 8) {
                add_path(system_paths_, argument.substr(8));
            } else if (argument.starts_with("-idirafter") && argument.size() > 10) {
                add_path(system_paths_, argument.substr(10));
            }
        }
    }

    std::string resolution_key(const PendingInclude& pending) const {
        return pending.source.string() + '\n' +
               (pending.directive.angled ? "<" : "\"") +
               pending.directive.name;
    }

    bool embedded_override(const fs::path& file) const {
        return file == entry_ ||
            std::any_of(vendor_roots_.begin(), vendor_roots_.end(),
                        [&](const fs::path& root) { return path_within(file, root); });
    }

    std::optional<Resolution> resolve_pending(const PendingInclude& pending) const {
        const auto known = resolutions_.find(resolution_key(pending));
        if (known != resolutions_.end()) return known->second;

        std::vector<std::pair<fs::path, bool>> candidates;
        if (!pending.directive.angled) {
            candidates.emplace_back(pending.source.parent_path(), false);
            for (const fs::path& root : quote_paths_) candidates.emplace_back(root, false);
        }
        for (const fs::path& root : include_paths_) candidates.emplace_back(root, false);
        for (const fs::path& root : system_paths_) candidates.emplace_back(root, true);

        for (const auto& [root, system] : candidates) {
            const fs::path candidate = normalized(root / pending.directive.name);
            std::error_code error;
            if (!fs::is_regular_file(candidate, error) || error) continue;
            const bool standard = system && !embedded_override(candidate) &&
                                  is_standard_header(pending.directive.name);
            return Resolution{candidate, standard};
        }
        return std::nullopt;
    }

    void process_line(std::string_view line) {
        if (lexical_.directive_possible()) {
            if (const auto marker = parse_line_marker(line)) {
                process_marker(*marker);
                return;
            }
        }

        if (pending_) flush_pending_without_child();

        if (current_kind_ == FileKind::embedded && lexical_.directive_possible()) {
            if (const auto include = parse_include(line)) {
                if (include->include_next) {
                    result_.diagnostics.push_back(
                        "#include_next is unsupported in " + current_file_.string());
                    return;
                }
                pending_ = PendingInclude{*include, current_file_};
                return;
            }
        }

        if (current_kind_ == FileKind::embedded) {
            append_source_line(current_file_, line);
            lexical_.observe(line);
        }
    }

    void process_marker(const LineMarker& marker) {
        const bool entering = has_flag(marker, 1);
        const bool returning = has_flag(marker, 2);
        const bool system = has_flag(marker, 3);
        fs::path marker_file;
        FileKind marker_kind = FileKind::pseudo;
        if (!marker.file.empty() && marker.file.front() != '<') {
            marker_file = fs::path(marker.file);
            if (marker_file.is_relative()) marker_file = command_.directory / marker_file;
            marker_file = normalized(marker_file);
            marker_kind = system && !embedded_override(marker_file)
                ? FileKind::system
                : FileKind::embedded;
        }

        if (!pending_ && entering && current_kind_ == FileKind::pseudo) {
            handle_forced_include(marker_file, marker_kind);
        }

        if (pending_ && entering) {
            const bool standard = marker_kind == FileKind::system &&
                                  is_standard_header(pending_->directive.name);
            resolutions_.insert_or_assign(
                resolution_key(*pending_), Resolution{marker_file, standard});
            result_.dependencies.push_back(DependencyEdge{
                pending_->source, marker_file, pending_->directive.name, standard});
            if (marker_kind == FileKind::system) {
                if (!is_standard_header(pending_->directive.name)) {
                    result_.diagnostics.push_back(
                        "non-standard system header <" + pending_->directive.name +
                        "> included from " + pending_->source.string() +
                        " resolved to " + marker_file.string());
                } else {
                    append_source_line(pending_->source,
                                       "#include <" + pending_->directive.name + ">");
                    add_standard_header(pending_->directive.name);
                }
            }
            pending_.reset();
        }

        if (entering) {
            physical_stack_.emplace_back(current_file_, current_kind_);
            current_file_ = std::move(marker_file);
            current_kind_ = marker_kind;
        } else if (returning && !physical_stack_.empty()) {
            current_file_ = std::move(physical_stack_.back().first);
            current_kind_ = physical_stack_.back().second;
            physical_stack_.pop_back();
        } else if (marker.file.empty() || marker.file.front() == '<') {
            current_file_.clear();
            current_kind_ = FileKind::pseudo;
        } else if (current_kind_ == FileKind::pseudo) {
            current_file_ = std::move(marker_file);
            current_kind_ = marker_kind;
        }

        if (current_kind_ == FileKind::embedded) add_embedded_file(current_file_);
        if (current_kind_ == FileKind::embedded && marker.line != 0) {
            append_source_line(current_file_,
                "#line " + std::to_string(marker.line) + " \"" +
                json_escape(marker.file) + "\"");
        }
    }

    void handle_forced_include(const fs::path& file, FileKind kind) {
        if (file.empty()) return;
        for (ForcedInclude& forced : forced_includes_) {
            if (forced.handled) continue;
            std::string spelling = forced.spelling;
            if (spelling.size() >= 2 && spelling.front() == '<' &&
                spelling.back() == '>') {
                spelling = spelling.substr(1, spelling.size() - 2);
            }
            const fs::path spelled_path(spelling);
            const bool matches = file.filename() == spelled_path.filename() &&
                (spelled_path.parent_path().empty() ||
                 file.string().ends_with(spelled_path.generic_string()));
            if (!matches) continue;

            forced.handled = true;
            const bool standard = kind == FileKind::system &&
                                  is_standard_header(spelling);
            result_.dependencies.push_back(
                DependencyEdge{entry_, file, spelling, standard});
            if (kind == FileKind::system) {
                if (!standard) {
                    result_.diagnostics.push_back(
                        "non-standard forced system header " + spelling +
                        " resolved to " + file.string());
                } else {
                    append_source_line(entry_, "#include <" + spelling + ">");
                    add_standard_header(spelling);
                }
            }
            return;
        }
    }

    void flush_pending_without_child() {
        if (!pending_) return;
        const std::optional<Resolution> resolution = resolve_pending(*pending_);
        if (resolution) {
            result_.dependencies.push_back(DependencyEdge{
                pending_->source, resolution->path, pending_->directive.name,
                resolution->standard});
            if (resolution->standard) {
                append_source_line(pending_->source,
                                   "#include <" + pending_->directive.name + ">");
                add_standard_header(pending_->directive.name);
            }
        } else if (pending_->directive.angled &&
                   is_standard_header(pending_->directive.name)) {
            append_source_line(pending_->source,
                               "#include <" + pending_->directive.name + ">");
            add_standard_header(pending_->directive.name);
        }
        pending_.reset();
    }

    void add_embedded_file(const fs::path& file) {
        if (std::find(result_.embedded_files.begin(), result_.embedded_files.end(), file) ==
            result_.embedded_files.end()) {
            result_.embedded_files.push_back(file);
            detect_licences(file.parent_path());
        }
    }

    void detect_licences(fs::path directory) {
        for (int depth = 0; depth < 5 && !directory.empty(); ++depth) {
            std::error_code error;
            fs::directory_iterator iterator(directory, error);
            if (!error) {
                for (const fs::directory_entry& entry : iterator) {
                    if (!entry.is_regular_file(error) || error) {
                        error.clear();
                        continue;
                    }
                    std::string name = entry.path().filename().string();
                    std::transform(name.begin(), name.end(), name.begin(),
                                   [](unsigned char ch) {
                                       return static_cast<char>(std::toupper(ch));
                                   });
                    const bool licence = name == "LICENSE" || name.starts_with("LICENSE.") ||
                                         name == "COPYING" || name.starts_with("COPYING.") ||
                                         name == "NOTICE" || name.starts_with("NOTICE.");
                    const fs::path path = normalized(entry.path());
                    if (licence &&
                        std::find(result_.license_files.begin(), result_.license_files.end(),
                                  path) == result_.license_files.end()) {
                        result_.license_files.push_back(path);
                    }
                }
            }
            const fs::path parent = directory.parent_path();
            if (parent == directory) break;
            directory = parent;
        }
    }

    void add_standard_header(const std::string& header) {
        if (std::find(result_.standard_headers.begin(), result_.standard_headers.end(),
                      header) == result_.standard_headers.end()) {
            result_.standard_headers.push_back(header);
        }
    }

    void append_raw(std::string_view text) {
        result_.text.append(text);
        output_line_ += static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n'));
    }

    void append_source_line(const fs::path& source, std::string_view line) {
        const std::size_t line_number = output_line_ + 1;
        result_.text.append(line);
        result_.text.push_back('\n');
        ++output_line_;
        if (!result_.spans.empty() && result_.spans.back().source == source &&
            result_.spans.back().output_end + 1 == line_number) {
            result_.spans.back().output_end = line_number;
        } else {
            result_.spans.push_back(SourceSpan{source, line_number, line_number});
        }
    }

    const CompileCommand& command_;
    const ShakeOptions& options_;
    BundleResult& result_;
    fs::path entry_;
    std::vector<fs::path> vendor_roots_;
    std::vector<fs::path> quote_paths_;
    std::vector<fs::path> include_paths_;
    std::vector<fs::path> system_paths_;
    fs::path current_file_;
    FileKind current_kind_ = FileKind::pseudo;
    std::optional<PendingInclude> pending_;
    std::vector<ForcedInclude> forced_includes_;
    std::map<std::string, Resolution> resolutions_;
    std::vector<std::pair<fs::path, FileKind>> physical_stack_;
    LexicalState lexical_;
    std::size_t output_line_ = 0;
};

} // namespace

BundleResult make_bundle(const ShakeOptions& options,
                         const CompileCommand& command) {
    BundleResult result;
    result.preprocess_arguments = preprocess_arguments(command, options.entry);
    const ProcessResult process = run_process(result.preprocess_arguments,
                                              command.directory);
    if (process.exit_code != 0) {
        throw std::runtime_error(
            "preprocessor failed with exit code " + std::to_string(process.exit_code) +
            "\ncommand: " + quote_command(result.preprocess_arguments) +
            "\n" + process.standard_error);
    }
    result.preprocess_stderr = process.standard_error;
    PreprocessedFilter(command, options, result).run(process.standard_output);
    SliceResult sliced = slice_translation_unit(
        result.text, options.entry, result.standard_headers,
        options.standard_header_policy, options.declaration_dependency_policy);
    result.text = std::move(sliced.text);
    result.standard_headers = std::move(sliced.standard_headers);
    result.standard_header_policy = options.standard_header_policy ==
            StandardHeaderPolicy::preserve_active
        ? "preserve-active-fallback" : "inferred";
    if (options.declaration_dependency_policy ==
        DeclarationDependencyPolicy::token) {
        result.declaration_dependency_policy = "token-conservative";
    } else if (sliced.semantic_dependencies) {
        result.declaration_dependency_policy = "semantic";
    } else {
        result.declaration_dependency_policy = "token-conservative-fallback";
    }
    result.semantic_backend = std::move(sliced.semantic_backend);
    result.retained_files = std::move(sliced.retained_files);
    result.declaration_slices = std::move(sliced.declarations);
    result.macro_slices = std::move(sliced.macros);
    result.spans = std::move(sliced.spans);
    result.retained_declarations = static_cast<std::size_t>(std::count_if(
        result.declaration_slices.begin(), result.declaration_slices.end(),
        [](const DeclarationSlice& declaration) { return declaration.retained; }));
    result.retained_macros = static_cast<std::size_t>(std::count_if(
        result.macro_slices.begin(), result.macro_slices.end(),
        [](const MacroSlice& macro) { return macro.retained; }));
    result.portability_policy = options.portability_policy == PortabilityPolicy::iso
        ? "iso" : "compiler-profile";
    result.compiler_extensions =
        audit_bundle(result.text, options.portability_policy).compiler_extensions;
    return result;
}

AuditResult audit_bundle(const std::string& text,
                         PortabilityPolicy portability_policy) {
    AuditResult result;
    LexicalState lexical;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t newline = text.find('\n', begin);
        const std::size_t end = newline == std::string::npos ? text.size() : newline;
        const std::string_view line(text.data() + begin, end - begin);
        if (lexical.directive_possible()) {
            if (const auto include = parse_include(line)) {
                if (include->include_next || !include->angled ||
                    !is_standard_header(include->name)) {
                    throw std::runtime_error("standard-only audit rejected include: " +
                                             std::string(line));
                }
            }
            const std::string_view directive = directive_word(line);
            if (directive == "import") {
                throw std::runtime_error(
                    "standard-only audit rejected compiler directive: " + trim(line));
            }
            if (directive == "pragma" || directive == "ident" ||
                directive == "sccs") {
                if (portability_policy == PortabilityPolicy::iso) {
                    throw std::runtime_error(
                        "ISO portability audit rejected compiler directive: " + trim(line));
                }
                record_unique(result.compiler_extensions,
                              "#" + std::string(directive));
            }
        }
        lexical.observe(line);
        if (newline == std::string::npos) break;
        begin = newline + 1;
    }
    AuditResult tokens = audit_portability_tokens(text, portability_policy);
    for (std::string& token : tokens.compiler_extensions) {
        record_unique(result.compiler_extensions, std::move(token));
    }
    return result;
}

void verify_bundle(const ShakeOptions& options,
                   const CompileCommand& command,
                   const fs::path& bundle_path) {
    std::ifstream input(bundle_path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("cannot open generated bundle for verification: " +
                                 bundle_path.string());
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    (void)audit_bundle(buffer.str(), options.portability_policy);

    const fs::path executable = bundle_path.string() + ".verify-executable";
    const std::vector<std::string> arguments = verification_arguments(
        command, options.entry, bundle_path, executable,
        options.portability_policy);
    const ProcessResult process = run_process(arguments, command.directory);
    std::error_code ignored;
    fs::remove(executable, ignored);
    if (process.exit_code != 0) {
        throw BundleVerificationError(
            "isolated bundle compile/link verification failed with exit code " +
            std::to_string(process.exit_code) + "\ncommand: " +
            quote_command(arguments) + "\n" + process.standard_error);
    }
}

void write_source_map(const fs::path& path,
                      const BundleResult& result,
                      const CompileCommand& command) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        throw std::runtime_error("cannot write source map: " + path.string());
    }
    std::string command_text;
    for (const std::string& argument : command.arguments) {
        command_text += argument;
        command_text.push_back('\0');
    }
    output << "{\n  \"format\": 2,\n  \"profile_hash_fnv1a64\": \"" << std::hex
           << fnv1a(command_text) << std::dec << "\",\n"
           << "  \"compile_directory\": \""
           << json_escape(command.directory.string()) << "\",\n"
           << "  \"preprocess_arguments\": [";
    for (std::size_t index = 0; index < result.preprocess_arguments.size(); ++index) {
        output << (index == 0 ? "\n" : ",\n") << "    \""
               << json_escape(result.preprocess_arguments[index]) << "\"";
    }
    output << (result.preprocess_arguments.empty() ? "" : "\n  ") << "],\n"
           << "  \"preprocess_diagnostics\": \""
           << json_escape(result.preprocess_stderr) << "\",\n"
           << "  \"embedded_files\": [";
    for (std::size_t index = 0; index < result.embedded_files.size(); ++index) {
        std::ifstream input(result.embedded_files[index], std::ios::binary);
        std::ostringstream contents;
        contents << input.rdbuf();
        output << (index == 0 ? "\n" : ",\n")
               << "    {\"path\": \""
               << json_escape(result.embedded_files[index].string())
               << "\", \"content_hash_fnv1a64\": \"" << std::hex
               << fnv1a(contents.str()) << std::dec << "\"}";
    }
    output << (result.embedded_files.empty() ? "" : "\n  ") << "],\n"
           << "  \"retained_files\": [";
    for (std::size_t index = 0; index < result.retained_files.size(); ++index) {
        output << (index == 0 ? "\n" : ",\n") << "    \""
               << json_escape(result.retained_files[index].string()) << "\"";
    }
    output << (result.retained_files.empty() ? "" : "\n  ") << "],\n"
           << "  \"license_files\": [";
    for (std::size_t index = 0; index < result.license_files.size(); ++index) {
        std::ifstream input(result.license_files[index], std::ios::binary);
        std::ostringstream contents;
        contents << input.rdbuf();
        output << (index == 0 ? "\n" : ",\n")
               << "    {\"path\": \""
               << json_escape(result.license_files[index].string())
               << "\", \"content_hash_fnv1a64\": \"" << std::hex
               << fnv1a(contents.str()) << std::dec << "\"}";
    }
    output << (result.license_files.empty() ? "" : "\n  ") << "],\n"
           << "  \"standard_headers\": [";
    for (std::size_t index = 0; index < result.standard_headers.size(); ++index) {
        output << (index == 0 ? "\n" : ",\n") << "    \""
               << json_escape(result.standard_headers[index]) << "\"";
    }
    output << (result.standard_headers.empty() ? "" : "\n  ") << "],\n"
           << "  \"standard_header_policy\": \""
           << json_escape(result.standard_header_policy) << "\",\n"
           << "  \"declaration_dependency_policy\": \""
           << json_escape(result.declaration_dependency_policy) << "\",\n"
           << "  \"semantic_backend\": \""
           << json_escape(result.semantic_backend) << "\",\n"
           << "  \"portability_policy\": \""
           << json_escape(result.portability_policy) << "\",\n"
           << "  \"compiler_extensions\": [";
    for (std::size_t index = 0; index < result.compiler_extensions.size(); ++index) {
        output << (index == 0 ? "\n" : ",\n") << "    \""
               << json_escape(result.compiler_extensions[index]) << "\"";
    }
    output << (result.compiler_extensions.empty() ? "" : "\n  ") << "],\n"
           << "  \"dependencies\": [";
    for (std::size_t index = 0; index < result.dependencies.size(); ++index) {
        const DependencyEdge& edge = result.dependencies[index];
        output << (index == 0 ? "\n" : ",\n")
               << "    {\"from\": \"" << json_escape(edge.from.string())
               << "\", \"to\": \"" << json_escape(edge.to.string())
               << "\", \"spelling\": \"" << json_escape(edge.spelling)
               << "\", \"standard\": " << (edge.standard ? "true" : "false")
               << "}";
    }
    output << (result.dependencies.empty() ? "" : "\n  ") << "],\n"
           << "  \"spans\": [";
    for (std::size_t index = 0; index < result.spans.size(); ++index) {
        const SourceSpan& span = result.spans[index];
        output << (index == 0 ? "\n" : ",\n")
               << "    {\"source\": \"" << json_escape(span.source.string())
               << "\", \"output_begin\": " << span.output_begin
               << ", \"output_end\": " << span.output_end << "}";
    }
    output << (result.spans.empty() ? "" : "\n  ") << "],\n"
           << "  \"slice\": {\n"
           << "    \"retained_declarations\": "
           << result.retained_declarations << ",\n"
           << "    \"total_declarations\": "
           << result.declaration_slices.size() << ",\n"
           << "    \"declarations\": [";
    for (std::size_t index = 0; index < result.declaration_slices.size(); ++index) {
        const DeclarationSlice& declaration = result.declaration_slices[index];
        output << (index == 0 ? "\n" : ",\n")
               << "      {\"source\": \""
               << json_escape(declaration.source.string())
               << "\", \"source_begin\": " << declaration.source_begin_line
               << ", \"source_end\": " << declaration.source_end_line
               << ", \"retained\": "
               << (declaration.retained ? "true" : "false")
               << ", \"reason\": \"" << json_escape(declaration.reason)
               << "\", \"definitions\": [";
        for (std::size_t symbol = 0; symbol < declaration.definitions.size(); ++symbol) {
            output << (symbol == 0 ? "" : ", ") << "\""
                   << json_escape(declaration.definitions[symbol]) << "\"";
        }
        output << "], \"references\": [";
        for (std::size_t symbol = 0; symbol < declaration.references.size(); ++symbol) {
            output << (symbol == 0 ? "" : ", ") << "\""
                   << json_escape(declaration.references[symbol]) << "\"";
        }
        output << "]}";
    }
    output << (result.declaration_slices.empty() ? "" : "\n    ")
           << "],\n"
           << "    \"retained_macros\": " << result.retained_macros << ",\n"
           << "    \"total_macro_directives\": " << result.macro_slices.size()
           << ",\n"
           << "    \"macros\": [";
    for (std::size_t index = 0; index < result.macro_slices.size(); ++index) {
        const MacroSlice& macro = result.macro_slices[index];
        output << (index == 0 ? "\n" : ",\n")
               << "      {\"source\": \"" << json_escape(macro.source.string())
               << "\", \"source_line\": " << macro.source_line
               << ", \"name\": \"" << json_escape(macro.name)
               << "\", \"definition\": " << (macro.definition ? "true" : "false")
               << ", \"undefinition\": "
               << (macro.undefinition ? "true" : "false")
               << ", \"retained\": " << (macro.retained ? "true" : "false")
               << ", \"reason\": \"" << json_escape(macro.reason)
               << "\", \"references\": [";
        for (std::size_t reference = 0; reference < macro.references.size(); ++reference) {
            output << (reference == 0 ? "" : ", ") << "\""
                   << json_escape(macro.references[reference]) << "\"";
        }
        output << "]}";
    }
    output << (result.macro_slices.empty() ? "" : "\n    ")
           << "]\n  }\n}\n";
}

std::string explain_dependency(const BundleResult& result,
                               const fs::path& entry,
                               const std::string& needle) {
    std::vector<std::size_t> declaration_targets;
    for (std::size_t index = 0; index < result.declaration_slices.size(); ++index) {
        const DeclarationSlice& declaration = result.declaration_slices[index];
        if (std::find(declaration.definitions.begin(), declaration.definitions.end(),
                      needle) != declaration.definitions.end()) {
            declaration_targets.push_back(index);
        }
    }
    if (!declaration_targets.empty()) {
        struct Parent {
            std::size_t declaration = 0;
            std::string symbol;
        };
        std::vector<std::optional<Parent>> parents(result.declaration_slices.size());
        std::vector<bool> visited(result.declaration_slices.size(), false);
        std::vector<std::size_t> queue;
        for (std::size_t index = 0; index < result.declaration_slices.size(); ++index) {
            const DeclarationSlice& declaration = result.declaration_slices[index];
            if (!declaration.retained ||
                declaration.reason.starts_with("referenced symbol ")) continue;
            visited[index] = true;
            queue.push_back(index);
        }
        for (std::size_t cursor = 0; cursor < queue.size(); ++cursor) {
            const std::size_t from = queue[cursor];
            for (const std::string& reference :
                 result.declaration_slices[from].references) {
                for (std::size_t to = 0; to < result.declaration_slices.size(); ++to) {
                    const DeclarationSlice& candidate = result.declaration_slices[to];
                    if (!candidate.retained || visited[to] ||
                        std::find(candidate.definitions.begin(), candidate.definitions.end(),
                                  reference) == candidate.definitions.end()) continue;
                    visited[to] = true;
                    parents[to] = Parent{from, reference};
                    queue.push_back(to);
                }
            }
        }

        auto location = [&](const DeclarationSlice& declaration) {
            return declaration.source.string() + ":" +
                std::to_string(declaration.source_begin_line) + "-" +
                std::to_string(declaration.source_end_line);
        };
        auto definitions_text = [](const DeclarationSlice& declaration) {
            std::string text;
            for (const std::string& definition : declaration.definitions) {
                if (!text.empty()) text += ", ";
                text += definition;
            }
            return text.empty() ? std::string("<anonymous>") : text;
        };

        std::ostringstream output;
        output << "declaration dependency: " << needle << '\n';
        for (const std::size_t target : declaration_targets) {
            const DeclarationSlice& declaration = result.declaration_slices[target];
            if (!declaration.retained) {
                output << "  [dropped] " << location(declaration)
                       << " defines " << definitions_text(declaration)
                       << " (no retained root reaches this declaration)\n";
                continue;
            }
            std::vector<std::size_t> chain{target};
            while (parents[chain.back()]) {
                chain.push_back(parents[chain.back()]->declaration);
            }
            std::reverse(chain.begin(), chain.end());
            for (std::size_t position = 0; position < chain.size(); ++position) {
                const std::size_t current = chain[position];
                const DeclarationSlice& step = result.declaration_slices[current];
                if (position == 0) {
                    output << "  [root] ";
                } else {
                    output << "    -> " << parents[current]->symbol << " => ";
                }
                output << location(step) << " defines " << definitions_text(step)
                       << " [" << step.reason << "]\n";
            }
        }
        return output.str();
    }

    const fs::path root = normalized(entry);
    std::map<fs::path, std::size_t> parent_edge;
    std::vector<fs::path> queue{root};
    std::size_t cursor = 0;
    std::optional<fs::path> target;

    auto matches = [&](const DependencyEdge& edge) {
        return edge.spelling.find(needle) != std::string::npos ||
               edge.to.string().find(needle) != std::string::npos;
    };

    while (cursor < queue.size() && !target) {
        const fs::path current = queue[cursor++];
        for (std::size_t index = 0; index < result.dependencies.size(); ++index) {
            const DependencyEdge& edge = result.dependencies[index];
            if (normalized(edge.from) != current) continue;
            const fs::path next = normalized(edge.to);
            if (matches(edge)) {
                parent_edge.try_emplace(next, index);
                target = next;
                break;
            }
            if (next != root && !parent_edge.contains(next)) {
                parent_edge.emplace(next, index);
                queue.push_back(next);
            }
        }
    }
    if (!target) {
        throw std::runtime_error("dependency not found: " + needle);
    }

    std::vector<const DependencyEdge*> chain;
    fs::path current = *target;
    while (current != root) {
        const auto found = parent_edge.find(current);
        if (found == parent_edge.end()) {
            throw std::runtime_error("dependency graph is disconnected while explaining " +
                                     needle);
        }
        const DependencyEdge& edge = result.dependencies[found->second];
        chain.push_back(&edge);
        current = normalized(edge.from);
    }
    std::reverse(chain.begin(), chain.end());

    std::ostringstream output;
    output << root.string() << '\n';
    for (const DependencyEdge* edge : chain) {
        output << "  -> " << edge->spelling << " => " << edge->to.string();
        if (edge->standard) output << " [standard]";
        output << '\n';
    }
    return output.str();
}

} // namespace ojx
