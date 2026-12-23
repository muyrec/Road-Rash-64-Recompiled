// Road Rash 64: Recompiled - turns the game's code into native code on the device, from the
// player's own ROM, when the game starts. Copyright (C) 2026 Muyrec. GPL-3.0-or-later.
//
// The app ships with no game code. src/funcmap.inc only says where each function sits in the ROM;
// here those functions are read from the ROM and recompiled with N64Recomp's live recompiler
// (the same recompiler that produces C at build time, but emitting machine code directly).
#include <chrono>
#include <cstdio>
#include <cstring>
#include <span>
#include <sstream>
#include <string>
#include <memory>
#include <unordered_map>
#include <vector>
#include "recomp.h"
#include "librecomp/game.hpp"
#include "librecomp/overlays.hpp"
#include "librecomp/sections.h"
#include "recompiler/context.h"
#include "recompiler/live_recompiler.h"
#include "rr64.h"

namespace {
struct FuncDef { const char* name; uint32_t vram; uint32_t size; };
#include "funcmap.inc"
}

// Functions the runtime provides in place of the game's own (libultra). The game code calls these directly.
#define RR64_NATIVE_FUNCS(X) \
    X(__osDisableInt) X(__osRestoreInt) X(osAiGetLength) X(osAiGetStatus) X(osAiSetFrequency) X(osAiSetNextBuffer) \
    X(osCartRomInit) X(osContGetReadData) X(osContInit) X(osContStartReadData) X(osCreateMesgQueue) X(osCreatePiManager) \
    X(osCreateThread) X(osCreateViManager) X(osEPiStartDma) X(osGetCount) X(osInitialize) X(osInvalDCache) X(osMotorInit) \
    X(osMotorStart) X(osMotorStop) X(osPfsAllocateFile) X(osPfsDeleteFile) X(osPfsFileState) X(osPfsFindFile) X(osPfsFreeBlocks) \
    X(osPfsInitPak) X(osPfsNumFiles) X(osPfsReadWriteFile) X(osPfsRepairId) X(osPiStartDma) X(osRecvMesg) X(osSendMesg) \
    X(osSetEventMesg) X(osSetIntMask) X(osSetThreadPri) X(osSpTaskLoad) X(osSpTaskStartGo) X(osSpTaskYield) X(osSpTaskYielded) \
    X(osStartThread) X(osViBlack) X(osViSetEvent) X(osViSetMode) X(osViSetSpecialFeatures) X(osViSwapBuffer) \
    X(osVirtualToPhysical) X(osWritebackDCacheAll)

extern "C" {
#define DECL(n) void n##_recomp(uint8_t* rdram, recomp_context* ctx);
RR64_NATIVE_FUNCS(DECL)
#undef DECL
recomp_func_t* get_function(int32_t vram);
void cop0_status_write(recomp_context* ctx, gpr value);
gpr cop0_status_read(recomp_context* ctx);
void switch_error(const char* func, uint32_t vram, uint32_t jtbl);
void do_break(uint32_t vram);
void pause_self(uint8_t* rdram);
}

static const std::unordered_map<std::string, recomp_func_t*> native_funcs{
#define ENTRY(n) { #n "_recomp", n##_recomp },
    RR64_NATIVE_FUNCS(ENTRY)
#undef ENTRY
};

// The section table the runtime uses to map addresses to functions. Function pointers are filled
// in once the code has been generated.
static std::vector<FuncEntry> func_entries;
static SectionTableEntry section_table[1];
static int overlay_sections_by_index[] = { -1 };
static std::unique_ptr<N64Recomp::LiveGeneratorOutput> generated;
static int32_t section_addresses_local[1];

void rr64_register_overlays() {
    func_entries.clear();
    for (const FuncDef& f : rr64_funcs)
        func_entries.push_back(FuncEntry{ .func = nullptr, .offset = f.vram - RR64_TEXT_VRAM, .rom_size = f.size });
    section_table[0] = SectionTableEntry{ .rom_addr = RR64_TEXT_ROM, .ram_addr = RR64_TEXT_VRAM, .size = RR64_TEXT_SIZE,
        .funcs = func_entries.data(), .num_funcs = func_entries.size(), .relocs = nullptr, .num_relocs = 0, .index = 0, .got_ram_addr = std::nullopt };
    recomp::overlays::overlay_section_table_data_t sections{ .code_sections = section_table, .num_code_sections = 1, .total_num_sections = 1 };
    recomp::overlays::overlays_by_index_t overlays{ .table = overlay_sections_by_index, .len = 1 };
    recomp::overlays::register_overlays(sections, overlays);
}

static void stub_func(uint8_t*, recomp_context*) {}

