// Road Rash 64: Recompiled - development only: uses the build-time C version of the game code
// (RecompiledFuncs/ from tools/generate.sh) instead of recompiling on the device, to compare speed and
// behaviour. Enabled with -DRR64_BUILDTIME_CODE=ON; never for builds you share.
// Copyright (C) 2026 Muyrec. GPL-3.0-or-later, see COPYING.
#include <string>
#include "librecomp/overlays.hpp"
#include "recomp_overlays.inl"
#include "rr64.h"

void rr64_register_overlays() {
    recomp::overlays::overlay_section_table_data_t sections{ .code_sections = section_table, .num_code_sections = ARRLEN(section_table), .total_num_sections = num_sections };
    recomp::overlays::overlays_by_index_t overlays{ .table = overlay_sections_by_index, .len = ARRLEN(overlay_sections_by_index) };
    recomp::overlays::register_overlays(sections, overlays);
}

bool rr64::recompile_game(std::string&) { fprintf(stderr, "Using the build-time game code\n"); return true; }
