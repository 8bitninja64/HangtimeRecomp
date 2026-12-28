#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// Pictures for the bundled launcher (Recomp Hub, recomp-hub.toml [artwork.prepared]), made on the
// player's PC from the player's own ROM by "hangtime --prepare": the launcher's logo is the title
// screen's, its background the game's championship trophy picture. Never part of a release.
//
// Writes <data folder>/launcher_art/logo.png and background.png. `rom` is the checked big-endian
// image (launcher_load_rom). False with `error` when they could not be made; the launcher then
// keeps its plain look, so callers must not fail because of it.
bool launcher_art_write(const std::vector<uint8_t>& rom, const std::filesystem::path& data_dir, std::string& error);

// Installs from before the pictures (0.1.4) keep their old recomp-hub.toml when the bundled launcher
// (Recomp Hub 0.2.0) updates them. Adds the [artwork.prepared] lines to this game's manifest beside
// the program when it has none. True when the file was changed.
bool launcher_art_link_manifest(const std::filesystem::path& manifest);
