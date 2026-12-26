package com.gowpsp.android;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.util.SparseIntArray;
import android.view.MotionEvent;
import android.view.View;
import java.util.Arrays;

final class TouchControlsView extends View {
    static final int CIRCLE = 8192;
    static final int CROSS = 16384;
    private static final int C_BUTTON = 4;
    private static final int C_DPAD = 3;
    private static final int C_LSTICK = 1;
    private static final int C_RSTICK = 2;
    static final int DOWN = 64;
    static final int LEFT = 128;
    static final int LT = 256;
    static final int RIGHT = 32;
    static final int RT = 512;
    static final int SELECT = 1;
    static final int SQUARE = 32768;
    static final int START = 8;
    static final int TRIANGLE = 4096;
    static final int UP = 16;
    private static final int QUICK = 1 << 30;  // o botao do salvamento rapido, que o jogo nao ve
    Runnable quick;
    private final float alpha;
    private Btn[] btns;
    private int buttons;
    private float dcx;
    private float dcy;
    private float dr;
    private final String evadeLabel;
    private final Paint fill;
    private final Paint label;
    private float lcx;
    private float lcy;
    private final Paint line;
    private float lr;
    private float lx;
    private float ly;
    private final SparseIntArray owner;
    private final SparseIntArray ownerBit;
    private float rcx;
    private float rcy;
    private float rr;
    private float rx;
    private float ry;
    private final float scale;
    private int sent;
    private float sentLx;
    private float sentLy;
    private float sentRx;
    private float sentRy;
    private float u;

    private static final class Btn {
        final int bit;
        final int color;
        final String label;
        final RectF r = new RectF();
        final boolean round;

        Btn(int i, String str, int i2, boolean z) {
            this.bit = i;
            this.label = str;
            this.color = i2;
            this.round = z;
        }
    }

    TouchControlsView(Context context, float f, float f2) {
        super(context);
        this.btns = new Btn[]{new Btn(TRIANGLE, "△", -10497099, true), new Btn(CIRCLE, "○", -1546389, true), new Btn(CROSS, "✕", -8410904, true), new Btn(SQUARE, "□", -2061360, true), new Btn(LT, "L", -1, false), new Btn(RT, "R", -1, false), new Btn(1, "SELECT", -1, false), new Btn(START, "START", -1, false)};
        if (BuildConfig.DEBUG) {
            this.btns = Arrays.copyOf(this.btns, this.btns.length + 1);
            this.btns[this.btns.length - 1] = new Btn(QUICK, "SAVE", -1517136, false);
        }
        this.fill = new Paint(1);
        Paint paint = new Paint(1);
        this.line = paint;
        Paint paint2 = new Paint(1);
        this.label = paint2;
        this.owner = new SparseIntArray();
        this.ownerBit = new SparseIntArray();
        this.sent = -1;
        this.sentLx = 9.0f;
        this.alpha = Math.max(0.1f, Math.min(1.0f, f));
        this.scale = f2;
        paint.setStyle(Paint.Style.STROKE);
        paint2.setTextAlign(Paint.Align.CENTER);
        paint2.setFakeBoldText(true);
        setHapticFeedbackEnabled(true);
        this.evadeLabel = context.getString(R.string.evade);
    }

    @Override // android.view.View
    protected void onSizeChanged(int i, int i2, int i3, int i4) {
        float f = i2;
        float f2 = i;
        float fMin = Math.min(f, 0.5f * f2) * 0.11f * this.scale;
        this.u = fMin;
        this.lr = 1.45f * fMin;
        this.lcx = fMin * 2.3f;
        this.lcy = f - (2.1f * fMin);
        this.dr = 1.25f * fMin;
        this.dcx = 2.3f * fMin;
        this.dcy = f - (5.85f * fMin);
        this.rr = fMin * 1.1f;
        this.rcx = f2 - (fMin * 3.2f);
        this.rcy = f - (1.6f * fMin);
        float f3 = f2 - (2.4f * fMin);
        float f4 = f - (4.7f * fMin);
        float f5 = 1.05f * fMin;
        float f6 = fMin * 0.55f;
        set(this.btns[0], f3, f4 - f5, f6);
        set(this.btns[1], f3 + f5, f4, f6);
        set(this.btns[2], f3, f4 + f5, f6);
        set(this.btns[3], f3 - f5, f4, f6);
        RectF rectF = this.btns[4].r;
        float f7 = this.u;
        rectF.set(f7 * 0.4f, f7 * 0.4f, f7 * 3.4f, f7 * 1.4f);
        RectF rectF2 = this.btns[5].r;
        float f8 = this.u;
        rectF2.set(f2 - (3.4f * f8), f8 * 0.4f, f2 - (f8 * 0.4f), f8 * 1.4f);
        RectF rectF3 = this.btns[6].r;
        float f9 = f2 / 2.0f;
        float f10 = this.u;
        rectF3.set(f9 - (f10 * 2.6f), f10 * 0.4f, f9 - (f10 * 0.3f), f10 * 1.1f);
        RectF rectF4 = this.btns[7].r;
        float f11 = this.u;
        rectF4.set((0.3f * f11) + f9, 0.4f * f11, f9 + (2.6f * f11), f11 * 1.1f);
        if (this.btns.length > 8) this.btns[8].r.set(f9 + 2.9f * f11, 0.4f * f11, f9 + 4.7f * f11, f11 * 1.1f);
    }

