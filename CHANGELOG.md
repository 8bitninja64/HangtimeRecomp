# Changelog

All notable changes are listed here. Versions follow `MAJOR.MINOR.PATCH`; 0.x releases are
work in progress.

## [0.1.2] - 2026-12-08

### Fixed
- Four-player games no longer stop with "process context: host process limit" at tip-off or
  later in the match. With four human players the game runs up to ~66 processes at once; the
  runtime allowed only 64 (issue #2).
- Windows: the previous run's log is kept as `hangtime.prev.log` (as on Linux), so a crash
  report survives the restart after it.

### Added
- In-game pause menu: F1 or Esc (gamepad: Back+Start or Guide) opens it over the running game,
  which pauses until you resume. Sections RESUME, GRAPHICS, CONTROLS, AUDIO, CHEATS and ABOUT,
  with mouse, keyboard or gamepad (LB/RB switch sections, B resumes). Most settings apply on
  resume; Render GPU, Graphics API and audio device apply at the next start. "Open the launcher"
  and "Quit game" are in RESUME. F1 used to close the game and open the launcher.
- Windows: launcher GRAPHICS page option "Graphics API": Direct3D 12 (default) or Vulkan, for
  PCs where Direct3D 12 crashes or stutters (issue #3).
- RecompLauncher support: every package carries `recomplauncher.json`. The launcher checks the
  ROM, builds the game files with its own setup screen (`hangtime --prepare ROM`), shows the
  settings and cheats on the game's page, and backs up saves. When the game is started by
  RecompLauncher, settings, saves and the log live in the launcher's data folder (an existing
  `hangtime.ini` and `saves/` next to the program are moved there once), RecompLauncher installs
  updates (the built-in updater is off), and Big Picture mode starts fullscreen.

### Changed
- Interrupt messages to a full game message queue follow N64ModernRuntime's defaults (controller,
  RSP, RDP and timer messages wait instead of being dropped).

## [0.1.1] - 2026-10-20

### Fixed
- Linux / Steam Deck: graphics glitches in 16:9 widescreen (crowd, bench and basket pieces drawn
  in the wrong place, black gaps in the background). Tested on a Steam Deck: a complete match in
  16:9 without a glitch.

### Changed
- Linux: much smaller install. The build tools ship compressed and are unpacked only while the
  game files are prepared; nothing is left behind afterwards (about 60 MB after the first start,
  was about 370 MB). Updating from 0.1.0 removes the old tools automatically.
- Linux: the previous run's log is kept as `hangtime.prev.log`.

## [0.1.0] - 2026-10-19 (first public pre-release)

### Added
- Complete NBA Hangtime (USA) game recompiled from the player's own ROM: menus, four quarters,
  halftime, statistics and final results.
- Saving: the game's own Controller Pak code over an emulated Controller Pak per controller
  (records, created players, options).
- Up to four players on gamepads and the keyboard, joined the game's way.
- Launcher update check and in-place updates from GitHub releases (SHA-256 checked).
- Windows and Linux (Steam Deck) packages with the first-start build kit.
- Windows x64 runtime (Direct3D 12; Vulkan optional) with launcher, keyboard and gamepad
  controls, local multiplayer, true 16:9 widescreen, original cheats, fullscreen.
- Native Linux x86-64 build (Vulkan), work in progress.
- First-start build of the game code from the player's ROM; nothing from the cartridge is
  distributed.
- One-command source build (`build.py`) from a fresh clone; content checks (`check_public.py`).
