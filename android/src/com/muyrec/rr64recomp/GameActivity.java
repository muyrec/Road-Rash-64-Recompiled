// Road Rash 64: Recompiled - the game itself, run by SDL (libmain.so).
// Copyright (C) 2026 Muyrec. GPL-3.0-or-later, see COPYING.
package com.muyrec.rr64recomp;

import org.libsdl.app.SDLActivity;

public class GameActivity extends SDLActivity {
    @Override protected String[] getLibraries() { return new String[] { "SDL2", "main" }; }

    // The game runs in its own process (":game" in the manifest). The native game can't be started a
    // second time in the same process, so when Android ends this screen, the process ends with it and
    // the next start is a clean one (before, that crashed with "Android only supports one window").
    @Override protected void onDestroy() {
        super.onDestroy();
        android.os.Process.killProcess(android.os.Process.myPid());
    }
}
