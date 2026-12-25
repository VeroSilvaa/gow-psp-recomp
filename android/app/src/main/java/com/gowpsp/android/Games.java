package com.gowpsp.android;

import android.content.Context;
import android.content.SharedPreferences;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;

/** Os dois jogos, as pastas do app e as opcoes guardadas. */
final class Games {
    static final class Game {
        final String key, id, title;
        Game(String key, String id, String title) { this.key = key; this.id = id; this.title = title; }
    }

    static final Game[] ALL = {new Game("coo", "UCUS98653", "Chains of Olympus"), new Game("gos", "UCUS98737", "Ghost of Sparta")};
    static final int AUTO = 0;  // quadros por segundo: "ilimitado", o melhor que o aparelho sustenta

    /** Como a imagem ocupa a tela: 0 original (16:9, com barras), 1 cheia (mostra mais do cenario), 2 cheia esticada. */
    static int screen(Context c) { return prefs(c).getInt("screen", prefs(c).getBoolean("wide", false) ? 1 : 0); }

    private Games() {}

    static Game byKey(String key) {
        for (Game g : ALL) if (g.key.equals(key)) return g;
        return ALL[0];
    }

    static Game byDiscId(String id) {
        for (Game g : ALL) if (g.id.equalsIgnoreCase(id)) return g;
        return null;
    }

    static SharedPreferences prefs(Context c) { return c.getSharedPreferences("settings", Context.MODE_PRIVATE); }

    static File root(Context c) {
        File f = c.getExternalFilesDir(null);
        return f != null ? f : c.getFilesDir();
    }

    static File folder(Context c, String name) {
        File f = new File(root(c), name);
        f.mkdirs();
        return f;
    }

    static boolean bundled(Context c, Game g) {
        return new File(c.getApplicationInfo().nativeLibraryDir, "libmain_" + g.key + ".so").isFile();
    }

    /** A imagem do executavel: copiada do APK a cada versao: o codigo nativo le de um arquivo. */
    static File image(Context c, Game g) throws IOException {
        File out = new File(c.getFilesDir(), g.id + "_" + BuildConfig.VERSION_CODE + ".bin");
        if (out.isFile()) return out;
        File[] old = c.getFilesDir().listFiles((dir, name) -> name.startsWith(g.id));
        if (old != null) for (File f : old) f.delete();
        File tmp = new File(out.getPath() + ".tmp");
        try (InputStream in = c.getAssets().open("games/" + g.id + "/image.bin"); FileOutputStream to = new FileOutputStream(tmp)) {
            byte[] buffer = new byte[65536];
            for (int n; (n = in.read(buffer)) > 0; ) to.write(buffer, 0, n);
        }
        if (!tmp.renameTo(out)) throw new IOException(out.getPath());
        return out;
    }

    static String language(Context c) {
        String set = prefs(c).getString("language", null);
        if (set != null) return set;
        String phone = c.getResources().getConfiguration().getLocales().get(0).getLanguage();
        return phone.equals("fr") || phone.equals("es") ? phone : "en";
    }
}
