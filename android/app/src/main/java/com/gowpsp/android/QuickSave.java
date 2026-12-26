package com.gowpsp.android;

import android.app.AlertDialog;
import android.graphics.Color;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.text.DateFormat;
import java.util.Date;

/** So na versao com depuracao: a janela do salvamento rapido. O jogo fica parado enquanto ela esta aberta (runtime/rt_state.c). */
final class QuickSave {
    private static final int SLOTS = 3, SAVE = 1, LOAD = 2;
    private final GameActivity game;
    private final Games.Game which;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final TextView[] what = new TextView[SLOTS];
    private final Button[] load = new Button[SLOTS];
    private AlertDialog dialog;
    private boolean busy;

    QuickSave(GameActivity game, Games.Game which) {
        this.game = game;
        this.which = which;
    }

    private File file(int slot) { return new File(Games.folder(game, "saves/" + which.id), "rapido" + (slot + 1) + ".state"); }

    void show() {
        if (dialog != null) return;
        GameActivity.nativePause(true);
        float d = game.getResources().getDisplayMetrics().density;
        LinearLayout rows = new LinearLayout(game);
        rows.setOrientation(LinearLayout.VERTICAL);
        rows.setPadding((int) (20 * d), (int) (8 * d), (int) (20 * d), 0);
        for (int i = 0; i < SLOTS; i++) {
            final int slot = i;
            LinearLayout row = new LinearLayout(game);
            row.setGravity(Gravity.CENTER_VERTICAL);
            what[i] = new TextView(game);
            what[i].setTextColor(Color.WHITE);
            row.addView(what[i], new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
            Button save = new Button(game);
            save.setText(R.string.quick_save);
            save.setOnClickListener(v -> ask(SAVE, slot));
            row.addView(save);
            load[i] = new Button(game);
            load[i].setText(R.string.quick_load);
            load[i].setOnClickListener(v -> ask(LOAD, slot));
            row.addView(load[i]);
            rows.addView(row);
        }
        TextView note = new TextView(game);
        note.setText(R.string.quick_note);
        note.setTextSize(12);
        note.setPadding(0, (int) (8 * d), 0, 0);
        rows.addView(note);
        ScrollView all = new ScrollView(game);
        all.addView(rows);
        refresh();
        dialog = new AlertDialog.Builder(game, android.R.style.Theme_DeviceDefault_Dialog_Alert).setTitle(R.string.quick_title).setView(all)
                .setNegativeButton(R.string.keep_playing, null).create();
        dialog.setOnDismissListener(x -> {
            dialog = null;
            GameActivity.nativePause(false);
        });
        dialog.show();
    }

    private void refresh() {
        for (int i = 0; i < SLOTS; i++) {
            File f = file(i);
            boolean there = f.exists();
            what[i].setText((i + 1) + "  " + (there ? level(f) + "\n     " + DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.MEDIUM).format(new Date(f.lastModified()))
                    : game.getString(R.string.quick_empty)));
            load[i].setEnabled(there);
        }
    }

    /** A fase, no cabecalho do arquivo (Head em rt_state.c). */
    private static String level(File f) {
        byte[] b = new byte[64];
        try (RandomAccessFile r = new RandomAccessFile(f, "r")) {
            r.seek(48);
            r.readFully(b);
        } catch (IOException e) {
            return "?";
        }
        int n = 0;
        while (n < b.length && b[n] != 0) n++;
        return new String(b, 0, n, StandardCharsets.UTF_8);
    }

    private void ask(int what, int slot) {
        if (busy) return;
        busy = true;
        GameActivity.nativeState(what, file(slot).getPath());
        wait(what, slot, 0);
    }

    private void wait(int what, int slot, int tries) {
        int r = GameActivity.nativeStateResult();
        if (r == 0 && tries < 300) {
            ui.postDelayed(() -> wait(what, slot, tries + 1), 50);
            return;
        }
        busy = false;
        int text = r == 1 ? what == SAVE ? R.string.quick_saved : R.string.quick_loaded : r == -1 ? R.string.quick_busy : r == -2 ? R.string.quick_other : R.string.quick_failed;
        Toast.makeText(game, text, Toast.LENGTH_SHORT).show();
        if (r != 1 || dialog == null) return;
        if (what == SAVE) {
            refresh();
            new Thread(() -> LogCopy.state(game, file(slot), which.key + "_rapido" + (slot + 1) + ".state")).start();
        } else dialog.dismiss();
    }
}
