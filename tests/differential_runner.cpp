#include "ojx/process.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

std::string read_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("cannot read differential input: " + path.string());
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 4) {
            throw std::runtime_error(
                "usage: ojx_differential_runner ORIGINAL BUNDLE INPUT...");
        }
        const std::filesystem::path working_directory = std::filesystem::current_path();
        for (int index = 3; index < argc; ++index) {
            const std::string input = read_file(argv[index]);
            const ojx::ProcessResult original = ojx::run_process(
                {argv[1]}, working_directory, input);
            const ojx::ProcessResult bundled = ojx::run_process(
                {argv[2]}, working_directory, input);
            if (original.exit_code != bundled.exit_code ||
                original.standard_output != bundled.standard_output) {
                std::cerr << "differential mismatch for " << argv[index]
                          << "\noriginal exit: " << original.exit_code
                          << "\nbundled exit: " << bundled.exit_code
                          << "\noriginal stdout:\n" << original.standard_output
                          << "\nbundled stdout:\n" << bundled.standard_output
                          << "\noriginal stderr:\n" << original.standard_error
                          << "\nbundled stderr:\n" << bundled.standard_error;
                return 1;
            }
        }
        std::cout << "differential outputs match\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "differential runner: " << error.what() << '\n';
        return 2;
    }
}

