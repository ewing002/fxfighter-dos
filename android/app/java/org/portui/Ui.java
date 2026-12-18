package org.portui;

import android.app.Activity;
import android.app.Dialog;
import android.content.Context;
import android.graphics.*;
import android.graphics.drawable.*;
import android.os.Build;
import android.view.*;
import android.widget.*;
import java.util.*;
import java.util.function.*;

/** The look of the ports on Android, the same as the launcher window on the PC (lui.c): dark glass cards, one accent colour, and
 *  controls drawn here. Everything works with touch and with a controller (focus ring, left / right change a value).
 *  Texts are English here and go through Lang. */
public class Ui {
    public interface Store { int get(String k, int def); String str(String k, String def); void set(String k, String v); }

    public static final int INK = 0xFFECEEF5, DIM = 0xFFB0B5C8, FAINT = 0xFF70748A, GLASS = 0xD00E0F18, ON_ACCENT = 0xFF181008;
    public final Activity act;
    public final int accent;
    public Store store;
    /** after every change; the controls that depend on others look at them again */
    private final List<Runnable> watchers = new ArrayList<>();

    public Ui(Activity a, Store s, int accentColor) { act = a; store = s; accent = accentColor; }

    public static String t(String s) { return Lang.t(s); }
    public int dp(float v) { return Math.round(v * act.getResources().getDisplayMetrics().density); }
    public int get(String k, int def) { return store.get(k, def); }
    public void set(String k, int v) { store.set(k, Integer.toString(v)); changed(); }
    public void changed() { for (Runnable r : new ArrayList<>(watchers)) r.run(); }
    public void watch(Runnable r) { watchers.add(r); r.run(); }
    public void forget() { watchers.clear(); }

    // ---------------------------------------------------------------- plain parts
    public TextView text(String s, float sp, int color) {
        TextView v = new TextView(act);
        v.setText(t(s)); v.setTextSize(sp); v.setTextColor(color);
        return v;
    }

