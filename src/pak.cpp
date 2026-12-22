// Road Rash 64: Recompiled - a Controller Pak kept in a file, so Big Game progress can be saved.
// Copyright (C) 2026 Muyrec. GPL-3.0-or-later, see COPYING.
//
// Replaces the runtime's "no pak" osPfs* stubs. The pak behaves like a real 32 KB Controller Pak
// (16 notes, 123 free pages of 256 bytes) and is stored as controller_pak.bin in the config folder.
#include <cstdint>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>
#include "recomp.h"
#include "rr64.h"

namespace {
enum : int32_t { PFS_OK = 0, PFS_ERR_INVALID = 5, PFS_DATA_FULL = 7, PFS_DIR_FULL = 8, PFS_ERR_EXIST = 9 };
constexpr int MAX_FILES = 16, PAGES = 123, PAGE = 256;

struct Note {
    bool used = false;
    uint16_t company = 0;
    uint32_t game = 0;
    uint8_t name[16] = {}, ext[4] = {};
    std::vector<uint8_t> data;
};
Note notes[MAX_FILES];
std::mutex mtx;
bool loaded = false;

std::filesystem::path pak_path() { return rr64::config_dir() / "controller_pak.bin"; }

void load() {
    if (loaded) return;
    loaded = true;
    std::ifstream f(pak_path(), std::ios::binary);
    if (!f) return;
    char magic[8] = {};
    f.read(magic, 8);
    if (memcmp(magic, "RR64PAK1", 8) != 0) return;
    for (auto& n : notes) {
        uint8_t used = 0; uint32_t size = 0;
        f.read((char*)&used, 1); f.read((char*)&n.company, 2); f.read((char*)&n.game, 4);
        f.read((char*)n.name, 16); f.read((char*)n.ext, 4); f.read((char*)&size, 4);
        if (!f || size > PAGES * PAGE) { for (auto& m : notes) m = Note{}; return; }
        n.used = used; n.data.resize(size);
        f.read((char*)n.data.data(), size);
    }
}

void save() {
    auto path = pak_path(), tmp = path; tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write("RR64PAK1", 8);
        for (auto& n : notes) {
            uint8_t used = n.used; uint32_t size = (uint32_t)n.data.size();
            f.write((char*)&used, 1); f.write((char*)&n.company, 2); f.write((char*)&n.game, 4);
            f.write((char*)n.name, 16); f.write((char*)n.ext, 4); f.write((char*)&size, 4);
            f.write((char*)n.data.data(), size);
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
}

int used_pages() {
    int p = 0;
    for (auto& n : notes) if (n.used) p += int((n.data.size() + PAGE - 1) / PAGE);
    return p;
}

// Arguments: a0-a3 in registers, the rest on the stack from sp+0x10 (MIPS o32).
gpr arg(recomp_context* ctx, uint8_t* rdram, int i) {
    switch (i) {
    case 0: return ctx->r4; case 1: return ctx->r5; case 2: return ctx->r6; case 3: return ctx->r7;
    default: return (gpr)(int32_t)MEM_W(0x10 + 4 * (i - 4), ctx->r29);
    }
}
void read_bytes(uint8_t* rdram, gpr addr, uint8_t* out, size_t n) { for (size_t i = 0; i < n; i++) out[i] = MEM_BU((int32_t)i, addr); }
void write_bytes(uint8_t* rdram, gpr addr, const uint8_t* in, size_t n) { for (size_t i = 0; i < n; i++) MEM_B((int32_t)i, addr) = in[i]; }

int find(uint16_t company, uint32_t game, const uint8_t* name, const uint8_t* ext) {
    for (int i = 0; i < MAX_FILES; i++) {
        auto& n = notes[i];
        if (n.used && n.company == company && n.game == game && !memcmp(n.name, name, 16) && !memcmp(n.ext, ext, 4)) return i;
    }
    return -1;
}
} // namespace

extern "C" {

// s32 osPfsInitPak(OSMesgQueue*, OSPfs*, int channel)
void osPfsInitPak_recomp(uint8_t* rdram, recomp_context* ctx) {
    std::lock_guard l{ mtx }; load();
    gpr pfs = ctx->r5;
    if (pfs) MEM_W(0x08, pfs) = (int32_t)ctx->r6;   // OSPfs.channel
    ctx->r2 = PFS_OK;
}

// s32 osPfsRepairId(OSPfs*) and osPfsChecker(OSPfs*)
void osPfsRepairId_recomp(uint8_t* rdram, recomp_context* ctx) { ctx->r2 = PFS_OK; }
void osPfsChecker_recomp(uint8_t* rdram, recomp_context* ctx) { ctx->r2 = PFS_OK; }

// s32 osPfsFreeBlocks(OSPfs*, s32* bytes_not_used)
void osPfsFreeBlocks_recomp(uint8_t* rdram, recomp_context* ctx) {
    std::lock_guard l{ mtx }; load();
    MEM_W(0, ctx->r5) = (PAGES - used_pages()) * PAGE;
    ctx->r2 = PFS_OK;
}

// s32 osPfsNumFiles(OSPfs*, s32* max_files, s32* files_used)
void osPfsNumFiles_recomp(uint8_t* rdram, recomp_context* ctx) {
    std::lock_guard l{ mtx }; load();
    int used = 0; for (auto& n : notes) used += n.used;
    MEM_W(0, ctx->r5) = MAX_FILES;
    MEM_W(0, ctx->r6) = used;
    ctx->r2 = PFS_OK;
}

// s32 osPfsFindFile(OSPfs*, u16 company, u32 game, u8* name, u8* ext, s32* file_no)
void osPfsFindFile_recomp(uint8_t* rdram, recomp_context* ctx) {
    std::lock_guard l{ mtx }; load();
    uint8_t name[16], ext[4];
    read_bytes(rdram, arg(ctx, rdram, 3), name, 16);
    read_bytes(rdram, arg(ctx, rdram, 4), ext, 4);
    int i = find(uint16_t(arg(ctx, rdram, 1)), uint32_t(arg(ctx, rdram, 2)), name, ext);
    if (i < 0) { ctx->r2 = PFS_ERR_INVALID; return; }
    MEM_W(0, arg(ctx, rdram, 5)) = i;
    ctx->r2 = PFS_OK;
}

// s32 osPfsAllocateFile(OSPfs*, u16 company, u32 game, u8* name, u8* ext, int size, s32* file_no)
void osPfsAllocateFile_recomp(uint8_t* rdram, recomp_context* ctx) {
    std::lock_guard l{ mtx }; load();
    uint8_t name[16], ext[4];
    uint16_t company = uint16_t(arg(ctx, rdram, 1)); uint32_t game = uint32_t(arg(ctx, rdram, 2));
    read_bytes(rdram, arg(ctx, rdram, 3), name, 16);
    read_bytes(rdram, arg(ctx, rdram, 4), ext, 4);
    int32_t size = (int32_t)arg(ctx, rdram, 5);
    gpr out = arg(ctx, rdram, 6);
    if (int i = find(company, game, name, ext); i >= 0) { MEM_W(0, out) = i; ctx->r2 = PFS_ERR_EXIST; return; }
    if (size <= 0 || (size + PAGE - 1) / PAGE > PAGES - used_pages()) { ctx->r2 = PFS_DATA_FULL; return; }
    for (int i = 0; i < MAX_FILES; i++) {
        if (notes[i].used) continue;
        Note& n = notes[i]; n = Note{};
        n.used = true; n.company = company; n.game = game;
        memcpy(n.name, name, 16); memcpy(n.ext, ext, 4);
        n.data.assign(((size + PAGE - 1) / PAGE) * PAGE, 0);
        save();
        MEM_W(0, out) = i;
        ctx->r2 = PFS_OK;
        return;
    }
    ctx->r2 = PFS_DIR_FULL;
}

// s32 osPfsDeleteFile(OSPfs*, u16 company, u32 game, u8* name, u8* ext)
void osPfsDeleteFile_recomp(uint8_t* rdram, recomp_context* ctx) {
    std::lock_guard l{ mtx }; load();
    uint8_t name[16], ext[4];
    read_bytes(rdram, arg(ctx, rdram, 3), name, 16);
    read_bytes(rdram, arg(ctx, rdram, 4), ext, 4);
    int i = find(uint16_t(arg(ctx, rdram, 1)), uint32_t(arg(ctx, rdram, 2)), name, ext);
    if (i < 0) { ctx->r2 = PFS_ERR_INVALID; return; }
    notes[i] = Note{};
    save();
    ctx->r2 = PFS_OK;
}

// s32 osPfsReadWriteFile(OSPfs*, s32 file_no, u8 flag, int offset, int size, u8* buffer)
void osPfsReadWriteFile_recomp(uint8_t* rdram, recomp_context* ctx) {
    std::lock_guard l{ mtx }; load();
    int file = (int32_t)arg(ctx, rdram, 1), flag = uint8_t(arg(ctx, rdram, 2));
    int32_t offset = (int32_t)arg(ctx, rdram, 3), size = (int32_t)arg(ctx, rdram, 4);
    gpr buf = arg(ctx, rdram, 5);
    if (file < 0 || file >= MAX_FILES || !notes[file].used || offset < 0 || size < 0 ||
        size_t(offset) + size_t(size) > notes[file].data.size()) { ctx->r2 = PFS_ERR_INVALID; return; }
    Note& n = notes[file];
    if (flag == 1) { read_bytes(rdram, buf, n.data.data() + offset, size); save(); }   // PFS_WRITE
    else write_bytes(rdram, buf, n.data.data() + offset, size);                       // PFS_READ
    ctx->r2 = PFS_OK;
}

// s32 osPfsFileState(OSPfs*, s32 file_no, OSPfsState*)
// OSPfsState: u32 file_size; u32 game_code; u16 company_code; char ext_name[4]; char game_name[16];
void osPfsFileState_recomp(uint8_t* rdram, recomp_context* ctx) {
    std::lock_guard l{ mtx }; load();
    int file = (int32_t)ctx->r5; gpr st = ctx->r6;
    if (file < 0 || file >= MAX_FILES || !notes[file].used) { ctx->r2 = PFS_ERR_INVALID; return; }
    Note& n = notes[file];
    MEM_W(0x00, st) = (int32_t)n.data.size();
    MEM_W(0x04, st) = (int32_t)n.game;
    MEM_H(0x08, st) = (int16_t)n.company;
    write_bytes(rdram, st + 0x0A, n.ext, 4);
    write_bytes(rdram, st + 0x0E, n.name, 16);
    ctx->r2 = PFS_OK;
}

} // extern "C"
