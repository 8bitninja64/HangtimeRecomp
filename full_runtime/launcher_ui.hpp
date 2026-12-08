#pragma once
#include "launcher.hpp"
enum class LauncherResult { Play, Quit };
// Shows the pre-game launcher in its own window (SDL video/gamecontroller must be initialised).
// Edits and saves `s`; returns Play only with a verified ROM in s.rom.
LauncherResult run_launcher(LauncherSettings& s);
// First-run build of the game files from the player's ROM (module_builder.hpp), with a progress
// window. Returns false with an explanation in `error` if it failed.
bool run_module_setup(const std::filesystem::path& rom, std::string& error);

// In-game pause menu content (ingame_menu.cpp hosts it over the running game): the launcher's look
// and its GRAPHICS / CONTROLS / AUDIO / CHEATS / ABOUT pages, plus RESUME (resume, open the
// launcher, quit). All calls run with the menu's ImGui context current and its lock held.
enum class IngameAction { None, Resume, Quit, OpenLauncher };
void launcher_ingame_setup();                          // fonts and style for the current context
void launcher_ingame_open(LauncherSettings& s);        // menu opened: RESUME section, bindings from s
IngameAction launcher_ingame_frame(float width, float height, LauncherSettings& s);   // inside NewFrame/Render
// Main thread, menu open: rebinding capture, section switching (LB/RB, PageUp/PageDown) and
// Back/Esc to resume. Returns true when the event must not reach ImGui.
bool launcher_ingame_event(const union SDL_Event& e, LauncherSettings& s, IngameAction& action);
void launcher_ingame_pad_rebind(struct _SDL_GameController* pad, LauncherSettings& s);   // gamepad rebinding capture
