#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <exception>
#include <poll.h>
#include <string>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

constexpr const char *kProgramName = "binary2text";
constexpr const char *kVersion = "1.0.0";
constexpr const char *kApostleMark =
    "01100010 01110101 01100100 01100100 01111001";
constexpr std::size_t kMaxInputBytes = 16U * 1024U * 1024U;
constexpr int kClipboardTimeoutMs = 5000;

struct Options {
    bool read_stdin = false;
    bool stdout_mode = false;
    bool clipboard = false;
    std::string positional_input;
    bool has_positional_input = false;
};

void print_banner() {
    const bool use_color = ::isatty(STDOUT_FILENO) == 1;
    if (use_color) {
        std::cout << "\033[32m";
    }
    std::cout
        << "01101100 01100001 01101101 01100101 01110010\n"
        << "+--------------------------------------------------+\n"
        << "|              B I N A R Y 2 T E X T               |\n"
        << "|                  L A M E R                       |\n"
        << "+--------------------------------------------------+\n";
    if (use_color) {
        std::cout << "\033[0m";
    }
}

void print_help() {
    print_banner();
    std::cout
        << "\nUsage:\n"
        << "  binary2text [OPTIONS] BINARY [BINARY ...]\n"
        << "  binary2text --stdout < encoded-bits.txt\n"
        << "  binary2text --clipboard < encoded-bits.txt\n\n"
        << "Decode whitespace-separated or continuous 8-bit binary bytes\n"
        << "into their corresponding output bytes. For readable terminal text,\n"
        << "encode characters as ASCII or UTF-8. The decoded byte sequence is\n"
        << "otherwise passed through unchanged.\n\n"
        << "Options:\n"
        << "  --help        Display this help and exit.\n"
        << "  --version     Display version and apostolic identity, then exit.\n"
        << "  --stdout      Read encoded input from standard input and write only\n"
        << "                decoded bytes to standard output (pipe-friendly).\n"
        << "  --clipboard   Copy decoded bytes to the system clipboard and also\n"
        << "                display the decoded text in the terminal. Accepts a\n"
        << "                positional binary string or piped standard input.\n\n"
        << "Examples:\n"
        << "  binary2text '01101000 01101001'\n"
        << "  printf '%s' '01101000 01101001' | binary2text --stdout\n"
        << "  binary2text --clipboard '01101000 01101001'\n"
        << "  cat encoded-bits.txt | binary2text --clipboard\n\n"
        << "Input rules:\n"
        << "  Every non-whitespace group must contain a whole number of bytes;\n"
        << "  each byte is exactly eight bits (0 or 1). ASCII whitespace may\n"
        << "  separate groups. Continuous binary input is also accepted.\n"
        << "  Maximum encoded input size: 16 MiB.\n";
}

void print_version() {
    std::cout << kProgramName << ' ' << kVersion << " ---- " << kApostleMark
              << "\nBuild: C++17 | POSIX clipboard integration\n";
}

bool is_ascii_whitespace(unsigned char value) {
    return value == ' ' || value == '\t' || value == '\n' ||
           value == '\r' || value == '\f' || value == '\v';
}

bool read_standard_input(std::string &input, std::string &error) {
    char buffer[8192];
    while (std::cin) {
        std::cin.read(buffer, static_cast<std::streamsize>(sizeof(buffer)));
        const std::streamsize count = std::cin.gcount();
        if (count > 0) {
            const auto amount = static_cast<std::size_t>(count);
            if (amount > kMaxInputBytes - input.size()) {
                error = "input exceeds the 16 MiB safety limit";
                return false;
            }
            input.append(buffer, amount);
        }
    }
    if (std::cin.bad()) {
        error = "failed while reading standard input";
        return false;
    }
    return true;
}

bool decode_binary(const std::string &encoded, std::string &decoded,
                   std::string &error) {
    if (encoded.empty()) {
        error = "no binary input was provided";
        return false;
    }
    if (encoded.size() > kMaxInputBytes) {
        error = "input exceeds the 16 MiB safety limit";
        return false;
    }

    decoded.clear();
    decoded.reserve(encoded.size() / 8U);
    std::size_t position = 0;
    while (position < encoded.size()) {
        while (position < encoded.size() &&
               is_ascii_whitespace(static_cast<unsigned char>(encoded[position]))) {
            ++position;
        }
        if (position == encoded.size()) {
            break;
        }

        const std::size_t group_start = position;
        while (position < encoded.size() &&
               !is_ascii_whitespace(static_cast<unsigned char>(encoded[position]))) {
            const unsigned char character =
                static_cast<unsigned char>(encoded[position]);
            if (character != '0' && character != '1') {
                error = "invalid character at input byte " +
                        std::to_string(position + 1U) +
                        ": expected only 0, 1, or whitespace";
                return false;
            }
            ++position;
        }

        const std::size_t group_length = position - group_start;
        if (group_length % 8U != 0U) {
            error = "binary group beginning at input byte " +
                    std::to_string(group_start + 1U) + " contains " +
                    std::to_string(group_length) +
                    " bit(s); each group must contain a whole number of 8-bit bytes";
            return false;
        }

        for (std::size_t offset = 0; offset < group_length; offset += 8U) {
            unsigned int value = 0;
            for (std::size_t bit = 0; bit < 8U; ++bit) {
                const char character = encoded[group_start + offset + bit];
                value = (value << 1U) | (character == '1' ? 1U : 0U);
            }
            decoded.push_back(static_cast<char>(value));
        }
    }

    if (decoded.empty()) {
        error = "no binary digits were provided";
        return false;
    }
    return true;
}

