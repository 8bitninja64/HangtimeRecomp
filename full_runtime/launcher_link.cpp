// Recomp Hub link (launcher_link.hpp): RECOMP_HUB_RETURN, and the Recomp Hub beside the program.
#include "launcher_link.hpp"
#include "launcher.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {
// The file the waiting Recomp Hub looks for after the game has closed; empty when it did not start us.
const fs::path& return_file() {
    static const fs::path path = [] {
#ifdef _WIN32
        const wchar_t* v = _wgetenv(L"RECOMP_HUB_RETURN");
        return v && *v ? fs::path(v) : fs::path();
#else
        const char* v = getenv("RECOMP_HUB_RETURN");
        return v && *v ? fs::path(v) : fs::path();
#endif
    }();
    return path;
}

// launcher(.exe) in packages that ship Recomp Hub, recomp-hub(.exe) where a player copied it in.
fs::path hub_program() {
#ifdef _WIN32
    for (const char* name : {"launcher.exe", "recomp-hub.exe"}) {
#else
    for (const char* name : {"launcher", "recomp-hub"}) {
#endif
        const fs::path p = launcher_exe_dir() / name;
        std::error_code ec;
        if (fs::is_regular_file(p, ec)) return p;
    }
    return {};
}

bool start_hub(const fs::path& program, bool show_hub) {
    const fs::path folder = program.parent_path();
#ifdef _WIN32
    std::wstring cmd = L"\"" + program.wstring() + L"\"" + (show_hub ? L" --show-hub" : L"");
    STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
    if (!CreateProcessW(program.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &si, &pi)) return false;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return true;
#else
    if (access(program.c_str(), X_OK) != 0) return false;
    const std::string exe = program.string(), dir = folder.string();
    const pid_t pid = fork();
    if (pid == 0) {
        setsid();
        usleep(500000);   // the game releases its window and audio device first
        if (chdir(dir.c_str()) == 0) {
            if (show_hub) execl(exe.c_str(), exe.c_str(), "--show-hub", static_cast<char*>(nullptr));
            else execl(exe.c_str(), exe.c_str(), static_cast<char*>(nullptr));
        }
        _exit(127);
    }
    return pid > 0;
#endif
}
}  // namespace

bool launcher_hub() { return !return_file().empty(); }

const char* launcher_updater() {
    if (launcher_managed()) return "RecompLauncher";
    if (launcher_hub()) return "the launcher";
    return nullptr;
}

bool launcher_open() {
    if (launcher_hub()) {
        std::ofstream f(return_file(), std::ios::binary | std::ios::trunc);
        f << "open\n";
        f.close();
        if (f) { fprintf(stderr, "LAUNCHER Recomp Hub opens when the game has closed\n"); return true; }
        fprintf(stderr, "LAUNCHER could not write %s\n", launcher_utf8(return_file()).c_str());
    }
    if (const fs::path hub = hub_program(); !hub.empty()) {
        const bool ok = start_hub(hub, true);
        fprintf(stderr, "LAUNCHER %s %s\n", launcher_utf8(hub.filename()).c_str(), ok ? "started" : "could not be started");
        if (ok) return true;
    }
    return launcher_restart({"--launcher"});
}

bool launcher_open_instead(int argc) {
    if (argc > 1 || launcher_managed() || launcher_hub()) return false;
    const fs::path hub = hub_program();
    if (hub.empty()) return false;
    // Without --show-hub: the launcher's own "Skip the launcher" choice may start the game directly.
    const bool ok = start_hub(hub, false);
    fprintf(stderr, "LAUNCHER started on its own: %s %s\n", launcher_utf8(hub.filename()).c_str(), ok ? "opens" : "could not be started, playing");
    return ok;
}
