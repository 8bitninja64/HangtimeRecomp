#pragma once
// RECOMP in the game's own GAME OPTIONS menu (FULL_GAME.md "Recomp Options"): the PC settings shown
// with the game's own menu widgets, the way the game shows its own options. Presentation only: the
// settings are the launcher's (LauncherSettings, hangtime.ini) and are applied by the same
// main-thread path as the F1 menu.
//
// Game side (game thread, inside the game's menu code): hangtime_options_menu() at the entry of the
// pill-menu runner 0x80052520 runs GAME OPTIONS itself, with a RECOMP item, and swaps the pill column
// for RECOMP's categories (and the cheat pages) through the same runner. The items' handlers are host
// functions at guest addresses no game code uses (registered in the runtime's indirect-call table);
// they run the game's own slider page (ADJUST SETTINGS) or checkbox page (GAME SWITCHES) code on rows
// built from the current settings. The game's data in RDRAM is never modified.
#include "launcher.hpp"

// Main thread: after hangtime_register_functions() (first call: registers the item handlers, on or
// off), then after each settings change. On unless --no-recomp-options / recomp_options=0; a change
// shows from the next visit of GAME OPTIONS. `vulkan_running` (first call): this run's graphics API
// (the API row marks a change "at restart").
void recomp_options_enable(bool on, bool vulkan_running);
// Main thread: the settings in effect (start, and after every change by any menu or key).
void recomp_options_publish(const LauncherSettings& s);
// Main thread, every loop: settings edited in the game's menu, to apply (then recomp_options_applied).
bool recomp_options_take(LauncherSettings& s);
// Main thread: the edited settings were applied (and saved); the game's menu continues.
void recomp_options_applied();
