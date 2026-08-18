#include "ojx/slicer.hpp"
#include "ojx/semantic_index.hpp"

#include <algorithm>
#include <cctype>
#include <deque>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace ojx {
namespace {

struct Token {
    std::string text;
    std::string spelling;
    std::size_t begin = 0;
    std::size_t end = 0;
    std::size_t line = 0;
};

struct Directive {
    std::size_t begin = 0;
    std::size_t end = 0;
    bool line_marker = false;
    bool macro_definition = false;
    bool macro_undefinition = false;
    std::string macro_name;
    std::set<std::string> macro_references;
};

struct LexedText {
    std::vector<Token> tokens;
    std::vector<Directive> directives;
};

struct LineOrigin {
    fs::path source;
    std::size_t logical_line = 0;
};

enum class DeclarationKind { function, type, alias, variable, pinned, unknown };

struct Segment {
    std::size_t token_begin = 0;
    std::size_t token_end = 0;
    std::size_t begin = 0;
    std::size_t end = 0;
    fs::path source;
    std::size_t source_line = 0;
    DeclarationKind kind = DeclarationKind::unknown;
    std::set<std::string> definitions;
    std::set<std::string> references;
    std::vector<std::string> namespace_openings;
    bool retained = false;
    std::string reason;
};

bool identifier_start(char ch) {
    const unsigned char value = static_cast<unsigned char>(ch);
    return std::isalpha(value) != 0 || ch == '_';
}

bool identifier_continue(char ch) {
    const unsigned char value = static_cast<unsigned char>(ch);
    return std::isalnum(value) != 0 || ch == '_';
}

bool space_without_newline(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\f' || ch == '\v';
}

std::size_t skip_quoted(std::string_view text, std::size_t position, char quote) {
    ++position;
    while (position < text.size()) {
        if (text[position] == '\\') {
            position += std::min<std::size_t>(2, text.size() - position);
        } else if (text[position++] == quote) {
            break;
        }
    }
    return position;
}

std::optional<std::size_t> raw_literal_end(std::string_view text, std::size_t position) {
    static constexpr std::string_view prefixes[] = {"R\"", "u8R\"", "uR\"", "UR\"", "LR\""};
    std::size_t prefix_size = 0;
    for (const std::string_view prefix : prefixes) {
        if (text.substr(position).starts_with(prefix)) {
            prefix_size = prefix.size();
            break;
        }
    }
    if (prefix_size == 0) return std::nullopt;
    const std::size_t delimiter_begin = position + prefix_size;
    const std::size_t open = text.find('(', delimiter_begin);
    if (open == std::string_view::npos || open - delimiter_begin > 16) return std::nullopt;
    const std::string delimiter(text.substr(delimiter_begin, open - delimiter_begin));
    const std::string close = ")" + delimiter + "\"";
    const std::size_t end = text.find(close, open + 1);
    return end == std::string_view::npos ? text.size() : end + close.size();
}

std::string_view directive_word(std::string_view line) {
    std::size_t position = 0;
    while (position < line.size() && space_without_newline(line[position])) ++position;
    if (position == line.size() || line[position++] != '#') return {};
    while (position < line.size() && space_without_newline(line[position])) ++position;
    if (position < line.size() && std::isdigit(static_cast<unsigned char>(line[position])) != 0) {
        return "line";
    }
    const std::size_t directive_begin = position;
    while (position < line.size() && identifier_continue(line[position])) ++position;
    return line.substr(directive_begin, position - directive_begin);
}

void observe_directive(std::string_view line,
                       std::unordered_map<std::string, std::string>& macros) {
    std::size_t position = 0;
    while (position < line.size() && space_without_newline(line[position])) ++position;
    if (position == line.size() || line[position++] != '#') return;
    while (position < line.size() && space_without_newline(line[position])) ++position;
    const std::size_t directive_begin = position;
    while (position < line.size() && identifier_continue(line[position])) ++position;
    const std::string_view directive = line.substr(directive_begin, position - directive_begin);
    while (position < line.size() && space_without_newline(line[position])) ++position;
    if (directive == "undef") {
        const std::size_t name_begin = position;
        while (position < line.size() && identifier_continue(line[position])) ++position;
        if (position > name_begin) macros.erase(std::string(line.substr(name_begin, position - name_begin)));
        return;
    }
    if (directive != "define" || position == line.size() || !identifier_start(line[position])) return;
    const std::size_t name_begin = position++;
    while (position < line.size() && identifier_continue(line[position])) ++position;
    const std::string name(line.substr(name_begin, position - name_begin));
    if (position < line.size() && line[position] == '(') return; // function-like macro
    while (position < line.size() && space_without_newline(line[position])) ++position;
    const std::size_t replacement_begin = position;
    while (position < line.size() && !space_without_newline(line[position])) ++position;
    const std::string replacement(line.substr(replacement_begin, position - replacement_begin));
    while (position < line.size() && space_without_newline(line[position])) ++position;
    if (!replacement.empty() && position == line.size()) macros[name] = replacement;
}

std::string expand_object_macro(std::string spelling,
                                const std::unordered_map<std::string, std::string>& macros) {
    std::unordered_set<std::string> seen;
    while (seen.insert(spelling).second) {
        const auto found = macros.find(spelling);
        if (found == macros.end() || found->second.empty()) break;
        spelling = found->second;
    }
    return spelling;
}

Directive describe_directive(std::string_view text, std::size_t begin,
                             std::size_t end, bool line_marker) {
    Directive result;
    result.begin = begin;
    result.end = end;
    result.line_marker = line_marker;
    std::string_view source = text.substr(begin, end - begin);
    std::size_t position = 0;
    auto skip_space = [&] {
        while (position < source.size()) {
            if (std::isspace(static_cast<unsigned char>(source[position])) != 0) {
                ++position;
            } else if (source[position] == '\\' && position + 1 < source.size() &&
                       source[position + 1] == '\n') {
                position += 2;
            } else {
                break;
            }
        }
    };
    skip_space();
    if (position == source.size() || source[position++] != '#') return result;
    skip_space();
    const std::size_t directive_begin = position;
    while (position < source.size() && identifier_continue(source[position])) ++position;
    const std::string_view directive =
        source.substr(directive_begin, position - directive_begin);
    if (directive != "define" && directive != "undef") return result;
    skip_space();
    if (position == source.size() || !identifier_start(source[position])) return result;
    const std::size_t name_begin = position++;
    while (position < source.size() && identifier_continue(source[position])) ++position;
    result.macro_name = std::string(source.substr(name_begin, position - name_begin));
    result.macro_definition = directive == "define";
    result.macro_undefinition = directive == "undef";
    if (!result.macro_definition) return result;

    std::unordered_set<std::string> parameters;
    if (position < source.size() && source[position] == '(') {
        int depth = 0;
        do {
            const char ch = source[position];
            if (ch == '(') ++depth;
            else if (ch == ')') --depth;
            else if (identifier_start(ch)) {
                const std::size_t parameter_begin = position++;
                while (position < source.size() && identifier_continue(source[position])) {
                    ++position;
                }
                parameters.emplace(source.substr(
                    parameter_begin, position - parameter_begin));
                continue;
            }
            ++position;
        } while (position < source.size() && depth > 0);
    }

    while (position < source.size()) {
        if (const auto raw_end = raw_literal_end(source, position)) {
            position = *raw_end;
            continue;
        }
        if (source[position] == '"' || source[position] == '\'') {
            position = skip_quoted(source, position, source[position]);
            continue;
        }
        if (source[position] == '/' && position + 1 < source.size() &&
            source[position + 1] == '/') break;
        if (source[position] == '/' && position + 1 < source.size() &&
            source[position + 1] == '*') {
            const std::size_t close = source.find("*/", position + 2);
            position = close == std::string_view::npos ? source.size() : close + 2;
            continue;
        }
        if (!identifier_start(source[position])) {
            ++position;
            continue;
        }
        const std::size_t reference_begin = position++;
        while (position < source.size() && identifier_continue(source[position])) ++position;
        std::string reference(source.substr(reference_begin, position - reference_begin));
        if (!parameters.contains(reference) && reference != result.macro_name) {
            result.macro_references.insert(std::move(reference));
        }
    }
    return result;
}

LexedText tokenize(std::string_view text) {
    LexedText result;
    std::unordered_map<std::string, std::string> macros;
    std::size_t position = 0, line = 0;
    bool line_prefix = true;
    while (position < text.size()) {
        const char ch = text[position];
        if (ch == '\n') {
            ++position;
            ++line;
            line_prefix = true;
            continue;
        }
        if (space_without_newline(ch)) {
            ++position;
            continue;
        }
        if (line_prefix && ch == '#') {
            const std::size_t directive_begin = position;
            const std::size_t directive_end = text.find('\n', position);
            const bool line_marker = directive_word(text.substr(
                position, (directive_end == std::string_view::npos ? text.size() : directive_end) -
                    position)) == "line";
            observe_directive(text.substr(position,
                (directive_end == std::string_view::npos ? text.size() : directive_end) - position),
                macros);
            do {
                const std::size_t newline = text.find('\n', position);
                if (newline == std::string_view::npos) {
                    result.directives.push_back(describe_directive(
                        text, directive_begin, text.size(), line_marker));
                    return result;
                }
                std::size_t last = newline;
                while (last > position && (text[last - 1] == '\r' || text[last - 1] == ' ' ||
                                           text[last - 1] == '\t')) {
                    --last;
                }
                position = newline + 1;
                ++line;
                line_prefix = true;
                if (last == 0 || text[last - 1] != '\\') break;
            } while (position < text.size());
            result.directives.push_back(describe_directive(
                text, directive_begin, position, line_marker));
            continue;
        }
        line_prefix = false;
        if (ch == '/' && position + 1 < text.size() && text[position + 1] == '/') {
            const std::size_t newline = text.find('\n', position + 2);
            position = newline == std::string_view::npos ? text.size() : newline;
            continue;
        }
        if (ch == '/' && position + 1 < text.size() && text[position + 1] == '*') {
            position += 2;
            while (position + 1 < text.size() &&
                   !(text[position] == '*' && text[position + 1] == '/')) {
                if (text[position] == '\n') ++line;
                ++position;
            }
            position = std::min(text.size(), position + 2);
            continue;
        }
        if (const auto raw_end = raw_literal_end(text, position)) {
            line += static_cast<std::size_t>(std::count(text.begin() +
                static_cast<std::ptrdiff_t>(position),
                text.begin() + static_cast<std::ptrdiff_t>(*raw_end), '\n'));
            position = *raw_end;
            continue;
        }
        if (ch == '"' || ch == '\'') {
            const std::size_t end = skip_quoted(text, position, ch);
            line += static_cast<std::size_t>(std::count(
                text.begin() + static_cast<std::ptrdiff_t>(position),
                text.begin() + static_cast<std::ptrdiff_t>(end), '\n'));
            position = end;
            continue;
        }
        if (identifier_start(ch)) {
            const std::size_t begin = position++;
            while (position < text.size() && identifier_continue(text[position])) ++position;
            const std::string spelling(text.substr(begin, position - begin));
            result.tokens.push_back(Token{
                expand_object_macro(spelling, macros), spelling, begin, position, line});
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(ch)) != 0) {
            const std::size_t begin = position++;
            while (position < text.size()) {
                const char next = text[position];
                if (identifier_continue(next) || next == '.' || next == '\'') ++position;
                else break;
            }
            const std::string spelling(text.substr(begin, position - begin));
            result.tokens.push_back(Token{spelling, spelling, begin, position, line});
            continue;
        }
        result.tokens.push_back(Token{
            std::string(1, ch), std::string(1, ch), position, position + 1, line});
        ++position;
    }
    return result;
}

