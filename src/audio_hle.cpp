// Road Rash 64: Recompiled - plays the game's audio command lists with a built-in implementation of
// the N64 audio microcode, instead of code taken from the ROM. Copyright (C) 2026 Muyrec. GPL-3.0-or-later.
//
// Road Rash 64's audio microcode uses the "naudio" command set; src/hle/ is mupen64plus-rsp-hle's
// implementation of it (GPL-2.0-or-later, see src/hle/LICENSES), used here unchanged apart from the
// glue below.
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include "librecomp/rsp.hpp"
extern "C" {
#include "hle/hle_internal.h"
#include "hle/ucodes.h"
}

static hle_t hle_state;
static unsigned int regs[32];

extern "C" {
void rsp_break(hle_t*, unsigned int setbits) { regs[0] |= setbits | SP_STATUS_BROKE | SP_STATUS_HALT; }
void mp3_task(hle_t*, unsigned int, uint32_t) {}
void HleVerboseMessage(void*, const char*, ...) {}
void HleInfoMessage(void*, const char*, ...) {}
static void print_msg(const char* kind, const char* message, va_list ap) {
    fprintf(stderr, "audio %s: ", kind); vfprintf(stderr, message, ap); fputc('\n', stderr);
}
void HleErrorMessage(void*, const char* message, ...) { va_list ap; va_start(ap, message); print_msg("error", message, ap); va_end(ap); }
void HleWarnMessage(void*, const char* message, ...) {
    static int warnings = 0;
    if (warnings++ >= 20) return;
    va_list ap; va_start(ap, message); print_msg("warning", message, ap); va_end(ap);
}
}

RspExitReason rr64_audio_task(uint8_t* rdram, uint32_t) {
    hle_t& h = hle_state;
    h.dram = rdram;
    h.dmem = dmem;              // holds the OSTask at 0xFC0, set up by the runtime
    h.sp_status = &regs[0];
    regs[0] = 0;
    alist_process_naudio(&h);
    return RspExitReason::Broke;
}
