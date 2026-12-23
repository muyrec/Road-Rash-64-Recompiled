// Road Rash 64: Recompiled - entry point: window, audio, game registration.
// Copyright (C) 2026 Muyrec. GPL-3.0-or-later, see COPYING.
#include <cstdio>
#include <cinttypes>
#include <fstream>
#include <vector>
#include <atomic>
#include <mutex>
#if !defined(_WIN32)
#define SDL_MAIN_HANDLED
#endif
#include "SDL.h"
#include "SDL_syswm.h"
#ifdef None
#undef None
#endif
#ifdef Status
#undef Status
#endif
#ifdef __ANDROID__
#include <jni.h>
#include <android/log.h>
#endif
#include "librecomp/game.hpp"
#include "librecomp/rsp.hpp"
#include "ultramodern/ultramodern.hpp"
#include "ultramodern/error_handling.hpp"
#include "rr64.h"
#if !defined(__ANDROID__)
#include <nfd.h>
#endif
#include "recomp.h"

extern "C" recomp_func_t* get_function(int32_t vram);

// The game's boot code (0x80000400): set the stack, clear .bss, call main. On a real N64 main
// never returns; here the boot thread does return once the game threads are running, so the
// original "break" after the call is left out.
static void rr64_entrypoint(uint8_t* rdram, recomp_context* ctx) {
    ctx->r29 = (gpr)(int32_t)0x803FFFF0;
    for (uint32_t a = 0x800A98C0; a < 0x800F8D00; a += 4) MEM_W(0, (gpr)(int32_t)a) = 0;
    get_function((int32_t)0x80009F60)(rdram, ctx);   // mainproc
}

gpr get_entrypoint_address() { return (gpr)(int32_t)0x80000400u; }
const char* get_rom_name() { return ".z64"; }
void rr64_register_overlays();
#ifdef RR64_AUDIO_COMPARE
extern RspUcodeFunc aspMain;
#endif

static SDL_Window* window = nullptr;
static std::filesystem::path cfg_dir, rom_arg;
static const std::u8string GAME_ID = u8"rr64.n64.us";

std::filesystem::path rr64::config_dir() { return cfg_dir; }

// ---------- audio: the game makes 16-bit stereo; SDL plays float ----------
static SDL_AudioDeviceID audio_dev = 0;
static uint32_t in_rate = 22050;
static SDL_AudioStream* stream = nullptr;
static std::mutex audio_mutex;
static constexpr int OUT_RATE = 48000;
// The game only keeps about one frame of sound queued, so any delay on its side (a heavy moment in a
// race) used to empty the queue and make the sound stutter. Playback starts, and restarts after running
// dry, only once this much is queued; the game is told the queue holds that much less, so it keeps
// producing sound exactly as before and the cushion stays.
static constexpr uint32_t CUSHION_MS = 70;
static constexpr uint32_t CUSHION_BYTES = OUT_RATE * 2 * sizeof(float) * CUSHION_MS / 1000;
static bool audio_playing = false;
static uint32_t audio_underruns = 0, audio_in_frames = 0;