std::vector<LineOrigin> origins_by_line(std::string_view text) {
    const std::size_t lines = 1 + static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n'));
    std::vector<LineOrigin> result(lines);
    fs::path current;
    std::size_t logical_line = 1;
    std::size_t begin = 0, line = 0;
    while (begin <= text.size()) {
        const std::size_t newline = text.find('\n', begin);
        const std::size_t end = newline == std::string_view::npos ? text.size() : newline;
        result[line] = LineOrigin{current, logical_line};
        std::string_view content = text.substr(begin, end - begin);
        std::size_t position = 0;
        while (position < content.size() && space_without_newline(content[position])) ++position;
        if (content.substr(position).starts_with("#line")) {
            position += 5;
            while (position < content.size() && space_without_newline(content[position])) ++position;
            while (position < content.size() && std::isdigit(
                   static_cast<unsigned char>(content[position])) != 0) ++position;
            while (position < content.size() && space_without_newline(content[position])) ++position;
            if (position < content.size() && content[position] == '"') {
                const std::size_t close = content.find('"', position + 1);
                if (close != std::string_view::npos) {
                    current = fs::path(content.substr(position + 1, close - position - 1));
                }
                std::size_t number_begin = 5;
                while (number_begin < content.size() && space_without_newline(content[number_begin])) {
                    ++number_begin;
                }
                logical_line = 0;
                while (number_begin < content.size() && std::isdigit(
                       static_cast<unsigned char>(content[number_begin])) != 0) {
                    logical_line = logical_line * 10 +
                        static_cast<std::size_t>(content[number_begin++] - '0');
                }
            }
        } else if (!current.empty()) {
            ++logical_line;
        }
        if (newline == std::string_view::npos) break;
        begin = newline + 1;
        ++line;
    }
    return result;
}

