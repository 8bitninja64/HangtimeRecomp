#pragma once
// Recomp Hub (recomp-hub.toml beside the program; FULL_GAME.md "Recomp Hub"): the owner's launcher,
// which sets up, configures and starts the game from the manifest. It starts the game with
// RECOMP_HUB_RETURN, the file to write when the player asks for the launcher from inside the game;
// it waits for the game and then opens its window. Packages may ship it beside the program as
// launcher(.exe); a player may also copy recomp-hub(.exe) in.

// Started by Recomp Hub: like a RecompLauncher start, a ROM argument goes straight into the game
// (no own launcher) and Recomp Hub installs updates (recomp-hub.toml [updates]).
bool launcher_hub();

// Open the launcher (F1 > RESUME): asks the Recomp Hub that waits for this game, else starts the
// Recomp Hub beside the program with --show-hub, else this program's own launcher (--launcher).
// True: it is on its way and the caller quits normally.
bool launcher_open();

// hangtime started by the player with no arguments while a Recomp Hub lies beside it: starts that
// launcher in place of the game's own (its "Skip the launcher" choice may then start the game).
// True: the caller exits. False with any argument, under a launcher, or with none beside it.
bool launcher_open_instead(int argc);
