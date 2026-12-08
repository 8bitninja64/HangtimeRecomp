// In-game pause menu host (ingame_menu.hpp): ImGui context, input from the main thread, drawing
// through RT64's render hook, pause and input hold.
#include "ingame_menu.hpp"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include "SDL.h"
#include "imgui.h"
#include "imgui/imgui_impl_sdl2_custom.h"
#include "hle/rt64_application.h"
#include "rhi/rt64_render_hooks.h"
// Volk (plume_vulkan.h) must come before the ImGui Vulkan backend, as in RT64's inspector.
#include "plume_vulkan.h"
#include "imgui/backends/imgui_impl_vulkan.h"
#ifdef _WIN32
#include "plume_d3d12.h"
#include "imgui/backends/imgui_impl_dx12.h"
#endif

namespace {
struct Menu {
    std::recursive_mutex lock;              // ImGui state: main thread (events) and present thread (frames)
    ImGuiContext* ctx = nullptr;
    SDL_Window* window = nullptr;
    RT64::Application* app = nullptr;
    bool vulkan = false;
    bool backend_ready = false;
    std::unique_ptr<plume::RenderDescriptorSet> dx12_font_set;   // the backend's font SRV in RT64's heap
    VkRenderPass vk_pass = VK_NULL_HANDLE; VkDevice vk_device = VK_NULL_HANDLE;
    LauncherSettings settings;              // edited by the menu while it is open
    std::chrono::steady_clock::time_point last_frame{};
    IngameAction pending = IngameAction::None;   // chosen in a frame or by an event; returned by update()
};
Menu g;
std::atomic<bool> g_open{false}, g_paused{false}, g_hold{false}, g_ready{false};
std::atomic<int> g_win_w{0}, g_win_h{0};
bool g_cursor_was_shown = true;

// Backend set-up on the present thread at the first frame (RT64's device and swap chain exist).
bool init_backend() {
    RT64::Application* app = g.app;
    if (!app || !app->device || !app->swapChain) return false;
#ifdef _WIN32
    if (!g.vulkan) {
        auto* device = static_cast<plume::D3D12Device*>(app->device.get());
        const auto* swap = static_cast<const plume::D3D12SwapChain*>(app->swapChain.get());
        plume::RenderDescriptorRange range(plume::RenderDescriptorRangeType::TEXTURE, 0, 1);
        g.dx12_font_set = device->createDescriptorSet(plume::RenderDescriptorSetDesc(&range, 1));
        auto* set = static_cast<plume::D3D12DescriptorSet*>(g.dx12_font_set.get());
        ImGui_ImplDX12_InitInfo info;
        info.Device = device->d3d;
        info.CommandQueue = swap->commandQueue->d3d;
        info.NumFramesInFlight = 2;
        info.RTVFormat = swap->nativeFormat;
        info.SrvDescriptorHeap = device->viewHeapAllocator->heap;
        info.LegacySingleSrvCpuDescriptor = device->viewHeapAllocator->getCPUHandleAt(set->viewAllocation.offset);
        info.LegacySingleSrvGpuDescriptor = device->viewHeapAllocator->getGPUHandleAt(set->viewAllocation.offset);
        return ImGui_ImplDX12_Init(&info);
    }
#endif
    auto* device = static_cast<plume::VulkanDevice*>(app->device.get());
    const auto* swap = static_cast<const plume::VulkanSwapChain*>(app->swapChain.get());
    ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_2, [](const char* name, void* instance) {
        return vkGetInstanceProcAddr(*reinterpret_cast<VkInstance*>(instance), name);
    }, &device->renderInterface->instance);
    g.vk_device = device->vk;
    g.vk_pass = plume::VulkanGraphicsPipeline::createRenderPass(device, &swap->pickedSurfaceFormat.format, 1, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT);
    ImGui_ImplVulkan_InitInfo info = {};
    info.Instance = device->renderInterface->instance;
    info.PhysicalDevice = device->physicalDevice;
    info.Device = device->vk;
    info.QueueFamily = swap->commandQueue->familyIndex;
    info.Queue = swap->commandQueue->queue->vk;
    info.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE;
    info.MinImageCount = 2;
    info.ImageCount = 2;
    info.PipelineInfoMain.RenderPass = g.vk_pass;
    return ImGui_ImplVulkan_Init(&info);
}

