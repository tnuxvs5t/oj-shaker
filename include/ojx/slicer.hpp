#pragma once

#include "ojx/model.hpp"

#include <string_view>

namespace ojx {

struct SliceResult {
    std::string text;
    std::vector<DeclarationSlice> declarations;
    std::vector<MacroSlice> macros;
    std::vector<fs::path> retained_files;
    std::vector<SourceSpan> spans;
    std::vector<std::string> standard_headers;
    std::string semantic_backend;
    bool semantic_dependencies = false;
};

/*
The slicer consumes one concrete preprocessed profile.  It splits namespace-scope
declarations and prefers libclang-resolved declaration references, with a conservative
token graph when semantic analysis is disabled or unavailable.  The closure is rooted
at main, observable global initialization and declarations that cannot yet be
classified safely.  Newlines are preserved so preprocessor provenance remains valid.
*/
SliceResult slice_translation_unit(
    std::string_view text,
    const fs::path& entry,
    const std::vector<std::string>& classified_standard_headers = {},
    StandardHeaderPolicy standard_header_policy = StandardHeaderPolicy::inferred,
    DeclarationDependencyPolicy declaration_dependency_policy =
        DeclarationDependencyPolicy::semantic);

} // namespace ojx
