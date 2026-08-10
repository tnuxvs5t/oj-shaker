#pragma once

#include "ojx/model.hpp"

#include <string_view>

namespace ojx {

struct ProcessResult {
    int exit_code = -1;
    std::string standard_output;
    std::string standard_error;
};

ProcessResult run_process(const std::vector<std::string>& arguments,
                          const fs::path& working_directory,
                          std::string_view standard_input = {});

std::string quote_command(const std::vector<std::string>& arguments);

} // namespace ojx
