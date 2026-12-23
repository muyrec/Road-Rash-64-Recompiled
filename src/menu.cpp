// Road Rash 64: Recompiled - pause menu, settings, key setup, cheats and touch controls.
// Copyright (C) 2026 Muyrec. GPL-3.0-or-later, see COPYING.
//
// Everything here is drawn with Dear ImGui on top of the game, from RT64's present thread
// (render hook). SDL events arrive on the main thread, so ImGui is only touched under `ui`.
#include <array>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <fstream>
#include <mutex>
#include <vector>
#include "SDL.h"
#include "json/json.hpp"
#include "imgui.h"
#include "imgui/imgui_impl_sdl2_custom.h"
#include "backends/imgui_impl_vulkan.h"
#include "rhi/rt64_render_hooks.h"
#include "plume_vulkan.h"
#include "recomp.h"
#include "rr64.h"
#include "font_anton.h"

namespace {
using json = nlohmann::json;
rr64::Settings cur;
std::mutex ui;                     // ImGui state and the touch fingers
SDL_Window* window = nullptr;
std::atomic<bool> open_flag{ false }, want_fullscreen{ false }, fullscreen_dirty{ false }, quit_req{ false };
bool imgui_ready = false;
// The game is paused exactly while the menu is open: always change both together.
void set_menu_open(bool open) { open_flag = open; ultramodern::set_paused(open); }
VkDescriptorPool unused_pool = VK_NULL_HANDLE;
ImFont* big = nullptr;
int tab = 0;

// ---- cheats: RAM codes from the US GameShark lists (P1) ----
struct Cheat { const char* name; const char* note; std::vector<std::array<uint32_t, 3>> writes; }; // addr, value, size (1/2)
const std::vector<Cheat> CHEATS = {
    { "Infinite money", "Big Game: your cash stays at $65,535.", { {0x800D6A7A, 0xFFFF, 2} } },
    { "Always place 1st", "Your race position is always first.", { {0x800D7856, 0x0000, 2} } },
    { "Infinite health", "Rider health stays full in races.", { {0x801BFE10, 0x4489, 2}, {0x801BFE12, 0x8000, 2} } },
    { "Infinite bike health", "Your bike never gets wrecked.", { {0x801B8A38, 0x42F0, 2}, {0x801B8A3C, 0x42F0, 2} } },
    { "All weapons", "Every weapon, unlimited.", { {0x801B8D7A,0x0505,2},{0x801B8D7C,0x0505,2},{0x801B8D7E,0x0505,2},{0x801B8D80,0x0505,2},{0x801B8D82,0x0505,2},{0x801B8D84,0x0505,2},{0x801B8D86,0x0505,2},{0x801B8D88,0x0505,2},{0x801B8D8A,0x0505,2},{0x801B8D8C,0x0505,2},{0x801B8D8E,0x0505,2},{0x801B8D90,0x0505,2},{0x801B8D92,0x0505,2},{0x801B8D94,0x0505,2} } },
    { "4x strength", "Your hits do four times the damage.", { {0x801C00D7, 0x02, 1} } },
    { "All tracks", "Every track is open.", { {0x800A77D6, 0x0001, 2} } },
    { "Scooter mode", "Everyone rides scooters.", { {0x800A77D4, 0x0001, 2} } },
    { "Cop mode", "Play as the police.", { {0x800A77D8, 0x0001, 2} } },
    { "Start with a club", "Begin races holding a club.", { {0x800A77DA, 0x0001, 2} } },
    { "Debug info on screen", "The developers' debug readout.", { {0x800A77C8, 0x0001, 2} } },
};
std::vector<bool> cheat_on(CHEATS.size(), false);

// ---- touch controls ----
struct TButton { const char* label; uint16_t bits; float x, y, r; };   // position and radius as screen-height fractions from the right edge (x<0) or left edge
// N64 bits: A 8000 B 4000 Z 2000 Start 1000 L 0020 R 0010 C-up 0008 C-down 0004 C-left 0002 C-right 0001
const TButton TBUTTONS[] = {
    { "GAS",   0x2000, -0.22f, 0.70f, 0.13f },
    { "BRAKE", 0x4000, -0.50f, 0.80f, 0.10f },
    { "A",     0x8000, -0.47f, 0.52f, 0.09f },
    { "C-L",   0x0002, -0.70f, 0.60f, 0.065f },
    { "C-R",   0x0001, -0.30f, 0.38f, 0.065f },
    { "C-U",   0x0008, -0.52f, 0.30f, 0.065f },
    { "C-D",   0x0004, -0.72f, 0.84f, 0.065f },
    { "R",     0x0010, -0.12f, 0.36f, 0.07f },
    { "L",     0x0020,  0.10f, 0.16f, 0.06f },
    { "START", 0x1000, -0.62f, 0.08f, 0.06f },
};
struct Finger { SDL_FingerID id; float x, y; bool stick; float ox, oy; };
std::vector<Finger> fingers;
bool touch_seen = false;
const float MENU_X = -0.08f, MENU_Y = 0.08f, MENU_R = 0.06f;   // menu button, top right

float W() { int w = 1, h = 1; if (window) SDL_GetWindowSize(window, &w, &h); return float(w); }
float H() { int w = 1, h = 1; if (window) SDL_GetWindowSize(window, &w, &h); return float(h); }
ImVec2 tb_pos(const TButton& b) { float h = H(); return { b.x < 0 ? W() + b.x * h : b.x * h, b.y * h }; }
ImVec2 menu_btn() { float h = H(); return { W() + MENU_X * h, MENU_Y * h }; }
ImVec2 stick_center() { float h = H(); return { 0.30f * h, 0.68f * h }; }

void update_touch_state() {   // under `ui`
    uint16_t bits = 0; float sx = 0, sy = 0; float h = H();
    for (auto& f : fingers) {
        if (f.stick) {
            float dx = (f.x - f.ox) / (0.14f * h), dy = (f.y - f.oy) / (0.14f * h);
            float len = std::sqrt(dx * dx + dy * dy); if (len > 1) { dx /= len; dy /= len; }
            sx = dx; sy = -dy;
            continue;
        }
        for (auto& b : TBUTTONS) {
            ImVec2 p = tb_pos(b); float r = b.r * h * 1.15f;
            if ((f.x - p.x) * (f.x - p.x) + (f.y - p.y) * (f.y - p.y) < r * r) bits |= b.bits;
        }
    }
    rr64::set_touch_state(bits, sx, sy);
}

// ---- settings file ----
std::filesystem::path settings_path() { return rr64::config_dir() / "settings.json"; }
void load_settings() {
    try {
        std::ifstream f(settings_path());
        if (!f.good()) return;
        json j = json::parse(f);
        cur.widescreen = j.value("widescreen", cur.widescreen);
        cur.framerate = j.value("framerate", cur.framerate);
        cur.resolution = j.value("resolution", cur.resolution);
        cur.msaa = j.value("msaa", cur.msaa);
        cur.touch_controls = j.value("touch_controls", cur.touch_controls);
        cur.touch_opacity = j.value("touch_opacity", cur.touch_opacity);
        cur.volume = j.value("volume", cur.volume);
        cur.rumble = j.value("rumble", cur.rumble);
        cur.fullscreen = j.value("fullscreen", cur.fullscreen);
        cur.fb_effects = j.value("fb_effects", cur.fb_effects);
        if (j.contains("cheats")) for (size_t i = 0; i < CHEATS.size(); i++) cheat_on[i] = j["cheats"].value(CHEATS[i].name, false);
    } catch (...) {}
}

// ---- ImGui on RT64's Vulkan device ----
void check_vk(VkResult) {}
bool init_imgui(plume::RenderCommandList* list, plume::RenderFramebuffer* fb) {
    auto* vl = static_cast<plume::VulkanCommandList*>(list);
    auto* vf = static_cast<const plume::VulkanFramebuffer*>(fb);
    plume::VulkanDevice* dev = vl->queue->device;
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    ImFontConfig fc; fc.FontDataOwnedByAtlas = false;
    io.Fonts->AddFontFromMemoryTTF((void*)FONT_ANTON, int(FONT_ANTON_SIZE), 34.0f, &fc);
    big = io.Fonts->AddFontFromMemoryTTF((void*)FONT_ANTON, int(FONT_ANTON_SIZE), 64.0f, &fc);
    ImGuiStyle& st = ImGui::GetStyle();
    ImGui::StyleColorsDark();
    st.WindowRounding = 10; st.FrameRounding = 8; st.GrabRounding = 8; st.TabRounding = 8;
    st.FramePadding = { 14, 8 }; st.ItemSpacing = { 12, 12 }; st.WindowPadding = { 24, 20 };
    st.ScrollbarSize = 26; st.GrabMinSize = 26;
    auto* c = st.Colors;
    c[ImGuiCol_WindowBg] = { 0.08f, 0.06f, 0.05f, 0.94f };
    c[ImGuiCol_Button] = { 0.45f, 0.18f, 0.06f, 1 }; c[ImGuiCol_ButtonHovered] = { 0.75f, 0.32f, 0.08f, 1 }; c[ImGuiCol_ButtonActive] = { 0.95f, 0.55f, 0.10f, 1 };
    c[ImGuiCol_FrameBg] = { 0.22f, 0.16f, 0.12f, 1 }; c[ImGuiCol_FrameBgHovered] = { 0.40f, 0.24f, 0.12f, 1 }; c[ImGuiCol_FrameBgActive] = { 0.55f, 0.30f, 0.10f, 1 };
    c[ImGuiCol_CheckMark] = { 1.0f, 0.80f, 0.20f, 1 }; c[ImGuiCol_SliderGrab] = { 1.0f, 0.65f, 0.15f, 1 }; c[ImGuiCol_SliderGrabActive] = { 1.0f, 0.85f, 0.30f, 1 };
    c[ImGuiCol_Header] = { 0.45f, 0.18f, 0.06f, 1 }; c[ImGuiCol_HeaderHovered] = { 0.75f, 0.32f, 0.08f, 1 }; c[ImGuiCol_HeaderActive] = { 0.95f, 0.55f, 0.10f, 1 };
    c[ImGuiCol_Tab] = { 0.30f, 0.14f, 0.06f, 1 }; c[ImGuiCol_TabHovered] = { 0.75f, 0.32f, 0.08f, 1 }; c[ImGuiCol_TabSelected] = { 0.85f, 0.42f, 0.08f, 1 };
    c[ImGuiCol_NavCursor] = { 1.0f, 0.85f, 0.30f, 1 };
    c[ImGuiCol_Text] = { 1.0f, 0.95f, 0.85f, 1 };

    ImGui_ImplSDL2_InitForVulkan(window);
    VkInstance inst = dev->renderInterface->instance;
    ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_2, [](const char* name, void* user) {
        return vkGetInstanceProcAddr(*reinterpret_cast<VkInstance*>(user), name);
    }, &inst);
    ImGui_ImplVulkan_InitInfo ii{};
    ii.Instance = inst;
    ii.PhysicalDevice = dev->physicalDevice;
    ii.Device = dev->vk;
    ii.QueueFamily = vl->queue->familyIndex;
    ii.Queue = vl->queue->queue->vk;
    ii.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE;
    ii.MinImageCount = 2; ii.ImageCount = 3;
    ii.CheckVkResultFn = check_vk;
    ii.PipelineInfoMain.RenderPass = vf->renderPass;
    ii.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    return ImGui_ImplVulkan_Init(&ii);
}

