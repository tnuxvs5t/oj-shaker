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
};

/*
The slicer consumes one concrete preprocessed profile.  It splits namespace-scope
declarations, builds a token-level symbol graph, and keeps the closure rooted at main,
observable global initialization and declarations that cannot yet be classified safely.
Newlines are preserved so the preprocessor provenance ranges remain valid.
*/
SliceResult slice_translation_unit(
    std::string_view text,
    const fs::path& entry,
    const std::vector<std::string>& classified_standard_headers = {});

} // namespace ojx
