// Road Rash 64: Recompiled - shared declarations.
// Copyright (C) 2026 Muyrec. GPL-3.0-or-later, see COPYING.
#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include "ultramodern/ultramodern.hpp"
struct SDL_Window;

namespace rr64 {
    std::string live_inputs();   // input.cpp: what the bindings read right now (Controls page)
    void watch_app_lifecycle();   // menu.cpp: Android background/foreground for the renderer
    bool recompile_game(std::string& error);   // live.cpp: builds the game code from the ROM
    // render.cpp
    std::unique_ptr<ultramodern::renderer::RendererContext> create_render_context(uint8_t* rdram, ultramodern::renderer::WindowHandle window, bool developer);

    // input.cpp: controllers, keyboard and touch, mapped to an N64 controller
    enum class Button { A, B, Z, Start, L, R, CUp, CDown, CLeft, CRight, DUp, DDown, DLeft, DRight, StickUp, StickDown, StickLeft, StickRight, Count };
    const char* button_name(Button b);
    void input_init(const std::filesystem::path& config_dir);
    void input_handle_event(const void* sdl_event);         // SDL_Event*
    void poll_input();
    bool get_input(int controller, uint16_t* buttons, float* x, float* y);
    void set_rumble(int controller, bool on);
    ultramodern::input::connected_device_info_t get_device_info(int controller);
    void set_touch_state(uint16_t buttons, float x, float y); // from the touch overlay
    // key setup
    struct Binding { int key = -1; int pad_button = -1; int pad_axis = -1; int axis_dir = 0; };
    Binding get_binding(Button b);
    void start_rebind(Button b);                            // next key or pad button pressed is used
    bool rebinding();
    int rebind_target();                                    // button being changed, or -1
    void reset_bindings();
    void save_bindings();

    // menu.cpp: pause menu, settings, cheats, touch controls (ImGui drawn through RT64)
    void menu_install_hooks();
    void menu_set_window(SDL_Window* window);
    void menu_main_thread();                                // window changes and quit, on the main thread
    bool menu_open();
    void menu_toggle();
    bool menu_handle_event(const void* sdl_event);         // true: used by the menu
    void apply_cheats(uint8_t* rdram);                      // once per frame, from the game thread

    // settings shared between menu and renderer
    struct Settings {
        bool widescreen = true;
        int framerate = 1;          // 0 original, 1 60 fps, 2 match display
        int resolution = 0;         // 0 window, 1 original 240p, 2 2x, 3 3x
        int msaa = 0;
        bool touch_controls = true;
        float touch_opacity = 0.6f;
        float volume = 1.0f;
        bool rumble = true;
        bool fullscreen = false;
        int fb_effects = 0;          // 0 automatic (off on Android), 1 on, 2 off
    };
    Settings& settings();
    void settings_changed();
    void save_settings();
    std::filesystem::path config_dir();
    uint8_t* rdram();                                      // the game's RAM (set when the renderer starts)
    bool framebuffer_effects_on();
#ifdef __ANDROID__
    void crash_reports_start(const std::string& dir);
    void crash_reports_clean_exit(const std::string& dir);
#endif                         // RT64 render-to-RAM, from fb_effects
}