static void set_frequency(uint32_t freq) {
    std::lock_guard l{ audio_mutex };
    in_rate = freq ? freq : 22050;
    if (stream) SDL_FreeAudioStream(stream);
    stream = SDL_NewAudioStream(AUDIO_F32, 2, in_rate, AUDIO_F32, 2, OUT_RATE);
}
static void queue_samples(int16_t* data, size_t count) {
    static std::vector<float> buf;
    buf.resize(count);
    float vol = rr64::settings().volume * (0.75f / 32768.0f);
    // RDRAM is word-swapped, so left and right arrive swapped
    for (size_t i = 0; i + 1 < count; i += 2) { buf[i] = data[i + 1] * vol; buf[i + 1] = data[i] * vol; }
    std::lock_guard l{ audio_mutex };
    audio_in_frames += uint32_t(count / 2);
    if (!stream) return;
    SDL_AudioStreamPut(stream, buf.data(), int(count * sizeof(float)));
    int avail = SDL_AudioStreamAvailable(stream);
    if (avail > 0) {
        static std::vector<float> out;
        out.resize(avail / sizeof(float));
        int got = SDL_AudioStreamGet(stream, out.data(), avail);
        uint32_t queued = SDL_GetQueuedAudioSize(audio_dev);
        // ran dry: pause until the cushion has built up again
        if (audio_playing && queued == 0) { SDL_PauseAudioDevice(audio_dev, 1); audio_playing = false; audio_underruns++; }
        // keep latency bounded: drop audio if far more than the cushion is waiting
        if (queued < CUSHION_BYTES + OUT_RATE * 2 * sizeof(float) * 60 / 1000 && got > 0) SDL_QueueAudio(audio_dev, out.data(), got);
        if (!audio_playing && SDL_GetQueuedAudioSize(audio_dev) >= CUSHION_BYTES) { SDL_PauseAudioDevice(audio_dev, 0); audio_playing = true; }
    }
}
static size_t frames_remaining() {
    uint64_t bytes = SDL_GetQueuedAudioSize(audio_dev);
    uint64_t frames = bytes / (2 * sizeof(float)) * in_rate / OUT_RATE;
    uint64_t cushion = uint64_t(in_rate) * CUSHION_MS / 1000;
    frames = frames > cushion ? frames - cushion : 0;
    uint32_t vi = in_rate / 60;
    if (getenv("RR64_AUDIO_LOG")) {
        static uint32_t last = 0, mn = 1u << 30, mx = 0, n = 0; uint32_t ms = uint32_t(bytes * 1000 / (OUT_RATE * 2 * sizeof(float)));
        mn = std::min(mn, ms); mx = std::max(mx, ms); n++;
        if (SDL_GetTicks() - last > 2000) { fprintf(stderr, "audio queued %u-%u ms over %u checks, %u underruns, %.0f%% of real time made\n", mn, mx, n, audio_underruns, audio_in_frames * 100.0 / (in_rate * (SDL_GetTicks() - last) / 1000.0)); audio_underruns = 0; audio_in_frames = 0; last = SDL_GetTicks(); mn = 1u << 30; mx = 0; n = 0; }
    }
    return frames > vi ? frames - vi : 0;
}

// ---------- window ----------
static ultramodern::gfx_callbacks_t::gfx_data_t create_gfx() {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
#ifdef __ANDROID__
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_HAPTIC | SDL_INIT_EVENTS) != 0) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        exit(1);
    }
    return nullptr;
}
static ultramodern::renderer::WindowHandle create_window(ultramodern::gfx_callbacks_t::gfx_data_t) {
    uint32_t flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
#if defined(__ANDROID__)
    flags |= SDL_WINDOW_VULKAN | SDL_WINDOW_FULLSCREEN;
    window = SDL_CreateWindow("Road Rash 64", 0, 0, 0, 0, flags);
#elif defined(_WIN32)
    window = SDL_CreateWindow("Road Rash 64: Recompiled", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 720, flags);
#else
    flags |= SDL_WINDOW_VULKAN;
    window = SDL_CreateWindow("Road Rash 64: Recompiled", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 720, flags);
#endif
    if (!window) { fprintf(stderr, "SDL window: %s\n", SDL_GetError()); exit(1); }
    rr64::menu_set_window(window);
    rr64::watch_app_lifecycle();
#if !defined(__ANDROID__)
    if (rr64::settings().fullscreen) SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN_DESKTOP);
#endif
#ifdef _WIN32
    SDL_SysWMinfo info; SDL_VERSION(&info.version); SDL_GetWindowWMInfo(window, &info);
    return ultramodern::renderer::WindowHandle{ info.info.win.window, GetCurrentThreadId() };