std::string find_executable(const std::string &name) {
    const char *path_env = std::getenv("PATH");
    if (path_env == nullptr) {
        return {};
    }
    const std::string path_value(path_env);
    std::size_t start = 0;
    while (start <= path_value.size()) {
        const std::size_t end = path_value.find(':', start);
        const std::string directory = path_value.substr(
            start, end == std::string::npos ? std::string::npos : end - start);
        const std::string candidate =
            (directory.empty() ? "." : directory) + "/" + name;
        struct stat file_status {};
        if (::stat(candidate.c_str(), &file_status) == 0 &&
            S_ISREG(file_status.st_mode) &&
            ::access(candidate.c_str(), X_OK) == 0) {
            return candidate;
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1U;
    }
    return {};
}

struct ClipboardCommand {
    std::string executable;
    std::vector<std::string> arguments;
};

bool choose_clipboard_command(ClipboardCommand &command) {
    const char *wayland = std::getenv("WAYLAND_DISPLAY");
    const char *session = std::getenv("XDG_SESSION_TYPE");
    const bool prefer_wayland =
        (wayland != nullptr && wayland[0] != '\0') ||
        (session != nullptr && std::strcmp(session, "wayland") == 0);

#if defined(__APPLE__)
    const std::vector<std::pair<std::string, std::vector<std::string>>> choices = {
        {"pbcopy", {}}};
#else
    const std::vector<std::pair<std::string, std::vector<std::string>>> wayland_choices = {
        {"wl-copy", {"--type", "text/plain;charset=utf-8"}},
        {"xclip", {"-selection", "clipboard", "-i"}},
        {"xsel", {"--clipboard", "--input"}}};
    const std::vector<std::pair<std::string, std::vector<std::string>>> x11_choices = {
        {"xclip", {"-selection", "clipboard", "-i"}},
        {"xsel", {"--clipboard", "--input"}},
        {"wl-copy", {"--type", "text/plain;charset=utf-8"}}};
    const auto &choices = prefer_wayland ? wayland_choices : x11_choices;
#endif

#if defined(__APPLE__)
    for (const auto &choice : choices) {
#else
    for (const auto &choice : choices) {
#endif
        const std::string executable = find_executable(choice.first);
        if (!executable.empty()) {
            command.executable = executable;
            command.arguments = choice.second;
            return true;
        }
    }
    return false;
}

void reap_after_failure(pid_t child) {
    if (child <= 0) {
        return;
    }
    (void)::kill(child, SIGTERM);
    int status = 0;
    for (int attempt = 0; attempt < 10; ++attempt) {
        const pid_t result = ::waitpid(child, &status, WNOHANG);
        if (result == child || (result < 0 && errno == ECHILD)) {
            return;
        }
        if (result < 0 && errno != EINTR) {
            return;
        }
        (void)::usleep(50000);
    }
    (void)::kill(child, SIGKILL);
    while (::waitpid(child, &status, 0) < 0 && errno == EINTR) {
    }
}

class ScopedFd {
public:
    explicit ScopedFd(int fd) noexcept : fd_(fd) {}
    ~ScopedFd() {
        if (fd_ >= 0) {
            (void)::close(fd_);
        }
    }
    ScopedFd(const ScopedFd &) = delete;
    ScopedFd &operator=(const ScopedFd &) = delete;

    int get() const noexcept { return fd_; }

    int close_checked() noexcept {
        if (fd_ < 0) {
            return 0;
        }
        const int descriptor = fd_;
        fd_ = -1;
        return ::close(descriptor);
    }

private:
    int fd_;
};

class ScopedChild {
public:
    explicit ScopedChild(pid_t pid) noexcept : pid_(pid) {}
    ~ScopedChild() { terminate_and_reap(); }
    ScopedChild(const ScopedChild &) = delete;
    ScopedChild &operator=(const ScopedChild &) = delete;

    pid_t get() const noexcept { return pid_; }
    void mark_reaped() noexcept { pid_ = -1; }
    void terminate_and_reap() noexcept {
        if (pid_ > 0) {
            reap_after_failure(pid_);
            pid_ = -1;
        }
    }

private:
    pid_t pid_;
};

bool copy_to_clipboard(const std::string &decoded, std::string &error) {
    ClipboardCommand command;
    if (!choose_clipboard_command(command)) {
        error = "no supported clipboard utility was found; install wl-clipboard "
                "(Wayland), xclip or xsel (X11), or use the platform clipboard tool";
        return false;
    }

    std::vector<char *> arguments;
    arguments.reserve(command.arguments.size() + 2U);
    arguments.push_back(const_cast<char *>(command.executable.c_str()));
    for (const std::string &argument : command.arguments) {
        arguments.push_back(const_cast<char *>(argument.c_str()));
    }
    arguments.push_back(nullptr);

    int raw_pipe_fds[2];
    if (::pipe(raw_pipe_fds) != 0) {
        error = "could not create clipboard pipe: " +
                std::string(std::strerror(errno));
        return false;
    }
    ScopedFd pipe_read(raw_pipe_fds[0]);
    ScopedFd pipe_write(raw_pipe_fds[1]);

    const pid_t child = ::fork();
    if (child < 0) {
        error = "could not start clipboard utility: " +
                std::string(std::strerror(errno));
        return false;
    }

    if (child == 0) {
        if (::close(pipe_write.get()) != 0) {
            _exit(126);
        }
        struct sigaction default_action {};
        default_action.sa_handler = SIG_DFL;
        if (::sigemptyset(&default_action.sa_mask) != 0 ||
            ::sigaction(SIGPIPE, &default_action, nullptr) != 0) {
            _exit(126);
        }
        if (::dup2(pipe_read.get(), STDIN_FILENO) < 0) {
            _exit(126);
        }
        if (::close(pipe_read.get()) != 0) {
            _exit(126);
        }
        ::execv(command.executable.c_str(), arguments.data());
        _exit(127);
    }

    ScopedChild child_process(child);
    if (pipe_read.close_checked() != 0) {
        const int saved_errno = errno;
        child_process.terminate_and_reap();
        error = "could not close unused clipboard pipe: " +
                std::string(std::strerror(saved_errno));
        return false;
    }
    const int previous_flags = ::fcntl(pipe_write.get(), F_GETFL, 0);
    if (previous_flags < 0 ||
        ::fcntl(pipe_write.get(), F_SETFL, previous_flags | O_NONBLOCK) < 0) {
        const int saved_errno = errno;
        (void)pipe_write.close_checked();
        child_process.terminate_and_reap();
        error = "could not configure clipboard pipe: " +
                std::string(std::strerror(saved_errno));
        return false;
    }

    struct sigaction ignore_action {};
    struct sigaction previous_action {};
    ignore_action.sa_handler = SIG_IGN;
    (void)::sigemptyset(&ignore_action.sa_mask);
    if (::sigaction(SIGPIPE, &ignore_action, &previous_action) != 0) {
        const int saved_errno = errno;
        (void)pipe_write.close_checked();
        child_process.terminate_and_reap();
        error = "could not protect clipboard write from SIGPIPE: " +
                std::string(std::strerror(saved_errno));
        return false;
    }

    bool write_ok = true;
    std::size_t offset = 0;
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(kClipboardTimeoutMs);
    while (offset < decoded.size()) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            error = "clipboard utility timed out while receiving data";
            write_ok = false;
            break;
        }
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - now);
        struct pollfd descriptor {};
        descriptor.fd = pipe_write.get();
        descriptor.events = POLLOUT;
        const int wait_ms = static_cast<int>(remaining.count());
        const int poll_result = ::poll(&descriptor, 1, wait_ms);
        if (poll_result < 0) {
            if (errno == EINTR) {
                continue;
            }
            error = "clipboard pipe polling failed: " +
                    std::string(std::strerror(errno));
            write_ok = false;
            break;
        }
        if (poll_result == 0) {
            error = "clipboard utility timed out while receiving data";
            write_ok = false;
            break;
        }
        if ((descriptor.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
            error = "clipboard utility closed its input before all data was copied";
            write_ok = false;
            break;
        }
        const ssize_t written = ::write(pipe_write.get(), decoded.data() + offset,
                                        decoded.size() - offset);
        if (written > 0) {
            offset += static_cast<std::size_t>(written);
        } else if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK ||
                                  errno == EINTR)) {
            continue;
        } else {
            error = "writing to clipboard utility failed: " +
                    std::string(std::strerror(errno));
            write_ok = false;
            break;
        }
    }

    const int close_result = pipe_write.close_checked();
    const int close_errno = errno;
    (void)::sigaction(SIGPIPE, &previous_action, nullptr);
    if (close_result != 0 && write_ok) {
        error = "could not close clipboard input pipe: " +
                std::string(std::strerror(close_errno));
        write_ok = false;
    }

    if (!write_ok) {
        child_process.terminate_and_reap();
        return false;
    }

    int status = 0;
    bool child_finished = false;
    while (std::chrono::steady_clock::now() < deadline) {
        const pid_t result = ::waitpid(child_process.get(), &status, WNOHANG);
        if (result == child_process.get()) {
            child_process.mark_reaped();
            child_finished = true;
            break;
        }
        if (result < 0 && errno != EINTR) {
            error = "could not collect clipboard utility status: " +
                    std::string(std::strerror(errno));
            child_process.terminate_and_reap();
            return false;
        }
        (void)::usleep(50000);
    }
    if (!child_finished) {
        child_process.terminate_and_reap();
        error = "clipboard utility did not exit before the timeout";
        return false;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        error = "clipboard utility reported failure";
        return false;
    }
    return true;
}