void shutdown_backend() {
    if (!g.backend_ready) return;
#ifdef _WIN32
    if (!g.vulkan) { ImGui_ImplDX12_Shutdown(); g.dx12_font_set.reset(); g.backend_ready = false; return; }
#endif
    ImGui_ImplVulkan_Shutdown();
    if (g.vk_pass) vkDestroyRenderPass(g.vk_device, g.vk_pass, nullptr);
    g.vk_pass = VK_NULL_HANDLE;
    g.backend_ready = false;
}

// RT64 render hooks (present thread). The draw hook runs after RT64 drew the game into the swap
// chain image and before it is presented, every VI, also while the game is paused.
void hook_init(plume::RenderInterface*, plume::RenderDevice*) {}
void hook_draw(plume::RenderCommandList* list, plume::RenderFramebuffer*) {
    if (!g_open.load() || !g_ready.load()) return;
    std::lock_guard<std::recursive_mutex> lock(g.lock);
    ImGui::SetCurrentContext(g.ctx);
    if (!g.backend_ready) {
        g.backend_ready = init_backend();
        if (!g.backend_ready) { fprintf(stderr, "MENU renderer backend failed; menu closed\n"); g.pending = IngameAction::Resume; return; }
    }
    ImGuiIO& io = ImGui::GetIO();
    const float ww = (float)g_win_w.load(), wh = (float)g_win_h.load();
    const float fw = (float)g.app->swapChain->getWidth(), fh = (float)g.app->swapChain->getHeight();
    if (ww < 1 || wh < 1 || fw < 1 || fh < 1) return;
    io.DisplaySize = {ww, wh};
    io.DisplayFramebufferScale = {fw / ww, fh / wh};
    const auto now = std::chrono::steady_clock::now();
    io.DeltaTime = g.last_frame.time_since_epoch().count() ? std::max(1e-4f, std::chrono::duration<float>(now - g.last_frame).count()) : 1.0f / 60.0f;
    g.last_frame = now;
#ifdef _WIN32
    if (!g.vulkan) ImGui_ImplDX12_NewFrame(); else
#endif
    ImGui_ImplVulkan_NewFrame();
    ImGui::NewFrame();
    const IngameAction action = launcher_ingame_frame(ww, wh, g.settings);
    if (action != IngameAction::None) g.pending = action;
    ImGui::Render();
#ifdef _WIN32
    if (!g.vulkan) {
        auto* cl = static_cast<plume::D3D12CommandList*>(list);
        cl->checkDescriptorHeaps();
        ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), cl->d3d);
        return;
    }
#endif
    auto* cl = static_cast<plume::VulkanCommandList*>(list);
    cl->checkActiveRenderPass();   // also when RT64 had nothing to draw this present
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cl->vk);
}
void hook_deinit() {
    std::lock_guard<std::recursive_mutex> lock(g.lock);
    if (g.ctx) { ImGui::SetCurrentContext(g.ctx); shutdown_backend(); }
    g_ready = false;
}

bool pad_held(SDL_GameController* pad, SDL_GameControllerButton b) { return pad && SDL_GameControllerGetButton(pad, b); }

