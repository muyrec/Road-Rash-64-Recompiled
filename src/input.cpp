// Road Rash 64: Recompiled - controllers, keyboard and touch, mapped to one N64 controller.
// Copyright (C) 2026 Muyrec. GPL-3.0-or-later, see COPYING.
#include <array>
#include <atomic>
#include <fstream>
#include <mutex>
#include <vector>
#include <cmath>
#include "SDL.h"
#include "json/json.hpp"
#include "rr64.h"

using rr64::Button;
static std::filesystem::path bind_file;
static std::array<rr64::Binding, size_t(Button::Count)> binds;
static std::mutex mtx;
static std::vector<SDL_GameController*> pads;
static std::atomic<int> g_rebind{ -1 };
static std::atomic<uint16_t> touch_buttons{ 0 };
static std::atomic<float> touch_x{ 0 }, touch_y{ 0 };
static uint16_t cur_buttons = 0; static float cur_x = 0, cur_y = 0;

// N64 button bits
enum : uint16_t { N_A = 0x8000, N_B = 0x4000, N_Z = 0x2000, N_START = 0x1000, N_DU = 0x0800, N_DD = 0x0400, N_DL = 0x0200, N_DR = 0x0100,
                  N_L = 0x0020, N_R = 0x0010, N_CU = 0x0008, N_CD = 0x0004, N_CL = 0x0002, N_CR = 0x0001 };
static const uint16_t BITS[] = { N_A, N_B, N_Z, N_START, N_L, N_R, N_CU, N_CD, N_CL, N_CR, N_DU, N_DD, N_DL, N_DR, 0, 0, 0, 0 };
static const char* NAMES[] = { "A", "B", "Z", "Start", "L", "R", "C Up", "C Down", "C Left", "C Right", "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right", "Stick Up", "Stick Down", "Stick Left", "Stick Right" };
const char* rr64::button_name(Button b) { return NAMES[int(b)]; }

