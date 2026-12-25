package com.gowpsp.android;

import android.content.Context;
import android.hardware.input.InputManager;
import android.os.Handler;
import android.os.Looper;
import android.view.InputDevice;
import android.view.InputEvent;
import android.view.KeyEvent;
import android.view.MotionEvent;
import java.util.LinkedHashMap;
import java.util.Map;

/** Percebe sozinho os controles (USB ou Bluetooth) que ja estao ligados, que chegam e que saem. */
final class Controllers implements InputManager.InputDeviceListener {
    interface Listener {
        /** connected: chegou agora; senao, saiu. */
        void onController(String name, boolean connected);
    }

    private final InputManager manager;
    private final Listener listener;
    private final Map<Integer, String> present = new LinkedHashMap<>();

    Controllers(Context c, Listener listener) {
        manager = (InputManager) c.getSystemService(Context.INPUT_SERVICE);
        this.listener = listener;
        for (int id : InputDevice.getDeviceIds()) if (is(InputDevice.getDevice(id))) present.put(id, InputDevice.getDevice(id).getName());
    }

    void start() {
        manager.registerInputDeviceListener(this, new Handler(Looper.getMainLooper()));
        for (int id : InputDevice.getDeviceIds()) onInputDeviceAdded(id);  // o que mudou enquanto ninguem ouvia
        for (Integer id : present.keySet().toArray(new Integer[0])) if (InputDevice.getDevice(id) == null) onInputDeviceRemoved(id);
    }

    void stop() { manager.unregisterInputDeviceListener(this); }

    boolean any() { return !present.isEmpty(); }

    /** O nome do primeiro controle ligado; null: nenhum. */
    String name() { return any() ? present.values().iterator().next() : null; }

    /** Alguns celulares dizem que os botoes laterais sao um "gamepad": pede um analogico, ou os botoes A e B. */
    static boolean is(InputDevice d) {
        if (d == null || d.isVirtual()) return false;
        boolean stick = d.supportsSource(InputDevice.SOURCE_JOYSTICK) && d.getMotionRange(MotionEvent.AXIS_X, InputDevice.SOURCE_JOYSTICK) != null
                && d.getMotionRange(MotionEvent.AXIS_Y, InputDevice.SOURCE_JOYSTICK) != null;
        if (stick) return true;
        boolean[] keys = d.hasKeys(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B);
        return d.supportsSource(InputDevice.SOURCE_GAMEPAD) && keys[0] && keys[1];
    }

    boolean from(InputEvent e) { return present.containsKey(e.getDeviceId()); }

    /** Um movimento de verdade, nao o tremor de um analogico parado. */
    static boolean moved(MotionEvent e) {
        int[] axes = {MotionEvent.AXIS_X, MotionEvent.AXIS_Y, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_HAT_X, MotionEvent.AXIS_HAT_Y};
        for (int axis : axes) if (Math.abs(e.getAxisValue(axis)) > 0.5f) return true;
        return false;
    }

    @Override
    public void onInputDeviceAdded(int id) {
        InputDevice d = InputDevice.getDevice(id);
        if (present.containsKey(id) || !is(d)) return;
        present.put(id, d.getName());
        listener.onController(d.getName(), true);
    }

    @Override
    public void onInputDeviceRemoved(int id) {
        String name = present.remove(id);
        if (name != null) listener.onController(name, false);
    }

    @Override
    public void onInputDeviceChanged(int id) { onInputDeviceAdded(id); }
}