const char* pad_name(int b) {
    static const char* N[] = { "A", "B", "X", "Y", "View", "Xbox", "Menu", "LS", "RS", "LB", "RB", "D-Up", "D-Down", "D-Left", "D-Right" };
    return b >= 0 && b < int(std::size(N)) ? N[b] : "?";
}
const char* axis_name(int a, int d) {
    switch (a) {
    case SDL_CONTROLLER_AXIS_LEFTX: return d > 0 ? "LS Right" : "LS Left";
    case SDL_CONTROLLER_AXIS_LEFTY: return d > 0 ? "LS Down" : "LS Up";
    case SDL_CONTROLLER_AXIS_RIGHTX: return d > 0 ? "RS Right" : "RS Left";
    case SDL_CONTROLLER_AXIS_RIGHTY: return d > 0 ? "RS Down" : "RS Up";
    case SDL_CONTROLLER_AXIS_TRIGGERLEFT: return "LT";
    case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: return "RT";
    }
    return "?";
}

void changed() { rr64::settings_changed(); }

bool combo(const char* label, int* v, const char* const* items, int n) {
    bool r = false;
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(label); ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.42f);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo((std::string("##") + label).c_str(), items[*v])) {
        for (int i = 0; i < n; i++) if (ImGui::Selectable(items[i], *v == i)) { *v = i; r = true; }
        ImGui::EndCombo();
    }
    return r;
}
bool toggle(const char* label, bool* v) {
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(label); ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.42f);
    return ImGui::Checkbox((std::string("##") + label).c_str(), v);
}

