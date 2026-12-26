package com.gowpsp.android;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.IOException;

/** Tela inicial: escolher a pasta das ISOs, as configuracoes e o jogo. */
public class LauncherActivity extends Activity implements Controllers.Listener {
    private static final int CARD = 0xE0231C1C, DIM = 0xFFC9C0B4, GOLD = 0xFFE8D9B0, RED = 0xFF8E1B1B;
    private TextView folder, pad;
    private Controllers controllers;
    private LinearLayout cards;
    private Button pick;
    private boolean all;  // as duas ISOs achadas: nada mais a escolher nem a avisar

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(24), dp(20), dp(24), dp(20));
        TextView title = text(page, "God of War PSP", 26, GOLD);
        title.setTypeface(Typeface.SERIF, Typeface.BOLD);
        text(page, getString(R.string.subtitle), 13, DIM);
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(0, dp(14), 0, dp(6));
        page.addView(row);
        pick = button(row, R.string.pick_folder, true);
        pick.setOnClickListener(v -> pickFolder());
        button(row, R.string.settings, false).setOnClickListener(v -> {
            AlertDialog.Builder d = Choices.dialog(this, false, null).setNegativeButton(R.string.cancel, null);
            if (all) d.setNeutralButton(R.string.pick_folder, (x, w) -> pickFolder());
            d.show();
        });
        pad = text(page, "", 13, DIM);
        folder = text(page, "", 13, DIM);
        cards = new LinearLayout(this);
        cards.setPadding(0, dp(12), 0, 0);
        page.addView(cards);
        text(page, getString(R.string.saves_note, Games.folder(this, "saves").getPath()), 12, DIM).setPadding(0, dp(16), 0, 0);
        ScrollView scroll = new ScrollView(this);
        /* "Pandemonium", John Martin, 1841 (Louvre), dominio publico; copia da Wikimedia Commons */
        getWindow().setBackgroundDrawable(new Picture(BitmapFactory.decodeResource(getResources(), R.drawable.wallpaper), 0, 0xB0100808, 0x50100808, false));
        scroll.setFitsSystemWindows(true);
        scroll.addView(page);
        setContentView(scroll);
        controllers = new Controllers(this, this);
        scan();
    }

    /** Tela cheia: a tela inicial tambem usa a tela toda, sem as barras do sistema. */
    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus) getWindow().getDecorView().setSystemUiVisibility(Games.screen(this) == 0 ? 0 : View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }

    @Override
    protected void onStart() {
        super.onStart();
        controllers.start();
        showPad();
        if (BuildConfig.DEBUG) new Thread(() -> LogCopy.now(this)).start();
    }

    @Override
    protected void onStop() {
        controllers.stop();
        super.onStop();
    }

    @Override
    public void onController(String name, boolean connected) { showPad(); }

    private void pickFolder() { startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), 1); }

    private void showPad() {
        pad.setVisibility(all && !controllers.any() ? View.GONE : View.VISIBLE);
        pad.setText(controllers.any() ? getString(R.string.pad_on, controllers.name()) : getString(R.string.pad_none));
        focusPlay();
    }

    /** Com um controle, o botao Jogar ja fica escolhido: basta apertar A. */
    private void focusPlay() {
        View play = cards.findViewWithTag("play");
        if (play != null && controllers.any()) play.requestFocus();
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        Uri tree = data.getData();
        getContentResolver().takePersistableUriPermission(tree, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        Games.prefs(this).edit().putString("isoTree", tree.toString()).apply();
        scan();
    }

    private void scan() {
        folder.setText(R.string.searching);
        String saved = Games.prefs(this).getString("isoTree", null);
        new Thread(() -> {
            String found = Discs.scan(this, saved == null ? null : Uri.parse(saved));
            boolean[] ready = new boolean[Games.ALL.length];
            Bitmap[] art = new Bitmap[ready.length];
            for (int i = 0; i < ready.length; i++) {
                try (ParcelFileDescriptor fd = Discs.openFor(this, Games.ALL[i])) {
                    ready[i] = fd != null;
                } catch (IOException ignored) {
                }
                if (ready[i]) art[i] = Discs.art(this, Games.ALL[i]);
            }
            runOnUiThread(() -> {
                folder.setText(found);
                show(ready, art);
            });
        }).start();
    }

    private void show(boolean[] ready, Bitmap[] art) {
        cards.removeAllViews();
        all = true;
        for (boolean one : ready) all &= one;
        pick.setVisibility(all ? View.GONE : View.VISIBLE);
        folder.setVisibility(all ? View.GONE : View.VISIBLE);
        showPad();
        for (int i = 0; i < ready.length; i++) {
            Games.Game game = Games.ALL[i];
            LinearLayout card = new LinearLayout(this);
            card.setOrientation(LinearLayout.VERTICAL);
            card.setPadding(dp(16), dp(14), dp(16), dp(14));
            card.setBackground(art[i] == null ? shape(CARD) : new Picture(art[i], dp(10), 0xD0100A0A, 0x20100A0A, true));
            card.setMinimumHeight(dp(190));
            LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1);
            place.rightMargin = dp(12);
            cards.addView(card, place);
            text(card, game.title, 20, GOLD).setTypeface(Typeface.SERIF, Typeface.BOLD);
            text(card, game.id, 12, DIM);
            boolean bundled = Games.bundled(this, game);
            text(card, getString(!bundled ? R.string.status_not_bundled : ready[i] ? R.string.iso_ready : R.string.status_not_installed), 14, 0xFFFFFFFF)
                    .setPadding(0, dp(8), 0, dp(8));
            if (bundled && ready[i]) {
                Button play = button(card, R.string.play, true);
                play.setTag("play");
                play.setOnClickListener(v -> startActivity(new Intent(this, GameActivity.class).putExtra("game", game.key)));
            }
        }
        focusPlay();
    }

    private int dp(int v) { return Math.round(v * getResources().getDisplayMetrics().density); }

    private GradientDrawable shape(int color) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(color);
        d.setCornerRadius(dp(10));
        return d;
    }

    private TextView text(LinearLayout in, String s, int size, int color) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(size);
        t.setTextColor(color);
        in.addView(t);
        return t;
    }

    private Button button(LinearLayout in, int s, boolean strong) {
        Button b = new Button(this);
        b.setText(s);
        b.setAllCaps(false);
        b.setTextColor(0xFFFFFFFF);
        b.setPadding(dp(18), 0, dp(18), 0);
        GradientDrawable chosen = shape(strong ? RED : 0xFF3A3030);
        chosen.setStroke(dp(3), GOLD);
        StateListDrawable look = new StateListDrawable();
        look.addState(new int[] {android.R.attr.state_focused}, chosen);
        look.addState(new int[0], shape(strong ? RED : 0xFF3A3030));
        b.setBackground(look);
        LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        place.rightMargin = dp(10);
        in.addView(b, place);
        return b;
    }
}