// Anything still pressed? (keys, gamepad buttons and triggers, sticks off centre)
bool anything_pressed() {
    int n = 0;
    const uint8_t* k = SDL_GetKeyboardState(&n);
    for (int i = 0; i < n; ++i) if (k[i]) return true;
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        SDL_GameController* p = SDL_IsGameController(i) ? SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i)) : nullptr;
        if (!p) continue;
        for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; ++b) if (SDL_GameControllerGetButton(p, (SDL_GameControllerButton)b)) return true;
        for (int a = 0; a < SDL_CONTROLLER_AXIS_MAX; ++a) if (std::abs((int)SDL_GameControllerGetAxis(p, (SDL_GameControllerAxis)a)) > 12000) return true;
    }
    return false;
}

void open_menu(const LauncherSettings& current) {
    std::lock_guard<std::recursive_mutex> lock(g.lock);
    ImGui::SetCurrentContext(g.ctx);
    g.settings = current;
    g.pending = IngameAction::None;
    launcher_ingame_open(g.settings);
    g.last_frame = {};
    g_cursor_was_shown = SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE;
    SDL_ShowCursor(SDL_ENABLE);
    g_hold = true; g_paused = true; g_open = true;
    fprintf(stderr, "MENU open\n");
}
}

void ingame_menu_init(SDL_Window* window) {
    std::lock_guard<std::recursive_mutex> lock(g.lock);
    g.window = window;
    g.ctx = ImGui::CreateContext();
    ImGui::SetCurrentContext(g.ctx);
    launcher_ingame_setup();
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;   // the cursor is set on the main thread only
    // Glyphs are baked on demand; a full atlas is replaced by a larger texture, which the backend's
    // single font descriptor (as in RT64's inspector) swaps under frames still in flight (one
    // garbled frame). Start large enough that the menu's sizes never outgrow it.
    ImGui::GetIO().Fonts->TexMinWidth = 2048;
    ImGui::GetIO().Fonts->TexMinHeight = 2048;
    ImGui_ImplSDL2_InitForOther(window);   // event translation only: frames are begun on the present thread
    int w = 0, h = 0; SDL_GetWindowSize(window, &w, &h); g_win_w = w; g_win_h = h;
    RT64::SetRenderHooks(hook_init, hook_draw, hook_deinit);
}

void ingame_menu_attach(RT64::Application* app, bool vulkan) {
    std::lock_guard<std::recursive_mutex> lock(g.lock);
    if (!g.ctx) return;   // menu not enabled (test runs)
    g.app = app; g.vulkan = vulkan; g_ready = app != nullptr;
}