#else
    return window;
#endif
}

static bool started = false;
static void start_game() {
    started = true;
    std::filesystem::path rom = rom_arg;
    bool picked = false;
    if (rom.empty()) rom = cfg_dir / "rom.z64";          // Android: copied here by the setup screen
    recomp::check_all_stored_roms();
#if !defined(__ANDROID__)
    // first start on a PC: ask for the ROM once (the runtime then keeps its own checked copy)
    if (!recomp::is_rom_valid(GAME_ID) && !std::filesystem::exists(rom)) {
        NFD_Init();
        nfdu8filteritem_t filter[1] = { { "N64 ROM", "z64,n64,v64" } };
        nfdu8char_t* path = nullptr;
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Road Rash 64",
            "Choose your Road Rash 64 (USA) ROM file. It is checked and copied once, so you only do this the first time.", window);
        if (NFD_OpenDialogU8(&path, filter, 1, nullptr) == NFD_OKAY) { rom = (const char8_t*)path; picked = true; NFD_FreePathU8(path); }
        NFD_Quit();
    }
#endif
    if (std::filesystem::exists(rom)) {
        auto r = recomp::select_rom(rom, GAME_ID);
        if (r != recomp::RomValidationError::Good) {
            const char* why = r == recomp::RomValidationError::IncorrectVersion ? "That is a different version of Road Rash 64. This needs the USA version."
                            : r == recomp::RomValidationError::IncorrectRom || r == recomp::RomValidationError::NotARom ? "That file is not Road Rash 64 (USA)."
                            : "The ROM file could not be read.";
            std::error_code ec;
            if (rom == cfg_dir / "rom.z64") std::filesystem::remove(rom, ec);   // ask again next time
            ultramodern::error_handling::message_box(why);
            ultramodern::quit();
            return;
        }
        std::error_code ec;
        if (rom == cfg_dir / "rom.z64") std::filesystem::remove(rom, ec);       // the checked copy is kept instead
        recomp::check_all_stored_roms();
    }
    (void)picked;
    if (!recomp::is_rom_valid(GAME_ID)) {
        ultramodern::error_handling::message_box("Road Rash 64 (USA) ROM not found. Start the app again and choose your ROM.");
        ultramodern::quit();
        return;
    }
    recomp::start_game(GAME_ID, "");
}

static void update_gfx(void*) {
    if (!started) start_game();
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) { ultramodern::quit(); return; }
        if (getenv("RR64_FAKETOUCH") && (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP || (e.type == SDL_MOUSEMOTION && e.motion.state))) {
            // test aid: turn the mouse into a finger so touch handling can be tried on a PC
            int w = 1, h = 1; SDL_GetWindowSize(window, &w, &h);
            int mx = e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x, my = e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y;
            SDL_Event f{}; f.type = e.type == SDL_MOUSEBUTTONDOWN ? SDL_FINGERDOWN : e.type == SDL_MOUSEBUTTONUP ? SDL_FINGERUP : SDL_FINGERMOTION;
            f.tfinger.fingerId = 1; f.tfinger.x = float(mx) / w; f.tfinger.y = float(my) / h;
            e = f;
        }
        if (rr64::menu_handle_event(&e)) continue;
        rr64::input_handle_event(&e);
    }
    rr64::menu_main_thread();
}

RspExitReason rr64_audio_task(uint8_t* rdram, uint32_t ucode_addr);   // audio_hle.cpp

