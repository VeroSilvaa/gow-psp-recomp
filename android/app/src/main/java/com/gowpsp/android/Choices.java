package com.gowpsp.android;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.SharedPreferences;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.TextView;
import java.util.ArrayList;

/** A janela de configuracoes, a mesma na tela inicial e dentro do jogo (la so com o que muda na hora). */
final class Choices {
    private final Activity a;
    private final SharedPreferences prefs;
    private final LinearLayout box;
    private final ArrayList<Runnable> save = new ArrayList<>();
    private SharedPreferences.Editor edit;

    private Choices(Activity a) {
        this.a = a;
        prefs = Games.prefs(a);
        box = new LinearLayout(a);
        box.setOrientation(LinearLayout.VERTICAL);
        int p = (int) (18 * a.getResources().getDisplayMetrics().density);
        box.setPadding(p, p / 2, p, p / 2);
    }

    static AlertDialog.Builder dialog(Activity a, boolean playing, Runnable saved) {
        Choices c = new Choices(a);
        c.pick(a.getString(R.string.s_res), "resScale", 2, new int[] {1, 2, 3, 4}, new String[] {"1x (480x272)", "2x (960x544)", "3x (1440x816)", "4x (1920x1088)"});
        c.pick(a.getString(R.string.s_fps), "fps", Games.AUTO, new int[] {30, 60, 90, 120, Games.AUTO}, new String[] {"30", "60", "90", "120", a.getString(R.string.fps_auto)});
        c.pick(a.getString(R.string.s_screen), "screen", Games.screen(a), new int[] {0, 1, 2},
                new String[] {a.getString(R.string.screen_original), a.getString(R.string.aspect_wide), a.getString(R.string.screen_stretch)});
        c.check(R.string.s_overlay, "overlay", BuildConfig.DEBUG);
        if (!playing) {
            c.words(a.getString(R.string.s_accel), "accel", "auto", new String[] {"auto", "vulkan", "gles"},
                    new String[] {a.getString(R.string.accel_auto), a.getString(R.string.accel_vulkan), a.getString(R.string.accel_gles)});
            c.pick(a.getString(R.string.s_msaa), "msaa", 0, new int[] {0, 2, 4}, new String[] {a.getString(R.string.off), "2x", "4x"});
            c.words(a.getString(R.string.s_language_gos), "language", Games.language(a), new String[] {"en", "fr", "es"}, new String[] {"English", "Français", "Español"});
            c.check(R.string.s_confirm_circle, "confirmCircle", false);
            c.check(R.string.s_skip_movies, "skipMovies", false);
            c.check(R.string.s_rumble, "rumble", true);
            c.check(R.string.s_hide_pad, "hideWithPad", true);
            c.check(R.string.s_evade, "stickEvade", true);
            c.bar(R.string.s_opacity, "touchOpacity", 55);
            c.bar(R.string.s_size, "touchSize", 50);
            c.action(R.string.update, () -> Updates.check(a));
            c.action(R.string.donate, () -> Donate.show(a));
            TextView version = new TextView(a);
            version.setText(a.getString(R.string.version, BuildConfig.VERSION_NAME));
            c.box.addView(version);
        }
        ScrollView scroll = new ScrollView(a);
        scroll.addView(c.box);
        return new AlertDialog.Builder(a).setTitle(R.string.settings).setView(scroll).setPositiveButton(R.string.save, (d, w) -> {
            c.edit = c.prefs.edit();
            for (Runnable r : c.save) r.run();
            c.edit.apply();
            if (saved != null) saved.run();
        });
    }

    private Spinner spinner(String title, String[] names, int at) {
        TextView t = new TextView(a);
        t.setText(title);
        box.addView(t);
        Spinner s = new Spinner(a);
        s.setAdapter(new ArrayAdapter<>(a, android.R.layout.simple_spinner_dropdown_item, names));
        s.setSelection(at);
        box.addView(s);
        return s;
    }

    private void pick(String title, String key, int usual, int[] values, String[] names) {
        int now = prefs.getInt(key, usual), at = 0;
        for (int i = 0; i < values.length; i++) if (values[i] == now) at = i;
        Spinner s = spinner(title, names, at);
        save.add(() -> edit.putInt(key, values[s.getSelectedItemPosition()]));
    }

    private void words(String title, String key, String usual, String[] values, String[] names) {
        String now = prefs.getString(key, usual);
        int at = 0;
        for (int i = 0; i < values.length; i++) if (values[i].equals(now)) at = i;
        Spinner s = spinner(title, names, at);
        save.add(() -> edit.putString(key, values[s.getSelectedItemPosition()]));
    }

    private void check(int title, String key, boolean usual) {
        CheckBox b = new CheckBox(a);
        b.setText(title);
        b.setChecked(prefs.getBoolean(key, usual));
        box.addView(b);
        save.add(() -> edit.putBoolean(key, b.isChecked()));
    }

    private void action(int title, Runnable what) {
        Button b = new Button(a);
        b.setText(title);
        b.setOnClickListener(v -> what.run());
        box.addView(b);
    }

    private void bar(int title, String key, int usual) {
        TextView t = new TextView(a);
        t.setText(title);
        box.addView(t);
        SeekBar s = new SeekBar(a);
        s.setMax(100);
        s.setProgress(prefs.getInt(key, usual));
        box.addView(s, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        save.add(() -> edit.putInt(key, s.getProgress()));
    }
}
