// Road Rash 64: Recompiled - pause menu (placeholder until the ImGui menu is in).
// Copyright (C) 2026 Muyrec. GPL-3.0-or-later, see COPYING.
#include <fstream>
#include "json/json.hpp"
#include "rr64.h"
static rr64::Settings s;
rr64::Settings& rr64::settings() { return s; }
void rr64::save_settings() {}
void rr64::menu_install_hooks() {}
bool rr64::menu_open() { return false; }
void rr64::menu_toggle() {}
bool rr64::menu_handle_event(const void*) { return false; }
void rr64::apply_cheats(uint8_t*) {}
