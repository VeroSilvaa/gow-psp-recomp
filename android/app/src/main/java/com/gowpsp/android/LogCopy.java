package com.gowpsp.android;

import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.MediaStore;
import android.util.Log;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/** So na versao com depuracao: copia os registros para Download/GoW-PSP-logs, onde qualquer gerenciador de arquivos ou FTP os le. */
final class LogCopy {
    private static final String PLACE = Environment.DIRECTORY_DOWNLOADS + "/GoW-PSP-logs/";

    private LogCopy() {}

    static void now(Context c) {
        if (!BuildConfig.DEBUG || Build.VERSION.SDK_INT < 29) return;
        File[] files = Games.folder(c, "logs").listFiles();
        if (files == null) return;
        for (File f : files) {
            try {
                copy(c.getContentResolver(), f, f.getName().replace(".log.old", "_anterior.log") + (f.getName().endsWith(".csv") ? "" : ".txt"));
            } catch (IOException | RuntimeException e) {
                Log.w("GowLogs", f.getName() + ": " + e);
            }
        }
    }

    /** Um salvamento rapido, para abrir noutro aparelho com a mesma versao do app. */
    static void state(Context c, File f, String name) {
        if (!BuildConfig.DEBUG || Build.VERSION.SDK_INT < 29) return;
        try {
            copy(c.getContentResolver(), f, name);
        } catch (IOException | RuntimeException e) {
            Log.w("GowLogs", name + ": " + e);
        }
    }

    private static void copy(ContentResolver r, File f, String name) throws IOException {
        Uri all = MediaStore.Downloads.EXTERNAL_CONTENT_URI, to = null;
        try (Cursor q = r.query(all, new String[] {MediaStore.MediaColumns._ID}, MediaStore.MediaColumns.RELATIVE_PATH + "=? AND " + MediaStore.MediaColumns.DISPLAY_NAME + "=?",
                new String[] {PLACE, name}, null)) {
            if (q != null && q.moveToFirst()) to = ContentUris.withAppendedId(all, q.getLong(0));
        }
        if (to == null) {
            ContentValues v = new ContentValues();
            v.put(MediaStore.MediaColumns.DISPLAY_NAME, name);
            v.put(MediaStore.MediaColumns.MIME_TYPE, name.endsWith(".csv") ? "text/csv" : name.endsWith(".txt") ? "text/plain" : "application/octet-stream");
            v.put(MediaStore.MediaColumns.RELATIVE_PATH, PLACE);
            to = r.insert(all, v);
        }
        if (to == null) throw new IOException("MediaStore");
        try (InputStream in = new FileInputStream(f); OutputStream out = r.openOutputStream(to, "wt")) {
            byte[] b = new byte[65536];
            for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
        }
    }
}