#ifdef RR64_AUDIO_COMPARE
// Development aid: runs each audio task with both the microcode recompiled from the ROM (rsp/aspMain.cpp,
// from tools/generate.sh) and the built-in player, and reports where the results differ. The game keeps
// the recompiled microcode's result.
static RspExitReason audio_compare(uint8_t* rdram, uint32_t ucode_addr) {
    // Both run in their own copy of memory that follows the game's memory except where that player has
    // written (the two keep their saved state in different layouts). The game gets the built-in player's
    // results, and the halfwords either player wrote in this task are compared.
    constexpr size_t RAM = 8 << 20, N = RAM / 2;
    static std::vector<int16_t> lw(N), hw(N), lb(N), hb(N); static std::vector<uint8_t> lo(N), ho(N);
    static uint8_t dmem_task[0x1000];
    static int tasks = 0, bad = 0, worst = 0, big = 0;
    int16_t* real = (int16_t*)rdram;
    for (size_t i = 0; i < N; i++) { int16_t v = real[i]; if (!lo[i]) lw[i] = v; if (!ho[i]) hw[i] = v; }
    lb = lw; hb = hw;
    memcpy(dmem_task, dmem, 0x1000);
    RspExitReason r = aspMain((uint8_t*)lw.data(), ucode_addr);
    memcpy(dmem, dmem_task, 0x1000);
    rr64_audio_task((uint8_t*)hw.data(), ucode_addr);
    size_t diff = 0; int maxd = 0; std::string ranges; size_t start = 0, n = 0, last = 0, rmax = 0;
    for (size_t i = 0; i <= N; i++) {
        bool lwr = i < N && lw[i] != lb[i], hwr = i < N && hw[i] != hb[i];
        if (lwr) lo[i] = 1;
        if (hwr) { ho[i] = 1; real[i] = hw[i]; }
        bool d = (lwr || hwr) && lw[i] != hw[i];
        if (d) {
            int dd = std::abs(lw[i] - hw[i]); diff++; maxd = std::max(maxd, dd);
            if (!n || i > last + 8) { if (n) ranges += " " + std::to_string(n) + "@" + std::to_string(start * 2) + "/" + std::to_string(rmax); start = i; n = 0; rmax = 0; }
            n++; last = i; rmax = std::max<size_t>(rmax, dd);
        }
        else if (i == N && n) ranges += " " + std::to_string(n) + "@" + std::to_string(start * 2) + "/" + std::to_string(rmax);
    }
    tasks++; if (diff) bad++;
    if (tasks > 3 && maxd > worst) { worst = maxd; fprintf(stderr, "audio task %d: new worst difference %d:%s\n", tasks, maxd, ranges.substr(0, 300).c_str()); }
    if (maxd > 100 && tasks > 3 && big++ < 1) {
        const OSTask* t = (const OSTask*)&dmem_task[0xFC0];
        uint32_t ptr = (uint32_t)(uintptr_t)t->t.data_ptr & 0xFFFFFF, size = t->t.data_size;
        for (uint32_t i = 0; i < size; i += 8) fprintf(stderr, "  %08x %08x\n", *(uint32_t*)((uint8_t*)lb.data() + ptr + i), *(uint32_t*)((uint8_t*)lb.data() + ptr + i + 4));
    }
    if (tasks % 500 == 0) fprintf(stderr, "audio compare: %d tasks, %d with differences\n", tasks, bad);
    return r;
}
#endif

static RspUcodeFunc* get_rsp_microcode(const OSTask* task) {
#ifdef RR64_AUDIO_COMPARE
    if (task->t.type == M_AUDTASK && getenv("RR64_AUDIO_COMPARE")) return audio_compare;
    if (task->t.type == M_AUDTASK && getenv("RR64_AUDIO_LLE")) return aspMain;
#endif
    if (task->t.type == M_AUDTASK) return rr64_audio_task;
    fprintf(stderr, "Unknown RSP task %" PRIu32 "\n", task->t.type);
    return nullptr;
}

static void message_box(const char* msg) {
    fprintf(stderr, "%s\n", msg);
#ifdef __ANDROID__
    __android_log_print(ANDROID_LOG_ERROR, "RR64", "%s", msg);
#endif
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Road Rash 64", msg, window);
}