bool opens_requires_expression(const std::vector<Token>& tokens,
                               std::size_t declaration_begin,
                               std::size_t open_brace) {
    if (open_brace == declaration_begin) return false;
    const std::size_t previous = open_brace - 1;
    if (tokens[previous].text == "requires") return true;
    if (tokens[previous].text != ")") return false;

    int parentheses = 0;
    for (std::size_t index = open_brace; index-- > declaration_begin;) {
        if (tokens[index].text == ")") {
            ++parentheses;
        } else if (tokens[index].text == "(" && --parentheses == 0) {
            return index > declaration_begin && tokens[index - 1].text == "requires";
        }
    }
    return false;
}

std::vector<Segment> split_segments(const std::vector<Token>& tokens,
                                    const std::vector<LineOrigin>& origins,
                                    std::string_view text) {
    std::vector<Segment> result;
    auto split_range = [&](auto&& self, std::size_t range_begin, std::size_t range_end,
                           const std::vector<std::string>& namespace_openings) -> void {
        std::optional<std::size_t> start;
        std::optional<std::size_t> pending_close;
        bool top_level_brace_continues_declaration = false;
        int braces = 0, parentheses = 0, brackets = 0;

        auto finish = [&](std::size_t token_end) {
            if (!start) return;
            std::optional<std::size_t> namespace_keyword;
            std::optional<std::size_t> namespace_open;
            int local_parentheses = 0, local_brackets = 0;
            for (std::size_t index = *start; index <= token_end; ++index) {
                const std::string& token = tokens[index].text;
                if (token == "(") ++local_parentheses;
                else if (token == ")") local_parentheses = std::max(0, local_parentheses - 1);
                else if (token == "[") ++local_brackets;
                else if (token == "]") local_brackets = std::max(0, local_brackets - 1);
                else if (local_parentheses == 0 && local_brackets == 0 &&
                         token == "namespace" && !namespace_open) {
                    namespace_keyword = index;
                } else if (local_parentheses == 0 && local_brackets == 0 && token == "{") {
                    if (namespace_keyword) namespace_open = index;
                    break;
                }
            }
            if (namespace_open) {
                int depth = 0;
                std::optional<std::size_t> close;
                for (std::size_t index = *namespace_open; index <= token_end; ++index) {
                    if (tokens[index].text == "{") ++depth;
                    else if (tokens[index].text == "}" && --depth == 0) {
                        close = index;
                        break;
                    }
                }
                if (close && *namespace_open + 1 < *close) {
                    std::vector<std::string> nested = namespace_openings;
                    nested.emplace_back(text.substr(
                        tokens[*start].begin,
                        tokens[*namespace_open].end - tokens[*start].begin));
                    self(self, *namespace_open + 1, *close, nested);
                }
            } else {
                Segment segment;
                segment.token_begin = *start;
                segment.token_end = token_end + 1;
                segment.begin = tokens[*start].begin;
                segment.end = tokens[token_end].end;
                segment.namespace_openings = namespace_openings;
                if (tokens[*start].line < origins.size()) {
                    segment.source = origins[tokens[*start].line].source;
                    segment.source_line = origins[tokens[*start].line].logical_line;
                }
                result.push_back(std::move(segment));
            }
            start.reset();
            pending_close.reset();
            top_level_brace_continues_declaration = false;
        };

        for (std::size_t index = range_begin; index < range_end; ++index) {
            const std::string& token = tokens[index].text;
            if (pending_close && braces == 0 && parentheses == 0 && brackets == 0 &&
                token != ";") {
                finish(*pending_close);
            }
            if (!start) start = index;
            if (token == "(") ++parentheses;
            else if (token == ")") parentheses = std::max(0, parentheses - 1);
            else if (token == "[") ++brackets;
            else if (token == "]") brackets = std::max(0, brackets - 1);
            else if (token == "{") {
                if (braces == 0 && parentheses == 0 && brackets == 0) {
                    top_level_brace_continues_declaration =
                        opens_requires_expression(tokens, *start, index);
                }
                ++braces;
            }
            else if (token == "}") {
                braces = std::max(0, braces - 1);
                if (braces == 0 && parentheses == 0 && brackets == 0) {
                    if (!top_level_brace_continues_declaration) pending_close = index;
                    top_level_brace_continues_declaration = false;
                }
            } else if (token == ";" && braces == 0 && parentheses == 0 && brackets == 0) {
                finish(index);
            }
        }
        if (pending_close) finish(*pending_close);
        else if (start) finish(range_end - 1);
    };

    if (!tokens.empty()) split_range(split_range, 0, tokens.size(), {});
    return result;
}

