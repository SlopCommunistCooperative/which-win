// which - a Windows implementation of the Unix `which` command.
//
// Scans every directory listed in the PATH environment variable and reports
// all matching executables for one or more command names. Extension handling
// mirrors the Windows command shell by consulting PATHEXT.

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include <argparse/argparse.hpp>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#endif

namespace fs = std::filesystem;

namespace {

// ANSI color helpers. Colors are only emitted when enabled (see below).
struct Palette {
    bool enabled = true;

    [[nodiscard]] std::string wrap(std::string_view code, std::string_view text) const {
        if (!enabled) {
            return std::string{text};
        }
        return std::string{"\033["} + std::string{code} + "m" + std::string{text} + "\033[0m";
    }

    [[nodiscard]] std::string green(std::string_view t) const { return wrap("1;32", t); }
    [[nodiscard]] std::string red(std::string_view t) const { return wrap("1;31", t); }
    [[nodiscard]] std::string cyan(std::string_view t) const { return wrap("36", t); }
    [[nodiscard]] std::string dim(std::string_view t) const { return wrap("2", t); }
};

// On Windows 10+, enable ANSI escape sequence processing so color codes render
// instead of printing literally. Returns true when the terminal is a real TTY.
bool enable_virtual_terminal() {
#ifdef _WIN32
    HANDLE handle = GetStdHandle(STD_OUTPUT_HANDLE);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD mode = 0;
    if (!GetConsoleMode(handle, &mode)) {
        return false;  // Output is redirected to a file/pipe, not a console.
    }
    SetConsoleMode(handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    return _isatty(_fileno(stdout)) != 0;
#else
    return true;
#endif
}

std::string get_env(const char* name) {
#ifdef _MSC_VER
    // _dupenv_s avoids the MSVC deprecation warning on getenv and is safe.
    char* buffer = nullptr;
    size_t size = 0;
    if (_dupenv_s(&buffer, &size, name) != 0 || buffer == nullptr) {
        return {};
    }
    std::string value{buffer};
    std::free(buffer);
    return value;
#else
    const char* value = std::getenv(name);
    return value ? std::string{value} : std::string{};
#endif
}

std::vector<std::string> split(const std::string& input, char delimiter) {
    std::vector<std::string> parts;
    std::string current;
    for (const char ch : input) {
        if (ch == delimiter) {
            if (!current.empty()) {
                parts.push_back(current);
            }
            current.clear();
        } else {
            current.push_back(ch);
        }
    }
    if (!current.empty()) {
        parts.push_back(current);
    }
    return parts;
}

std::string to_lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

// Directories on PATH, de-duplicated while preserving order.
std::vector<std::string> path_directories() {
    const std::vector<std::string> raw = split(get_env("PATH"), ';');
    std::vector<std::string> unique;
    std::vector<std::string> seen;
    for (const auto& dir : raw) {
        const std::string key = to_lower(dir);
        if (std::find(seen.begin(), seen.end(), key) == seen.end()) {
            seen.push_back(key);
            unique.push_back(dir);
        }
    }
    return unique;
}

// Executable extensions from PATHEXT (e.g. .COM;.EXE;.BAT;.CMD), lower-cased.
std::vector<std::string> executable_extensions() {
    std::string pathext = get_env("PATHEXT");
    if (pathext.empty()) {
        pathext = ".COM;.EXE;.BAT;.CMD";
    }
    std::vector<std::string> extensions;
    for (auto& ext : split(pathext, ';')) {
        extensions.push_back(to_lower(ext));
    }
    return extensions;
}

// Candidate file names to test for a query in a directory: the bare name plus
// the name with each executable extension appended.
std::vector<std::string> candidate_names(const std::string& command,
                                          const std::vector<std::string>& extensions) {
    std::vector<std::string> names{command};
    for (const auto& ext : extensions) {
        names.push_back(command + ext);
    }
    return names;
}

struct Match {
    std::string filename;
    std::string directory;
};

// When `all` is false, returns at most the first match (native `which`
// default). When true, returns every unique match across the PATH (`-a`).
std::vector<Match> find_matches(const std::string& command,
                                const std::vector<std::string>& directories,
                                const std::vector<std::string>& extensions,
                                bool all) {
    std::vector<Match> matches;
    std::vector<std::string> seen;  // Lower-cased full paths already reported.

    for (const auto& dir : directories) {
        std::error_code ec;
        const fs::path base{dir};
        for (const auto& name : candidate_names(command, extensions)) {
            const fs::path candidate = base / name;
            if (!fs::is_regular_file(candidate, ec)) {
                continue;
            }
            const std::string key = to_lower(candidate.string());
            if (std::find(seen.begin(), seen.end(), key) != seen.end()) {
                continue;
            }
            seen.push_back(key);
            matches.push_back(Match{name, base.string()});
            if (!all) {
                return matches;
            }
        }
    }
    return matches;
}

}  // namespace

int main(int argc, char** argv) {
    argparse::ArgumentParser program("which", "1.0.0");
    program.add_description(
        "Locate executables on the Windows PATH and list every match found.");

    program.add_argument("commands")
        .help("one or more command names to locate (e.g. clion git python)")
        .remaining();

    program.add_argument("-a", "--all")
        .help("list all matches on the PATH instead of just the first")
        .flag();

    program.add_argument("--no-color")
        .help("disable colored output")
        .flag();

    try {
        program.parse_args(argc, argv);
    } catch (const std::exception& err) {
        std::cerr << err.what() << '\n' << program;
        return 2;
    }

    std::vector<std::string> commands;
    try {
        commands = program.get<std::vector<std::string>>("commands");
    } catch (const std::logic_error&) {
        // No command was supplied.
    }

    Palette palette;
    const bool is_tty = enable_virtual_terminal();
    const bool no_color_env = !get_env("NO_COLOR").empty();
    palette.enabled = is_tty && !program.get<bool>("--no-color") && !no_color_env;

    if (commands.empty()) {
        std::cerr << palette.red("error: ") << "no command name provided.\n\n" << program;
        return 2;
    }

    const std::vector<std::string> directories = path_directories();
    const std::vector<std::string> extensions = executable_extensions();
    const bool list_all = program.get<bool>("--all");

    bool all_found = true;
    for (const auto& command : commands) {
        const std::vector<Match> matches = find_matches(command, directories, extensions, list_all);
        if (matches.empty()) {
            all_found = false;
            std::cout << palette.red("[not found] ")
                      << command
                      << palette.dim(" is not on the PATH")
                      << '\n';
            continue;
        }
        for (const auto& match : matches) {
            std::cout << palette.green(match.filename)
                      << palette.cyan(" -> ")
                      << match.directory
                      << '\n';
        }
    }

    return all_found ? 0 : 1;
}
