// RECOMP in the game's GAME OPTIONS menu (recomp_options.hpp, FULL_GAME.md "Recomp Options").
//
// The game's option screens (source/opt.c, researched 2026-12-10 in this ROM) are data driven:
//   0x800506B0  GAME OPTIONS screen: runs the pill-menu runner on the menu at 0x80099FE4.
//   0x80052520  pill-menu runner (menu, player): build 0x80052670 (cursor = 0 at 0x80052700), then
//               per frame input/draw; Up/Down sounds 0x31/0x32, any button 0x2F: shows the item's
//               title and help, calls its handler through a jalr (0x80052EC8); nonzero = leave. It
//               releases nothing when it returns (the GAME OPTIONS screen's exit clears the screen).
//               Menu object (handle in s0 of the build): +8 cursor, +0xC header text, +0x10 handle of
//               the pill objects {count, then 0x18 each: sprite, label, description, help, -, item}.
//   menu        {x, y, items, count}; GAME OPTIONS = {0x2C, 0x25, 0x80099F64, 4}. The column's place
//               is not in it: every frame the runner passes globals (0x8009A154/58, scaled) to
//               0x80053108 (at 0x80052604), and pill i is drawn i * spacing below: 6 pills fit, a 7th
//               is cut by the screen's bottom edge. The background art has the shadows of the 4
//               original pills, so a column cannot be moved without showing them.
//   item        0x20 bytes {label, description, y, title, help, 0, 0, handler}; y places the
//               description in the panel beside its pill (y 0x51 = first pill, 0x1B per pill);
//               SWITCHES 0x80050974,
//               SETTINGS 0x80051844, CONTROLLER 0x8005099C, EXIT 0x80050968 (returns 1).
//   0x80053154  checkbox page runner (desc): GAME SWITCHES = 0x8009A0C8 {count, rows, layout...},
//               row {label, byte*}; Left/Right toggle (0x35/0x36), any button leaves. Rows are
//               placed at the global spacing 0x8009A17C: five fit in the panel.
//   0x80051844  SETTINGS: its own loop over the slider page 0x8009A074 {count, rows, cursor, heading
//               text, -}, row 0x20 {label, heading, min, max, value, objects x3}: sleep 1, build
//               0x80051AA0, clamp 0x80051A30, then per frame input 0x80052064 (Left/Right step the
//               value, pitched sound from 0x800A2198[value]: values 0..10), draw 0x80051C04 (the
//               cursor row's heading through 0x80063138 every frame), sleep 1; close 0x80051998. Four
//               rows fit in the panel.
// Text is the game's font: lower case shows as capitals, '\n' breaks lines.
#include "recomp_options.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <string>
#include <vector>
#include "cheats.hpp"
#include "hangtime_full.h"

void hangtime_register_host_function(uint32_t vram, recomp_func_t* func);   // runtime_support.cpp
uint32_t hangtime_poll_count();                                             // main.cpp