    private static void set(Btn btn, float f, float f2, float f3) {
        btn.r.set(f - f3, f2 - f3, f + f3, f2 + f3);
    }

    @Override // android.view.View
    protected void onDraw(Canvas canvas) {
        int i = (int) (this.alpha * 255.0f);
        this.line.setStrokeWidth(Math.max(2.0f, this.u * 0.05f));
        stick(canvas, this.lcx, this.lcy, this.lr, this.lx, this.ly, i, null);
        stick(canvas, this.rcx, this.rcy, this.rr, this.rx, this.ry, i, this.evadeLabel);
        float f = this.dr * 0.33f;
        int[] iArr = {UP, RIGHT, DOWN, LEFT};
        int i2 = 0;
        while (true) {
            if (i2 >= 4) {
                break;
            }
            float f2 = i2 == 1 ? 1.0f : i2 == 3 ? -1.0f : 0.0f;
            float f3 = i2 != 0 ? i2 == 2 ? 1.0f : 0.0f : -1.0f;
            float f4 = this.dcx;
            float f5 = this.dr;
            float f6 = f4 + (f2 * f5 * 0.8f);
            float f7 = this.dcy + (f3 * f5 * 0.8f);
            RectF rectF = new RectF(f6 - f, f7 - f, f6 + f, f7 + f);
            boolean z = (this.buttons & iArr[i2]) != 0;
            this.fill.setColor(z ? -1 : -14671840);
            this.fill.setAlpha(z ? i : i / 2);
            float f8 = 0.3f * f;
            canvas.drawRoundRect(rectF, f8, f8, this.fill);
            this.line.setColor(-1);
            this.line.setAlpha(i);
            canvas.drawRoundRect(rectF, f8, f8, this.line);
            i2++;
        }
        for (Btn btn : this.btns) {
            boolean z2 = (this.buttons & btn.bit) != 0;
            this.fill.setColor(z2 ? btn.color : -14671840);
            this.fill.setAlpha(z2 ? i : i / 2);
            this.line.setColor(btn.color);
            this.line.setAlpha(i);
            this.label.setColor(z2 ? -16777216 : btn.color);
            this.label.setAlpha(i);
            if (btn.round) {
                canvas.drawOval(btn.r, this.fill);
                canvas.drawOval(btn.r, this.line);
                this.label.setTextSize(btn.r.height() * 0.5f);
            } else {
                float fHeight = btn.r.height() / 2.0f;
                canvas.drawRoundRect(btn.r, fHeight, fHeight, this.fill);
                canvas.drawRoundRect(btn.r, fHeight, fHeight, this.line);
                this.label.setTextSize(btn.r.height() * (btn.label.length() > 1 ? 0.38f : 0.55f));
            }
            canvas.drawText(btn.label, btn.r.centerX(), btn.r.centerY() - ((this.label.descent() + this.label.ascent()) / 2.0f), this.label);
        }
    }