std::atomic<float> menu_scroll_pending{ 0.0f };   // touch drag distance to scroll the menu page by
void draw_menu() {
    ImGuiIO& io = ImGui::GetIO();
    float w = io.DisplaySize.x, h = io.DisplaySize.y;
    float scale = std::clamp(h / 900.0f, 0.55f, 2.0f);
    io.FontGlobalScale = scale;
    ImGui::GetStyle().FontScaleMain = 1.0f;
    ImGui::GetBackgroundDrawList()->AddRectFilled({ 0, 0 }, { w, h }, IM_COL32(0, 0, 0, 120));
    ImVec2 size = { std::min(w * 0.92f, 1500.0f * scale), h * 0.9f };
    ImGui::SetNextWindowPos({ w * 0.5f, h * 0.5f }, ImGuiCond_Always, { 0.5f, 0.5f });
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::Begin("##menu", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PushFont(big);
    ImGui::TextColored({ 1.0f, 0.75f, 0.2f, 1 }, "ROAD RASH 64");
    ImGui::PopFont();
    ImGui::SameLine(); ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 260 * scale);
    if (ImGui::Button("RESUME", { 230 * scale, 0 })) set_menu_open(false);

    const char* tabs[] = { "GAME", "GRAPHICS", "CONTROLS", "TOUCH", "CHEATS" };
    for (int i = 0; i < 5; i++) {
        if (i) ImGui::SameLine();
        bool sel = tab == i;
        if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyle().Colors[ImGuiCol_ButtonActive]);
        if (ImGui::Button(tabs[i])) tab = i;
        if (sel) ImGui::PopStyleColor();
    }
    ImGui::Separator();
    ImGui::BeginChild("##page", { 0, 0 }, false);
    if (float d = menu_scroll_pending.exchange(0.0f); d != 0.0f) ImGui::SetScrollY(ImGui::GetScrollY() - d);
    rr64::Settings s = cur; bool dirty = false;
    if (tab == 0) {
        ImGui::TextWrapped("Paused. Your game continues where you left it when you resume.");
        if (ImGui::Button("RESUME GAME", { -1, 0 })) set_menu_open(false);
#ifndef __ANDROID__
        if (ImGui::Button(cur.fullscreen ? "WINDOWED" : "FULL SCREEN", { -1, 0 })) { s.fullscreen = !cur.fullscreen; dirty = true; fullscreen_dirty = true; }
#endif
        ImGui::SetNextItemWidth(-1);
        int vol = int(std::lround(cur.volume * 100));
        ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Volume"); ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.42f); ImGui::SetNextItemWidth(-1);
        if (ImGui::SliderInt("##vol", &vol, 0, 100, "%d%%")) { s.volume = vol / 100.0f; dirty = true; }
        dirty |= toggle("Controller vibration", &s.rumble);
        ImGui::Spacing();
        ImGui::TextWrapped("Saving: Big Game saves go to a built-in Controller Pak, so 'Save Game' always works.");
        ImGui::TextWrapped("Unlock Thrash and Multiplayer at the main menu: C-Up, C-Up, L, C-Down, Z, L, Z, C-Up.");
        ImGui::Spacing();
        if (ImGui::Button("QUIT GAME", { -1, 0 })) quit_req = true;
    } else if (tab == 1) {
        dirty |= toggle("Widescreen (16:9 and wider)", &s.widescreen);
        const char* fr[] = { "Original (about 20-30 fps)", "60 fps (smooth)", "Match display" };
        dirty |= combo("Frame rate", &s.framerate, fr, 3);
        const char* res[] = { "Match window", "Original (240p)", "2x", "3x", "4x" };
        dirty |= combo("Resolution", &s.resolution, res, 5);
        const char* aa[] = { "Off", "MSAA 2x", "MSAA 4x" };
        dirty |= combo("Anti-aliasing", &s.msaa, aa, 3);
        const char* fx[] = { "Automatic", "On", "Off" };
        dirty |= combo("Framebuffer effects", &s.fb_effects, fx, 3);
        ImGui::TextWrapped("60 fps adds in-between frames; the game itself still runs at its normal speed.");
        ImGui::TextWrapped("Framebuffer effects copy each frame back to the game. Road Rash 64 doesn't need it, and it crashes some phone graphics drivers, so Automatic turns it off on Android.");
    } else if (tab == 2) {
        ImGui::TextWrapped("Pick CHANGE, then press the key or controller button to use. Esc cancels a keyboard change.");
        ImGui::TextWrapped("Pressed now: %s", rr64::live_inputs().c_str());
        if (ImGui::BeginTable("##binds", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("N64", 0, 1.1f); ImGui::TableSetupColumn("Keyboard", 0, 1.1f);
            ImGui::TableSetupColumn("Controller", 0, 1.0f); ImGui::TableSetupColumn("", 0, 0.8f);
            ImGui::TableHeadersRow();
            for (int i = 0; i < int(rr64::Button::Count); i++) {
                auto b = rr64::get_binding(rr64::Button(i));
                ImGui::TableNextRow(); ImGui::PushID(i);
                ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(rr64::button_name(rr64::Button(i)));
                ImGui::TableNextColumn(); ImGui::TextUnformatted(b.key >= 0 ? SDL_GetScancodeName(SDL_Scancode(b.key)) : "-");
                ImGui::TableNextColumn(); ImGui::TextUnformatted(b.pad_button >= 0 ? pad_name(b.pad_button) : b.pad_axis >= 0 ? axis_name(b.pad_axis, b.axis_dir) : "-");
                ImGui::TableNextColumn();
                if (rr64::rebinding() && rr64::rebind_target() == i) ImGui::TextColored({ 1, 0.8f, 0.2f, 1 }, "PRESS...");
                else if (ImGui::Button("CHANGE", { -1, 0 })) rr64::start_rebind(rr64::Button(i));
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (ImGui::Button("RESET TO DEFAULTS", { -1, 0 })) rr64::reset_bindings();
        rr64::save_bindings();
    } else if (tab == 3) {
        dirty |= toggle("Show touch controls", &s.touch_controls);
        ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Opacity"); ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.42f); ImGui::SetNextItemWidth(-1);
        dirty |= ImGui::SliderFloat("##op", &s.touch_opacity, 0.15f, 1.0f, "%.2f");
        ImGui::TextWrapped("Left thumb: steer anywhere on the left side. Right side: GAS (Z), BRAKE (B), A, C buttons, R, L and START. Tap the button at the top right for this menu.");
    } else if (tab == 4) {
        ImGui::TextWrapped("Cheats work like GameShark codes and stay on until you turn them off.");
        for (size_t i = 0; i < CHEATS.size(); i++) {
            bool v = cheat_on[i];
            if (ImGui::Checkbox(CHEATS[i].name, &v)) { cheat_on[i] = v; dirty = true; }
            ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.5f);
            ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("%s", CHEATS[i].note);
        }
    }
    ImGui::EndChild();
    ImGui::End();
    if (dirty) { cur = s; changed(); }
}

void draw_touch() {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    float h = H(); float a = cur.touch_opacity;
    auto col = [&](int r, int g, int b, float k) { return IM_COL32(r, g, b, int(255 * a * k)); };
    uint16_t pressed = 0; ImVec2 knob = stick_center(); bool stick_active = false; ImVec2 base = stick_center();
    for (auto& f : fingers) {
        if (f.stick) {
            stick_active = true; base = { f.ox, f.oy };
            float dx = f.x - f.ox, dy = f.y - f.oy, len = std::sqrt(dx * dx + dy * dy), m = 0.14f * h;
            if (len > m) { dx *= m / len; dy *= m / len; }
            knob = { f.ox + dx, f.oy + dy };
            continue;
        }
        for (auto& b : TBUTTONS) { ImVec2 p = tb_pos(b); float r = b.r * h * 1.15f; if ((f.x - p.x) * (f.x - p.x) + (f.y - p.y) * (f.y - p.y) < r * r) pressed |= b.bits; }
    }
    if (!stick_active) knob = base;
    dl->AddCircleFilled(base, 0.14f * h, col(20, 20, 20, 0.45f), 48);
    dl->AddCircle(base, 0.14f * h, col(255, 230, 200, 0.7f), 48, 3);
    dl->AddCircleFilled(knob, 0.06f * h, col(255, 160, 60, 0.85f), 32);
    ImFont* f = ImGui::GetFont();
    for (auto& b : TBUTTONS) {
        ImVec2 p = tb_pos(b); float r = b.r * h; bool on = pressed & b.bits;
        dl->AddCircleFilled(p, r, on ? col(255, 150, 40, 0.9f) : col(30, 20, 15, 0.55f), 40);
        dl->AddCircle(p, r, col(255, 220, 180, 0.8f), 40, 3);
        float fs = r * (strlen(b.label) > 2 ? 0.55f : 0.9f);
        ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0, b.label);
        dl->AddText(f, fs, { p.x - ts.x / 2, p.y - ts.y / 2 }, col(255, 245, 230, 1), b.label);
    }
}