namespace {
constexpr uint32_t GAME_OPTIONS_MENU = 0x80099FE4, GAME_SWITCHES_PAGE = 0x8009A0C8, GAME_SETTINGS_PAGE = 0x8009A074;
constexpr uint32_t PILL_MENU = 0x80052520, CHECKBOX_PAGE = 0x80053154, SLEEP = 0x80063A68;
// Handles and objects (the GAME SWITCHES page close 0x8005359C releases its page this way):
// 0x80065E78 handle -> data (counts a use), 0x80064DE8 delete a sprite/text object, 0x80065FAC free.
constexpr uint32_t HANDLE_DATA = 0x80065E78, DELETE_OBJECT = 0x80064DE8, FREE_HANDLE = 0x80065FAC;
constexpr uint32_t SLIDER_BUILD = 0x80051AA0, SLIDER_CLAMP = 0x80051A30, SLIDER_INPUT = 0x80052064,
                   SLIDER_DRAW = 0x80051C04, SLIDER_CLOSE = 0x80051998, SLIDER_X = 0x8009A10C, SLIDER_Y = 0x8009A110;
// Host-owned guest memory: above the 8 MB the game knows (osMemSize), inside the runtime's RDRAM
// allocation, so the game never allocates or overwrites it. One area for the pill column on screen,
// one for the open page. Handlers: guest addresses that are only keys of the indirect-call table.
constexpr uint32_t MENU_AREA = 0x80F00000, PAGE_AREA = 0x80F04000, AREA_END = 0x80F0E000;
constexpr uint32_t HANDLERS = 0x80F0FF00;
constexpr int MAX_HANDLERS = 16;

std::atomic<bool> enabled{false};
bool vulkan_running = false;
std::mutex lock;
std::condition_variable changed;
LauncherSettings current, edited;
bool pending = false, applied = false;

uint8_t* ram = nullptr;
int32_t& word(uint32_t a) { return *reinterpret_cast<int32_t*>(ram + (a - 0x80000000u)); }
uint8_t& byte(uint32_t a) { return ram[(a ^ 3u) - 0x80000000u]; }   // RDRAM holds big-endian words natively

struct Writer {   // bump allocation in one area
    uint32_t at, end;
    uint32_t text(const std::string& s) {
        const uint32_t p = at;
        for (char c : s) byte(at++) = (uint8_t)c;
        byte(at++) = 0;
        at = (at + 3) & ~3u;
        check();
        return p;
    }
    uint32_t words(size_t n) {
        const uint32_t p = at;
        for (size_t i = 0; i < n; ++i) word(at + 4 * (uint32_t)i) = 0;
        at += 4 * (uint32_t)n;
        check();
        return p;
    }
    void check() const { if (at > end) { fprintf(stderr, "FAIL: recomp options memory overflow\n"); fflush(stderr); std::abort(); } }
};

// ---- Settings rows (the launcher's settings; same values and defaults as its pages) ----
std::string ex(const LauncherSettings& s, const char* k, const char* def) { auto it = s.extra.find(k); return it == s.extra.end() ? def : it->second; }
struct Row {
    const char* label;            // slider: short label in the pill (<= 5 characters); checkbox: <= 14
    const char* name;             // heading: "NAME: VALUE"
    std::vector<std::string> values;
    std::function<int(const LauncherSettings&)> get;
    std::function<void(LauncherSettings&, int)> set;
    bool restart = false;         // takes effect at the next start
    int running = -1;             // restart rows: the value in effect now
};
Row choice(const char* label, const char* name, std::vector<std::string> values, std::function<int(const LauncherSettings&)> get,
           std::function<void(LauncherSettings&, int)> set) { return Row{label, name, std::move(values), std::move(get), std::move(set)}; }
Row toggle(const char* label, const char* name, bool LauncherSettings::* field) {
    return choice(label, name, {"OFF", "ON"}, [field](const LauncherSettings& s) { return s.*field ? 1 : 0; },
                  [field](LauncherSettings& s, int v) { s.*field = v != 0; });
}

struct Page {
    const char* pill;    // label in the category column
    const char* desc;    // right panel while the pill is selected
    const char* title;   // page header
    bool checkbox;       // GAME SWITCHES page (on/off rows) or ADJUST SETTINGS page (values)
    std::vector<Row> rows;
};

const std::vector<Page>& pages() {
    static const std::vector<Page> p = [] {
        std::vector<Page> v;
        const std::vector<int> res = {0, 720, 1080, 1440, 2160};
        v.push_back({"DISPLAY", "push a button\nto adjust window,\nwidescreen and\nresolution", "DISPLAY", false, {
            choice("MODE", "WINDOW", {"WINDOWED", "BORDERLESS", "FULLSCREEN"}, [](const LauncherSettings& s) { return std::clamp(s.window_mode, 0, 2); },
                   [](LauncherSettings& s, int i) { s.window_mode = i; }),
            toggle("WIDE", "WIDESCREEN", &LauncherSettings::widescreen),
            choice("RES", "RESOLUTION", {"AUTO", "720P", "1080P", "1440P", "4K"},
                   [res](const LauncherSettings& s) { auto it = std::find(res.begin(), res.end(), s.resolution); return it == res.end() ? 0 : (int)(it - res.begin()); },
                   [res](LauncherSettings& s, int i) { s.resolution = res[i]; }),
        }});
        v.push_back({"GRAPHICS", "push a button\nto adjust\nanti-aliasing,\nsprites and\ntextures", "GRAPHICS", false, {
            choice("MSAA", "MSAA", {"OFF", "2X", "4X", "8X"}, [](const LauncherSettings& s) { return s.msaa >= 8 ? 3 : s.msaa >= 4 ? 2 : s.msaa >= 2 ? 1 : 0; },
                   [](LauncherSettings& s, int i) { s.msaa = i ? 1 << i : 0; }),
            choice("2D", "SPRITES", {"ORIGINAL", "SCALED", "ALL"}, [](const LauncherSettings& s) { return std::clamp(atoi(ex(s, "upscale2d", "1").c_str()), 0, 2); },
                   [](LauncherSettings& s, int i) { s.extra["upscale2d"] = std::to_string(i); }),
            choice("FILT", "FILTER", {"3-POINT", "BILINEAR"}, [](const LauncherSettings& s) { return ex(s, "three_point", "1") == "0" ? 1 : 0; },
                   [](LauncherSettings& s, int i) { s.extra["three_point"] = i ? "0" : "1"; }),
        }});
        v.push_back({"AUDIO", "push a button\nto adjust the\npc volume", "AUDIO", false, {
            choice("VOL", "VOLUME", {"0", "10", "20", "30", "40", "50", "60", "70", "80", "90", "100"},
                   [](const LauncherSettings& s) { return std::clamp((s.master_volume + 5) / 10, 0, 10); },
                   [](LauncherSettings& s, int i) { s.master_volume = i * 10; }),
        }});
        v.push_back({"CONTROLS", "push a button\nto choose players\nfor keyboard and\ngamepads", "CONTROLS", false, {
            choice("KEYB", "KEYBOARD", {"PLAYER 1", "PLAYER 2", "PLAYER 3", "PLAYER 4"},
                   [](const LauncherSettings& s) { return std::clamp(atoi(ex(s, "keyboard_player", "1").c_str()), 1, 4) - 1; },
                   [](LauncherSettings& s, int i) { s.extra["keyboard_player"] = std::to_string(i + 1); }),
            choice("PADS", "GAMEPADS", {"AUTO", "ALWAYS 4"}, [](const LauncherSettings& s) { return ex(s, "controllers", "auto") == "4" ? 1 : 0; },
                   [](LauncherSettings& s, int i) { s.extra["controllers"] = i ? "4" : "auto"; }),
            choice("PAD2", "PAD 2", {"PLAYER 2", "PLAYER 3"}, [](const LauncherSettings& s) { return ex(s, "pad_order", "1234") == "1324" ? 1 : 0; },
                   [](LauncherSettings& s, int i) { s.extra["pad_order"] = i ? "1324" : "1234"; }),
        }});
        // The game's own cheats, five per page (GAME SWITCHES pages hold five rows).
        static const std::vector<std::pair<const char*, const char*>> short_names = {
            {"unlimited_turbo", "Infinite Turbo"}, {"legal_goaltending", "Goaltending"}, {"no_cpu_assist", "No CPU Assist"},
            {"shot_percentage", "Shot Percent"}, {"big_head", "Big Head"}, {"huge_head", "Huge Head"}, {"rooftop", "Rooftop Court"},
            {"aba_ball", "ABA Ball"}, {"max_power", "Max Power"}, {"max_steal", "Max Steal"}, {"always_on_fire", "Always On Fire"}};
        std::vector<Row> cheats;
        for (const CheatInfo& c : cheat_registry()) {
            if (!c.available) continue;
            const char* label = c.name;
            for (const auto& [id, n] : short_names) if (id == std::string(c.id)) label = n;
            const std::string id = c.id;
            cheats.push_back(choice(label, label, {"OFF", "ON"}, [id](const LauncherSettings& s) { return s.cheats.count(id) ? 1 : 0; },
                                    [id](LauncherSettings& s, int i) { if (i) s.cheats.insert(id); else s.cheats.erase(id); }));
        }
        static const char* const cheat_pills[] = {"CHEATS 1", "CHEATS 2", "CHEATS 3", "CHEATS 4", "CHEATS 5"};
        for (size_t i = 0, n = 0; i < cheats.size(); i += 5, ++n)
            v.push_back({cheat_pills[std::min<size_t>(n, 4)], "push a button\nto turn the\ngame cheats\non or off", "CHEATS", true,
                         std::vector<Row>(cheats.begin() + i, cheats.begin() + std::min(cheats.size(), i + 5))});
        std::vector<Row> system;
#ifdef _WIN32
        Row api = choice("API", "API", {"D3D12", "VULKAN"}, [](const LauncherSettings& s) { return ex(s, "graphics_api", "d3d12") == "vulkan" ? 1 : 0; },
                         [](LauncherSettings& s, int i) { s.extra["graphics_api"] = i ? "vulkan" : "d3d12"; });
        api.restart = true;
        system.push_back(api);
#endif
        system.push_back(choice("START", "LAUNCHER", {"SHOWN", "SKIPPED"}, [](const LauncherSettings& s) { return s.skip_launcher ? 1 : 0; },
                                [](LauncherSettings& s, int i) { s.skip_launcher = i != 0; }));
        // Skip intro (main.cpp skip_intro_buttons / hangtime_skip_intro_screen): used at the next start. Slider pages fit 4 rows
        // with DEFAULTS, so it lives here, not on CONTROLS (3 rows).
        system.push_back(choice("INTRO", "INTRO", {"SHOWN", "SKIPPED"}, [](const LauncherSettings& s) { return ex(s, "skip_intro", "0") == "1" ? 1 : 0; },
                                [](LauncherSettings& s, int i) { s.extra["skip_intro"] = i ? "1" : "0"; }));
        v.push_back({"SYSTEM", "push a button\nfor the graphics\napi, launcher\nand intro", "SYSTEM", false, system});
        // Cheat pages last (their own column, from CHEATS in GAME OPTIONS).
        std::stable_partition(v.begin(), v.end(), [](const Page& p) { return !p.checkbox; });
        return v;
    }();
    return p;
}
bool is_cheat_page(const Page& p) { return p.checkbox; }

// ---- Menu levels (pill columns), run through the game's pill-menu runner ----
enum class Level { Main, Categories, Cheats };
enum class Action { None, OpenCategories, OpenCheats, Back, Page };
struct HandlerSlot { Action action = Action::None; int page = -1; };
std::array<HandlerSlot, MAX_HANDLERS> slots;
Action transition = Action::None;
int pending_cursor = -1;
uint32_t column_handle = 0;   // the pill column on screen (its build's s0)
constexpr size_t MAX_PILLS = 6;
void dispatch(int n, uint8_t* rdram, recomp_context* ctx);
template <int N> void handler(uint8_t* rdram, recomp_context* ctx) { dispatch(N, rdram, ctx); }
template <int... N> constexpr std::array<recomp_func_t*, sizeof...(N)> handler_table(std::integer_sequence<int, N...>) { return {handler<N>...}; }
constexpr auto handler_funcs = handler_table(std::make_integer_sequence<int, MAX_HANDLERS>{});

struct Pill { std::string label, desc, title, help; Action action; int page; uint32_t original = 0; };
const char* SLIDER_HELP = "up/dn: move cursor\nlft/rgt: change\nbuttons: save & exit";
const char* CHECK_HELP = "up/dn: move cursor\nlft/rt: toggle check\nbuttons: save & exit";

// The pills of a level, written as a menu in MENU_AREA (the original items copied for Main).
uint32_t build_level(Level level) {
    std::vector<Pill> pills;
    const uint32_t original = (uint32_t)word(GAME_OPTIONS_MENU + 8);
    if (level == Level::Main) {
        for (uint32_t i = 0; i < 3; ++i) pills.push_back({"", "", "", "", Action::None, -1, original + 0x20 * i});
        pills.push_back({"RECOMP", "push a button\nto adjust\nrecomp options", "RECOMP OPTIONS", "", Action::OpenCategories, -1});
        pills.push_back({"CHEATS", "push a button\nto turn the\ngame cheats\non or off", "CHEATS", "", Action::OpenCheats, -1});
        pills.push_back({"", "", "", "", Action::None, -1, original + 0x20 * 3});
    } else if (level == Level::Categories) {
        for (size_t i = 0; i < pages().size(); ++i)
            if (!is_cheat_page(pages()[i])) pills.push_back({pages()[i].pill, pages()[i].desc, pages()[i].title, SLIDER_HELP, Action::Page, (int)i});
        pills.push_back({"BACK", "push a button\nto return to\ngame options", "", "", Action::Back, -1});
    } else {
        for (size_t i = 0; i < pages().size(); ++i)
            if (is_cheat_page(pages()[i])) pills.push_back({pages()[i].pill, pages()[i].desc, pages()[i].title, CHECK_HELP, Action::Page, (int)i});
        pills.push_back({"BACK", "push a button\nto return to\ngame options", "", "", Action::Back, -1});
    }
    if (pills.size() > MAX_PILLS) { fprintf(stderr, "FAIL: recomp options: %zu pills in a column\n", pills.size()); fflush(stderr); std::abort(); }
    // Descriptions beside their pill (the original's 0x51 for the first, 0x1B apart), inside the panel.
    std::vector<int> ys;
    for (size_t i = 0; i < pills.size(); ++i) ys.push_back(std::min(0x51 + 0x1B * (int)i, 0xCC));
    Writer w{MENU_AREA, PAGE_AREA};
    const uint32_t items = w.words(8 * pills.size());
    int handler = 0;
    for (size_t i = 0; i < pills.size(); ++i) {
        const uint32_t it = items + 0x20 * (uint32_t)i;
        const Pill& p = pills[i];
        if (p.original) {   // the game's own item, as it has it (only its row moves)
            for (uint32_t k = 0; k < 8; ++k) word(it + 4 * k) = word(p.original + 4 * k);
        } else {
            if (handler >= MAX_HANDLERS) { fprintf(stderr, "FAIL: recomp options: too many menu items\n"); fflush(stderr); std::abort(); }
            slots[handler] = {p.action, p.page};
            word(it + 0x00) = (int32_t)w.text(p.label);
            word(it + 0x04) = (int32_t)w.text(p.desc);
            word(it + 0x0C) = p.title.empty() ? 0 : (int32_t)w.text(p.title);
            word(it + 0x10) = p.help.empty() ? 0 : (int32_t)w.text(p.help);
            word(it + 0x1C) = (int32_t)(HANDLERS + 4 * handler++);
        }
        word(it + 0x08) = ys[i];
    }
    const uint32_t menu = w.words(4);
    word(menu + 0x0) = word(GAME_OPTIONS_MENU + 0x0);
    word(menu + 0x4) = word(GAME_OPTIONS_MENU + 0x4);
    word(menu + 0x8) = (int32_t)items;
    word(menu + 0xC) = (int32_t)pills.size();
    return menu;
}

// Calls a game function (a0..a2) as a guest caller would; false if a process transfer unwinds
// through us (then nothing more may touch guest state: process_context.h).
bool call(uint8_t* rdram, recomp_context* ctx, uint32_t func, int32_t a0, int32_t a1 = 0, int32_t a2 = 0) {
    ctx->r4 = a0; ctx->r5 = a1; ctx->r6 = a2;
    LOOKUP_FUNC(func)(rdram, ctx);
    return !hangtime_unwinding();
}

// Removes a pill column the runner left on screen (its objects, then its handles), as the game's
// GAME SWITCHES page close does; false when unwinding.
bool release_column(uint8_t* rdram, recomp_context* ctx, uint32_t handle) {
    if (!call(rdram, ctx, HANDLE_DATA, (int32_t)handle)) return false;
    const uint32_t object = (uint32_t)ctx->r2, pills_handle = (uint32_t)word(object + 0x10), header = (uint32_t)word(object + 0xC);
    if (!call(rdram, ctx, HANDLE_DATA, (int32_t)pills_handle)) return false;
    const uint32_t pills = (uint32_t)ctx->r2;
    const int count = word(pills);
    for (int i = 0; i < count; ++i)
        for (uint32_t field = 0; field < 0xC; field += 4)   // sprite, label, description
            if (!call(rdram, ctx, DELETE_OBJECT, word(pills + 4 + 0x18 * (uint32_t)i + field))) return false;
    return call(rdram, ctx, DELETE_OBJECT, (int32_t)header) && call(rdram, ctx, FREE_HANDLE, (int32_t)pills_handle) &&
           call(rdram, ctx, FREE_HANDLE, (int32_t)handle);
}

LauncherSettings snapshot() { std::lock_guard<std::mutex> g(lock); return current; }
// Hands the edited settings to the main thread (apply_menu_settings, save) and waits for it.
void submit(const LauncherSettings& n) {
    std::unique_lock<std::mutex> g(lock);
    edited = n; pending = true; applied = false;
    changed.wait(g, [] { return applied; });
}

std::string value_text(const Row& r, int v) {
    if (r.restart && r.running >= 0 && v != r.running) return r.values[v] + " AT RESTART";
    return std::string(r.name) + ": " + r.values[v];
}

// One page on the game's own page code; returns false when unwinding.
bool run_page(uint8_t* rdram, recomp_context* ctx, const Page& page) {
    const LauncherSettings before = snapshot();
    std::vector<Row> rows = page.rows;
    const bool reset_row = !page.checkbox;
    if (reset_row) rows.push_back(choice("RESET", "DEFAULTS", {"NO", "YES"}, [](const LauncherSettings&) { return 0; }, [](LauncherSettings&, int) {}));
    std::vector<int> start(rows.size());
    for (size_t i = 0; i < rows.size(); ++i) start[i] = rows[i].get(before);
    Writer w{PAGE_AREA, AREA_END};
    std::vector<int> end(rows.size());
    if (page.checkbox) {
        const uint32_t bytes = w.words((rows.size() + 3) / 4), list = w.words(2 * rows.size());
        for (size_t i = 0; i < rows.size(); ++i) {
            word(list + 8 * (uint32_t)i) = (int32_t)w.text(rows[i].label);
            word(list + 8 * (uint32_t)i + 4) = (int32_t)(bytes + (uint32_t)i);
            byte(bytes + (uint32_t)i) = (uint8_t)start[i];
        }
        const uint32_t desc = w.words(10);
        for (uint32_t i = 0; i < 10; ++i) word(desc + 4 * i) = word(GAME_SWITCHES_PAGE + 4 * i);   // the game's layout words
        word(desc) = (int32_t)rows.size();
        word(desc + 4) = (int32_t)list;
        if (!call(rdram, ctx, CHECKBOX_PAGE, (int32_t)desc)) return false;
        for (size_t i = 0; i < rows.size(); ++i) end[i] = byte(bytes + (uint32_t)i) ? 1 : 0;
    } else {
        // ADJUST SETTINGS' own sequence (0x80051844) on our page; the heading shows the value.
        const uint32_t list = w.words(8 * rows.size());
        std::vector<std::vector<uint32_t>> headings(rows.size());
        for (size_t i = 0; i < rows.size(); ++i) {
            const uint32_t r = list + 0x20 * (uint32_t)i;
            for (size_t v = 0; v < rows[i].values.size(); ++v) headings[i].push_back(w.text(value_text(rows[i], (int)v)));
            word(r + 0x00) = (int32_t)w.text(rows[i].label);
            word(r + 0x04) = (int32_t)headings[i][start[i]];
            word(r + 0x08) = 0;
            word(r + 0x0C) = (int32_t)rows[i].values.size() - 1;
            word(r + 0x10) = start[i];
        }
        const uint32_t desc = w.words(5);
        for (uint32_t i = 0; i < 5; ++i) word(desc + 4 * i) = word(GAME_SETTINGS_PAGE + 4 * i);
        word(desc) = (int32_t)rows.size();
        word(desc + 4) = (int32_t)list;
        if (!call(rdram, ctx, SLEEP, 1) || !call(rdram, ctx, SLIDER_BUILD, (int32_t)desc) || !call(rdram, ctx, SLIDER_CLAMP, (int32_t)desc)) return false;
        for (;;) {
            if (!call(rdram, ctx, SLIDER_INPUT, (int32_t)desc)) return false;
            const bool done = (ctx->r2 & 0xFF) != 0;
            // The heading follows the value; the meter (frame = value, 0..10: 0x800A216C) is drawn
            // with the value spread over the whole bar, then the row holds the index again.
            std::vector<int> index(rows.size());
            for (size_t i = 0; i < rows.size(); ++i) {
                const uint32_t r = list + 0x20 * (uint32_t)i;
                const int n = (int)rows[i].values.size();
                index[i] = std::clamp(word(r + 0x10), 0, n - 1);
                word(r + 0x04) = (int32_t)headings[i][index[i]];
                word(r + 0x10) = n > 1 ? (index[i] * 10 + (n - 1) / 2) / (n - 1) : 0;
            }
            const int32_t lo = (int32_t)((uint32_t)word(SLIDER_X) * 0x140u), x = lo / 0x190;
            const int32_t y0 = (int32_t)((uint32_t)word(SLIDER_Y) * 0xF0u), y = y0 >= 0 ? y0 >> 8 : (y0 + 0xFF) >> 8;
            if (!call(rdram, ctx, SLIDER_DRAW, (int32_t)desc, x, y)) return false;
            for (size_t i = 0; i < rows.size(); ++i) word(list + 0x20 * (uint32_t)i + 0x10) = index[i];
            if (!call(rdram, ctx, SLEEP, 1)) return false;
            if (done) break;
        }
        if (!call(rdram, ctx, SLIDER_CLOSE, (int32_t)desc) || !call(rdram, ctx, SLEEP, 1)) return false;
        for (size_t i = 0; i < rows.size(); ++i) end[i] = std::clamp(word(list + 0x20 * (uint32_t)i + 0x10), 0, (int)rows[i].values.size() - 1);
    }
    // Only rows the player changed are written (a volume of 55 stays 55 unless moved).
    LauncherSettings n = before;
    const LauncherSettings defaults{};
    const bool reset = reset_row && end.back() == 1;
    std::string log;
    for (size_t i = 0; i + (reset_row ? 1 : 0) < rows.size(); ++i) {
        if (reset) rows[i].set(n, rows[i].get(defaults));
        else if (end[i] != start[i]) rows[i].set(n, end[i]);
        log += std::string(" ") + rows[i].label + "=" + rows[i].values[rows[i].get(n)];
    }
    fprintf(stderr, "OPTIONS page %s closed%s%s (poll %u)\n", page.title, log.c_str(), reset ? " (defaults)" : "", hangtime_poll_count());
    submit(n);
    return true;
}

// Item handlers (called by the pill-menu runner through its jalr, like the game's own handlers).
void dispatch(int n, uint8_t* rdram, recomp_context* ctx) {
    ram = rdram;
    const HandlerSlot slot = slots[n];
    ctx->r29 -= 0x40;   // a frame of our own below the runner's, as a guest handler would have
    int32_t result = 1;
    switch (slot.action) {
    case Action::OpenCategories: case Action::OpenCheats: case Action::Back: transition = slot.action; break;
    case Action::Page:
        fprintf(stderr, "OPTIONS page %s open (poll %u)\n", pages()[slot.page].title, hangtime_poll_count());
        if (!run_page(rdram, ctx, pages()[slot.page])) return;   // unwinding: touch nothing
        result = 0;   // stay in the column
        break;
    default: break;
    }
    ctx->r29 += 0x40;
    ctx->r2 = result;
}
}   // namespace

