# Changelog

All notable changes are listed here. Versions follow `MAJOR.MINOR.PATCH`; 0.x releases are
work in progress.

## [0.1.5] - 2026-12-29

### Added
- The launcher shows the game's own art: the title screen's logo and the championship trophy as its
  background. The pictures are made on your PC from your ROM during setup and are never part of a
  download. After updating from 0.1.4, press Set Up once; the art appears the next time the launcher
  opens.

### Changed
- The bundled launcher is now built on Recomp Hub 0.3.0: from now on, updates it installs also bring
  newer launchers. If you update from 0.1.4 inside the launcher you keep its older launcher program;
  download the package once to get the new one.

## [0.1.4] - 2026-12-27

### Added
- A new launcher: every download now includes the NBA Hangtime Launcher (`launcher.exe`, `./launcher`
  on Linux), built on [Recomp Hub](https://github.com/8bitninja64/recomp-hub) (GPL-3.0-or-later,
  shipped unmodified). It sets the game up from your ROM step by step, offers graphics presets
  (Original, Standard, Performance, Quality), all settings and cheats, a safe mode, logs for bug
  reports, and installs updates. `hangtime.exe` without a ROM opens it, and "Open the launcher" in
  the in-game menu returns to it. `hangtime.exe ROM` still starts the game directly.
- Recomp Hub support for players who already use it: `recomp-hub.toml` beside the program describes
  the game, its settings and its updates.

### Changed
- After an update that changes how the game files are built, they are built again automatically
  on the next start (no stale game module).
- Release downloads are also published under fixed names (`HangtimeRecomp-win64.zip`,
  `HangtimeRecomp-linux-x86_64.tar.gz`), which the launcher's updater looks for.

## [0.1.3] - 2026-12-11

### Added
- PC settings and cheats in the game's own menu: the title screen's OPTIONS now lists **RECOMP**
  and **CHEATS** next to SWITCHES, SETTINGS and CONTROLLER. RECOMP has DISPLAY (window,
  widescreen, resolution), GRAPHICS (MSAA, 2D sprites, texture filter), AUDIO, CONTROLS and SYSTEM
  (graphics API, launcher, intro) pages, CHEATS has four pages of cheats, all drawn and driven by
  the game's own option screens. Values apply when you leave a page. Turn it off on the launcher
  GRAPHICS page ("RECOMP in the game's GAME OPTIONS menu") or with `recomp_options=0`. During a
  match F1 stays the way to the settings.
- Skip intro (off by default): the game starts on the title screen; the one-controller notice,
  the legal screen and the logos at power-on are left out. Launcher CONTROLS page "Skip intro:
  start on the title screen", RECOMP > SYSTEM > INTRO in the game's options, or `skip_intro=1`.
- Launcher GRAPHICS page: a "Heavy" note when the render resolution is above your display or
  MSAA is 8x (integrated graphics can fall below 60 fps there, and the game slows down).

### Fixed
- 16:9 widescreen: the tip-off JUMP meters sit at the screen edges instead of floating at the
  4:3 edges.
- No click when the in-game menu pauses the game, or when you resume: the sound now fades out
  and back in over a few milliseconds.
- In-game menu and launcher: with keyboard or gamepad a page now starts at its first control.
  On ABOUT the update controls could not be selected at all. ABOUT also shows the result of
  "Check now" (up to date, update available, or why the check failed).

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
