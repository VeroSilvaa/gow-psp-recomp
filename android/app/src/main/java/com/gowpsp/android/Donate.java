package com.gowpsp.android;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.graphics.drawable.BitmapDrawable;
import android.view.Gravity;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

/** Doacao por Pix: o mesmo QR e o mesmo codigo dos outros projetos do autor. */
final class Donate {
    private static final String CODE = "00020126580014BR.GOV.BCB.PIX01362c7f2bbb-2b6b-4b41-8b5c-b47a222531d65204000053039865802BR5915VERIDIANO SILVA6008REDENCAO62070503***6304DD08";

    private Donate() {}

    static void show(Activity a) {
        float d = a.getResources().getDisplayMetrics().density;
        LinearLayout box = new LinearLayout(a);
        box.setGravity(Gravity.CENTER_VERTICAL);
        box.setPadding((int) (20 * d), (int) (10 * d), (int) (20 * d), 0);
        ImageView qr = new ImageView(a);
        BitmapDrawable picture = (BitmapDrawable) a.getDrawable(R.drawable.pix_qr);
        picture.setFilterBitmap(false);
        qr.setImageDrawable(picture);
        qr.setContentDescription("QR Code Pix");
        box.addView(qr, new LinearLayout.LayoutParams((int) (190 * d), (int) (190 * d)));
        TextView t = new TextView(a);
        t.setText(R.string.donate_text);
        t.setTextSize(15);
        t.setPadding((int) (18 * d), 0, 0, 0);
        box.addView(t, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        ScrollView scroll = new ScrollView(a);
        scroll.addView(box);
        new AlertDialog.Builder(a).setTitle(R.string.donate).setView(scroll).setNegativeButton(R.string.close, null)
                .setPositiveButton(R.string.donate_copy, (x, w) -> {
                    a.getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("Pix", CODE));
                    Toast.makeText(a, R.string.donate_copied, Toast.LENGTH_SHORT).show();
                }).show();
    }
}
