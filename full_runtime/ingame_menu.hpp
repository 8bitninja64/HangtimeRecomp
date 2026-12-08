#pragma once
// In-game pause menu, drawn over the running game (the pattern of the other ports: Blitz 2003,
// Tenchu Z, Contra ReBirth). F1 or Esc, or gamepad Back+Start / Guide, opens it; the game pauses
// at its next controller poll and the last frame stays on screen under the menu. Content:
// launcher_ui.cpp (launcher_ingame_*). Drawn through RT64's render hook with Dear ImGui's
// Direct3D 12 / Vulkan backends (as RT64's own inspector does); RT64 itself is unmodified.
//
// Threads: events and results on the main (window) thread; drawing on RT64's present thread;
// ingame_menu_pauses_game() / ingame_menu_blocks_input() on game threads. One lock guards ImGui.
#include "launcher_ui.hpp"

namespace RT64 { struct Application; }
union SDL_Event;
struct SDL_Window;

// Main thread, before the renderer starts (the hooks must be set before RT64's setup).
void ingame_menu_init(SDL_Window* window);
// Renderer thread, after a successful RT64 setup (rt64_context.cpp).
void ingame_menu_attach(RT64::Application* app, bool vulkan);

// Main thread: every SDL event first. True = the menu used it (do not pass it on).
bool ingame_menu_event(const SDL_Event& e, const LauncherSettings& current);

// Main thread, once per loop. When the menu closed, returns its action and the edited settings
// (to apply before ingame_menu_resume()). The game stays paused until ingame_menu_resume().
struct IngameMenuResult { IngameAction action = IngameAction::None; LauncherSettings settings; };
IngameMenuResult ingame_menu_update();
void ingame_menu_resume();

bool ingame_menu_is_open();
bool ingame_menu_pauses_game();    // game thread: wait while true (main.cpp on_poll)
bool ingame_menu_blocks_input();   // the game sees no input: menu open, or keys/buttons still held after it closed
