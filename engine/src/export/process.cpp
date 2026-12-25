#include "export/process.h"

#include <algorithm>
#include <cstring>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace ae {

#ifdef _WIN32

namespace {

std::wstring wide(const std::string& text) { return path_from_utf8(text).wstring(); }

// The quoting that programs built with Microsoft's or MinGW's runtime undo.
void add_argument(std::wstring& line, const std::wstring& argument) {
    if (!line.empty()) line += L' ';
    if (!argument.empty() && argument.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        line += argument;
        return;
    }
    line += L'"';
    std::size_t backslashes = 0;
    for (const wchar_t c : argument) {
        if (c == L'\\') {
            ++backslashes;
            continue;
        }
        line.append(c == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
        backslashes = 0;
        line += c;
    }
    line.append(backslashes * 2, L'\\');
    line += L'"';
}

void close(HANDLE& handle) {
    if (handle && handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    handle = nullptr;
}

}  // namespace

struct Process::State {
    HANDLE process = nullptr;
    HANDLE input = nullptr;
};

std::optional<Process> Process::start(const fs::path& program, const std::vector<std::string>& arguments, const fs::path& output, const fs::path& errors, bool with_input, std::string& why_not) {
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    const auto create = [&](const fs::path& path) { return CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); };
    HANDLE out = create(output);
    HANDLE err = create(errors);
    HANDLE in = nullptr;
    HANDLE ours = nullptr;
    if (with_input) {
        if (CreatePipe(&in, &ours, &inherit, 1 << 20)) SetHandleInformation(ours, HANDLE_FLAG_INHERIT, 0);
    } else {
        in = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
    }
    const auto give_up = [&](const std::string& reason) {
        why_not = reason;
        for (HANDLE* handle : {&out, &err, &in, &ours}) close(*handle);
        return std::nullopt;
    };
    if (out == INVALID_HANDLE_VALUE || err == INVALID_HANDLE_VALUE || !in || in == INVALID_HANDLE_VALUE) return give_up("its input or output cannot be opened");

    std::wstring line;
    add_argument(line, program.wstring());
    for (const std::string& argument : arguments) add_argument(line, wide(argument));

    // The program gets these three handles and no others.
    HANDLE shared[] = {in, out, err};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<std::byte> memory(size);
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof startup;
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = in;
    startup.StartupInfo.hStdOutput = out;
    startup.StartupInfo.hStdError = err;
    startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(memory.data());
    if (!InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &size)) return give_up("Windows refused to prepare it");
    UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, shared, sizeof shared, nullptr, nullptr);
    PROCESS_INFORMATION info{};
    const BOOL started = CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, nullptr, &startup.StartupInfo, &info);
    const DWORD problem = GetLastError();
    DeleteProcThreadAttributeList(startup.lpAttributeList);
    if (!started) return give_up("Windows error " + std::to_string(problem));
    for (HANDLE* handle : {&in, &out, &err}) close(*handle);
    CloseHandle(info.hThread);
    auto state = std::make_unique<State>();
    state->process = info.hProcess;
    state->input = ours;
    return Process(std::move(state));
}

bool Process::write(std::span<const std::byte> bytes) {
    while (!bytes.empty()) {
        DWORD written = 0;
        const auto part = static_cast<DWORD>(std::min<std::size_t>(bytes.size(), 1u << 20));
        if (!state_->input || !WriteFile(state_->input, bytes.data(), part, &written, nullptr)) return false;
        bytes = bytes.subspan(written);
    }
    return true;
}

int Process::finish() {
    close(state_->input);
    WaitForSingleObject(state_->process, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(state_->process, &code);
    close(state_->process);
    return static_cast<int>(code);
}

Process::~Process() {
    if (!state_) return;
    close(state_->input);
    if (state_->process) {
        TerminateProcess(state_->process, 1);
        WaitForSingleObject(state_->process, INFINITE);
        close(state_->process);
    }
}

int own_process_id() { return static_cast<int>(GetCurrentProcessId()); }

bool process_is_running(int id) {
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(id));
    if (!process) return GetLastError() == ERROR_ACCESS_DENIED;
    const bool running = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    CloseHandle(process);
    return running;
}