const std::unordered_set<std::string>& keywords() {
    static const std::unordered_set<std::string> values = {
        "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor",
        "bool", "break", "case", "catch", "char", "char8_t", "char16_t", "char32_t",
        "class", "compl", "concept", "const", "consteval", "constexpr", "constinit",
        "const_cast", "continue", "co_await", "co_return", "co_yield", "decltype",
        "default", "delete", "do", "double", "dynamic_cast", "else", "enum", "explicit",
        "export", "extern", "false", "float", "for", "friend", "goto", "if", "inline",
        "int", "long", "mutable", "namespace", "new", "noexcept", "not", "not_eq",
        "nullptr", "operator", "or", "or_eq", "private", "protected", "public", "register",
        "reinterpret_cast", "requires", "return", "short", "signed", "sizeof", "static",
        "static_assert", "static_cast", "struct", "switch", "template", "this", "thread_local",
        "throw", "true", "try", "typedef", "typeid", "typename", "union", "unsigned",
        "using", "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq"
    };
    return values;
}

bool is_identifier(const Token& token) {
    return !token.text.empty() && identifier_start(token.text.front()) &&
        std::all_of(token.text.begin() + 1, token.text.end(), identifier_continue);
}

std::vector<std::size_t> top_level_positions(const Segment& segment,
                                             const std::vector<Token>& tokens) {
    std::vector<std::size_t> result;
    int braces = 0, parentheses = 0, brackets = 0;
    for (std::size_t index = segment.token_begin; index < segment.token_end; ++index) {
        const std::string& token = tokens[index].text;
        if (braces == 0 && parentheses == 0 && brackets == 0) {
            result.push_back(index);
        }
        if (token == "{") ++braces;
        else if (token == "}") braces = std::max(0, braces - 1);
        else if (token == "(") ++parentheses;
        else if (token == ")") parentheses = std::max(0, parentheses - 1);
        else if (token == "[") ++brackets;
        else if (token == "]") brackets = std::max(0, brackets - 1);
    }
    return result;
}

std::size_t after_template_prefix(const Segment& segment, const std::vector<Token>& tokens) {
    std::size_t position = segment.token_begin;
    while (position + 1 < segment.token_end && tokens[position].text == "template" &&
           tokens[position + 1].text == "<") {
        position += 2;
        int depth = 1;
        while (position < segment.token_end && depth > 0) {
            if (tokens[position].text == "<") ++depth;
            else if (tokens[position].text == ">") --depth;
            ++position;
        }
    }
    return position;
}

void define_type_or_alias(Segment& segment, const std::vector<Token>& tokens,
                          const std::vector<std::size_t>& top) {
    for (std::size_t position = 0; position < top.size(); ++position) {
        const std::string& token = tokens[top[position]].text;
        if (token == "struct" || token == "class" || token == "union" || token == "enum") {
            std::size_t next = position + 1;
            if (token == "enum" && next < top.size() &&
                (tokens[top[next]].text == "class" || tokens[top[next]].text == "struct")) {
                ++next;
            }
            if (next < top.size() && is_identifier(tokens[top[next]])) {
                segment.definitions.insert(tokens[top[next]].text);
                segment.kind = DeclarationKind::type;
                return;
            }
        }
        if (token == "concept" && position + 1 < top.size() &&
            is_identifier(tokens[top[position + 1]])) {
            segment.definitions.insert(tokens[top[position + 1]].text);
            segment.kind = DeclarationKind::type;
            return;
        }
        if (token == "using") {
            if (position + 1 < top.size() && tokens[top[position + 1]].text == "namespace") {
                segment.kind = DeclarationKind::pinned;
                return;
            }
            if (position + 1 < top.size() && is_identifier(tokens[top[position + 1]])) {
                segment.definitions.insert(tokens[top[position + 1]].text);
                segment.kind = DeclarationKind::alias;
                return;
            }
        }
        if (token == "namespace") {
            if (position + 1 < top.size() && is_identifier(tokens[top[position + 1]])) {
                segment.definitions.insert(tokens[top[position + 1]].text);
                segment.kind = DeclarationKind::type;
            } else {
                segment.kind = DeclarationKind::pinned;
            }
            return;
        }
        if (token == "static_assert") {
            segment.kind = DeclarationKind::pinned;
            return;
        }
    }
}

std::optional<std::size_t> first_top_level(const std::vector<Token>& tokens,
                                           const std::vector<std::size_t>& top,
                                           std::string_view spelling) {
    for (const std::size_t index : top) if (tokens[index].text == spelling) return index;
    return std::nullopt;
}

void define_function_or_variable(Segment& segment, const std::vector<Token>& tokens,
                                 const std::vector<std::size_t>& top) {
    const auto equal = first_top_level(tokens, top, "=");
    const auto semicolon = first_top_level(tokens, top, ";");
    if (!equal) {
        static const std::unordered_set<std::string> non_names = {
            "alignas", "alignof", "decltype", "noexcept", "requires", "sizeof", "typeid"
        };
        for (const std::size_t index : top) {
            if (index + 1 >= segment.token_end || tokens[index + 1].text != "(") continue;
            if (!is_identifier(tokens[index]) || non_names.contains(tokens[index].text)) continue;
            segment.definitions.insert(tokens[index].text);
            segment.kind = DeclarationKind::function;
            return;
        }
    }

    const std::size_t boundary = equal.value_or(semicolon.value_or(segment.token_end));
    for (std::size_t position = top.size(); position-- > 0;) {
        const std::size_t index = top[position];
        if (index >= boundary || !is_identifier(tokens[index]) ||
            keywords().contains(tokens[index].text)) continue;
        segment.definitions.insert(tokens[index].text);
        segment.kind = DeclarationKind::variable;
        return;
    }
}