    public GradientDrawable round(int fill, float r, int line) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(fill); d.setCornerRadius(dp(r));
        if (line != 0) d.setStroke(dp(1), line);
        return d;
    }

    /** normal / pressed / focused (controller) / switched off */
    public Drawable states(int fill, int pressed, float r) {
        StateListDrawable s = new StateListDrawable();
        GradientDrawable f = round(pressed, r, 0);
        f.setStroke(dp(2), accent);
        s.addState(new int[]{android.R.attr.state_pressed}, round(pressed, r, 0));
        s.addState(new int[]{android.R.attr.state_focused}, f);
        s.addState(new int[0], round(fill, r, 0));
        return s;
    }

    private void focusable(View v) {
        v.setFocusable(true); v.setClickable(true);
        if (Build.VERSION.SDK_INT >= 26) v.setDefaultFocusHighlightEnabled(false);
    }

    /** A pane with a title; the settings go into it. */
    public LinearLayout card(LinearLayout column, String title) {
        LinearLayout l = new LinearLayout(act);
        l.setOrientation(LinearLayout.VERTICAL);
        l.setBackground(round(GLASS, 14, 0x22FFFFFF));
        l.setPadding(dp(8), dp(12), dp(8), dp(10));
        TextView h = text(title, 16, accent);
        h.setTypeface(Typeface.DEFAULT_BOLD);
        h.setPadding(dp(8), 0, dp(8), dp(4));
        l.addView(h);
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, -2);
        p.bottomMargin = dp(12);
        column.addView(l, p);
        return l;
    }

    public TextView button(String s, boolean strong, Runnable r) {
        TextView b = text(s, 15, strong ? ON_ACCENT : INK);
        b.setGravity(Gravity.CENTER);
        b.setPadding(dp(12), dp(9), dp(12), dp(9));
        b.setMinHeight(dp(42));
        if (strong) {
            b.setTypeface(Typeface.DEFAULT_BOLD);
            int light = mix(accent, 0xFFFFFFFF, 0.35f);
            GradientDrawable f = round(light, 10, 0);
            f.setStroke(dp(3), 0xFFFFFFFF);
            StateListDrawable d2 = new StateListDrawable();
            d2.addState(new int[]{android.R.attr.state_focused}, f);
            d2.addState(new int[]{android.R.attr.state_pressed}, round(light, 10, 0));
            d2.addState(new int[0], round(accent, 10, 0));
            b.setBackground(d2);
        } else b.setBackground(states(0x24FFFFFF, 0x48FFFFFF, 10));
        focusable(b);
        b.setOnClickListener(v -> r.run());
        return b;
    }

    public TextView button(LinearLayout l, String s, Runnable r) {
        TextView b = button(s, false, r);
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, -2);
        p.setMargins(dp(6), dp(4), dp(6), dp(4));
        l.addView(b, p);
        return b;
    }

    public TextView note(LinearLayout l, String s) {
        TextView v = text(s, 12.5f, DIM);
        v.setPadding(dp(8), dp(2), dp(8), dp(6));
        l.addView(v);
        return v;
    }

    public static int mixed(int accent) { return mix(accent, 0xFFFFFFFF, 0.35f); }

    static int mix(int a, int b, float k) {
        int r = 0;
        for (int s = 0; s < 32; s += 8) r |= (int) ((a >>> s & 255) * (1 - k) + (b >>> s & 255) * k) << s;
        return r;
    }

    private static void enable(View v, BooleanSupplier on) {
        boolean e = on == null || on.getAsBoolean();
        v.setAlpha(e ? 1 : 0.38f);
        setEnabled(v, e);
    }
    private static void setEnabled(View v, boolean e) {
        v.setEnabled(e);
        if (v instanceof ViewGroup) for (int i = 0; i < ((ViewGroup) v).getChildCount(); i++) setEnabled(((ViewGroup) v).getChildAt(i), e);
    }

    /** name and explanation, one below the other */
    private LinearLayout names(String name, String hint) {
        LinearLayout n = new LinearLayout(act);
        n.setOrientation(LinearLayout.VERTICAL);
        n.addView(text(name, 15, INK));
        if (hint != null) n.addView(text(hint, 12, DIM));
        return n;
    }

    private LinearLayout row() {
        LinearLayout r = new LinearLayout(act);
        r.setGravity(Gravity.CENTER_VERTICAL);
        r.setPadding(dp(8), dp(7), dp(8), dp(7));
        r.setMinimumHeight(dp(46));
        return r;
    }

    // ---------------------------------------------------------------- on / off
    public void toggle(LinearLayout l, String name, String hint, String key, int def, BooleanSupplier enabled) { toggle(l, name, hint, key, def, 1, enabled); }
    /** on: the value stored for "on" */
    public void toggle(LinearLayout l, String name, String hint, String key, int def, int on, BooleanSupplier enabled) {
        LinearLayout r = row();
        r.setBackground(states(0, 0x26FFFFFF, 8));
        focusable(r);
        Switch s = new Switch(key, def);
        r.addView(names(name, hint), new LinearLayout.LayoutParams(0, -2, 1));
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(dp(46), dp(26));
        p.leftMargin = dp(12);
        r.addView(s, p);
        r.setContentDescription(t(name));
        r.setOnClickListener(v -> set(key, get(key, def) != 0 ? 0 : on));
        l.addView(r);
        watch(() -> { enable(r, enabled); s.invalidate(); });
    }

    private class Switch extends View {
        final String key; final int def; final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        float at = -1;
        Switch(String k, int d) { super(act); key = k; def = d; }
        @Override protected void onDraw(Canvas c) {
            float to = get(key, def) != 0 ? 1 : 0, h = getHeight(), w = getWidth(), r = h / 2;
            if (at < 0) at = to;
            if (Math.abs(at - to) > 0.02f) { at += (to - at) * 0.3f; postInvalidateOnAnimation(); } else at = to;
            p.setColor(mix(0xFF4A4E62, accent, at));
            c.drawRoundRect(0, 0, w, h, r, r, p);
            p.setColor(0xFFFFFFFF);
            c.drawCircle(r + (w - h) * at, r, r - dp(3), p);
        }
    }

    // ---------------------------------------------------------------- a choice of a few, all visible
    public void choice(LinearLayout l, String name, String hint, String key, int def, String[] names, int[] values, BooleanSupplier enabled) {
        LinearLayout r = new LinearLayout(act);
        r.setOrientation(LinearLayout.VERTICAL);
        r.setPadding(dp(8), dp(7), dp(8), dp(7));
        r.addView(names(name, hint));
        Segments s = new Segments(key, def, names, values);
        s.setContentDescription(t(name));
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, dp(40));
        p.topMargin = dp(5);
        r.addView(s, p);
        l.addView(r);
        watch(() -> { enable(r, enabled); s.invalidate(); });
    }

    private class Segments extends View {
        final String key; final int def; final String[] names; final int[] values;
        final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        Segments(String k, int d, String[] n, int[] v) { super(act); key = k; def = d; names = n; values = v; focusable(this); }
        int current() { int v = get(key, def); for (int i = 0; i < values.length; i++) if (values[i] == v) return i; return -1; }
        @Override protected void onDraw(Canvas c) {
            float w = getWidth(), h = getHeight(), r = dp(10), g = dp(3), one = (w - 2 * g) / names.length;
            p.setStyle(Paint.Style.FILL); p.setColor(0x28FFFFFF);
            c.drawRoundRect(0, 0, w, h, r, r, p);
            int cur = current();
            p.setTextAlign(Paint.Align.CENTER);
            for (int i = 0; i < names.length; i++) {
                float x = g + i * one;
                if (i == cur) { p.setColor(accent); c.drawRoundRect(x, g, x + one, h - g, r - g, r - g, p); }
                p.setColor(i == cur ? ON_ACCENT : INK);
                p.setTypeface(i == cur ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
                String[] line = {t(names[i])};
                float sp = act.getResources().getDisplayMetrics().scaledDensity;
                p.setTextSize(13.5f * sp);
                int cut = line[0].lastIndexOf(' ');
                if (p.measureText(line[0]) > one - dp(6) && cut > 0) line = new String[]{line[0].substring(0, cut), line[0].substring(cut + 1)};      // two lines
                for (float z = line.length > 1 ? 12 : 13.5f; z > 8; z -= 0.5f) {
                    p.setTextSize(z * sp);
                    float m = 0;
                    for (String s : line) m = Math.max(m, p.measureText(s));
                    if (m <= one - dp(6)) break;
                }
                float lh = p.getTextSize() * 1.12f, y = h / 2 - (p.ascent() + p.descent()) / 2 - (line.length - 1) * lh / 2;
                for (int k = 0; k < line.length; k++) c.drawText(line[k], x + one / 2, y + k * lh, p);
            }
            if (isFocused()) { p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(dp(2)); p.setColor(mix(accent, 0xFFFFFFFF, 0.5f)); c.drawRoundRect(dp(1), dp(1), w - dp(1), h - dp(1), r, r, p); }
        }
        @Override protected void onFocusChanged(boolean on, int dir, Rect from) { super.onFocusChanged(on, dir, from); invalidate(); }
        @Override public boolean onTouchEvent(MotionEvent e) {
            if (!isEnabled()) return false;
            if (e.getAction() == MotionEvent.ACTION_UP) {
                int i = (int) (e.getX() * names.length / Math.max(1, getWidth()));
                if (i >= 0 && i < names.length && e.getY() >= 0 && e.getY() <= getHeight()) { playSoundEffect(SoundEffectConstants.CLICK); Ui.this.set(key, values[i]); }
            }
            return true;
        }
        @Override public boolean onKeyDown(int k, KeyEvent e) {
            int d = k == KeyEvent.KEYCODE_DPAD_LEFT ? -1 : k == KeyEvent.KEYCODE_DPAD_RIGHT ? 1 : 0, i = current() + d;
            if (d == 0 || i < 0 || i >= names.length) return super.onKeyDown(k, e);      // past the end: on to the next column
            Ui.this.set(key, values[i]);
            return true;
        }
        @Override public boolean performClick() { super.performClick(); Ui.this.set(key, values[(current() + 1) % names.length]); return true; }
    }

    // ---------------------------------------------------------------- a number
    public void slider(LinearLayout l, String name, String hint, String key, int def, int min, int max, int step, String unit, BooleanSupplier enabled) {
        LinearLayout r = new LinearLayout(act);
        r.setOrientation(LinearLayout.VERTICAL);
        r.setPadding(dp(8), dp(7), dp(8), dp(3));
        LinearLayout top = new LinearLayout(act);
        TextView v = text("", 14, accent);
        top.addView(names(name, hint), new LinearLayout.LayoutParams(0, -2, 1));
        top.addView(v);
        r.addView(top);
        Bar b = new Bar(key, def, min, max, step);
        b.setContentDescription(t(name));
        r.addView(b, new LinearLayout.LayoutParams(-1, dp(34)));
        l.addView(r);
        watch(() -> { enable(r, enabled); v.setText(get(key, def) + unit); b.invalidate(); });
    }

    private class Bar extends View {
        final String key; final int def, min, max, step;
        final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        float x0, y0; boolean drag;
        Bar(String k, int d, int lo, int hi, int st) { super(act); key = k; def = d; min = lo; max = hi; step = st; focusable(this); }
        @Override protected void onDraw(Canvas c) {
            float h = getHeight() / 2f, pad = dp(11), w = getWidth() - 2 * pad, k = Math.max(0, Math.min(1, (get(key, def) - min) / (float) (max - min))), t = dp(3);
            p.setColor(0x38FFFFFF); c.drawRoundRect(pad, h - t, pad + w, h + t, t, t, p);
            p.setColor(accent); c.drawRoundRect(pad, h - t, pad + w * k, h + t, t, t, p);
            if (isFocused() || drag) { p.setColor(accent & 0x66FFFFFF); c.drawCircle(pad + w * k, h, dp(15), p); }
            p.setColor(0xFFFFFFFF); c.drawCircle(pad + w * k, h, dp(9), p);
        }
        @Override protected void onFocusChanged(boolean on, int dir, Rect from) { super.onFocusChanged(on, dir, from); invalidate(); }
        void to(float x) {
            float k = (x - dp(11)) / Math.max(1, getWidth() - 2 * dp(11));
            put(min + Math.round(k * (max - min) / step) * step);
        }
        void put(int v) { v = Math.max(min, Math.min(max, v)); if (v != get(key, def)) Ui.this.set(key, v); }
        @Override public boolean onTouchEvent(MotionEvent e) {
            if (!isEnabled()) return false;
            switch (e.getAction()) {
            case MotionEvent.ACTION_DOWN: x0 = e.getX(); y0 = e.getY(); drag = false; return true;
            case MotionEvent.ACTION_MOVE:
                if (!drag && Math.abs(e.getX() - x0) > dp(5) && Math.abs(e.getX() - x0) > Math.abs(e.getY() - y0)) { drag = true; getParent().requestDisallowInterceptTouchEvent(true); }
                if (drag) to(e.getX());
                return true;
            case MotionEvent.ACTION_UP: to(e.getX());        // a tap sets it too
            default: drag = false; invalidate(); return true;
            }
        }
        @Override public boolean onKeyDown(int k, KeyEvent e) {
            int d = k == KeyEvent.KEYCODE_DPAD_LEFT ? -step : k == KeyEvent.KEYCODE_DPAD_RIGHT ? step : 0, v = get(key, def);
            if (d == 0 || (e.getRepeatCount() == 0 && (d < 0 ? v <= min : v >= max))) return super.onKeyDown(k, e);
            put(v + d);
            return true;
        }
    }

    // ---------------------------------------------------------------- a choice from a list
    public void list(LinearLayout l, String name, String hint, String[] names, IntSupplier now, IntConsumer pick) {
        LinearLayout r = row();
        r.setBackground(states(0, 0x26FFFFFF, 8));
        focusable(r);
        TextView v = text("", 14, INK);
        v.setGravity(Gravity.CENTER);
        v.setBackground(round(0x28FFFFFF, 8, 0));
        v.setPadding(dp(12), dp(7), dp(12), dp(7));
        r.addView(names(name, hint), new LinearLayout.LayoutParams(0, -2, 1));
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-2, -2);
        p.leftMargin = dp(10);
        r.addView(v, p);
        r.setOnClickListener(x -> choose(name, names, now.getAsInt(), pick));
        l.addView(r);
        watch(() -> v.setText(t(names[Math.max(0, now.getAsInt())]) + "  ▾"));
    }

    public void choose(String title, String[] names, int cur, IntConsumer pick) {
        Panel d = new Panel(this, title);
        View at = null;
        for (int i = 0; i < names.length; i++) {
            final int k = i;
            TextView b = button(d.body, names[i], () -> { d.dismiss(); pick.accept(k); changed(); });
            if (i == cur) { b.setTextColor(accent); b.setTypeface(Typeface.DEFAULT_BOLD); at = b; }
        }
        d.show();
        if (at != null) at.requestFocus();
    }

    public void ask(String title, String text, String yes, Runnable r) {
        Panel d = new Panel(this, title);
        note(d.body, text).setTextSize(15);
        if (yes != null) button(d.body, yes, () -> { d.dismiss(); r.run(); });
        button(d.body, yes == null ? "OK" : "Cancel", d::dismiss).requestFocus();
        d.show();
    }

    /** A window of the same look over the screen; the controller's A and B work in it. */
    public static class Panel extends Dialog {
        public final LinearLayout body;
        public final ScrollView scroll;
        private final Ui ui;
        public Panel(Ui u, String title) {
            super(u.act, android.R.style.Theme_Translucent_NoTitleBar);
            ui = u;
            body = new LinearLayout(u.act);
            body.setOrientation(LinearLayout.VERTICAL);
            body.setPadding(u.dp(14), u.dp(14), u.dp(14), u.dp(12));
            if (title != null) {
                TextView h = u.text(title, 17, u.accent);
                h.setTypeface(Typeface.DEFAULT_BOLD);
                h.setPadding(u.dp(8), 0, u.dp(8), u.dp(8));
                body.addView(h);
            }
            scroll = new ScrollView(u.act);
            scroll.setFocusable(false);
            scroll.addView(body);
            scroll.setBackground(u.round(0xF2141622, 16, 0x33FFFFFF));
            setContentView(scroll);
            setCanceledOnTouchOutside(true);
            place(Gravity.CENTER, u.dp(380), 0.6f, 0);
        }
        public void place(int gravity, int width, float dim, int margin) {
            Window w = getWindow();
            WindowManager.LayoutParams p = w.getAttributes();
            p.gravity = gravity; p.width = Math.min(width, ui.act.getResources().getDisplayMetrics().widthPixels - ui.dp(24)); p.height = -2;
            p.x = p.y = margin; p.dimAmount = dim;
            if (Build.VERSION.SDK_INT >= 28) p.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            w.setAttributes(p);
            if (dim > 0) w.addFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND); else w.clearFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND);
        }
        @Override public void show() {
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);      // otherwise the system bars come out for a moment
            super.show();
            hideBars(getWindow());
            getWindow().clearFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
        }
        @Override public boolean dispatchKeyEvent(KeyEvent e) { KeyEvent k = pad(e); return super.dispatchKeyEvent(k == null ? e : k); }
    }

    /** The controller's A is "press", B is "back": not every device says so by itself. */
    public static KeyEvent pad(KeyEvent e) {
        int k = e.getKeyCode(), to = k == KeyEvent.KEYCODE_BUTTON_A ? KeyEvent.KEYCODE_DPAD_CENTER : k == KeyEvent.KEYCODE_BUTTON_B ? KeyEvent.KEYCODE_BACK : 0;
        return to == 0 ? null : new KeyEvent(e.getDownTime(), e.getEventTime(), e.getAction(), to, e.getRepeatCount(), e.getMetaState(), e.getDeviceId(), e.getScanCode(), e.getFlags(), InputDevice.SOURCE_DPAD);
    }

    public static void hideBars(Window w) {
        if (Build.VERSION.SDK_INT >= 30) {
            WindowInsetsController c = w.getDecorView().getWindowInsetsController();
            if (c == null) return;
            c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            c.hide(WindowInsets.Type.systemBars());
        } else w.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }

    // ---------------------------------------------------------------- controller buttons, by SDL's names
    private static final Object[][] PAD = {
        {"a", "A", KeyEvent.KEYCODE_BUTTON_A}, {"b", "B", KeyEvent.KEYCODE_BUTTON_B}, {"x", "X", KeyEvent.KEYCODE_BUTTON_X}, {"y", "Y", KeyEvent.KEYCODE_BUTTON_Y},
        {"back", "Back", KeyEvent.KEYCODE_BUTTON_SELECT}, {"guide", "Guide", KeyEvent.KEYCODE_BUTTON_MODE}, {"start", "Start", KeyEvent.KEYCODE_BUTTON_START},
        {"leftstick", "L3", KeyEvent.KEYCODE_BUTTON_THUMBL}, {"rightstick", "R3", KeyEvent.KEYCODE_BUTTON_THUMBR},
        {"leftshoulder", "LB", KeyEvent.KEYCODE_BUTTON_L1}, {"rightshoulder", "RB", KeyEvent.KEYCODE_BUTTON_R1},
        {"lefttrigger", "LT", KeyEvent.KEYCODE_BUTTON_L2}, {"righttrigger", "RT", KeyEvent.KEYCODE_BUTTON_R2}};

    private static String padNames(String list) {
        StringBuilder s = new StringBuilder();
        for (String one : list.split(",")) for (Object[] p : PAD) if (p[0].equals(one)) s.append(s.length() > 0 ? ", " : "").append(p[1]);
        return s.length() > 0 ? s.toString() : "-";
    }

    /** Pressing the row asks for a button; held down: one more button for the same action. */
    public void padButton(LinearLayout l, String name, String key, String def) {
        LinearLayout r = row();
        r.setBackground(states(0, 0x26FFFFFF, 8));
        focusable(r);
        TextView v = text("", 14, INK);
        v.setGravity(Gravity.CENTER);
        v.setBackground(round(0x28FFFFFF, 8, 0));
        v.setPadding(dp(12), dp(6), dp(12), dp(6));
        r.addView(text(name, 15, INK), new LinearLayout.LayoutParams(0, -2, 1));
        r.addView(v);
        r.setOnClickListener(x -> grab(name, b -> store.set(key, b)));
        r.setOnLongClickListener(x -> { grab(name, b -> {
            String old = store.str(key, def);
            if (!("," + old + ",").contains("," + b + ",")) store.set(key, old.isEmpty() ? b : old + "," + b);
        }); return true; });
        l.addView(r);
        watch(() -> v.setText(padNames(store.str(key, def))));
    }

    private void grab(String name, Consumer<String> done) {
        Panel d = new Panel(this, name) {
            boolean armed;
            void got(String b) { if (isShowing()) { dismiss(); done.accept(b); changed(); } }
            @Override public boolean dispatchKeyEvent(KeyEvent e) {
                if (e.getKeyCode() == KeyEvent.KEYCODE_BACK && !e.isFromSource(InputDevice.SOURCE_GAMEPAD)) return super.dispatchKeyEvent(e);
                if (e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0) armed = true;      // not the press that opened this
                if (e.getAction() == KeyEvent.ACTION_UP && armed) for (Object[] p : PAD) if ((int) p[2] == e.getKeyCode()) got((String) p[0]);
                return true;
            }
            @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
                if (Math.max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_BRAKE)) > 0.6f) got("lefttrigger");
                else if (Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS)) > 0.6f) got("righttrigger");
                return true;
            }
        };
        note(d.body, "Press the button on the controller.").setTextSize(15);
        button(d.body, "Cancel", d::dismiss);
        d.show();
    }

    public static String controllerName() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d != null && !d.isVirtual() && (d.getSources() & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD && d.hasKeys(KeyEvent.KEYCODE_BUTTON_A)[0]) return d.getName();
        }
        return "";
    }
}