#else

struct Process::State {
    pid_t process = 0;
    int input = -1;
};

std::optional<Process> Process::start(const fs::path& program, const std::vector<std::string>& arguments, const fs::path& output, const fs::path& errors, bool with_input, std::string& why_not) {
    // All memory is allocated before the fork, because only simple calls are allowed after it.
    std::vector<std::string> texts = {program.string()};
    texts.insert(texts.end(), arguments.begin(), arguments.end());
    std::vector<char*> list;
    for (std::string& text : texts) list.push_back(text.data());
    list.push_back(nullptr);

    int out = open(output.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    int err = open(errors.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    int pipe_ends[2] = {-1, -1};
    if (with_input) {
        if (pipe2(pipe_ends, O_CLOEXEC) != 0) pipe_ends[0] = -1;
    } else {
        pipe_ends[0] = open("/dev/null", O_RDONLY | O_CLOEXEC);
    }
    int failure[2] = {-1, -1};  // Tells whether exec worked: it closes this pipe if so.
    const auto shut = [](int descriptor) {
        if (descriptor >= 0) close(descriptor);
    };
    const auto give_up = [&](const std::string& reason) {
        why_not = reason;
        for (const int descriptor : {out, err, pipe_ends[0], pipe_ends[1], failure[0], failure[1]}) shut(descriptor);
        return std::nullopt;
    };
    if (out < 0 || err < 0 || pipe_ends[0] < 0 || pipe2(failure, O_CLOEXEC) != 0) return give_up("its input or output cannot be opened");

    std::signal(SIGPIPE, SIG_IGN);  // Writing to a program that ended is an error to handle, not a reason to die.
    const pid_t child = fork();
    if (child < 0) return give_up(std::strerror(errno));
    if (child == 0) {
        std::signal(SIGPIPE, SIG_DFL);
        dup2(pipe_ends[0], 0);
        dup2(out, 1);
        dup2(err, 2);
        execv(list[0], list.data());
        const int problem = errno;
        [[maybe_unused]] const auto told = ::write(failure[1], &problem, sizeof problem);
        _exit(127);
    }
    for (int* descriptor : {&out, &err, &pipe_ends[0], &failure[1]}) {
        shut(*descriptor);
        *descriptor = -1;
    }
    int problem = 0;
    ssize_t got = 0;
    while ((got = read(failure[0], &problem, sizeof problem)) < 0 && errno == EINTR) {}
    if (got > 0) {
        waitpid(child, nullptr, 0);
        return give_up(std::strerror(problem));
    }
    shut(failure[0]);
    auto state = std::make_unique<State>();
    state->process = child;
    state->input = pipe_ends[1];
    return Process(std::move(state));
}

bool Process::write(std::span<const std::byte> bytes) {
    while (!bytes.empty()) {
        if (state_->input < 0) return false;
        const ssize_t written = ::write(state_->input, bytes.data(), bytes.size());
        if (written < 0 && errno == EINTR) continue;
        if (written < 0) return false;
        bytes = bytes.subspan(static_cast<std::size_t>(written));
    }
    return true;
}

int Process::finish() {
    if (state_->input >= 0) close(state_->input);
    state_->input = -1;
    int status = 0;
    while (waitpid(state_->process, &status, 0) < 0 && errno == EINTR) {}
    state_->process = 0;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

Process::~Process() {
    if (!state_) return;
    if (state_->input >= 0) close(state_->input);
    if (state_->process > 0) {
        kill(state_->process, SIGKILL);
        while (waitpid(state_->process, nullptr, 0) < 0 && errno == EINTR) {}
    }
}

int own_process_id() { return static_cast<int>(getpid()); }

bool process_is_running(int id) { return id > 0 && (kill(id, 0) == 0 || errno == EPERM); }

#endif

Process::Process(std::unique_ptr<State> state) : state_(std::move(state)) {}
Process::Process(Process&&) noexcept = default;
Process& Process::operator=(Process&& other) noexcept {
    std::swap(state_, other.state_);
    return *this;
}

}  // namespace ae