// Defaults: Road Rash uses Z (gas), B (brake), A (attack), C buttons, R (look back)
static void defaults() {
    auto k = [](Button b, SDL_Scancode key, int pad, int axis = -1, int dir = 0) { binds[size_t(b)] = { int(key), pad, axis, dir }; };
    k(Button::A, SDL_SCANCODE_X, SDL_CONTROLLER_BUTTON_A);
    k(Button::B, SDL_SCANCODE_C, SDL_CONTROLLER_BUTTON_B);
    k(Button::Z, SDL_SCANCODE_Z, -1, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 1);
    k(Button::Start, SDL_SCANCODE_RETURN, SDL_CONTROLLER_BUTTON_START);
    k(Button::L, SDL_SCANCODE_Q, SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
    k(Button::R, SDL_SCANCODE_E, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
    k(Button::CUp, SDL_SCANCODE_I, -1, SDL_CONTROLLER_AXIS_RIGHTY, -1);
    k(Button::CDown, SDL_SCANCODE_K, -1, SDL_CONTROLLER_AXIS_RIGHTY, 1);
    k(Button::CLeft, SDL_SCANCODE_J, -1, SDL_CONTROLLER_AXIS_RIGHTX, -1);
    k(Button::CRight, SDL_SCANCODE_L, -1, SDL_CONTROLLER_AXIS_RIGHTX, 1);
    k(Button::DUp, SDL_SCANCODE_T, SDL_CONTROLLER_BUTTON_DPAD_UP);
    k(Button::DDown, SDL_SCANCODE_G, SDL_CONTROLLER_BUTTON_DPAD_DOWN);
    k(Button::DLeft, SDL_SCANCODE_F, SDL_CONTROLLER_BUTTON_DPAD_LEFT);
    k(Button::DRight, SDL_SCANCODE_H, SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
    k(Button::StickUp, SDL_SCANCODE_UP, -1, SDL_CONTROLLER_AXIS_LEFTY, -1);
    k(Button::StickDown, SDL_SCANCODE_DOWN, -1, SDL_CONTROLLER_AXIS_LEFTY, 1);
    k(Button::StickLeft, SDL_SCANCODE_LEFT, -1, SDL_CONTROLLER_AXIS_LEFTX, -1);
    k(Button::StickRight, SDL_SCANCODE_RIGHT, -1, SDL_CONTROLLER_AXIS_LEFTX, 1);
}
void rr64::reset_bindings() { std::lock_guard l{ mtx }; defaults(); }
rr64::Binding rr64::get_binding(Button b) { std::lock_guard l{ mtx }; return binds[size_t(b)]; }
void rr64::start_rebind(Button b) { g_rebind = int(b); }
bool rr64::rebinding() { return g_rebind >= 0; }
int rr64::rebind_target() { return g_rebind; }

void rr64::save_bindings() {
    nlohmann::json j = nlohmann::json::array();
    { std::lock_guard l{ mtx }; for (auto& b : binds) j.push_back({ b.key, b.pad_button, b.pad_axis, b.axis_dir }); }
    std::ofstream(bind_file) << j.dump(1);
}
void rr64::input_init(const std::filesystem::path& dir) {
    defaults();
    bind_file = dir / "controls.json";
    try {
        std::ifstream f(bind_file);
        if (f.good()) {
            auto j = nlohmann::json::parse(f);
            for (size_t i = 0; i < binds.size() && i < j.size(); i++) binds[i] = { j[i][0], j[i][1], j[i][2], j[i][3] };
        }
    } catch (...) { defaults(); }
}

static void open_pads() {
    for (auto* p : pads) SDL_GameControllerClose(p);
    pads.clear();
    for (int i = 0; i < SDL_NumJoysticks(); i++) if (SDL_IsGameController(i)) if (auto* p = SDL_GameControllerOpen(i)) pads.push_back(p);
}

void rr64::input_handle_event(const void* ev) {
    const SDL_Event& e = *static_cast<const SDL_Event*>(ev);
    if (e.type == SDL_CONTROLLERDEVICEADDED || e.type == SDL_CONTROLLERDEVICEREMOVED) { std::lock_guard l{ mtx }; open_pads(); return; }
    int t = g_rebind;
    if (t < 0) return;
    std::lock_guard l{ mtx };
    auto& b = binds[size_t(t)];
    if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        if (e.key.keysym.scancode != SDL_SCANCODE_ESCAPE) b.key = e.key.keysym.scancode;
        g_rebind = -1;
    } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        b.pad_button = e.cbutton.button; b.pad_axis = -1; b.axis_dir = 0; g_rebind = -1;
    } else if (e.type == SDL_CONTROLLERAXISMOTION && std::abs(e.caxis.value) > 24000) {
        b.pad_axis = e.caxis.axis; b.axis_dir = e.caxis.value > 0 ? 1 : -1; b.pad_button = -1; g_rebind = -1;
    }
}

void rr64::set_touch_state(uint16_t buttons, float x, float y) { touch_buttons = buttons; touch_x = x; touch_y = y; }

void rr64::poll_input() {
    std::lock_guard l{ mtx };
    if (pads.empty() && SDL_NumJoysticks() > 0) open_pads();
    const uint8_t* keys = SDL_GetKeyboardState(nullptr);
    uint16_t buttons = 0; float sx = 0, sy = 0;
    bool menu = rr64::menu_open() || g_rebind >= 0;
    for (size_t i = 0; i < binds.size() && !menu; i++) {
        const auto& b = binds[i]; float v = 0;
        if (b.key >= 0 && keys[b.key]) v = 1;
        for (auto* p : pads) {
            if (b.pad_button >= 0 && SDL_GameControllerGetButton(p, SDL_GameControllerButton(b.pad_button))) v = 1;
            if (b.pad_axis >= 0) {
                float a = SDL_GameControllerGetAxis(p, SDL_GameControllerAxis(b.pad_axis)) / 32767.0f * b.axis_dir;
                if (a > v) v = a;
            }
        }
        Button btn = Button(i);
        if (btn >= Button::StickUp) {
            if (v < 0.15f) v = 0; // dead zone
            if (btn == Button::StickUp) sy += v; else if (btn == Button::StickDown) sy -= v; else if (btn == Button::StickLeft) sx -= v; else sx += v;
        } else if (v > 0.5f) {
            buttons |= BITS[i];
            // Road Rash 64 ignores the D-pad, so it also moves the stick (menus, steering)
            if (btn == Button::DUp) sy += 1; else if (btn == Button::DDown) sy -= 1;
            else if (btn == Button::DLeft) sx -= 1; else if (btn == Button::DRight) sx += 1;
        }
    }
    if (!menu) {
        buttons |= touch_buttons;
        if (touch_x != 0 || touch_y != 0) { sx = touch_x; sy = touch_y; }
    }
    float len = std::sqrt(sx * sx + sy * sy);
    if (len > 1) { sx /= len; sy /= len; }
    cur_buttons = buttons; cur_x = sx; cur_y = sy;
}

bool rr64::get_input(int controller, uint16_t* buttons, float* x, float* y) {
    if (controller != 0) return false;
    *buttons = cur_buttons; *x = cur_x; *y = cur_y;
    return true;
}
void rr64::set_rumble(int controller, bool on) {
    if (controller != 0) return;
    if (!rr64::settings().rumble) on = false;
    std::lock_guard l{ mtx };
    for (auto* p : pads) SDL_GameControllerRumble(p, on ? 0xC000 : 0, on ? 0xC000 : 0, on ? 1000 : 0);
}
ultramodern::input::connected_device_info_t rr64::get_device_info(int controller) {
    if (controller == 0) return { ultramodern::input::Device::Controller, ultramodern::input::Pak::RumblePak };
    return { ultramodern::input::Device::None, ultramodern::input::Pak::None };
}
