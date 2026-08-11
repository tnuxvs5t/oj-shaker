#include "ojx/semantic_index.hpp"

#ifdef OJX_HAVE_LIBCLANG
#include <clang-c/Index.h>
#endif

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>
#include <vector>

namespace ojx {

#ifdef OJX_HAVE_LIBCLANG
namespace {

constexpr const char* semantic_filename = "/tmp/ojx-semantic-input.cpp";

bool is_identifier_continue(char ch) {
    const unsigned char value = static_cast<unsigned char>(ch);
    return std::isalnum(value) != 0 || ch == '_';
}

bool is_line_marker(std::string_view line) {
    std::size_t position = 0;
    while (position < line.size() &&
           std::isspace(static_cast<unsigned char>(line[position])) != 0) {
        ++position;
    }
    if (position == line.size() || line[position++] != '#') return false;
    while (position < line.size() &&
           std::isspace(static_cast<unsigned char>(line[position])) != 0) {
        ++position;
    }
    if (position < line.size() &&
        std::isdigit(static_cast<unsigned char>(line[position])) != 0) {
        return true;
    }
    constexpr std::string_view keyword = "line";
    return line.substr(position).starts_with(keyword) &&
        (position + keyword.size() == line.size() ||
         !is_identifier_continue(line[position + keyword.size()]));
}

std::string semantic_source(std::string_view text) {
    std::string result(text);
    std::size_t begin = 0;
    while (begin < result.size()) {
        const std::size_t newline = result.find('\n', begin);
        const std::size_t end = newline == std::string::npos ? result.size() : newline;
        if (is_line_marker(std::string_view(result).substr(begin, end - begin))) {
            std::fill(result.begin() + static_cast<std::ptrdiff_t>(begin),
                      result.begin() + static_cast<std::ptrdiff_t>(end), ' ');
        }
        if (newline == std::string::npos) break;
        begin = newline + 1;
    }
    return result;
}

std::string cx_string(CXString value) {
    const char* data = clang_getCString(value);
    std::string result = data == nullptr ? "" : data;
    clang_disposeString(value);
    return result;
}

bool physical_offset(CXSourceLocation location, bool expansion,
                     std::size_t& offset) {
    CXFile file = nullptr;
    unsigned raw_offset = 0;
    if (expansion) {
        clang_getExpansionLocation(
            location, &file, nullptr, nullptr, &raw_offset);
    } else {
        clang_getSpellingLocation(
            location, &file, nullptr, nullptr, &raw_offset);
    }
    if (file == nullptr || cx_string(clang_getFileName(file)) != semantic_filename) {
        return false;
    }
    offset = raw_offset;
    return true;
}

struct CursorState {
    SemanticIndexResult& result;
};

void append_reference(CursorState& state, CXCursor reference, CXCursor target) {
    if (clang_Cursor_isNull(target) != 0 ||
        clang_equalCursors(reference, target) != 0) {
        return;
    }
    std::size_t reference_offset = 0;
    if (!physical_offset(clang_getCursorLocation(reference), true,
                         reference_offset)) {
        return;
    }
    CXCursor definition = clang_getCursorDefinition(target);
    if (clang_Cursor_isNull(definition) == 0) target = definition;
    std::size_t target_offset = 0;
    if (!physical_offset(clang_getCursorLocation(target), false, target_offset)) {
        return;
    }
    const std::string name = cx_string(clang_getCursorSpelling(target));
    state.result.dependencies.push_back(SemanticDependency{
        reference_offset, {target_offset}, name});
}

CXChildVisitResult visit_cursor(CXCursor cursor, CXCursor, CXClientData data) {
    auto& state = *static_cast<CursorState*>(data);
    if (clang_getCursorKind(cursor) == CXCursor_TranslationUnit) {
        return CXChildVisit_Recurse;
    }
    std::size_t cursor_offset = 0;
    if (!physical_offset(clang_getCursorLocation(cursor), true, cursor_offset)) {
        return CXChildVisit_Continue;
    }

    if (clang_getCursorKind(cursor) == CXCursor_OverloadedDeclRef) {
        const unsigned count = clang_getNumOverloadedDecls(cursor);
        for (unsigned index = 0; index < count; ++index) {
            append_reference(state, cursor, clang_getOverloadedDecl(cursor, index));
        }
    } else {
        append_reference(state, cursor, clang_getCursorReferenced(cursor));
    }
    return CXChildVisit_Recurse;
}

std::string first_parse_error(CXTranslationUnit unit) {
    std::string result;
    const unsigned count = clang_getNumDiagnostics(unit);
    for (unsigned index = 0; index < count; ++index) {
        CXDiagnostic diagnostic = clang_getDiagnostic(unit, index);
        if (clang_getDiagnosticSeverity(diagnostic) >= CXDiagnostic_Error &&
            result.empty()) {
            result = cx_string(clang_formatDiagnostic(
                diagnostic, clang_defaultDiagnosticDisplayOptions()));
        }
        clang_disposeDiagnostic(diagnostic);
    }
    return result;
}

} // namespace
#endif

SemanticIndexResult build_semantic_index(std::string_view text) {
#ifndef OJX_HAVE_LIBCLANG
    (void)text;
    return SemanticIndexResult{false, "token fallback: libclang unavailable", {}};
#else
    SemanticIndexResult result;
    result.backend = "libclang " + cx_string(clang_getClangVersion());

    CXIndex index = clang_createIndex(1, 0);
    if (index == nullptr) {
        result.backend = "token fallback: cannot create libclang index";
        return result;
    }
    // GCC's preprocessed stream carries #line markers for provenance.  libclang
    // diagnostics do not need those markers.  They do not affect C++ name
    // binding, so blank them without changing byte offsets used to map semantic
    // references back to segments.
    std::string owned_text = semantic_source(text);
    CXUnsavedFile unsaved{
        semantic_filename, owned_text.data(),
        static_cast<unsigned long>(owned_text.size())};
    const char* arguments[] = {"-x", "c++", "-std=c++23"};
    CXTranslationUnit unit = nullptr;
    const CXErrorCode status = clang_parseTranslationUnit2(
        index, semantic_filename, arguments, 3, &unsaved, 1,
        CXTranslationUnit_KeepGoing |
            CXTranslationUnit_IgnoreNonErrorsFromIncludedFiles,
        &unit);

    const std::string parse_error = unit == nullptr ? "" : first_parse_error(unit);
    if (status == CXError_Success && unit != nullptr && parse_error.empty()) {
        result.available = true;
        CursorState state{result};
        clang_visitChildren(
            clang_getTranslationUnitCursor(unit), visit_cursor, &state);
    } else {
        result.backend = "token fallback: libclang parse failed";
        if (!parse_error.empty()) result.backend += ": " + parse_error;
    }

    if (unit != nullptr) clang_disposeTranslationUnit(unit);
    clang_disposeIndex(index);
    return result;
#endif
}

} // namespace ojx