void draw_menu_button() {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    ImVec2 p = menu_btn(); float r = MENU_R * H(); float a = std::max(cur.touch_opacity, 0.35f);
    dl->AddCircleFilled(p, r, IM_COL32(30, 20, 15, int(150 * a)), 32);
    for (int i = -1; i <= 1; i++) dl->AddRectFilled({ p.x - r * 0.45f, p.y + i * r * 0.32f - r * 0.07f }, { p.x + r * 0.45f, p.y + i * r * 0.32f + r * 0.07f }, IM_COL32(255, 240, 220, int(230 * a)), 3);
}

// The menu is driven by touch on phones: ImGui only knows mice, and Android's touch-to-mouse
// conversion is off (so steering never clicks things), so hand it the first finger as a mouse.
// Dragging up and down also scrolls, for the longer pages. Called under `ui`.
// Touch in the menu: a tap is a click; dragging scrolls the page directly (1:1 with the finger) and
// cancels the click, so buttons under the finger don't fire.
SDL_FingerID menu_finger = -1; float menu_start_y = 0, menu_last_y = 0; bool menu_dragging = false;
void menu_touch(const SDL_Event& e, float x, float y) {
    ImGuiIO& io = ImGui::GetIO();
    if (e.type == SDL_FINGERDOWN && menu_finger == -1) {
        menu_finger = e.tfinger.fingerId; menu_start_y = menu_last_y = y; menu_dragging = false;
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        io.AddMousePosEvent(x, y);
        io.AddMouseButtonEvent(0, true);
    } else if (e.tfinger.fingerId == menu_finger) {
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        if (e.type == SDL_FINGERMOTION) {
            float threshold = ImGui::GetFontSize() > 0 ? ImGui::GetFontSize() * 0.6f : 12.0f;
            if (!menu_dragging && std::fabs(y - menu_start_y) > threshold) {
                menu_dragging = true;
                io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);   // release away from the button: no click
                io.AddMouseButtonEvent(0, false);
                menu_last_y = menu_start_y;
            }
            if (menu_dragging) { menu_scroll_pending.fetch_add(y - menu_last_y); menu_last_y = y; }
            else io.AddMousePosEvent(x, y);
        } else if (e.type == SDL_FINGERUP) {
            if (!menu_dragging) { io.AddMousePosEvent(x, y); io.AddMouseButtonEvent(0, false); }
            menu_finger = -1; menu_dragging = false;
        }
    }
}