// Entry of the pill-menu runner 0x80052520. For GAME OPTIONS (menu 0x80099FE4): runs the runner
// itself, level after level, and returns nonzero (the hooked call then returns at once).
extern "C" int hangtime_options_menu(uint8_t* rdram, recomp_context* ctx) {
    if (!enabled || (uint32_t)ctx->r4 != GAME_OPTIONS_MENU) return 0;
    ram = rdram;
    const gpr player = ctx->r5;
    Level level = Level::Main;
    int cursor = 0;
    fprintf(stderr, "OPTIONS game options with RECOMP\n");
    for (;;) {
        transition = Action::None;
        const uint32_t menu = build_level(level);
        pending_cursor = cursor;
        ctx->r4 = (int32_t)menu; ctx->r5 = player;
        column_handle = 0;
        LOOKUP_FUNC(PILL_MENU)(rdram, ctx);   // the hook sees our menu and lets the runner run
        if (hangtime_unwinding()) return 1;
        if (transition != Action::None && column_handle && !release_column(rdram, ctx, column_handle)) return 1;
        if (transition == Action::OpenCategories) { level = Level::Categories; cursor = 0; }
        else if (transition == Action::OpenCheats) { level = Level::Cheats; cursor = 0; }
        else if (transition == Action::Back) { cursor = level == Level::Cheats ? 4 : 3; level = Level::Main; }
        else return 1;   // one of the game's own items left the menu (EXIT)
        fprintf(stderr, "OPTIONS column %s (poll %u)\n", level == Level::Main ? "game options" : level == Level::Categories ? "recomp options" : "cheats", hangtime_poll_count());
    }
}