static void message_box(const char* msg);
// Runs on the game thread once the ROM is loaded, before the game's own code starts.
static void on_init(uint8_t*, recomp_context*) {
    std::string err;
    if (!rr64::recompile_game(err)) {
        message_box(("Couldn't prepare the game from your ROM: " + err).c_str());
        std::_Exit(1);
    }
}

static void vi_callback() { rr64::apply_cheats(rr64::rdram()); }

#ifdef __ANDROID__
extern "C" int SDL_main(int argc, char** argv) {
#else
int main(int argc, char** argv) {
#endif
    // config folder: next to nothing in the install, so saves survive updates
#if defined(__ANDROID__)
    cfg_dir = SDL_AndroidGetInternalStoragePath();
    rr64::crash_reports_start(cfg_dir.string());
    fprintf(stderr, "Road Rash 64: Recompiled 1.1.6 starting\n");
    if (std::filesystem::exists(cfg_dir / "crashtest")) { std::filesystem::remove(cfg_dir / "crashtest"); fprintf(stderr, "crash test\n"); volatile int* p = nullptr; *p = 1; }
#else
    char* pref = SDL_GetPrefPath("Muyrec", "RR64Recomp");
    cfg_dir = pref ? pref : ".";
    SDL_free(pref);
#endif
    std::filesystem::create_directories(cfg_dir);
    for (int i = 1; i < argc; i++) if (argv[i][0] != '-') rom_arg = argv[i];
    if (const char* r = getenv("RR64_ROM")) rom_arg = r;

#if defined(__ANDROID__)
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");   // Back opens the menu instead of closing the game
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
#endif
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_XBOX, "1");
    SDL_InitSubSystem(SDL_INIT_AUDIO);
    SDL_AudioSpec want{}; want.freq = OUT_RATE; want.format = AUDIO_F32; want.channels = 2; want.samples = getenv("RR64_AUDIO_SAMPLES") ? atoi(getenv("RR64_AUDIO_SAMPLES")) : 512;
    audio_dev = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
    if (!audio_dev) fprintf(stderr, "Audio: %s\n", SDL_GetError());
    // stays paused until the first cushion of sound is queued (queue_samples)
    set_frequency(22050);

    rr64::input_init(cfg_dir);
    recomp::register_config_path(cfg_dir);
    recomp::GameEntry game{};
    game.rom_hash = 0x517F53BCD9D13BF2ULL;
    game.internal_name = "ROAD RASH 64";
    game.display_name = "Road Rash 64";
    game.game_id = GAME_ID;
    game.save_type = recomp::SaveType::None;
    game.is_enabled = true;
    game.entrypoint_address = get_entrypoint_address();
    game.entrypoint = rr64_entrypoint;
    game.on_init_callback = on_init;
    recomp::register_game(game);
    rr64_register_overlays();
    rr64::menu_install_hooks();

    recomp::Configuration cfg{};
    cfg.argc = argc; cfg.argv = argv;
    cfg.project_version = recomp::Version{ 1, 1, 6 };
    cfg.rsp_callbacks = { .get_rsp_microcode = get_rsp_microcode };
    cfg.renderer_callbacks = { .create_render_context = rr64::create_render_context };
    cfg.audio_callbacks = { .queue_samples = queue_samples, .get_frames_remaining = frames_remaining, .set_frequency = set_frequency };
    cfg.input_callbacks = { .poll_input = rr64::poll_input, .get_input = rr64::get_input, .set_rumble = rr64::set_rumble, .get_connected_device_info = rr64::get_device_info };
    cfg.gfx_callbacks = { .create_gfx = create_gfx, .create_window = create_window, .update_gfx = update_gfx };
    cfg.events_callbacks = { .vi_callback = vi_callback };
    cfg.error_handling_callbacks = { .message_box = message_box };
    recomp::start(cfg);
#if defined(__ANDROID__)
    rr64::crash_reports_clean_exit(cfg_dir.string());
#endif
    return 0;
}
