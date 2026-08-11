#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace ojx {

struct SemanticDependency {
    std::size_t reference_offset = 0;
    std::vector<std::size_t> target_offsets;
    std::string name;
};

struct SemanticIndexResult {
    bool available = false;
    std::string backend;
    std::vector<SemanticDependency> dependencies;
};

/*
The semantic index is an optional precision backend.  Clang owns parsing and
name lookup; ojx only maps resolved entity references back to physical offsets
in the already concrete, filtered translation unit.  Failure is non-fatal and
the caller must retain the conservative token graph as a fallback.
*/
SemanticIndexResult build_semantic_index(std::string_view text);

} // namespace ojx
