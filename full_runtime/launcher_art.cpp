// The launcher's pictures from the player's ROM (launcher_art.hpp).
//
// The game's full-screen pictures are 320x240, 8 bits per pixel, packed. 0x8005D794 loads one: its
// 24-byte frame record {ROM offset, packed size, 0, width, height, 0, palette id, colours, index,
// packing} names packing 9, which 0x8005C3D8 unpacks. The records are at ROM 0xA860F0 (offsets
// relative to the data after them); the palettes, {count, RGBA5551 colours} each padded to 4 bytes,
// at ROM 0xDC028. Checked against RDRAM of the running game: title pixels and palette identical.
#include "launcher_art.hpp"
#include "launcher.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>

#define STB_IMAGE_RESIZE_IMPLEMENTATION
#define STB_IMAGE_RESIZE_STATIC
#include "stb/stb_image_resize2.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#include "stb/stb_image_write.h"

namespace fs = std::filesystem;

namespace {
constexpr int W = 320, H = 240;
struct Picture { uint32_t data, palette; };
constexpr Picture TITLE{0xA9AF75, 0xDC2F4};    // frame 2, palette 0x52E
constexpr Picture TROPHY{0xAE17ED, 0xDD01C};   // frame 9, palette 0x535

// 0x8005C3D8: LZ with a flag bit per item, low bit first: 0 a literal byte, 1 a copy from earlier output.
bool unpack(const std::vector<uint8_t>& rom, size_t at, std::vector<uint8_t>& out) {
    constexpr size_t SIZE = (size_t)W * H;
    out.clear(); out.reserve(SIZE);
    bool ok = true;
    auto next = [&]() -> unsigned { if (at >= rom.size()) { ok = false; return 0; } return rom[at++]; };
    unsigned flags = 0;
    while (ok) {
        flags >>= 1;
        if (!(flags & 0xFF00)) flags = next() | 0xFF00;
        if (!(flags & 1)) { out.push_back((uint8_t)next()); if (out.size() > SIZE) return false; continue; }
        const unsigned b = next();
        size_t distance, length = 2;
        if (b >= 0x60) distance = 0x100 - b;
        else {
            distance = (b & 15) << 8 | next();
            if (distance == 0) break;   // end mark
            length = (b >> 4) == 5 ? next() + 8 : (b >> 4) + 3;
        }
        if (distance > out.size() || out.size() + length > SIZE) return false;
        for (; length; --length) out.push_back(out[out.size() - distance]);
    }
    return ok && out.size() == SIZE;
}

bool read_picture(const std::vector<uint8_t>& rom, const Picture& p, std::vector<uint8_t>& rgb) {
    std::vector<uint8_t> index;
    if (rom.size() < p.palette + 2 + 512 || !unpack(rom, p.data, index)) return false;
    const unsigned count = rom[p.palette] << 8 | rom[p.palette + 1];
    if (count != 256) return false;
    rgb.resize(index.size() * 3);
    for (size_t i = 0; i < index.size(); ++i) {
        const uint8_t* c = &rom[p.palette + 2 + index[i] * 2];
        const unsigned v = c[0] << 8 | c[1];
        for (int k = 0; k < 3; ++k) rgb[i * 3 + k] = (uint8_t)((v >> (11 - 5 * k) & 31) * 255 / 31);
    }
    return true;
}

bool write_png(const fs::path& path, int w, int h, int channels, const std::vector<uint8_t>& pixels) {
    std::vector<uint8_t> png;
    const auto append = [](void* to, void* data, int size) {
        auto* bytes = static_cast<uint8_t*>(data);
        static_cast<std::vector<uint8_t>*>(to)->insert(static_cast<std::vector<uint8_t>*>(to)->end(), bytes, bytes + size);
    };
    if (!stbi_write_png_to_func(append, &png, w, h, channels, pixels.data(), w * channels)) return false;
    // Written beside and renamed, so a launcher never reads half a picture.
    fs::path part = path; part += ".part";
    {
        std::ofstream f(part, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(png.data()), (std::streamsize)png.size());
        if (!f.flush()) return false;
    }
    std::error_code ec;
    fs::rename(part, path, ec);
    if (ec) { std::error_code ignore; fs::remove(part, ignore); }
    return !ec;
}

// The logo is part of the one flat title picture: its shapes are cut out by place, the yellow words by
// colour, so the chevrons behind them become transparent.
std::vector<uint8_t> logo_mask(const std::vector<uint8_t>& rgb) {
    std::vector<uint8_t> mask(W * H), yellow(W * H);
    auto in = [](int x, int y, int x0, int y0, int x1, int y1) { return x >= x0 && x <= x1 && y >= y0 && y <= y1; };
    auto words = [&](int x, int y) { return in(x, y, 32, 46, 102, 74) || in(x, y, 16, 100, 307, 140); };   // NBA; HANG TIME
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        const int i = y * W + x, r = rgb[i * 3], g = rgb[i * 3 + 1], b = rgb[i * 3 + 2];
        const bool diamond = std::abs(x - 165.5) + std::abs(y - 125.3) * 1.005 <= 65.2;
        const bool badge = in(x, y, 105, 46, 118, 74);
        const bool bars = in(x, y, 15, 94, 314, 97) || in(x, y, 4, 142, 303, 146);
        yellow[i] = words(x, y) && r > 95 && g > 75 && g * 10 > r * 6 && b * 10 < g * 8;
        mask[i] = diamond || badge || bars || yellow[i];
    }
    // The words' light edges: greyish pixels up to two steps from yellow.
    for (int y = 2; y < H - 2; ++y) for (int x = 2; x < W - 2; ++x) {
        const int i = y * W + x, r = rgb[i * 3], g = rgb[i * 3 + 1], b = rgb[i * 3 + 2];
        if (mask[i] || !words(x, y) || std::min({r, g, b}) <= 70 || std::abs(r - b) >= 110) continue;
        for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx)
            if (std::abs(dx) + std::abs(dy) <= 2 && yellow[i + dy * W + dx]) mask[i] = 1;
    }
    return mask;
}

