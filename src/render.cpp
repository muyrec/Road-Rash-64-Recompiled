#include <thread>
#include <chrono>
#include <fstream>
#include <filesystem>
// Road Rash 64: Recompiled - RT64 renderer hookup.
// Copyright (C) 2026 Muyrec. GPL-3.0-or-later, see COPYING.
// Follows the approach of Zelda 64: Recompiled's RT64 context (GPL-3.0).
#include <cstring>
#define HLSL_CPU
#include "hle/rt64_application.h"
#ifdef None
#undef None
#endif
#include "ultramodern/ultramodern.hpp"
#include "rr64.h"

static uint8_t DMEM[0x1000], IMEM[0x1000], HEADER[0x40];
static uint32_t MI_INTR_REG, DPC_START_REG, DPC_END_REG, DPC_CURRENT_REG, DPC_STATUS_REG, DPC_CLOCK_REG, DPC_BUFBUSY_REG, DPC_PIPEBUSY_REG, DPC_TMEM_REG;
static void check_interrupts() {}

using RT64::UserConfiguration;
static RT64::Application* current_app = nullptr;
static uint8_t* game_rdram = nullptr;
uint8_t* rr64::rdram() { return game_rdram; }

// The menu's settings, as RT64 options
namespace RT64 { void SetFramebufferSyncEnabled(bool enabled); }   // lib/rt64 render/rt64_native_target.cpp (patched)

static void apply_settings(RT64::Application* app) {
    const rr64::Settings& s = rr64::settings();
    auto& u = app->userConfig;
    switch (s.resolution) {
        case 1: u.resolution = UserConfiguration::Resolution::Original; break;
        case 2: u.resolution = UserConfiguration::Resolution::Manual; u.resolutionMultiplier = 2.0; break;
        case 3: u.resolution = UserConfiguration::Resolution::Manual; u.resolutionMultiplier = 3.0; break;
        case 4: u.resolution = UserConfiguration::Resolution::Manual; u.resolutionMultiplier = 4.0; break;
        default: u.resolution = UserConfiguration::Resolution::WindowIntegerScale; break;
    }
    u.downsampleMultiplier = 1;
    u.antialiasing = s.msaa == 2 ? UserConfiguration::Antialiasing::MSAA4X : s.msaa == 1 ? UserConfiguration::Antialiasing::MSAA2X : UserConfiguration::Antialiasing::None;
    u.aspectRatio = s.widescreen ? UserConfiguration::AspectRatio::Expand : UserConfiguration::AspectRatio::Original;
    u.extAspectRatio = u.aspectRatio;
    u.refreshRate = s.framerate == 0 ? UserConfiguration::RefreshRate::Original : s.framerate == 2 ? UserConfiguration::RefreshRate::Display : UserConfiguration::RefreshRate::Manual;
    u.refreshRateTarget = 60;
    u.displayBuffering = UserConfiguration::DisplayBuffering::Triple;
    u.filtering = UserConfiguration::Filtering::AntiAliasedPixelScaling;
    // Copying finished frames back into the game's RAM crashes Qualcomm's Vulkan driver (Adreno).
    app->emulatorConfig.framebuffer.renderToRAM = rr64::framebuffer_effects_on();
    RT64::SetFramebufferSyncEnabled(rr64::framebuffer_effects_on());
}

class RR64Context : public ultramodern::renderer::RendererContext {
public:
    std::unique_ptr<RT64::Application> app;
    rr64::Settings applied;   // what RT64 was last set up with