void hook_init(plume::RenderInterface*, plume::RenderDevice*) {}
void hook_deinit() {
    std::lock_guard l{ ui };
    if (!imgui_ready) return;
    ImGui_ImplVulkan_Shutdown(); ImGui_ImplSDL2_Shutdown(); ImGui::DestroyContext();
    imgui_ready = false;
}
void hook_draw(plume::RenderCommandList* list, plume::RenderFramebuffer* fb) {
    std::lock_guard l{ ui };
    auto* vl = static_cast<plume::VulkanCommandList*>(list);
    std::lock_guard q{ *vl->queue->queue->mutex };
    if (!imgui_ready) { if (!init_imgui(list, fb)) return; imgui_ready = true; }
    bool menu = open_flag;
    bool show_touch = cur.touch_controls && touch_seen && !menu;
#ifdef __ANDROID__
    show_touch = cur.touch_controls && !menu;
#endif
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGuiIO& io = ImGui::GetIO();
    io.MouseDrawCursor = false;
    ImGui::NewFrame();
    if (menu) draw_menu();
    if (show_touch) draw_touch();
    if (!menu && (show_touch || touch_seen)) draw_menu_button();
    ImGui::Render();
    vl->checkActiveRenderPass();
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), vl->vk);
}
} // namespace

rr64::Settings& rr64::settings() { return cur; }
bool rr64::framebuffer_effects_on() {
    if (getenv("RR64_FBFX")) return atoi(getenv("RR64_FBFX")) != 0;
#ifdef __ANDROID__
    return cur.fb_effects == 1;
#else
    return cur.fb_effects != 2;
#endif
}
void rr64::save_settings() {
    json j;
    j["widescreen"] = cur.widescreen; j["framerate"] = cur.framerate; j["resolution"] = cur.resolution; j["msaa"] = cur.msaa;
    j["touch_controls"] = cur.touch_controls; j["touch_opacity"] = cur.touch_opacity; j["volume"] = cur.volume;
    j["rumble"] = cur.rumble; j["fullscreen"] = cur.fullscreen; j["fb_effects"] = cur.fb_effects;
    json c = json::object(); for (size_t i = 0; i < CHEATS.size(); i++) c[CHEATS[i].name] = bool(cheat_on[i]);
    j["cheats"] = c;
    std::ofstream(settings_path()) << j.dump(1);
}