// The runner's build 0x80052670 just set the cursor to 0 (0x80052700): coming back to a column puts
// it on the item that was opened.
extern "C" void hangtime_options_cursor(uint8_t* rdram, recomp_context* ctx) {
    if (pending_cursor < 0) return;   // not one of our columns
    ram = rdram;
    column_handle = (uint32_t)ctx->r16;
    const uint32_t object = (uint32_t)word((uint32_t)ctx->r29 + 0x20);
    word(object + 8) = pending_cursor;
    pending_cursor = -1;
}

void recomp_options_enable(bool on, bool vulkan) {
    // The handlers are registered on the first call (at start, before the game thread runs: the
    // indirect-call table is not changed while the game looks functions up), on or off.
    static bool registered = false;
    if (!registered) {
        for (int i = 0; i < MAX_HANDLERS; ++i) hangtime_register_host_function(HANDLERS + 4 * i, handler_funcs[i]);
        registered = true;
        vulkan_running = vulkan;
        for (const Page& p : pages())
            for (const Row& r : p.rows)
                if (r.restart) const_cast<Row&>(r).running = vulkan ? 1 : 0;   // the API row (only restart row)
        fprintf(stderr, "OPTIONS recomp options in GAME OPTIONS: %s\n", on ? "on" : "off");
    } else if (enabled != on) {
        fprintf(stderr, "OPTIONS recomp options in GAME OPTIONS: %s (from the next visit)\n", on ? "on" : "off");
    }
    enabled = on;   // read when GAME OPTIONS opens
}
void recomp_options_publish(const LauncherSettings& s) { std::lock_guard<std::mutex> g(lock); current = s; }
bool recomp_options_take(LauncherSettings& s) {
    std::lock_guard<std::mutex> g(lock);
    if (!pending) return false;
    s = edited; pending = false;
    return true;
}
void recomp_options_applied() {
    { std::lock_guard<std::mutex> g(lock); applied = true; }
    changed.notify_all();
}