void analyse_segment(Segment& segment, const std::vector<Token>& tokens) {
    std::vector<std::size_t> top = top_level_positions(segment, tokens);
    const std::size_t declaration_start = after_template_prefix(segment, tokens);
    top.erase(std::remove_if(top.begin(), top.end(), [&](std::size_t index) {
                  return index < declaration_start;
              }), top.end());
    define_type_or_alias(segment, tokens, top);
    if (segment.kind == DeclarationKind::unknown) {
        define_function_or_variable(segment, tokens, top);
    }
    if (segment.kind == DeclarationKind::unknown) segment.kind = DeclarationKind::pinned;

    for (std::size_t index = segment.token_begin; index < segment.token_end; ++index) {
        if (!is_identifier(tokens[index]) || keywords().contains(tokens[index].text) ||
            segment.definitions.contains(tokens[index].text)) continue;
        segment.references.insert(tokens[index].text);
    }
}

fs::path normalized(const fs::path& path, const fs::path& base = {}) {
    if (path.empty()) return {};
    const fs::path candidate = path.is_relative() && !base.empty() ? base / path : path;
    std::error_code error;
    fs::path result = fs::weakly_canonical(candidate, error);
    return error ? candidate.lexically_normal() : result;
}

std::size_t line_of(std::string_view text, std::size_t position) {
    return 1 + static_cast<std::size_t>(std::count(text.begin(),
        text.begin() + static_cast<std::ptrdiff_t>(std::min(position, text.size())), '\n'));
}

std::string line_path(const fs::path& path) {
    std::string result;
    for (const char ch : path.string()) {
        if (ch == '\\' || ch == '"') result.push_back('\\');
        result.push_back(ch);
    }
    return result;
}

std::optional<std::string> included_header(std::string_view directive) {
    std::size_t position = 0;
    while (position < directive.size() && space_without_newline(directive[position])) ++position;
    if (position == directive.size() || directive[position++] != '#') return std::nullopt;
    while (position < directive.size() && space_without_newline(directive[position])) ++position;
    if (!directive.substr(position).starts_with("include")) return std::nullopt;
    position += 7;
    while (position < directive.size() && space_without_newline(directive[position])) ++position;
    if (position == directive.size() || directive[position++] != '<') return std::nullopt;
    const std::size_t close = directive.find('>', position);
    if (close == std::string_view::npos) return std::nullopt;
    return std::string(directive.substr(position, close - position));
}

