#pragma once

#include "ojx/model.hpp"

namespace ojx {

CompileCommand load_compile_command(const fs::path& database,
                                    const fs::path& entry);

std::vector<std::string> split_posix_command(const std::string& command);

} // namespace ojx