bool write_logo(const std::vector<uint8_t>& title, const fs::path& path) {
    constexpr int X = 2, Y = 43, CW = 316, CH = 150, SCALE = 4;
    const std::vector<uint8_t> mask = logo_mask(title);
    std::vector<uint8_t> cut(CW * CH * 4), out((size_t)CW * SCALE * CH * SCALE * 4);
    for (int y = 0; y < CH; ++y) for (int x = 0; x < CW; ++x) {
        const int from = (y + Y) * W + x + X, to = (y * CW + x) * 4;
        std::copy_n(&title[from * 3], 3, &cut[to]);
        cut[to + 3] = mask[from] ? 255 : 0;
    }
    if (!stbir_resize(cut.data(), CW, CH, 0, out.data(), CW * SCALE, CH * SCALE, 0, STBIR_RGBA, STBIR_TYPE_UINT8, STBIR_EDGE_CLAMP, STBIR_FILTER_CATMULLROM)) return false;
    for (size_t i = 3; i < out.size(); i += 4) out[i] = (uint8_t)std::clamp((out[i] - 64) * 2, 0, 255);   // crisp edges
    return write_png(path, CW * SCALE, CH * SCALE, 4, out);
}

// The launcher darkens the left (its menu) and the bottom (its button help), so the trophy stands
// right of the middle and above the bar, fading to black at the left and below.
bool write_background(const std::vector<uint8_t>& trophy, const fs::path& path) {
    constexpr int BW = 1920, BH = 1080, PW = 1216, PH = 912, LEFT = 800;
    std::vector<uint8_t> big((size_t)PW * PH * 3), out((size_t)BW * BH * 3);
    if (!stbir_resize(trophy.data(), W, H, 0, big.data(), PW, PH, 0, STBIR_RGB, STBIR_TYPE_UINT8, STBIR_EDGE_CLAMP, STBIR_FILTER_CATMULLROM)) return false;
    auto smooth = [](float t) { t = std::clamp(t, 0.f, 1.f); return t * t * (3 - 2 * t); };
    for (int y = 0; y < PH; ++y) for (int x = 0; x < std::min(PW, BW - LEFT); ++x) {
        const float f = smooth(x / 260.f) * smooth((PH - 1 - y) / 40.f);
        for (int k = 0; k < 3; ++k) out[((size_t)y * BW + LEFT + x) * 3 + k] = (uint8_t)(big[((size_t)y * PW + x) * 3 + k] * f + 0.5f);
    }
    return write_png(path, BW, BH, 3, out);
}
}  // namespace

bool launcher_art_write(const std::vector<uint8_t>& rom, const fs::path& data_dir, std::string& error) {
    std::vector<uint8_t> title, trophy;
    if (!read_picture(rom, TITLE, title) || !read_picture(rom, TROPHY, trophy)) { error = "the game's pictures could not be read"; return false; }
    const fs::path dir = data_dir / "launcher_art";
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (!write_logo(title, dir / "logo.png") || !write_background(trophy, dir / "background.png")) {
        error = "cannot write to " + launcher_utf8(dir);
        return false;
    }
    return true;
}

bool launcher_art_link_manifest(const fs::path& manifest) {
    std::string text;
    {
        std::ifstream f(manifest, std::ios::binary);
        if (!f) return false;
        text.assign(std::istreambuf_iterator<char>(f), {});
    }
    if (text.find("\nid = \"nba-hangtime\"") == std::string::npos || text.find("[artwork") != std::string::npos) return false;
    const auto theme = text.find("\n[theme]");
    if (theme == std::string::npos) return false;
    const std::string eol = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    std::string add = "# Made from the player's ROM by the setup step (launcher_art.cpp), never shipped." + eol
        + "[artwork.prepared]" + eol
        + "background = \"{game_dir}/launcher_art/background.png\"" + eol
        + "logo = \"{game_dir}/launcher_art/logo.png\"" + eol + eol;
    // Above the comment that belongs to [theme].
    size_t at = theme + 1;
    while (at >= 2) {
        const size_t line = text.rfind('\n', at - 2);
        const size_t start = line == std::string::npos ? 0 : line + 1;
        if (text[start] != '#') break;
        at = start;
    }
    text.insert(at, add);
    fs::path part = manifest; part += ".part";
    {
        std::ofstream f(part, std::ios::binary | std::ios::trunc);
        f.write(text.data(), (std::streamsize)text.size());
        if (!f.flush()) return false;
    }
    std::error_code ec;
    fs::rename(part, manifest, ec);
    if (ec) { std::error_code ignore; fs::remove(part, ignore); }
    return !ec;
}
