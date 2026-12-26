#pragma once
// First-run build of the game module on the player's machine (RELEASE_LEGAL.md "Architecture"):
// runs N64Recomp and RSPRecomp on the player's verified ROM with the shipped configuration, then
// compiles the generated code with the bundled Zig toolchain into hangtime_game.dll / .so in the
// player's data folder. Package layout beside the executable (package_release.py):
//   setup/full.toml, setup/full.symbols.toml, setup/audio_rsp.toml   recompiler configuration
//   setup/sdk/include/..., setup/sdk/src/{game_module_api.cpp,rsp.cpp} what the module compiles against
//   tools/N64Recomp[.exe], tools/RSPRecomp[.exe], tools/zig/zig[.exe]
//     (Linux: the same three as one archive, tools/buildkit.tar.xz, unpacked only while building)
//   hangtime.lib (Windows: the runtime's import library)
#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>

struct ModuleBuildPaths {
    std::filesystem::path setup, tools, zig, import_lib, work, output;
    std::filesystem::path ready;   // hangtime_game.ready: written last by a finished build (recomplauncher.json "done")
};
struct ModuleBuildProgress {
    std::atomic<float> fraction{0};
    std::atomic<bool> done{false}, ok{false};
    std::mutex mutex;
    std::string step;      // current step, for the progress screen
    std::string error;     // why it failed (with the log path)
    std::filesystem::path log;
    void set_step(const std::string& s) { std::lock_guard<std::mutex> l(mutex); step = s; }
    std::string get_step() { std::lock_guard<std::mutex> l(mutex); return step; }
};

ModuleBuildPaths module_build_paths();                       // from the executable and data folders
bool module_build_available(const ModuleBuildPaths& paths);  // the setup kit and tools are present
// Linux: removes a loose kit and Zig cache that an earlier package left (unused once the kit is an archive).
void module_build_tidy(const ModuleBuildPaths& paths);
// Writes paths.ready (the runtime version, module API, ROM and build kit it was built for).
void module_mark_ready(const ModuleBuildPaths& paths);
// setup/kit.id: the SHA-256 of the build kit (setup/ and tools/), written by package_release.py; empty
// in development builds. A module from another kit was generated or compiled differently.
std::string module_kit_id(const ModuleBuildPaths& paths);
// Removes the module (and its ready file) when the ready file names another build kit than the one
// installed now, so the next load fails and the module is built again. The built-in updater does this
// itself (update_check.cpp kit_changed); an update installed by Recomp Hub only replaces the package
// files. A ready file without a kit (written before 0.1.4) counts as another kit when it names another
// runtime version, so the first update from such a release builds the module again. True: it was removed.
bool module_drop_if_other_kit(const ModuleBuildPaths& paths);
// Blocking; run it on a worker thread. Writes paths.output on success. The ready file is removed
// first and written only once the module is installed, so a build cut short never looks finished.
void module_build(const ModuleBuildPaths& paths, const std::filesystem::path& rom, ModuleBuildProgress& progress);
