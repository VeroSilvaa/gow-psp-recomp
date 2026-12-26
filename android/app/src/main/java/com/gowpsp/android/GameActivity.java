package com.gowpsp.android;

import android.app.AlertDialog;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.content.pm.ActivityInfo;
import android.graphics.Color;
import android.graphics.Typeface;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Debug;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.os.PowerManager;
import android.util.DisplayMetrics;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Collections;
import org.libsdl.app.SDLActivity;

/**
 * O jogo. O SDL cuida da janela, do som e dos controles; o codigo nativo comeca em runtime/rt_android.c.
 * Extras: "game" = coo ou gos; "args" = opcoes a mais do programa, separadas por "|" (testes pelo adb).
 */
public class GameActivity extends SDLActivity implements Controllers.Listener {
    static native void nativeTouch(int buttons, float lx, float ly, float rx, float ry);
    static native int nativeRenderer();
    static native String nativePerfText();
    static native void nativeVideo(int scale, int fps, int screen);
    static native void nativeState(int what, String path);
    static native int nativeStateResult();
    static native void nativePause(boolean on);
    static native void nativeDevice(int graphicsKb, int thermal, int batteryDecidegrees);

    private final Handler ui = new Handler(Looper.getMainLooper());
    private Games.Game game;
    private TouchControlsView touch;
    private Controllers controllers;
    private TextView perf;
    private HandlerThread measureThread;
    private Handler measure;
    private boolean wantVulkan, toldRenderer;

    private Games.Game game() {
        if (game == null) game = Games.byKey(String.valueOf(getIntent().getStringExtra("game")));
        return game;
    }

    @Override
    protected String[] getLibraries() { return new String[] {"SDL3", "main_" + game().key}; }