bool parse_options(int argc, char **argv, Options &options, std::string &error) {
    if (argc == 2 && std::strcmp(argv[1], "--help") == 0) {
        print_help();
        std::exit(0);
    }
    if (argc == 2 && std::strcmp(argv[1], "--version") == 0) {
        print_version();
        std::exit(0);
    }

    bool positional_only = false;
    for (int index = 1; index < argc; ++index) {
        const std::string argument(argv[index]);
        if (!positional_only && argument == "--") {
            positional_only = true;
        } else if (!positional_only && argument == "--stdout") {
            options.stdout_mode = true;
            options.read_stdin = true;
        } else if (!positional_only && argument == "--clipboard") {
            options.clipboard = true;
        } else if (!positional_only && argument.rfind("--", 0) == 0) {
            error = "unknown option: " + argument;
            return false;
        } else {
            if (options.has_positional_input) {
                options.positional_input.push_back(' ');
            }
            options.positional_input += argument;
            options.has_positional_input = true;
        }
    }

    if (options.stdout_mode && options.has_positional_input) {
        error = "--stdout reads from standard input; do not provide positional binary input";
        return false;
    }
    if (!options.stdout_mode && !options.has_positional_input && options.clipboard) {
        if (::isatty(STDIN_FILENO) == 1) {
            error = "--clipboard needs a binary argument or piped standard input";
            return false;
        }
        options.read_stdin = true;
    }
    if (!options.stdout_mode && !options.has_positional_input && !options.clipboard) {
        error = "binary input is required; use --help for usage";
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char **argv) {
    struct sigaction ignore_sigpipe {};
    ignore_sigpipe.sa_handler = SIG_IGN;
    (void)::sigemptyset(&ignore_sigpipe.sa_mask);
    if (::sigaction(SIGPIPE, &ignore_sigpipe, nullptr) != 0) {
        std::cerr << kProgramName << ": could not configure SIGPIPE handling: "
                  << std::strerror(errno) << '\n';
        return 1;
    }

    try {
        Options options;
        std::string error;
        if (!parse_options(argc, argv, options, error)) {
            std::cerr << kProgramName << ": " << error << '\n';
            return 2;
        }

        if (options.read_stdin && options.stdout_mode &&
            ::isatty(STDIN_FILENO) == 1) {
            std::cerr << kProgramName
                      << ": --stdout requires input redirected from a pipe or file\n";
            return 2;
        }

        std::string encoded;
        if (options.read_stdin) {
            if (!read_standard_input(encoded, error)) {
                std::cerr << kProgramName << ": " << error << '\n';
                return 1;
            }
        } else {
            encoded = options.positional_input;
        }

        std::string decoded;
        if (!decode_binary(encoded, decoded, error)) {
            std::cerr << kProgramName << ": " << error << '\n';
            return 2;
        }

        if (options.clipboard && !copy_to_clipboard(decoded, error)) {
            std::cerr << kProgramName << ": clipboard error: " << error << '\n';
            return 3;
        }

        if (!options.stdout_mode) {
            print_banner();
            std::cout << "\nDecoded text:\n";
        }
        std::cout.write(decoded.data(), static_cast<std::streamsize>(decoded.size()));
        if (!options.stdout_mode) {
            std::cout.put('\n');
        }
        std::cout.flush();
        if (!std::cout) {
            std::cerr << kProgramName << ": failed writing decoded output\n";
            return 1;
        }
        return 0;
    } catch (const std::bad_alloc &) {
        std::cerr << kProgramName << ": insufficient memory to complete operation\n";
        return 1;
    } catch (const std::exception &exception) {
        std::cerr << kProgramName << ": unexpected failure: " << exception.what() << '\n';
        return 1;
    }
}
