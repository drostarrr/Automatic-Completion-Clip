// Runs an external program (ffmpeg) without flashing a console window.
#include "Recorder.hpp"

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
#else
    #include <spawn.h>
    #include <sys/wait.h>
    #ifdef __APPLE__
        #include <crt_externs.h> // dylibs can't use `environ` directly on macOS
        #define RECORDER_ENVIRON (*_NSGetEnviron())
    #else
        extern char** environ;
        #define RECORDER_ENVIRON environ
    #endif
#endif

namespace recorder {

#ifdef _WIN32

namespace {
    std::wstring widen(std::string const& s) {
        if (s.empty()) return {};
        int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        std::wstring out(static_cast<size_t>(len), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
        return out;
    }

    // Standard Windows command-line quoting (as understood by CommandLineToArgvW / the MSVC CRT)
    std::wstring quoteArg(std::wstring const& arg) {
        if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
        std::wstring out = L"\"";
        size_t backslashes = 0;
        for (wchar_t c : arg) {
            if (c == L'\\') {
                ++backslashes;
            }
            else if (c == L'"') {
                out.append(backslashes * 2 + 1, L'\\');
                out.push_back(L'"');
                backslashes = 0;
            }
            else {
                out.append(backslashes, L'\\');
                out.push_back(c);
                backslashes = 0;
            }
        }
        out.append(backslashes * 2, L'\\');
        out.push_back(L'"');
        return out;
    }
}

int runProcess(std::vector<std::string> const& args) {
    if (args.empty()) return -1;
    std::wstring cmd;
    for (auto const& a : args) {
        if (!cmd.empty()) cmd.push_back(L' ');
        cmd += quoteArg(widen(a));
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    // lpApplicationName = nullptr makes Windows search PATH for "ffmpeg(.exe)"
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return -1;
    }
    WaitForSingleObject(pi.hProcess, 10 * 60 * 1000); // ffmpeg stream copy is fast; 10 min is a generous cap
    DWORD exitCode = 1;
    if (!GetExitCodeProcess(pi.hProcess, &exitCode) || exitCode == STILL_ACTIVE) {
        TerminateProcess(pi.hProcess, 1);
        exitCode = 1;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(exitCode);
}

#else

int runProcess(std::vector<std::string> const& args) {
    if (args.empty()) return -1;
    std::vector<char*> argv;
    for (auto const& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);

    // GD launched from Finder has a minimal PATH, so also try common Homebrew locations
    std::vector<std::string> candidates = {args[0]};
    if (args[0].find('/') == std::string::npos) {
        candidates.push_back("/opt/homebrew/bin/" + args[0]);
        candidates.push_back("/usr/local/bin/" + args[0]);
    }
    for (auto const& exe : candidates) {
        pid_t pid;
        if (posix_spawnp(&pid, exe.c_str(), nullptr, nullptr, argv.data(), RECORDER_ENVIRON) != 0) continue;
        int status = 0;
        if (waitpid(pid, &status, 0) < 0) return 1;
        return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    }
    return -1;
}

#endif

} // namespace recorder