    @Override
    protected String[] getArguments() {
        SharedPreferences p = Games.prefs(this);
        Games.Game g = game();
        File logs = BuildConfig.DEBUG ? Games.folder(this, "logs") : null;  // a versao publicada nao grava registros
        ArrayList<String> a = new ArrayList<>();
        a.add(logs == null ? "" : new File(logs, g.key + ".log").getPath());
        a.add(logs == null ? "" : new File(logs, g.key + "_desempenho.csv").getPath());
        ParcelFileDescriptor iso = Discs.openFor(this, g);
        if (iso == null) Discs.scan(this, null);  // primeira vez, aberto pelo adb: a ISO na pasta do app
        if (iso == null) iso = Discs.openFor(this, g);
        try {
            Collections.addAll(a, "--image", Games.image(this, g).getPath(), "--boot", "--disc", iso == null ? "?" : "fd:" + iso.detachFd());
        } catch (IOException e) {
            Collections.addAll(a, "--image", "?", "--boot");
        }
        Collections.addAll(a, "--ms0", Games.folder(this, "saves/" + g.id).getPath(), "--window", "--fullscreen");
        String accel = p.getString("accel", "auto");
        wantVulkan = accel.equals("vulkan") || accel.equals("auto") && getPackageManager().hasSystemFeature("android.hardware.vulkan.version", 0x401000);
        if (wantVulkan) Collections.addAll(a, "--renderer", "gpu", "--gpu-driver", "vulkan", "--pipeline-cache", new File(getFilesDir(), g.key + "_pipelines.txt").getPath());
        else Collections.addAll(a, "--renderer", "soft");
        Collections.addAll(a, "--res-scale", String.valueOf(p.getInt("resScale", 2)));
        int fps = p.getInt("fps", Games.AUTO), msaa = p.getInt("msaa", 0);
        if (fps != 60) Collections.addAll(a, "--fps", fps == Games.AUTO ? "auto" : String.valueOf(fps));
        if (msaa > 1) Collections.addAll(a, "--msaa", String.valueOf(msaa));
        int screen = Games.screen(this);
        if (screen == 2) a.add("--stretch");
        if (screen == 1) {
            DisplayMetrics m = new DisplayMetrics();
            getWindowManager().getDefaultDisplay().getRealMetrics(m);
            Collections.addAll(a, "--aspect", Math.max(m.widthPixels, m.heightPixels) + ":" + Math.min(m.widthPixels, m.heightPixels));
        }
        if (g.key.equals("gos")) Collections.addAll(a, "--language", Games.language(this));
        if (p.getBoolean("confirmCircle", false)) Collections.addAll(a, "--confirm", "circle");
        if (p.getBoolean("skipMovies", false)) a.add("--skip-movies");
        if (p.getBoolean("rumble", true)) a.add("--rumble");
        if (!p.getBoolean("stickEvade", true)) a.add("--no-stick-evade");
        String more = BuildConfig.DEBUG ? getIntent().getStringExtra("args") : null;
        if (more != null && !more.isEmpty()) Collections.addAll(a, more.split("\\|"));
        return a.toArray(new String[0]);
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (mBrokenLibraries || mLayout == null) return;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (Build.VERSION.SDK_INT >= 28) getWindow().getAttributes().layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        SharedPreferences p = Games.prefs(this);
        touch = new TouchControlsView(this, p.getInt("touchOpacity", 55) / 100f, 0.75f + p.getInt("touchSize", 50) / 200f);
        mLayout.addView(touch, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        if (BuildConfig.DEBUG) touch.quick = new QuickSave(this, game())::show;
        perf = new TextView(this);
        perf.setTypeface(Typeface.MONOSPACE);
        perf.setTextSize(8);
        perf.setTextColor(Color.WHITE);
        perf.setBackgroundColor(0x90000000);
        perf.setPadding(10, 4, 10, 4);
        perf.setClickable(false);
        android.widget.RelativeLayout.LayoutParams at = new android.widget.RelativeLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        at.leftMargin = Math.round(getResources().getDisplayMetrics().widthPixels * 0.175f);  // entre L e SELECT: nao cobre os controles
        mLayout.addView(perf, at);
        showChoices();
        controllers = new Controllers(this, this);
        controllers.start();
        showTouch(!controllers.any());
        if (controllers.any()) Toast.makeText(this, getString(R.string.pad_on, controllers.name()), Toast.LENGTH_SHORT).show();
    }

    /** O SDL deixaria a janela girar para retrato. */
    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    @Override
    protected void onDestroy() {
        if (controllers != null) controllers.stop();
        super.onDestroy();
        System.exit(0);  // o codigo do jogo guarda estado global: a proxima partida precisa de um processo novo
    }

    private void showChoices() { perf.setVisibility(Games.prefs(this).getBoolean("overlay", BuildConfig.DEBUG) ? View.VISIBLE : View.GONE); }

    // --- controles: ligou ou usou um, os botoes da tela somem; tocou na tela ou desligou, eles voltam ---

    @Override
    public void onController(String name, boolean connected) {
        Toast.makeText(this, getString(connected ? R.string.pad_on : R.string.pad_off, name), Toast.LENGTH_SHORT).show();
        showTouch(!controllers.any());
    }

    private void showTouch(boolean show) {
        show |= !Games.prefs(this).getBoolean("hideWithPad", true);
        if (show == (touch.getVisibility() == View.VISIBLE)) return;
        if (!show) touch.release();
        touch.setVisibility(show ? View.VISIBLE : View.GONE);
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent e) {
        if (touch != null && e.getActionMasked() == MotionEvent.ACTION_DOWN && e.isFromSource(InputDevice.SOURCE_TOUCHSCREEN)) showTouch(true);
        return super.dispatchTouchEvent(e);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (touch != null && touch.getVisibility() == View.VISIBLE && controllers.from(e) && Controllers.moved(e)) showTouch(false);
        return super.dispatchGenericMotionEvent(e);
    }

    // --- medidor ---

    @Override
    protected void onResume() {
        super.onResume();
        if (perf == null || measureThread != null) return;
        measureThread = new HandlerThread("gow medidor");
        measureThread.start();
        measure = new Handler(measureThread.getLooper());
        measure.post(deviceTask);
        ui.post(textTask);
    }

    @Override
    protected void onPause() {
        ui.removeCallbacks(textTask);
        if (measureThread != null) measureThread.quitSafely();
        measureThread = null;
        super.onPause();
    }

    private final Runnable textTask = new Runnable() {
        @Override
        public void run() {
            perf.setText(nativePerfText());
            int renderer = nativeRenderer();
            if (renderer != 0 && !toldRenderer) {
                toldRenderer = true;
                if (wantVulkan && renderer == 2) Toast.makeText(GameActivity.this, R.string.vulkan_failed, Toast.LENGTH_LONG).show();
            }
            ui.postDelayed(this, 1000);
        }
    };

    private final Runnable deviceTask = new Runnable() {
        @Override
        public void run() {
            Debug.MemoryInfo info = new Debug.MemoryInfo();
            Debug.getMemoryInfo(info);
            int graphics = -1, thermal = -1, battery = -1;
            try {
                graphics = Integer.parseInt(info.getMemoryStat("summary.graphics"));
            } catch (NumberFormatException ignored) {
            }
            if (Build.VERSION.SDK_INT >= 29) thermal = ((PowerManager) getSystemService(Context.POWER_SERVICE)).getCurrentThermalStatus();
            Intent status = getApplicationContext().registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
            if (status != null) battery = status.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, -1);
            nativeDevice(graphics, thermal, battery);
            LogCopy.now(GameActivity.this);
            measure.postDelayed(this, 5000);
        }
    };

    /** Voltar, ou o botao central do controle, abre o menu: resolucao, quadros por segundo e medidor mudam na hora; ou sair. */
    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        if (touch != null && controllers.from(e)) {
            showTouch(false);
            if (e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_MODE) {
                if (e.getAction() == KeyEvent.ACTION_UP) menu();
                return true;
            }
        }
        if (e.getKeyCode() != KeyEvent.KEYCODE_BACK || (e.getSource() & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD) return super.dispatchKeyEvent(e);
        if (e.getAction() == KeyEvent.ACTION_UP) menu();
        return true;
    }

    private void menu() {
        SharedPreferences p = Games.prefs(this);
        touch.release();
        Choices.dialog(this, true, () -> {
            nativeVideo(p.getInt("resScale", 2), p.getInt("fps", Games.AUTO), Games.screen(this));
            showChoices();
        }).setTitle(game().title).setNegativeButton(R.string.keep_playing, null).setNeutralButton(R.string.quit, (d, w) ->
                new AlertDialog.Builder(this).setMessage(R.string.quit_msg).setPositiveButton(R.string.quit, (d2, w2) -> SDLActivity.nativeSendQuit())
                        .setNegativeButton(R.string.keep_playing, null).show()).show();
    }
}