void rr64::menu_install_hooks() {
    load_settings();
    RT64::SetRenderHooks(hook_init, hook_draw, hook_deinit);
}
void rr64::menu_set_window(SDL_Window* w) { window = w; }
bool rr64::menu_open() { return open_flag; }
void rr64::menu_toggle() { set_menu_open(!open_flag); }

bool rr64::menu_handle_event(const void* ev) {
    const SDL_Event& e = *static_cast<const SDL_Event*>(ev);
    bool was_open = open_flag;
    // open / close
    if ((e.type == SDL_KEYDOWN && !e.key.repeat && !rr64::rebinding() &&
         (e.key.keysym.scancode == SDL_SCANCODE_ESCAPE || e.key.keysym.scancode == SDL_SCANCODE_F1 || e.key.keysym.scancode == SDL_SCANCODE_AC_BACK)) ||
        (e.type == SDL_CONTROLLERBUTTONDOWN && !rr64::rebinding() &&
         (e.cbutton.button == SDL_CONTROLLER_BUTTON_BACK || e.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE))) {
        rr64::menu_toggle();
        return true;
    }
    if (e.type == SDL_FINGERDOWN || e.type == SDL_FINGERMOTION || e.type == SDL_FINGERUP) {
        std::lock_guard l{ ui };
        touch_seen = true;
        float x = e.tfinger.x * W(), y = e.tfinger.y * H();
        if (e.type == SDL_FINGERDOWN) {
            ImVec2 m = menu_btn(); float r = MENU_R * H() * 1.3f;
            if (!open_flag && (x - m.x) * (x - m.x) + (y - m.y) * (y - m.y) < r * r) { set_menu_open(true); return true; }
            if (!open_flag) fingers.push_back({ e.tfinger.fingerId, x, y, x < W() * 0.4f && y > H() * 0.3f, x, y });
        } else if (e.type == SDL_FINGERMOTION) {
            for (auto& f : fingers) if (f.id == e.tfinger.fingerId) { f.x = x; f.y = y; }
        } else {
            std::erase_if(fingers, [&](const Finger& f) { return f.id == e.tfinger.fingerId; });
        }
        if (open_flag) fingers.clear();
        update_touch_state();
        if (open_flag && imgui_ready) menu_touch(e, x, y);
        return true;
    }
    if (!was_open || rr64::rebinding()) return false;
    std::lock_guard l{ ui };
    if (getenv("RR64_DEBUGUI")) fprintf(stderr, "menu event %x ready %d\n", e.type, imgui_ready);
    if (imgui_ready) { bool used = ImGui_ImplSDL2_ProcessEvent(&e); if (getenv("RR64_DEBUGUI")) fprintf(stderr, " used %d\n", used); }
    // while the menu is up the game gets nothing (controller hot-plug still goes through)
    return e.type != SDL_CONTROLLERDEVICEADDED && e.type != SDL_CONTROLLERDEVICEREMOVED;
}