const std::vector<std::pair<std::string_view, std::string_view>>& standard_symbol_headers() {
    static const std::vector<std::pair<std::string_view, std::string_view>> values = {
        {"all_of", "algorithm"}, {"any_of", "algorithm"}, {"binary_search", "algorithm"},
        {"clamp", "algorithm"}, {"copy", "algorithm"}, {"copy_if", "algorithm"},
        {"count", "algorithm"}, {"count_if", "algorithm"}, {"equal", "algorithm"},
        {"fill", "algorithm"}, {"find", "algorithm"}, {"find_if", "algorithm"},
        {"is_sorted", "algorithm"}, {"lexicographical_compare", "algorithm"},
        {"lower_bound", "algorithm"}, {"max", "algorithm"}, {"max_element", "algorithm"},
        {"merge", "algorithm"}, {"min", "algorithm"}, {"min_element", "algorithm"},
        {"minmax", "algorithm"}, {"next_permutation", "algorithm"},
        {"none_of", "algorithm"}, {"nth_element", "algorithm"},
        {"partial_sort", "algorithm"}, {"partition", "algorithm"},
        {"reverse", "algorithm"}, {"rotate", "algorithm"}, {"sort", "algorithm"},
        {"stable_sort", "algorithm"}, {"transform", "algorithm"},
        {"upper_bound", "algorithm"}, {"array", "array"}, {"bitset", "bitset"},
        {"bit_ceil", "bit"}, {"bit_floor", "bit"}, {"bit_width", "bit"},
        {"countl_zero", "bit"}, {"countr_zero", "bit"}, {"has_single_bit", "bit"},
        {"popcount", "bit"}, {"rotl", "bit"}, {"rotr", "bit"},
        {"assert", "cassert"}, {"isalnum", "cctype"}, {"isalpha", "cctype"},
        {"isdigit", "cctype"}, {"isspace", "cctype"}, {"tolower", "cctype"},
        {"toupper", "cctype"}, {"chrono", "chrono"}, {"duration", "chrono"},
        {"steady_clock", "chrono"}, {"system_clock", "chrono"},
        {"abs", "cmath"}, {"acos", "cmath"}, {"atan2", "cmath"}, {"ceil", "cmath"},
        {"cos", "cmath"}, {"exp", "cmath"}, {"floor", "cmath"}, {"hypot", "cmath"},
        {"log", "cmath"}, {"pow", "cmath"}, {"sin", "cmath"}, {"sqrt", "cmath"},
        {"complex", "complex"}, {"floating_point", "concepts"},
        {"integral", "concepts"}, {"same_as", "concepts"},
        {"strict_weak_order", "concepts"}, {"byte", "cstddef"},
        {"nullptr_t", "cstddef"}, {"ptrdiff_t", "cstddef"}, {"size_t", "cstddef"},
        {"int8_t", "cstdint"}, {"int16_t", "cstdint"}, {"int32_t", "cstdint"},
        {"int64_t", "cstdint"}, {"uint8_t", "cstdint"}, {"uint16_t", "cstdint"},
        {"uint32_t", "cstdint"}, {"uint64_t", "cstdint"}, {"abort", "cstdlib"},
        {"exit", "cstdlib"}, {"free", "cstdlib"}, {"malloc", "cstdlib"},
        {"memcpy", "cstring"}, {"memmove", "cstring"}, {"memset", "cstring"},
        {"strlen", "cstring"}, {"deque", "deque"}, {"exception", "exception"},
        {"current_exception", "exception"}, {"filesystem", "filesystem"},
        {"forward_list", "forward_list"}, {"bind", "functional"},
        {"function", "functional"}, {"greater", "functional"}, {"hash", "functional"},
        {"invoke", "functional"}, {"less", "functional"}, {"mem_fn", "functional"},
        {"reference_wrapper", "functional"}, {"async", "future"}, {"future", "future"},
        {"promise", "future"}, {"initializer_list", "initializer_list"},
        {"setfill", "iomanip"}, {"setprecision", "iomanip"}, {"setw", "iomanip"},
        {"ios", "ios"}, {"ios_base", "ios"}, {"streamsize", "ios"},
        {"cerr", "iostream"}, {"cin", "iostream"}, {"clog", "iostream"},
        {"cout", "iostream"}, {"advance", "iterator"}, {"back_inserter", "iterator"},
        {"begin", "iterator"}, {"data", "iterator"}, {"distance", "iterator"},
        {"end", "iterator"}, {"input_iterator_tag", "iterator"},
        {"next", "iterator"}, {"prev", "iterator"},
        {"random_access_iterator_tag", "iterator"}, {"size", "iterator"},
        {"numeric_limits", "limits"}, {"list", "list"}, {"map", "map"},
        {"multimap", "map"}, {"addressof", "memory"}, {"allocator", "memory"},
        {"make_shared", "memory"}, {"make_unique", "memory"}, {"shared_ptr", "memory"},
        {"unique_ptr", "memory"}, {"weak_ptr", "memory"}, {"mutex", "mutex"},
        {"lock_guard", "mutex"}, {"bad_alloc", "new"}, {"nothrow", "new"},
        {"accumulate", "numeric"}, {"gcd", "numeric"}, {"iota", "numeric"},
        {"inner_product", "numeric"}, {"lcm", "numeric"}, {"partial_sum", "numeric"},
        {"reduce", "numeric"}, {"nullopt", "optional"}, {"optional", "optional"},
        {"priority_queue", "queue"}, {"queue", "queue"},
        {"mt19937", "random"}, {"mt19937_64", "random"},
        {"uniform_int_distribution", "random"}, {"ranges", "ranges"},
        {"regex", "regex"}, {"multiset", "set"}, {"set", "set"},
        {"span", "span"}, {"istringstream", "sstream"},
        {"ostringstream", "sstream"}, {"stringstream", "sstream"},
        {"stack", "stack"}, {"invalid_argument", "stdexcept"},
        {"logic_error", "stdexcept"}, {"out_of_range", "stdexcept"},
        {"runtime_error", "stdexcept"}, {"string", "string"},
        {"to_string", "string"}, {"stoll", "string"}, {"string_view", "string_view"},
        {"jthread", "thread"}, {"thread", "thread"}, {"apply", "tuple"},
        {"make_tuple", "tuple"}, {"tie", "tuple"}, {"tuple", "tuple"},
        {"common_type_t", "type_traits"}, {"decay_t", "type_traits"},
        {"enable_if_t", "type_traits"}, {"is_integral_v", "type_traits"},
        {"is_same_v", "type_traits"}, {"remove_cvref_t", "type_traits"},
        {"underlying_type_t", "type_traits"}, {"type_info", "typeinfo"},
        {"unordered_map", "unordered_map"}, {"unordered_multimap", "unordered_map"},
        {"unordered_set", "unordered_set"}, {"unordered_multiset", "unordered_set"},
        {"as_const", "utility"}, {"declval", "utility"}, {"exchange", "utility"},
        {"forward", "utility"}, {"move", "utility"}, {"pair", "utility"},
        {"swap", "utility"}, {"get_if", "variant"}, {"holds_alternative", "variant"},
        {"variant", "variant"}, {"visit", "variant"}, {"vector", "vector"}
    };
    return values;
}

std::set<std::string> required_standard_headers(const std::vector<Segment>& segments,
                                                std::string_view text) {
    std::unordered_set<std::string> symbols;
    std::set<std::string> result;
    for (const Segment& segment : segments) {
        if (!segment.retained) continue;
        symbols.insert(segment.references.begin(), segment.references.end());
        const std::string_view source = text.substr(segment.begin, segment.end - segment.begin);
        if (source.find("<=>") != std::string_view::npos) result.insert("compare");
    }
    for (const auto& [symbol, header] : standard_symbol_headers()) {
        if (symbols.contains(std::string(symbol))) result.insert(std::string(header));
    }
    return result;
}

struct OutputChunk {
    std::size_t begin = 0;
    std::size_t end = 0;
    std::optional<std::size_t> segment;
};

} // namespace

