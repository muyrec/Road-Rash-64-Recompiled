// Road Rash 64: Recompiled - the game itself, run by SDL (libmain.so).
// Copyright (C) 2026 Muyrec. GPL-3.0-or-later, see COPYING.
package com.muyrec.rr64recomp;

import org.libsdl.app.SDLActivity;

public class GameActivity extends SDLActivity {
    @Override protected String[] getLibraries() { return new String[] { "SDL2", "main" }; }
}