bool ingame_menu_event(const SDL_Event& e, const LauncherSettings& current) {
    if (!g.ctx) return false;
    if (e.type == SDL_WINDOWEVENT && (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e.window.event == SDL_WINDOWEVENT_RESIZED)) {
        int w = 0, h = 0; SDL_GetWindowSize(g.window, &w, &h); g_win_w = w; g_win_h = h;
    }
    const bool key = e.type == SDL_KEYDOWN && !e.key.repeat;
    const bool open_key = key && (e.key.keysym.scancode == SDL_SCANCODE_F1 || e.key.keysym.scancode == SDL_SCANCODE_ESCAPE);
    // Gamepad: Guide, or Back+Start together (either order).
    bool open_pad = false;
    if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        SDL_GameController* p = SDL_GameControllerFromInstanceID(e.cbutton.which);
        const int b = e.cbutton.button;
        open_pad = b == SDL_CONTROLLER_BUTTON_GUIDE || (b == SDL_CONTROLLER_BUTTON_START && pad_held(p, SDL_CONTROLLER_BUTTON_BACK))
                || (b == SDL_CONTROLLER_BUTTON_BACK && pad_held(p, SDL_CONTROLLER_BUTTON_START));
    }
    if (!g_open.load()) {
        if ((open_key || open_pad) && g_ready.load()) { open_menu(current); return true; }
        return false;
    }
    // Open: the menu takes every input event; window and device events still reach main.cpp.
    const bool input = (e.type >= SDL_KEYDOWN && e.type <= SDL_TEXTINPUT) || (e.type >= SDL_MOUSEMOTION && e.type <= SDL_MOUSEWHEEL)
                    || (e.type >= SDL_CONTROLLERAXISMOTION && e.type <= SDL_CONTROLLERBUTTONUP);
    if (!input) return false;
    std::lock_guard<std::recursive_mutex> lock(g.lock);
    ImGui::SetCurrentContext(g.ctx);
    IngameAction action = IngameAction::None;
    if ((key && e.key.keysym.scancode == SDL_SCANCODE_F1) || (open_pad && e.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE)) { g.pending = IngameAction::Resume; return true; }
    if (launcher_ingame_event(e, g.settings, action)) { if (action != IngameAction::None) g.pending = action; return true; }
    ImGuiIO& io = ImGui::GetIO();
    if (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) {   // gamepad -> ImGui navigation (as the launcher)
        static const std::pair<int, ImGuiKey> m[] = {{SDL_CONTROLLER_BUTTON_A, ImGuiKey_GamepadFaceDown}, {SDL_CONTROLLER_BUTTON_B, ImGuiKey_GamepadFaceRight},
            {SDL_CONTROLLER_BUTTON_X, ImGuiKey_GamepadFaceLeft}, {SDL_CONTROLLER_BUTTON_Y, ImGuiKey_GamepadFaceUp},
            {SDL_CONTROLLER_BUTTON_DPAD_UP, ImGuiKey_GamepadDpadUp}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, ImGuiKey_GamepadDpadDown},
            {SDL_CONTROLLER_BUTTON_DPAD_LEFT, ImGuiKey_GamepadDpadLeft}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, ImGuiKey_GamepadDpadRight}};
        for (auto& [b, k] : m) if (e.cbutton.button == b) io.AddKeyEvent(k, e.type == SDL_CONTROLLERBUTTONDOWN);
        return true;
    }
    if (e.type == SDL_CONTROLLERAXISMOTION && (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX || e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY)) {
        const float v = e.caxis.value / 32767.0f;   // the left stick navigates like the D-pad
        const bool x = e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX;
        io.AddKeyAnalogEvent(x ? ImGuiKey_GamepadLStickLeft : ImGuiKey_GamepadLStickUp, v < -0.5f, v < 0 ? -v : 0);
        io.AddKeyAnalogEvent(x ? ImGuiKey_GamepadLStickRight : ImGuiKey_GamepadLStickDown, v > 0.5f, v > 0 ? v : 0);
        return true;
    }
    SDL_Event copy = e;
    ImGui_ImplSDL2_ProcessEvent(&copy);
    return true;
}

IngameMenuResult ingame_menu_update() {
    IngameMenuResult r;
    if (!g.ctx) return r;
    if (g_hold.load() && !g_open.load() && !anything_pressed()) g_hold = false;   // released after closing: the game may read input again
    if (!g_open.load()) return r;
    std::lock_guard<std::recursive_mutex> lock(g.lock);
    ImGui::SetCurrentContext(g.ctx);
    for (int i = 0; i < SDL_NumJoysticks(); ++i)   // gamepad rebinding capture (CONTROLS) polls the pads
        if (SDL_IsGameController(i)) launcher_ingame_pad_rebind(SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i)), g.settings);
    if (g.pending == IngameAction::None) return r;
    r.action = g.pending; r.settings = g.settings;
    g.pending = IngameAction::None;
    g_open = false;                    // the present thread stops drawing the menu
    SDL_ShowCursor(g_cursor_was_shown ? SDL_ENABLE : SDL_DISABLE);
    fprintf(stderr, "MENU close action=%d\n", (int)r.action);
    return r;
}

void ingame_menu_resume() { g_paused = false; }
bool ingame_menu_is_open() { return g_open.load(); }
bool ingame_menu_pauses_game() { return g_paused.load(); }
bool ingame_menu_blocks_input() { return g_hold.load() || g_open.load(); }
