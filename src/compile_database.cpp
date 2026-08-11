#include "ojx/compile_database.hpp"

#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace ojx {
namespace {

struct RawCommand {
    std::string directory;
    std::string file;
    std::string command;
    std::vector<std::string> arguments;
};

class JsonReader {
public:
    explicit JsonReader(std::string input) : input_(std::move(input)) {}

    std::vector<RawCommand> read_database() {
        skip_space();
        expect('[');
        std::vector<RawCommand> result;
        skip_space();
        if (take(']')) {
            return result;
        }
        while (true) {
            result.push_back(read_command());
            skip_space();
            if (take(']')) {
                break;
            }
            expect(',');
        }
        skip_space();
        if (position_ != input_.size()) {
            fail("trailing data after compilation database");
        }
        return result;
    }

private:
    RawCommand read_command() {
        RawCommand result;
        skip_space();
        expect('{');
        skip_space();
        if (take('}')) {
            return result;
        }
        while (true) {
            const std::string key = read_string();
            skip_space();
            expect(':');
            if (key == "directory") {
                result.directory = read_string();
            } else if (key == "file") {
                result.file = read_string();
            } else if (key == "command") {
                result.command = read_string();
            } else if (key == "arguments") {
                result.arguments = read_string_array();
            } else {
                skip_value();
            }
            skip_space();
            if (take('}')) {
                break;
            }
            expect(',');
        }
        return result;
    }

    std::vector<std::string> read_string_array() {
        skip_space();
        expect('[');
        std::vector<std::string> result;
        skip_space();
        if (take(']')) {
            return result;
        }
        while (true) {
            result.push_back(read_string());
            skip_space();
            if (take(']')) {
                break;
            }
            expect(',');
        }
        return result;
    }

    void skip_value() {
        skip_space();
        if (position_ >= input_.size()) {
            fail("expected JSON value");
        }
        if (input_[position_] == '"') {
            (void)read_string();
            return;
        }
        if (input_[position_] == '[') {
            expect('[');
            skip_space();
            if (take(']')) {
                return;
            }
            while (true) {
                skip_value();
                skip_space();
                if (take(']')) {
                    return;
                }
                expect(',');
            }
        }
        if (input_[position_] == '{') {
            expect('{');
            skip_space();
            if (take('}')) {
                return;
            }
            while (true) {
                (void)read_string();
                skip_space();
                expect(':');
                skip_value();
                skip_space();
                if (take('}')) {
                    return;
                }
                expect(',');
            }
        }
        while (position_ < input_.size()) {
            const char ch = input_[position_];
            if (ch == ',' || ch == ']' || ch == '}' ||
                std::isspace(static_cast<unsigned char>(ch)) != 0) {
                break;
            }
            ++position_;
        }
    }

    std::string read_string() {
        skip_space();
        expect('"');
        std::string result;
        while (position_ < input_.size()) {
            const char ch = input_[position_++];
            if (ch == '"') {
                return result;
            }
            if (ch != '\\') {
                result.push_back(ch);
                continue;
            }
            if (position_ >= input_.size()) {
                fail("unfinished escape sequence");
            }
            const char escaped = input_[position_++];
            switch (escaped) {
            case '"': result.push_back('"'); break;
            case '\\': result.push_back('\\'); break;
            case '/': result.push_back('/'); break;
            case 'b': result.push_back('\b'); break;
            case 'f': result.push_back('\f'); break;
            case 'n': result.push_back('\n'); break;
            case 'r': result.push_back('\r'); break;
            case 't': result.push_back('\t'); break;
            case 'u': append_unicode_escape(result); break;
            default: fail("unsupported JSON escape sequence");
            }
        }
        fail("unterminated JSON string");
    }

    void append_unicode_escape(std::string& output) {
        if (position_ + 4 > input_.size()) {
            fail("short Unicode escape");
        }
        unsigned value = 0;
        for (int index = 0; index < 4; ++index) {
            const char ch = input_[position_++];
            value <<= 4U;
            if (ch >= '0' && ch <= '9') value += static_cast<unsigned>(ch - '0');
            else if (ch >= 'a' && ch <= 'f') value += static_cast<unsigned>(ch - 'a' + 10);
            else if (ch >= 'A' && ch <= 'F') value += static_cast<unsigned>(ch - 'A' + 10);
            else fail("invalid Unicode escape");
        }
        if (value <= 0x7fU) {
            output.push_back(static_cast<char>(value));
        } else if (value <= 0x7ffU) {
            output.push_back(static_cast<char>(0xc0U | (value >> 6U)));
            output.push_back(static_cast<char>(0x80U | (value & 0x3fU)));
        } else {
            output.push_back(static_cast<char>(0xe0U | (value >> 12U)));
            output.push_back(static_cast<char>(0x80U | ((value >> 6U) & 0x3fU)));
            output.push_back(static_cast<char>(0x80U | (value & 0x3fU)));
        }
    }

