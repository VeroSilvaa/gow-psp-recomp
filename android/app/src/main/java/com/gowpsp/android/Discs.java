package com.gowpsp.android;

import android.content.Context;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;
import java.util.Locale;

/** Acha as ISOs na pasta escolhida (e na pasta do app) e reconhece o jogo de cada uma. O jogo le a ISO direto, sem copia. */
final class Discs {
    private static final int SECTOR = 2048;

    private Discs() {}

    /** Guarda a ISO de cada jogo nas opcoes ("iso_coo", "iso_gos") e conta o que achou, uma linha por arquivo. */
    static String scan(Context c, Uri tree) {
        StringBuilder found = new StringBuilder();
        File[] own = Games.root(c).listFiles((dir, name) -> name.toLowerCase(Locale.ROOT).endsWith(".iso"));
        if (own != null) for (File f : own) check(c, Uri.fromFile(f), f.getName(), found);
        if (tree != null) {
            try {
                walk(c, tree, DocumentsContract.getTreeDocumentId(tree), 0, found);
            } catch (RuntimeException e) {
                found.append(c.getString(R.string.folder_error, String.valueOf(e.getMessage()))).append('\n');
            }
        }
        return found.toString().trim();
    }

    private static void walk(Context c, Uri tree, String folder, int depth, StringBuilder found) {
        String[] columns = {DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME, DocumentsContract.Document.COLUMN_MIME_TYPE};
        try (Cursor q = c.getContentResolver().query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, folder), columns, null, null, null)) {
            while (q != null && q.moveToNext()) {
                String id = q.getString(0), name = q.getString(1);
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(q.getString(2))) {
                    if (depth < 1) walk(c, tree, id, depth + 1, found);
                } else if (name != null && name.toLowerCase(Locale.ROOT).endsWith(".iso")) {
                    check(c, DocumentsContract.buildDocumentUriUsingTree(tree, id), name, found);
                }
            }
        }
    }

    private static void check(Context c, Uri iso, String name, StringBuilder found) {
        try (ParcelFileDescriptor fd = open(c, iso); FileInputStream in = new FileInputStream(fd.getFileDescriptor())) {
            String id = discId(in.getChannel());
            Games.Game game = Games.byDiscId(id);
            if (game == null) {
                found.append(c.getString(R.string.disc_unsupported, name, id)).append('\n');
                return;
            }
            Games.prefs(c).edit().putString("iso_" + game.key, iso.toString()).apply();
            found.append(c.getString(R.string.disc_found, name, game.title, id)).append('\n');
        } catch (IOException | RuntimeException e) {
            found.append(name).append(": ").append(e.getMessage()).append('\n');
        }
    }

    static ParcelFileDescriptor open(Context c, Uri iso) throws IOException {
        ParcelFileDescriptor fd = "file".equals(iso.getScheme())
                ? ParcelFileDescriptor.open(new File(iso.getPath()), ParcelFileDescriptor.MODE_READ_ONLY)
                : c.getContentResolver().openFileDescriptor(iso, "r");
        if (fd == null) throw new IOException(iso.toString());
        return fd;
    }

    /** A ISO guardada de um jogo, se ainda abre; null: nao ha. */
    static ParcelFileDescriptor openFor(Context c, Games.Game game) {
        String saved = Games.prefs(c).getString("iso_" + game.key, null);
        if (saved == null) return null;
        try {
            return open(c, Uri.parse(saved));
        } catch (IOException | RuntimeException e) {
            return null;
        }
    }

    /** O codigo do disco: os 10 primeiros caracteres de UMD_DATA.BIN, na raiz da ISO 9660 ("UCUS-98653"). */
    static String discId(FileChannel ch) throws IOException {
        int[] file = find(ch, root(ch), "UMD_DATA.BIN");
        if (file == null) return "?";
        byte[] id = new byte[10];
        read(ch, file[0], SECTOR).get(id);
        return new String(id, StandardCharsets.US_ASCII).replace("-", "");
    }

    /** O plano de fundo que a propria ISO traz (PSP_GAME/PIC1.PNG, o que o PSP mostra no menu), reduzido e guardado no app; null: nao tem. */
    static Bitmap art(Context c, Games.Game game) {
        String iso = Games.prefs(c).getString("iso_" + game.key, null);
        File kept = new File(c.getFilesDir(), "art_" + game.key + ".jpg");
        if (iso != null && iso.equals(Games.prefs(c).getString("art_" + game.key, null))) {
            Bitmap b = BitmapFactory.decodeFile(kept.getPath());
            if (b != null) return b;
        }
        try (ParcelFileDescriptor fd = openFor(c, game)) {
            if (fd == null) return null;
            FileChannel ch = new FileInputStream(fd.getFileDescriptor()).getChannel();
            int[] folder = find(ch, root(ch), "PSP_GAME"), file = folder == null ? null : find(ch, folder, "PIC1.PNG");
            if (file == null || file[1] <= 0 || file[1] > 32 << 20) return null;
            byte[] png = read(ch, file[0], file[1]).array();
            BitmapFactory.Options o = new BitmapFactory.Options();
            o.inJustDecodeBounds = true;
            BitmapFactory.decodeByteArray(png, 0, png.length, o);
            o.inJustDecodeBounds = false;
            for (o.inSampleSize = 1; o.outWidth / (o.inSampleSize * 2) >= 960; ) o.inSampleSize *= 2;
            Bitmap b = BitmapFactory.decodeByteArray(png, 0, png.length, o);
            if (b == null) return null;
            try (FileOutputStream out = new FileOutputStream(kept)) {
                if (b.compress(Bitmap.CompressFormat.JPEG, 92, out)) Games.prefs(c).edit().putString("art_" + game.key, iso).apply();
            }
            return b;
        } catch (IOException | RuntimeException e) {
            return null;
        }
    }

    /** {setor, bytes} da pasta raiz */
    private static int[] root(FileChannel ch) throws IOException {
        ByteBuffer volume = read(ch, 16, SECTOR);
        if (volume.get(1) != 'C' || volume.get(2) != 'D' || volume.get(3) != '0') throw new IOException("ISO 9660?");
        return new int[] {volume.getInt(156 + 2), volume.getInt(156 + 10)};
    }

    /** {setor, bytes} do arquivo ou pasta de nome dado dentro de uma pasta; null: nao ha */
    private static int[] find(FileChannel ch, int[] folder, String wanted) throws IOException {
        ByteBuffer dir = read(ch, folder[0], Math.min(folder[1], 64 * SECTOR));
        for (int at = 0; at + 33 < dir.capacity(); ) {
            int length = dir.get(at) & 255;
            if (length == 0) {
                at = (at / SECTOR + 1) * SECTOR;
                continue;
            }
            byte[] name = new byte[dir.get(at + 32) & 255];
            for (int i = 0; i < name.length; i++) name[i] = dir.get(at + 33 + i);
            if (new String(name, StandardCharsets.US_ASCII).split(";")[0].equalsIgnoreCase(wanted)) return new int[] {dir.getInt(at + 2), dir.getInt(at + 10)};
            at += length;
        }
        return null;
    }

    private static ByteBuffer read(FileChannel ch, long sector, int bytes) throws IOException {
        ByteBuffer b = ByteBuffer.allocate(bytes).order(java.nio.ByteOrder.LITTLE_ENDIAN);
        while (b.hasRemaining() && ch.read(b, sector * SECTOR + b.position()) > 0) { }
        b.clear();
        return b;
    }
}