    private void stick(Canvas canvas, float f, float f2, float f3, float f4, float f5, int i, String str) {
        this.fill.setColor(-14671840);
        this.fill.setAlpha(i / 2);
        canvas.drawCircle(f, f2, f3, this.fill);
        this.line.setColor(-1);
        this.line.setAlpha(i);
        canvas.drawCircle(f, f2, f3, this.line);
        this.fill.setColor(-1517136);
        this.fill.setAlpha(i);
        canvas.drawCircle((f4 * f3 * 0.6f) + f, (f5 * f3 * 0.6f) + f2, 0.42f * f3, this.fill);
        if (str != null) {
            this.label.setColor(-1);
            this.label.setAlpha(i);
            this.label.setTextSize(0.22f * f3);
            canvas.drawText(str, f, (f2 - f3) - (f3 * 0.12f), this.label);
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int action = e.getActionMasked(), at = e.getActionIndex(), id = e.getPointerId(at), gone = -1;
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                int kind = hitKind(e.getX(at), e.getY(at));
                if (kind != 0) {
                    this.owner.put(id, kind);
                    this.ownerBit.put(id, 0);
                    move(id, e.getX(at), e.getY(at), true);
                }
                break;
            }
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); i++) move(e.getPointerId(i), e.getX(i), e.getY(i), false);
                break;
            case MotionEvent.ACTION_CANCEL:
                this.owner.clear();
                this.ownerBit.clear();
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
                this.owner.delete(id);
                this.ownerBit.delete(id);
                gone = id;
                break;
            default:
        }
        recompute(e, gone);
        return true;
    }

    private int hitKind(float f, float f2) {
        if (dist(f, f2, this.lcx, this.lcy) < this.lr * 1.35f) {
            return 1;
        }
        if (dist(f, f2, this.rcx, this.rcy) < this.rr * 1.35f) {
            return C_RSTICK;
        }
        if (dist(f, f2, this.dcx, this.dcy) < this.dr * 1.25f) {
            return C_DPAD;
        }
        if (buttonAt(f, f2) != 0) {
            return C_BUTTON;
        }
        return 0;
    }

    private int buttonAt(float f, float f2) {
        float f3 = Float.MAX_VALUE;
        int i = 0;
        for (Btn btn : this.btns) {
            float f4 = this.u * 0.25f;
            if (f >= btn.r.left - f4 && f <= btn.r.right + f4 && f2 >= btn.r.top - f4 && f2 <= btn.r.bottom + f4) {
                float fDist = dist(f, f2, btn.r.centerX(), btn.r.centerY());
                if (fDist < f3) {
                    i = btn.bit;
                    f3 = fDist;
                }
            }
        }
        return i;
    }

    private void move(int i, float f, float f2, boolean z) {
        int i2;
        int i3 = this.owner.get(i, 0);
        if (i3 == C_BUTTON) {
            int iButtonAt = buttonAt(f, f2);
            if (iButtonAt == 0 || iButtonAt == this.ownerBit.get(i, 0)) {
                return;
            }
            if (iButtonAt == QUICK) {
                if (z && this.quick != null) {
                    performHapticFeedback(1);
                    release();
                    this.quick.run();
                }
                return;
            }
            this.ownerBit.put(i, iButtonAt);
            performHapticFeedback(1);
            return;
        }
        if (i3 != C_DPAD) {
            if (i3 == 1 || i3 == C_RSTICK) {
                float f3 = i3 == 1 ? this.lcx : this.rcx;
                float f4 = i3 == 1 ? this.lcy : this.rcy;
                float f5 = i3 == 1 ? this.lr : this.rr;
                float f6 = (f - f3) / f5;
                float f7 = (f2 - f4) / f5;
                float fHypot = (float) Math.hypot(f6, f7);
                if (fHypot > 1.0f) {
                    f6 /= fHypot;
                    f7 /= fHypot;
                }
                if (i3 == 1) {
                    this.lx = f6;
                    this.ly = f7;
                    return;
                } else {
                    this.rx = f6;
                    this.ry = f7;
                    return;
                }
            }
            return;
        }
        float f8 = f - this.dcx;
        float f9 = this.dr;
        double d = f8 / f9;
        double d2 = (f2 - this.dcy) / f9;
        if (Math.hypot(d, d2) > 0.25d) {
            double degrees = Math.toDegrees(Math.atan2(d2, d));
            i2 = (degrees <= -67.5d || degrees >= 67.5d) ? 0 : RIGHT;
            if (degrees > 22.5d && degrees < 157.5d) {
                i2 |= DOWN;
            }
            if (degrees > 112.5d || degrees < -112.5d) {
                i2 |= LEFT;
            }
            if (degrees > -157.5d && degrees < -22.5d) {
                i2 |= UP;
            }
        } else {
            i2 = 0;
        }
        if (i2 != this.ownerBit.get(i, 0) && i2 != 0) {
            performHapticFeedback(1);
        }
        this.ownerBit.put(i, i2);
    }

    private void recompute(MotionEvent motionEvent, int i) {
        boolean z = false;
        boolean z2 = false;
        int i2 = 0;
        for (int i3 = 0; i3 < this.owner.size(); i3++) {
            int iKeyAt = this.owner.keyAt(i3);
            int iValueAt = this.owner.valueAt(i3);
            if (iKeyAt != i) {
                if (iValueAt == C_BUTTON || iValueAt == C_DPAD) {
                    i2 |= this.ownerBit.get(iKeyAt, 0);
                }
                if (iValueAt == 1) {
                    z = true;
                }
                if (iValueAt == C_RSTICK) {
                    z2 = true;
                }
            }
        }
        if (!z) {
            this.lx = 0.0f;
            this.ly = 0.0f;
        }
        if (!z2) {
            this.rx = 0.0f;
            this.ry = 0.0f;
        }
        this.buttons = i2;
        send();
        invalidate();
    }

    void release() {
        this.owner.clear();
        this.ownerBit.clear();
        this.ry = 0.0f;
        this.rx = 0.0f;
        this.ly = 0.0f;
        this.lx = 0.0f;
        this.buttons = 0;
        send();
        invalidate();
    }

    private void send() {
        int i = this.buttons;
        if (i == this.sent && this.lx == this.sentLx && this.ly == this.sentLy && this.rx == this.sentRx && this.ry == this.sentRy) {
            return;
        }
        this.sent = i;
        float f = this.lx;
        this.sentLx = f;
        float f2 = this.ly;
        this.sentLy = f2;
        float f3 = this.rx;
        this.sentRx = f3;
        float f4 = this.ry;
        this.sentRy = f4;
        try {
            GameActivity.nativeTouch(i, f, f2, f3, f4);
        } catch (UnsatisfiedLinkError unused) {
        }
    }

    private static float dist(float f, float f2, float f3, float f4) {
        return (float) Math.hypot(f - f3, f2 - f4);
    }
}