// Main-thread work the menu asked for (window changes and quitting).
#ifdef __ANDROID__
// Android takes the window surface away while the app is in the background (recent apps, switching
// apps). Told straight away, not through the event queue, so the renderer lets go of it in time and
// makes a new one when the app comes back (otherwise the screen stays black).
static int SDLCALL app_lifecycle(void*, SDL_Event* e) {
    if (e->type == SDL_APP_WILLENTERBACKGROUND || e->type == SDL_APP_DIDENTERBACKGROUND) plume::setAndroidSurfaceLost(true);
    else if (e->type == SDL_APP_DIDENTERFOREGROUND) plume::setAndroidSurfaceLost(false);
    return 1;
}
void rr64::watch_app_lifecycle() { SDL_AddEventWatch(app_lifecycle, nullptr); }
#else
void rr64::watch_app_lifecycle() {}
#endif

void rr64::menu_main_thread() {
    if (fullscreen_dirty.exchange(false) && window)
        SDL_SetWindowFullscreen(window, cur.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    if (quit_req.exchange(false)) ultramodern::quit();
}

// Once per VI from the runtime: write enabled cheat values, like a GameShark does.
void rr64::apply_cheats(uint8_t* rdram) {
    // The game's own "Game resolution" option (0 normal, 1 wide, 2 letterbox, 3 high res) is kept at
    // normal: the app's Widescreen setting gives a true 16:9 picture instead, and the game's wide and
    // other modes don't work with the renderer (black screen or crash, and a sky that doesn't fill the screen).
    if (!rdram || !ultramodern::is_game_started()) return;
    MEM_B(0, (gpr)(int32_t)0x8009CC57) = 0;
    for (size_t i = 0; i < CHEATS.size(); i++) {
        if (!cheat_on[i]) continue;
        for (auto& w : CHEATS[i].writes) {
            gpr a = (gpr)(int32_t)w[0];
            if (w[2] == 1) MEM_B(0, a) = int8_t(w[1]);
            else MEM_H(0, a) = int16_t(w[1]);
        }
    }
}