    void skip_space() {
        while (position_ < input_.size() &&
               std::isspace(static_cast<unsigned char>(input_[position_])) != 0) {
            ++position_;
        }
    }

    bool take(char expected) {
        skip_space();
        if (position_ < input_.size() && input_[position_] == expected) {
            ++position_;
            return true;
        }
        return false;
    }

    void expect(char expected) {
        skip_space();
        if (position_ >= input_.size() || input_[position_] != expected) {
            fail(std::string("expected '") + expected + "'");
        }
        ++position_;
    }

    [[noreturn]] void fail(const std::string& message) const {
        throw std::runtime_error("invalid compile_commands.json at byte " +
                                 std::to_string(position_) + ": " + message);
    }

    std::string input_;
    std::size_t position_ = 0;
};

std::string read_file(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("cannot open compilation database: " + path.string());
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

fs::path normalized(const fs::path& path) {
    std::error_code error;
    fs::path result = fs::weakly_canonical(path, error);
    return error ? path.lexically_normal() : result;
}

} // namespace

std::vector<std::string> split_posix_command(const std::string& command) {
    enum class State { unquoted, single_quoted, double_quoted };
    State state = State::unquoted;
    std::vector<std::string> result;
    std::string current;
    bool started = false;

    for (std::size_t index = 0; index < command.size(); ++index) {
        const char ch = command[index];
        if (state == State::single_quoted) {
            if (ch == '\'') state = State::unquoted;
            else current.push_back(ch);
            started = true;
            continue;
        }
        if (state == State::double_quoted) {
            if (ch == '"') {
                state = State::unquoted;
            } else if (ch == '\\' && index + 1 < command.size()) {
                const char next = command[index + 1];
                if (next == '"' || next == '\\' || next == '$' || next == '`') {
                    current.push_back(next);
                    ++index;
                } else {
                    current.push_back(ch);
                }
            } else {
                current.push_back(ch);
            }
            started = true;
            continue;
        }

        if (std::isspace(static_cast<unsigned char>(ch)) != 0) {
            if (started) {
                result.push_back(std::move(current));
                current.clear();
                started = false;
            }
        } else if (ch == '\'') {
            state = State::single_quoted;
            started = true;
        } else if (ch == '"') {
            state = State::double_quoted;
            started = true;
        } else if (ch == '\\') {
            if (++index >= command.size()) {
                throw std::runtime_error("compile command ends with a backslash");
            }
            current.push_back(command[index]);
            started = true;
        } else {
            current.push_back(ch);
            started = true;
        }
    }

    if (state != State::unquoted) {
        throw std::runtime_error("unterminated quote in compile command");
    }
    if (started) {
        result.push_back(std::move(current));
    }
    return result;
}

CompileCommand load_compile_command(const fs::path& database,
                                    const fs::path& entry) {
    fs::path database_file = database;
    if (fs::is_directory(database_file)) {
        database_file /= "compile_commands.json";
    }
    database_file = normalized(database_file);
    const auto entries = JsonReader(read_file(database_file)).read_database();
    const fs::path normalized_entry = normalized(entry);

    for (const RawCommand& raw : entries) {
        fs::path directory = raw.directory.empty() ? database_file.parent_path()
                                                    : fs::path(raw.directory);
        if (directory.is_relative()) {
            directory = database_file.parent_path() / directory;
        }
        directory = normalized(directory);
        fs::path file = fs::path(raw.file);
        if (file.is_relative()) {
            file = directory / file;
        }
        file = normalized(file);
        if (file != normalized_entry) {
            continue;
        }

        std::vector<std::string> arguments = raw.arguments;
        if (arguments.empty()) {
            arguments = split_posix_command(raw.command);
        }
        if (arguments.empty()) {
            throw std::runtime_error("matching compilation database entry has no command");
        }
        return CompileCommand{directory, file, std::move(arguments)};
    }

    throw std::runtime_error("entry not found in compilation database: " +
                             normalized_entry.string());
}

} // namespace ojx