// Builds the recompiler's view of the game from the ROM, the same way N64Recomp does from syms.toml.
static bool build_context(std::span<const uint8_t> rom, N64Recomp::Context& ctx, std::unordered_map<size_t, recomp_func_t*>& natives) {
    ctx.rom.assign(rom.begin(), rom.end());
    N64Recomp::Section& sec = ctx.sections.emplace_back();
    sec.rom_addr = RR64_TEXT_ROM; sec.ram_addr = RR64_TEXT_VRAM; sec.size = RR64_TEXT_SIZE;
    sec.name = ".text"; sec.executable = true; sec.relocatable = false;
    ctx.section_functions.resize(1);
    for (const FuncDef& f : rr64_funcs) {
        size_t index = ctx.functions.size();
        N64Recomp::Function fn{};
        fn.name = f.name; fn.vram = f.vram; fn.rom = f.vram - RR64_TEXT_VRAM + RR64_TEXT_ROM; fn.section_index = 0;
        if (fn.rom + f.size > rom.size()) return false;
        fn.words.resize(f.size / 4);
        memcpy(fn.words.data(), rom.data() + fn.rom, f.size);
        if (N64Recomp::reimplemented_funcs.contains(fn.name)) { fn.name += "_recomp"; fn.reimplemented = true; fn.ignored = true; }
        else if (N64Recomp::ignored_funcs.contains(fn.name)) { fn.name += "_recomp"; fn.ignored = true; }
        else if (N64Recomp::renamed_funcs.contains(fn.name)) { fn.name += "_recomp"; }
        if (fn.ignored) {
            auto it = native_funcs.find(fn.name);
            if (it != native_funcs.end()) natives[index] = it->second;
        }
        sec.function_addrs.push_back(fn.vram);
        ctx.functions_by_name[fn.name] = index;
        ctx.functions_by_vram[fn.vram].push_back(index);
        ctx.section_functions[0].push_back(index);
        ctx.functions.emplace_back(std::move(fn));
    }
    // Stubbed functions (debug output and the like) do nothing. They're given a native empty function
    // rather than recompiled as empty, as the live recompiler doesn't emit a return for a stubbed body.
    for (const char* s : rr64_stubs) {
        auto it = ctx.functions_by_name.find(s);
        if (it == ctx.functions_by_name.end()) return false;
        ctx.functions[it->second].ignored = true;
        natives[it->second] = stub_func;
    }
    return true;
}

bool rr64::recompile_game(std::string& error) {
    auto t0 = std::chrono::steady_clock::now();
    N64Recomp::live_recompiler_init();
    N64Recomp::Context ctx{};
    std::unordered_map<size_t, recomp_func_t*> natives;
    if (!build_context(recomp::get_rom(), ctx, natives)) { error = "The ROM doesn't match the function map."; return false; }

    section_addresses_local[0] = (int32_t)RR64_TEXT_VRAM;
    N64Recomp::LiveGeneratorInputs inputs{
        .base_event_index = 0,
        .cop0_status_write = cop0_status_write,
        .cop0_status_read = cop0_status_read,
        .switch_error = switch_error,
        .do_break = do_break,
        .get_function = get_function,
        .syscall_handler = nullptr,
        .pause_self = pause_self,
        .trigger_event = nullptr,
        .reference_section_addresses = section_addresses_local,
        .local_section_addresses = section_addresses_local,
        .run_hook = nullptr,
        .entry_func_hooks = {},
        .return_func_hooks = {},
        .original_section_indices = {},
        .native_functions = std::move(natives),
    };
    N64Recomp::LiveGenerator generator{ ctx.functions.size(), inputs };
    std::vector<std::vector<uint32_t>> statics(1);
    for (size_t i = 0; i < ctx.functions.size(); i++) {
        const auto& fn = ctx.functions[i];
        if (fn.ignored || fn.words.empty()) continue;
        std::ostringstream dummy;
        if (!N64Recomp::recompile_function_live(generator, ctx, i, dummy, statics, false)) {
            error = "Couldn't recompile " + fn.name + ".";
            return false;
        }
    }
    for (auto& s : statics) if (!s.empty()) { error = "Unexpected static function."; return false; }
    generated = std::make_unique<N64Recomp::LiveGeneratorOutput>(generator.finish());
    if (!generated->good) { error = "Code generation failed."; return false; }

    size_t count = 0;
    for (size_t i = 0; i < ctx.functions.size(); i++) {
        recomp_func_t* f = generated->functions[i];
        if (!f) { auto it = inputs.native_functions.find(i); if (it != inputs.native_functions.end()) f = it->second; }
        func_entries[i].func = f;
        if (f) { recomp::overlays::add_loaded_function((int32_t)ctx.functions[i].vram, f); count++; }
    }
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    fprintf(stderr, "Recompiled %zu functions (%zu KB of native code) in %.0f ms\n", count, generated->code_size / 1024, ms);
    return true;
}
