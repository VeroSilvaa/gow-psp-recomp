package com.gowpsp.android;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.net.Uri;
import android.util.Log;
import android.widget.Toast;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import org.json.JSONObject;

/** "Procurar atualizacao": pergunta ao GitHub qual e a versao mais nova. So quando o jogador pede; nada do aparelho e enviado. */
final class Updates {
    static final String PAGE = "https://github.com/" + BuildConfig.UPDATE_REPO + "/releases/latest";
    private static final String ASK = "https://api.github.com/repos/" + BuildConfig.UPDATE_REPO + "/releases/latest";

    private Updates() {}

    static void check(Activity a) {
        Toast.makeText(a, R.string.update_checking, Toast.LENGTH_SHORT).show();
        new Thread(() -> {
            String tag = null;
            int code = 0;
            try {
                HttpURLConnection c = (HttpURLConnection) new URL(ASK).openConnection();
                c.setConnectTimeout(8000);
                c.setReadTimeout(8000);
                c.setRequestProperty("Accept", "application/vnd.github+json");
                c.setRequestProperty("User-Agent", "GoW-PSP-Android");
                try {
                    code = c.getResponseCode();
                    if (code == 200) {
                        JSONObject j = new JSONObject(read(c.getInputStream()));
                        tag = j.getString("tag_name");
                    }
                } finally {
                    c.disconnect();
                }
            } catch (Exception e) {
                Log.w("GowUpdate", "no answer: " + e);
                code = 0;
            }
            String newest = tag;
            int got = code;
            a.runOnUiThread(() -> answer(a, got, newest));
        }, "gow update").start();
    }

    private static void answer(Activity a, int code, String newest) {
        if (a.isFinishing() || a.isDestroyed()) return;
        AlertDialog.Builder d = new AlertDialog.Builder(a).setTitle(R.string.update);
        if (newest != null && compare(newest, BuildConfig.VERSION_NAME) > 0)
            d.setMessage(a.getString(R.string.update_found, newest, BuildConfig.VERSION_NAME)).setNegativeButton(R.string.cancel, null)
                    .setPositiveButton(R.string.update_get, (x, w) -> open(a, PAGE));
        else  /* 404: ainda nao ha versao publicada */
            d.setMessage(newest != null || code == 404 ? a.getString(R.string.update_none, BuildConfig.VERSION_NAME) : a.getString(R.string.update_failed))
                    .setPositiveButton(android.R.string.ok, null);
        d.show();
    }

    static void open(Activity a, String link) {
        try {
            a.startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(link)));
        } catch (ActivityNotFoundException e) {
            Toast.makeText(a, link, Toast.LENGTH_LONG).show();
        }
    }

    private static String read(InputStream in) throws Exception {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] b = new byte[8192];
        for (int n; (n = in.read(b)) > 0 && out.size() < 1 << 20;) out.write(b, 0, n);
        return out.toString("UTF-8");
    }

    /** v1.7.10 > 1.7.9; o que vem depois de "-" nao conta. */
    static int compare(String a, String b) {
        String[] x = a.replaceFirst("^[vV]", "").split("-")[0].split("\\."), y = b.replaceFirst("^[vV]", "").split("-")[0].split("\\.");
        for (int i = 0; i < Math.max(x.length, y.length); i++) {
            int d = Integer.compare(i < x.length ? number(x[i]) : 0, i < y.length ? number(y[i]) : 0);
            if (d != 0) return d;
        }
        return 0;
    }

    private static int number(String s) {
        String digits = s.replaceAll("\\D.*", "");
        return digits.isEmpty() || digits.length() > 9 ? 0 : Integer.parseInt(digits);
    }
}