SliceResult slice_translation_unit(
    std::string_view text,
    const fs::path& entry,
    const std::vector<std::string>& classified_standard_headers,
    StandardHeaderPolicy standard_header_policy,
    DeclarationDependencyPolicy declaration_dependency_policy) {
    const LexedText lexed = tokenize(text);
    const std::vector<Token>& tokens = lexed.tokens;
    const std::vector<LineOrigin> origins = origins_by_line(text);
    std::vector<Segment> segments = split_segments(tokens, origins, text);
    for (Segment& segment : segments) analyse_segment(segment, tokens);

    std::unordered_map<std::string, std::vector<std::size_t>> definitions;
    for (std::size_t index = 0; index < segments.size(); ++index) {
        for (const std::string& name : segments[index].definitions) {
            definitions[name].push_back(index);
        }
    }

    std::vector<std::vector<std::pair<std::size_t, std::string>>> semantic_edges(
        segments.size());
    bool use_semantic_graph = false;
    SemanticIndexResult semantic;
    if (declaration_dependency_policy == DeclarationDependencyPolicy::semantic) {
        semantic = build_semantic_index(text);
        use_semantic_graph = semantic.available;
        if (use_semantic_graph) {
            auto segment_at = [&](std::size_t offset) -> std::optional<std::size_t> {
                for (std::size_t index = 0; index < segments.size(); ++index) {
                    if (segments[index].begin <= offset && offset < segments[index].end) {
                        return index;
                    }
                }
                return std::nullopt;
            };
            for (const SemanticDependency& dependency : semantic.dependencies) {
                const auto from = segment_at(dependency.reference_offset);
                if (!from) continue;
                for (const std::size_t target_offset : dependency.target_offsets) {
                    const auto target = segment_at(target_offset);
                    if (!target || *target == *from) continue;
                    auto& edges = semantic_edges[*from];
                    const auto duplicate = std::find_if(
                        edges.begin(), edges.end(), [&](const auto& edge) {
                            return edge.first == *target;
                        });
                    if (duplicate == edges.end()) {
                        edges.emplace_back(*target, dependency.name);
                    }
                }
            }
        }
    } else {
        semantic.backend = "token-conservative";
    }

    const fs::path normalized_entry = normalized(entry);
    std::deque<std::size_t> queue;
    auto retain = [&](std::size_t index, std::string reason) {
        if (segments[index].retained) return;
        segments[index].retained = true;
        segments[index].reason = std::move(reason);
        queue.push_back(index);
    };

    bool found_main = false;
    for (std::size_t index = 0; index < segments.size(); ++index) {
        Segment& segment = segments[index];
        if (segment.definitions.contains("main")) {
            retain(index, "entry point main");
            found_main = true;
        } else if (segment.kind == DeclarationKind::variable) {
            retain(index, "observable namespace-scope initialization");
        } else if (segment.kind == DeclarationKind::pinned) {
            retain(index, "unclassified namespace-scope declaration kept conservatively");
        }
    }
    if (!found_main) {
        for (std::size_t index = 0; index < segments.size(); ++index) {
            if (normalized(segments[index].source, normalized_entry.parent_path()) ==
                normalized_entry) {
                retain(index, "entry source fallback: no main declaration found");
            }
        }
    }

    while (!queue.empty()) {
        const std::size_t from = queue.front();
        queue.pop_front();
        if (use_semantic_graph) {
            for (const auto& [to, name] : semantic_edges[from]) {
                retain(to, "semantic reference " + name);
            }
        } else {
            for (const std::string& reference : segments[from].references) {
                const auto found = definitions.find(reference);
                if (found == definitions.end()) continue;
                for (const std::size_t to : found->second) {
                    retain(to, "referenced symbol " + reference);
                }
            }
        }
    }

    std::unordered_map<std::string, std::set<std::string>> macro_dependencies;
    for (const Directive& directive : lexed.directives) {
        if (!directive.macro_name.empty()) {
            macro_dependencies[directive.macro_name].insert(
                directive.macro_references.begin(), directive.macro_references.end());
        }
    }
    std::unordered_set<std::string> needed_macros;
    std::unordered_map<std::string, std::string> macro_reasons;
    std::deque<std::string> macro_queue;
    auto require_macro = [&](const std::string& name, std::string reason) {
        if (macro_dependencies.contains(name) && needed_macros.insert(name).second) {
            macro_reasons.emplace(name, std::move(reason));
            macro_queue.push_back(name);
        }
    };
    for (const Segment& segment : segments) {
        if (!segment.retained) continue;
        for (std::size_t index = segment.token_begin; index < segment.token_end; ++index) {
            require_macro(tokens[index].spelling, "used by retained declaration");
        }
        for (const std::string& opening : segment.namespace_openings) {
            const LexedText namespace_tokens = tokenize(opening);
            for (const Token& token : namespace_tokens.tokens) {
                require_macro(token.spelling, "used by retained namespace wrapper");
            }
        }
    }
    while (!macro_queue.empty()) {
        const std::string name = std::move(macro_queue.front());
        macro_queue.pop_front();
        for (const std::string& reference : macro_dependencies[name]) {
            require_macro(reference, "referenced by retained macro " + name);
        }
    }

    std::set<fs::path> retained_files;
    SliceResult result;
    result.semantic_backend = semantic.backend;
    result.semantic_dependencies = use_semantic_graph;
    result.declarations.reserve(segments.size());
    for (const Segment& segment : segments) {
        DeclarationSlice evidence;
        evidence.source = normalized(segment.source, normalized_entry.parent_path());
        evidence.source_begin_line = segment.source_line != 0
            ? segment.source_line : line_of(text, segment.begin);
        evidence.source_end_line = evidence.source_begin_line +
            static_cast<std::size_t>(std::count(
                text.begin() + static_cast<std::ptrdiff_t>(segment.begin),
                text.begin() + static_cast<std::ptrdiff_t>(segment.end), '\n'));
        evidence.definitions.assign(segment.definitions.begin(), segment.definitions.end());
        evidence.references.assign(segment.references.begin(), segment.references.end());
        evidence.retained = segment.retained;
        evidence.reason = segment.reason;
        result.declarations.push_back(std::move(evidence));
        if (segment.retained) {
            if (!segment.source.empty()) {
                retained_files.insert(normalized(
                    segment.source, normalized_entry.parent_path()));
            }
        }
    }
    for (const Directive& directive : lexed.directives) {
        if (directive.macro_name.empty()) continue;
        const std::size_t physical_line = line_of(text, directive.begin);
        MacroSlice evidence;
        if (physical_line != 0 && physical_line - 1 < origins.size()) {
            evidence.source = normalized(
                origins[physical_line - 1].source, normalized_entry.parent_path());
            evidence.source_line = origins[physical_line - 1].logical_line;
        }
        evidence.name = directive.macro_name;
        evidence.references.assign(
            directive.macro_references.begin(), directive.macro_references.end());
        evidence.definition = directive.macro_definition;
        evidence.undefinition = directive.macro_undefinition;
        evidence.retained = needed_macros.contains(directive.macro_name);
        evidence.reason = evidence.retained
            ? macro_reasons[directive.macro_name]
            : "not referenced by retained code";
        if (evidence.retained && !evidence.source.empty()) {
            retained_files.insert(evidence.source);
        }
        result.macros.push_back(std::move(evidence));
    }

    const std::unordered_set<std::string> classified_headers(
        classified_standard_headers.begin(), classified_standard_headers.end());
    std::set<std::string> required_headers;
    if (standard_header_policy == StandardHeaderPolicy::inferred) {
        required_headers = required_standard_headers(segments, text);
        for (const Directive& directive : lexed.directives) {
            const auto header = included_header(
                text.substr(directive.begin, directive.end - directive.begin));
            if (!header || !classified_headers.contains(*header)) continue;
            const std::size_t physical_line = line_of(text, directive.begin);
            fs::path source;
            if (physical_line != 0 && physical_line - 1 < origins.size()) {
                source = normalized(
                    origins[physical_line - 1].source, normalized_entry.parent_path());
            }
            if (source.empty()) source = normalized_entry;
            if (retained_files.contains(source)) required_headers.insert(*header);
        }
        result.standard_headers.assign(required_headers.begin(), required_headers.end());
    } else {
        std::unordered_set<std::string> seen;
        for (const Directive& directive : lexed.directives) {
            const auto header = included_header(
                text.substr(directive.begin, directive.end - directive.begin));
            if (header && classified_headers.contains(*header) && seen.insert(*header).second) {
                result.standard_headers.push_back(*header);
            }
        }
    }

    std::vector<OutputChunk> chunks;
    for (std::size_t index = 0; index < segments.size(); ++index) {
        if (segments[index].retained) {
            chunks.push_back(OutputChunk{segments[index].begin, segments[index].end, index});
        }
    }
    std::optional<std::size_t> standard_include_position;
    for (const Directive& directive : lexed.directives) {
        if (directive.line_marker) continue;
        if (const auto header = included_header(
                text.substr(directive.begin, directive.end - directive.begin));
            header && classified_headers.contains(*header)) {
            if (standard_header_policy == StandardHeaderPolicy::inferred) {
                if (!standard_include_position) standard_include_position = directive.begin;
                continue;
            }
        }
        const bool inside_retained_segment = std::any_of(
            segments.begin(), segments.end(), [&](const Segment& segment) {
                return segment.retained && segment.begin <= directive.begin &&
                    directive.end <= segment.end;
            });
        if (!inside_retained_segment) {
            if ((directive.macro_definition || directive.macro_undefinition) &&
                !needed_macros.contains(directive.macro_name)) continue;
            chunks.push_back(OutputChunk{directive.begin, directive.end, std::nullopt});
        }
    }
    std::sort(chunks.begin(), chunks.end(), [](const OutputChunk& left, const OutputChunk& right) {
        if (left.begin != right.begin) return left.begin < right.begin;
        return left.end < right.end;
    });

    result.text = "// Generated by oj-shaker-X declaration slicing mode.\n"
                  "// Concrete compile profile; see the adjacent .map.json evidence.\n\n";
    std::size_t next_line = 4;
    bool emitted_standard_headers = false;
    const std::size_t header_position = standard_include_position.value_or(0);
    auto emit_standard_headers = [&] {
        if (emitted_standard_headers) return;
        for (const std::string& header : required_headers) {
            result.text += "#include <" + header + ">\n";
            ++next_line;
        }
        if (!required_headers.empty()) {
            result.text.push_back('\n');
            ++next_line;
        }
        emitted_standard_headers = true;
    };
    for (const OutputChunk& chunk : chunks) {
        if (!emitted_standard_headers && chunk.begin >= header_position) {
            emit_standard_headers();
        }
        if (chunk.segment) {
            const Segment& segment = segments[*chunk.segment];
            for (const std::string& opening : segment.namespace_openings) {
                result.text += opening;
                if (result.text.empty() || result.text.back() != '\n') {
                    result.text.push_back('\n');
                }
                next_line += 1 + static_cast<std::size_t>(std::count(
                    opening.begin(), opening.end(), '\n'));
            }
            if (!segment.source.empty()) {
                const std::string marker = "#line " + std::to_string(segment.source_line) +
                    " \"" + line_path(segment.source) + "\"\n";
                result.text += marker;
                ++next_line;
            }
            const std::size_t output_begin = next_line;
            std::string_view source = text.substr(chunk.begin, chunk.end - chunk.begin);
            result.text.append(source);
            next_line += static_cast<std::size_t>(std::count(source.begin(), source.end(), '\n'));
            if (result.text.empty() || result.text.back() != '\n') {
                result.text.push_back('\n');
                ++next_line;
            }
            if (!segment.source.empty()) {
                result.spans.push_back(SourceSpan{
                    normalized(segment.source, normalized_entry.parent_path()),
                    output_begin, next_line - 1});
            }
            for (std::size_t depth = 0; depth < segment.namespace_openings.size(); ++depth) {
                result.text += "}\n";
                ++next_line;
            }
        } else {
            std::string_view directive = text.substr(chunk.begin, chunk.end - chunk.begin);
            result.text.append(directive);
            next_line += static_cast<std::size_t>(std::count(
                directive.begin(), directive.end(), '\n'));
            if (result.text.empty() || result.text.back() != '\n') {
                result.text.push_back('\n');
                ++next_line;
            }
        }
    }
    emit_standard_headers();
    result.retained_files.assign(retained_files.begin(), retained_files.end());
    return result;
}

} // namespace ojx
