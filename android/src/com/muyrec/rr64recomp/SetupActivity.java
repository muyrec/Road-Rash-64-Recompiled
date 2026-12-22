// Road Rash 64: Recompiled - first start: ask for the player's own ROM, then run the game.
// Copyright (C) 2026 Muyrec. GPL-3.0-or-later, see COPYING.
package com.muyrec.rr64recomp;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

public class SetupActivity extends Activity {
    private static final int PICK_ROM = 1;
    private TextView status;

    // The game keeps its own checked copy of the ROM here once it has run once.
    private boolean haveRom() {
        File dir = getFilesDir();
        return new File(dir, "rr64.n64.us.z64").exists() || new File(dir, "rom.z64").exists();
    }

    private void startGame() {
        startActivity(new Intent(this, GameActivity.class));
        finish();
    }

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        if (haveRom()) { startGame(); return; }
        float d = getResources().getDisplayMetrics().density;
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setGravity(Gravity.CENTER);
        box.setBackgroundColor(Color.rgb(20, 14, 10));
        int pad = (int)(32 * d);
        box.setPadding(pad, pad, pad, pad);

        TextView title = new TextView(this);
        title.setText("ROAD RASH 64");
        title.setTextColor(Color.rgb(255, 190, 50));
        title.setTextSize(34);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setGravity(Gravity.CENTER);
        box.addView(title);

        TextView info = new TextView(this);
        info.setText("This app runs your own copy of Road Rash 64.\nChoose your Road Rash 64 (USA) ROM file (.z64, .n64 or .v64). It is copied into the app once.");
        info.setTextColor(Color.rgb(240, 228, 210));
        info.setTextSize(17);
        info.setGravity(Gravity.CENTER);
        info.setPadding(0, (int)(16 * d), 0, (int)(24 * d));
        box.addView(info);

        Button pick = new Button(this);
        pick.setText("CHOOSE ROM");
        pick.setTextSize(20);
        pick.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                i.addCategory(Intent.CATEGORY_OPENABLE);
                i.setType("*/*");
                startActivityForResult(i, PICK_ROM);
            }
        });
        box.addView(pick);

        status = new TextView(this);
        status.setTextColor(Color.rgb(255, 120, 90));
        status.setTextSize(16);
        status.setGravity(Gravity.CENTER);
        status.setPadding(0, (int)(16 * d), 0, 0);
        box.addView(status);
        setContentView(box);
        pick.requestFocus();
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK_ROM || result != RESULT_OK || data == null || data.getData() == null) return;
        Uri uri = data.getData();
        File out = new File(getFilesDir(), "rom.z64");
        try (InputStream in = getContentResolver().openInputStream(uri); OutputStream os = new FileOutputStream(out)) {
            byte[] buf = new byte[1 << 16];
            long total = 0;
            int n;
            byte[] head = new byte[64];
            int headLen = 0;
            while ((n = in.read(buf)) > 0) {
                if (headLen < 64) { int k = Math.min(64 - headLen, n); System.arraycopy(buf, 0, head, headLen, k); headLen += k; }
                os.write(buf, 0, n);
                total += n;
                if (total > 64L * 1024 * 1024) throw new Exception("too big");
            }
            if (!looksLikeRoadRash(head, headLen)) {
                out.delete();
                status.setText("That file is not Road Rash 64. Choose the USA version.");
                return;
            }
        } catch (Exception e) {
            out.delete();
            status.setText("Could not read that file.");
            return;
        }
        startGame();
    }

    // Internal name at 0x20, in any of the three N64 byte orders. The game checks the exact version itself.
    private static boolean looksLikeRoadRash(byte[] h, int len) {
        if (len < 0x30) return false;
        byte[] b = h.clone();
        int magic = ((b[0] & 0xFF) << 24) | ((b[1] & 0xFF) << 16) | ((b[2] & 0xFF) << 8) | (b[3] & 0xFF);
        if (magic == 0x37804012) { for (int i = 0; i + 1 < len; i += 2) { byte t = b[i]; b[i] = b[i + 1]; b[i + 1] = t; } }
        else if (magic == 0x40123780) { for (int i = 0; i + 3 < len; i += 4) { byte t = b[i]; b[i] = b[i + 3]; b[i + 3] = t; t = b[i + 1]; b[i + 1] = b[i + 2]; b[i + 2] = t; } }
        else if (magic != 0x80371240) return false;
        String name = new String(b, 0x20, 12, java.nio.charset.StandardCharsets.US_ASCII);
        return name.equals("ROAD RASH 64");
    }
}