    RR64Context(uint8_t* rdram, ultramodern::renderer::WindowHandle window, bool developer) {
        RT64::Application::Core core{};
#if defined(_WIN32)
        core.window = window.window;
#else
        core.window = window;
#endif
        game_rdram = rdram;
        core.checkInterrupts = check_interrupts;
        core.HEADER = HEADER; core.RDRAM = rdram; core.DMEM = DMEM; core.IMEM = IMEM;
        core.MI_INTR_REG = &MI_INTR_REG;
        core.DPC_START_REG = &DPC_START_REG; core.DPC_END_REG = &DPC_END_REG; core.DPC_CURRENT_REG = &DPC_CURRENT_REG; core.DPC_STATUS_REG = &DPC_STATUS_REG;
        core.DPC_CLOCK_REG = &DPC_CLOCK_REG; core.DPC_BUFBUSY_REG = &DPC_BUFBUSY_REG; core.DPC_PIPEBUSY_REG = &DPC_PIPEBUSY_REG; core.DPC_TMEM_REG = &DPC_TMEM_REG;
        auto* vi = ultramodern::renderer::get_vi_regs();
        core.VI_STATUS_REG = &vi->VI_STATUS_REG; core.VI_ORIGIN_REG = &vi->VI_ORIGIN_REG; core.VI_WIDTH_REG = &vi->VI_WIDTH_REG; core.VI_INTR_REG = &vi->VI_INTR_REG;
        core.VI_V_CURRENT_LINE_REG = &vi->VI_V_CURRENT_LINE_REG; core.VI_TIMING_REG = &vi->VI_TIMING_REG; core.VI_V_SYNC_REG = &vi->VI_V_SYNC_REG; core.VI_H_SYNC_REG = &vi->VI_H_SYNC_REG;
        core.VI_LEAP_REG = &vi->VI_LEAP_REG; core.VI_H_START_REG = &vi->VI_H_START_REG; core.VI_V_START_REG = &vi->VI_V_START_REG; core.VI_V_BURST_REG = &vi->VI_V_BURST_REG;
        core.VI_X_SCALE_REG = &vi->VI_X_SCALE_REG; core.VI_Y_SCALE_REG = &vi->VI_Y_SCALE_REG;

        RT64::ApplicationConfiguration appConfig;
        appConfig.useConfigurationFile = false;
        appConfig.detectDataPath = false;
        appConfig.dataPath = rr64::config_dir() / "rt64";   // RT64 otherwise uses $HOME/.rt64 (/data on Android)
        app = std::make_unique<RT64::Application>(core, appConfig);
        apply_settings(app.get());
        applied = rr64::settings();
        app->userConfig.developerMode = developer;
        app->userConfig.graphicsAPI = UserConfiguration::GraphicsAPI::Vulkan;
        app->enhancementConfig.f3dex.forceBranch = false;
        app->enhancementConfig.textureLOD.scale = true;
        app->enhancementConfig.presentation.mode = RT64::EnhancementConfiguration::Presentation::Mode::SkipBuffering;

        uint32_t thread_id = 0;
#ifdef _WIN32
        thread_id = window.thread_id;
#endif
        auto r = app->setup(thread_id);
        switch (r) {
            case RT64::Application::SetupResult::Success: setup_result = ultramodern::renderer::SetupResult::Success; break;
            case RT64::Application::SetupResult::DynamicLibrariesNotFound: setup_result = ultramodern::renderer::SetupResult::DynamicLibrariesNotFound; break;
            case RT64::Application::SetupResult::InvalidGraphicsAPI: setup_result = ultramodern::renderer::SetupResult::InvalidGraphicsAPI; break;
            case RT64::Application::SetupResult::GraphicsAPINotFound: setup_result = ultramodern::renderer::SetupResult::GraphicsAPINotFound; break;
            default: setup_result = ultramodern::renderer::SetupResult::GraphicsDeviceNotFound; break;
        }
        chosen_api = app->chosenGraphicsAPI == UserConfiguration::GraphicsAPI::D3D12 ? ultramodern::renderer::GraphicsApi::D3D12 : ultramodern::renderer::GraphicsApi::Vulkan;
        if (setup_result != ultramodern::renderer::SetupResult::Success) { app = nullptr; return; }
        current_app = app.get();
    }
    ~RR64Context() override { current_app = nullptr; }
    bool valid() override { return app != nullptr; }
    bool update_config(const ultramodern::renderer::GraphicsConfig&, const ultramodern::renderer::GraphicsConfig&) override { return false; }
    void enable_instant_present() override {
        app->enhancementConfig.presentation.mode = RT64::EnhancementConfiguration::Presentation::Mode::PresentEarly;
        app->updateEnhancementConfig();
    }
    void send_dl(const OSTask* task) override {
        if (rr64_settings_dirty.exchange(false)) {
            // Only redo the expensive parts when their own setting changed: dropping framebuffers
            // and rebuilding for MSAA both stall a frame or more (the lag when changing frame rate).
            rr64::Settings& prev = applied;
            const rr64::Settings& now = rr64::settings();
            bool fbs = now.resolution != prev.resolution || now.msaa != prev.msaa || now.widescreen != prev.widescreen;
            bool msaa = now.msaa != prev.msaa;
            bool emu = now.fb_effects != prev.fb_effects;
            apply_settings(app.get());
            app->updateUserConfig(fbs);
            if (emu) app->updateEmulatorConfig();
            if (msaa) app->updateMultisampling();
            prev = now;
        }
        if (getenv("RR64_DUMPDL") && std::filesystem::exists("/tmp/dumpdl")) {
            static int n = 0;
            std::filesystem::path out = "/tmp/dl" + std::to_string(n++);
            std::ofstream f(out, std::ios::binary);
            uint32_t hdr[4] = { (uint32_t)task->t.ucode, (uint32_t)task->t.ucode_data, (uint32_t)task->t.data_ptr, (uint32_t)task->t.data_size };
            f.write((const char*)hdr, sizeof hdr);
            f.write((const char*)app->core.RDRAM, 8 * 1024 * 1024);
            if (n >= 3) std::filesystem::remove("/tmp/dumpdl");
        }
        if (getenv("RR64_STATS")) {
            static int frames = 0; static auto t0 = std::chrono::steady_clock::now();
            frames++; auto t = std::chrono::steady_clock::now();
            { static auto last = t; uint8_t* r = app->core.RDRAM; float dt; uint32_t w = *(uint32_t*)(r + 0x9CBA8); memcpy(&dt, &w, 4);
              uint16_t flag = *(uint16_t*)(r + ((0xA2190) ^ 2));
              static int n = 0; if (++n % 30 == 0) { auto f = [&](uint32_t a) { float v; uint32_t w2 = *(uint32_t*)(r + a); memcpy(&v, &w2, 4); return v; };
                fprintf(stderr, "game dt %.4f real %.4f flag %u parts %.1f %.1f %.1f sum %.1f state %.4f cnt %u\n", dt, std::chrono::duration<double>(t - last).count(), flag, f(0xA2198), f(0xA219C), f(0xA21A0), f(0xA21A4), f(0x9CD78), *(uint32_t*)(r + 0xA249C)); } last = t; }
            if (t - t0 >= std::chrono::seconds(2)) { fprintf(stderr, "game frames/s %.1f\n", frames / std::chrono::duration<double>(t - t0).count()); frames = 0; t0 = t; }
        }
        if (const char* t = getenv("RR64_THROTTLE_MS")) std::this_thread::sleep_for(std::chrono::milliseconds(atoi(t)));
        app->state->rsp->reset();
        app->interpreter->loadUCodeGBI(task->t.ucode & 0x3FFFFFF, task->t.ucode_data & 0x3FFFFFF, true);
        app->processDisplayLists(app->core.RDRAM, task->t.data_ptr & 0x3FFFFFF, 0, true);
    }
    void send_dummy_workload(uint32_t fb_address) override {
        app->state->rsp->reset();
        app->processDisplayLists(app->core.RDRAM, 0, 0, true);
    }
    void update_screen() override {
        // while the menu is up the game is paused: keep re-presenting the last frame so the menu redraws
        app->state->debuggerInspector.paused = rr64::menu_open();
        app->updateScreen();
    }
    void shutdown() override { if (app) app->end(); }
    uint32_t get_display_framerate() const override { return app->presentQueue->ext.sharedResources->swapChainRate; }
    float get_resolution_scale() const override {
        if (app->userConfig.resolution == UserConfiguration::Resolution::Manual) return float(app->userConfig.resolutionMultiplier);
        if (app->userConfig.resolution == UserConfiguration::Resolution::Original) return 1.0f;
        uint32_t h = app->sharedQueueResources->swapChainHeight;
        return h ? std::max(float((h + 239) / 240), 1.0f) : 1.0f;
    }
    static std::atomic<bool> rr64_settings_dirty;
};
std::atomic<bool> RR64Context::rr64_settings_dirty{ false };

void rr64::settings_changed() { RR64Context::rr64_settings_dirty = true; save_settings(); }

std::unique_ptr<ultramodern::renderer::RendererContext> rr64::create_render_context(uint8_t* rdram, ultramodern::renderer::WindowHandle window, bool developer) {
    return std::make_unique<RR64Context>(rdram, window, developer);
}
