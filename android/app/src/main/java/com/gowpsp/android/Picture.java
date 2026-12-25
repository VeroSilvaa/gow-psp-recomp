package com.gowpsp.android;

import android.graphics.Bitmap;
import android.graphics.BitmapShader;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.drawable.Drawable;

/** Uma imagem que cobre todo o fundo (corta o que sobra), com cantos redondos e um escurecido por cima para o texto. */
final class Picture extends Drawable {
    private final Bitmap picture;
    private final float corner;
    private final int from, to;
    private final boolean across;
    private final Paint image = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG), shade = new Paint(Paint.ANTI_ALIAS_FLAG);

    /** Escurecido de from ate to: da esquerda para a direita (across) ou de cima para baixo. */
    Picture(Bitmap picture, float corner, int from, int to, boolean across) {
        this.picture = picture;
        this.corner = corner;
        this.from = from;
        this.to = to;
        this.across = across;
    }

    @Override
    protected void onBoundsChange(Rect b) {
        float w = picture.getWidth(), h = picture.getHeight(), k = Math.max(b.width() / w, b.height() / h);
        Matrix m = new Matrix();
        m.setScale(k, k);
        m.postTranslate(b.left + (b.width() - w * k) / 2, b.top + (b.height() - h * k) / 2);
        BitmapShader s = new BitmapShader(picture, Shader.TileMode.CLAMP, Shader.TileMode.CLAMP);
        s.setLocalMatrix(m);
        image.setShader(s);
        shade.setShader(new LinearGradient(b.left, b.top, across ? b.right : b.left, across ? b.top : b.bottom, from, to, Shader.TileMode.CLAMP));
    }

    @Override
    public void draw(Canvas c) {
        RectF r = new RectF(getBounds());
        c.drawRoundRect(r, corner, corner, image);
        c.drawRoundRect(r, corner, corner, shade);
    }

    @Override
    public void setAlpha(int alpha) { }

    @Override
    public void setColorFilter(ColorFilter filter) { }

    @Override
    public int getOpacity() { return PixelFormat.TRANSLUCENT; }
}
