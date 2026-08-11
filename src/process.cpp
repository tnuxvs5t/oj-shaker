#include "ojx/process.hpp"

#include <array>
#include <cerrno>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <thread>

#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace ojx {
namespace {

void close_descriptor(int descriptor) {
    if (descriptor >= 0) {
        while (::close(descriptor) < 0 && errno == EINTR) {}
    }
}

void read_descriptor(int descriptor, std::string& output) {
    std::array<char, 16 * 1024> buffer{};
    while (true) {
        const ssize_t count = ::read(descriptor, buffer.data(), buffer.size());
        if (count > 0) {
            output.append(buffer.data(), static_cast<std::size_t>(count));
        } else if (count == 0) {
            break;
        } else if (errno != EINTR) {
            break;
        }
    }
    close_descriptor(descriptor);
}

void write_descriptor(int descriptor, std::string_view input) {
    std::size_t offset = 0;
    while (offset < input.size()) {
        const ssize_t count = ::write(descriptor, input.data() + offset,
                                      input.size() - offset);
        if (count > 0) {
            offset += static_cast<std::size_t>(count);
        } else if (count < 0 && errno != EINTR) {
            break;
        }
    }
    close_descriptor(descriptor);
}

bool shell_safe(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' ||
           ch == '.' || ch == '/' || ch == ':' || ch == '=' || ch == '+';
}

} // namespace

ProcessResult run_process(const std::vector<std::string>& arguments,
                          const fs::path& working_directory,
                          std::string_view standard_input) {
    if (arguments.empty()) {
        throw std::runtime_error("cannot execute an empty command");
    }

    int output_pipe[2] = {-1, -1};
    int error_pipe[2] = {-1, -1};
    int input_pipe[2] = {-1, -1};
    if (::pipe(output_pipe) != 0 || ::pipe(error_pipe) != 0 ||
        ::pipe(input_pipe) != 0) {
        close_descriptor(output_pipe[0]);
        close_descriptor(output_pipe[1]);
        close_descriptor(error_pipe[0]);
        close_descriptor(error_pipe[1]);
        close_descriptor(input_pipe[0]);
        close_descriptor(input_pipe[1]);
        throw std::runtime_error("cannot create process pipes: " +
                                 std::string(std::strerror(errno)));
    }

    const pid_t child = ::fork();
    if (child < 0) {
        close_descriptor(output_pipe[0]);
        close_descriptor(output_pipe[1]);
        close_descriptor(error_pipe[0]);
        close_descriptor(error_pipe[1]);
        close_descriptor(input_pipe[0]);
        close_descriptor(input_pipe[1]);
        throw std::runtime_error("cannot fork: " + std::string(std::strerror(errno)));
    }

    if (child == 0) {
        (void)::dup2(output_pipe[1], STDOUT_FILENO);
        (void)::dup2(error_pipe[1], STDERR_FILENO);
        (void)::dup2(input_pipe[0], STDIN_FILENO);
        close_descriptor(output_pipe[0]);
        close_descriptor(output_pipe[1]);
        close_descriptor(error_pipe[0]);
        close_descriptor(error_pipe[1]);
        close_descriptor(input_pipe[0]);
        close_descriptor(input_pipe[1]);
        if (::chdir(working_directory.c_str()) != 0) {
            const std::string message = "ojx: cannot chdir to " +
                                        working_directory.string() + ": " +
                                        std::strerror(errno) + "\n";
            write_descriptor(STDERR_FILENO, message);
            _exit(126);
        }

        std::vector<char*> raw_arguments;
        raw_arguments.reserve(arguments.size() + 1);
        for (const std::string& argument : arguments) {
            raw_arguments.push_back(const_cast<char*>(argument.c_str()));
        }
        raw_arguments.push_back(nullptr);
        ::execvp(raw_arguments.front(), raw_arguments.data());
        const std::string message = "ojx: cannot execute " + arguments.front() +
                                    ": " + std::strerror(errno) + "\n";
        write_descriptor(STDERR_FILENO, message);
        _exit(127);
    }

    close_descriptor(output_pipe[1]);
    close_descriptor(error_pipe[1]);
    close_descriptor(input_pipe[0]);
    ProcessResult result;
    std::thread output_reader(read_descriptor, output_pipe[0],
                              std::ref(result.standard_output));
    std::thread error_reader(read_descriptor, error_pipe[0],
                             std::ref(result.standard_error));
    std::optional<std::thread> input_writer;
    if (standard_input.empty()) close_descriptor(input_pipe[1]);
    else input_writer.emplace(write_descriptor, input_pipe[1], standard_input);

    int status = 0;
    while (::waitpid(child, &status, 0) < 0) {
        if (errno != EINTR) {
            status = -1;
            break;
        }
    }
    output_reader.join();
    error_reader.join();
    if (input_writer) input_writer->join();

    if (status >= 0 && WIFEXITED(status)) {
        result.exit_code = WEXITSTATUS(status);
    } else if (status >= 0 && WIFSIGNALED(status)) {
        result.exit_code = 128 + WTERMSIG(status);
    }
    return result;
}

std::string quote_command(const std::vector<std::string>& arguments) {
    std::string result;
    for (const std::string& argument : arguments) {
        if (!result.empty()) result.push_back(' ');
        bool safe = !argument.empty();
        for (const char ch : argument) safe = safe && shell_safe(ch);
        if (safe) {
            result += argument;
            continue;
        }
        result.push_back('\'');
        for (const char ch : argument) {
            if (ch == '\'') result += "'\\''";
            else result.push_back(ch);
        }
        result.push_back('\'');
    }
    return result;
}

} // namespace ojx
