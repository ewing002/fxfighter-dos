package org.fxfighterport.dos;

import android.graphics.*;
import android.view.*;
import java.io.File;
import java.util.*;
import org.portui.Ini;
import org.portui.Lang;

/** Érintőgombok: bal oldalt nyolcirányú gyűrű, jobb oldalt PUNCH és KICK (a kettő közé érve mindkettő), fölül ESC, ABC, szünet és
 *  a menü gombja. A gyűrű és az ütés/rúgás pár áthelyezhető és átméretezhető (edit), a helyük az options.cfg-be mentődik
 *  (touch_pad_x/y/s, touch_act_x/y/s: ezrelék / százalék). Láthatóság: touchshow (0 ki, 1 automatikus, 2 mindig), touchalpha (%). */
final class TouchPad extends View {
    private static final int L = 1, R = 2, U = 4, D = 8, PUNCH = 16, KICK = 32;
    private static final int INK = 0xFFECEEF5, ON = LauncherActivity.ACCENT, BACK = 0xFF101828;

    private static final class Btn {
        final String label;
        final int key;
        final RectF r = new RectF();
        int pointer = -1;
        Btn(String l, int k) { label = l; key = k; }
    }

    private final List<Btn> board = new ArrayList<>();
    private final Btn esc = new Btn("ESC", 0), pause = new Btn("II", KeyEvent.KEYCODE_BREAK), abc = new Btn("ABC", 0), menu = new Btn("☰", 0);
    private final Btn[] small = {esc, abc, pause, menu};
    private final Btn eMinus = new Btn("−", 0), ePlus = new Btn("+", 0), eReset = new Btn("DEFAULT", 0), eDone = new Btn("DONE", 0);
    private final Btn[] editBtns = {eMinus, ePlus, eReset, eDone};
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), line = new Paint(Paint.ANTI_ALIAS_FLAG), text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final RectF tmp = new RectF();
    private final GameActivity activity;
    private final File cfg;
    private final Map<Integer, Integer> hits = new HashMap<>();     // ujj -> az ütés/rúgás bitjei
    private float unit, padX, padY, padR, px, py, kx, ky, br, actX, actY;
    private int padPointer = -1, dirs, sent;
    private boolean keyboard, controls = true, editing;
    // a mentett elrendezés: -1 = alaphelyzet
    private int padXp = -1, padYp = -1, padS = 100, actXp = -1, actYp = -1, actS = 100, show = 1, alpha = 80;
    private int dragWhat, dragPointer = -1, last = 1;              // 1 = gyűrű, 2 = ütés/rúgás
    private float dragDX, dragDY;

    TouchPad(GameActivity c) {
        super(c);
        activity = c;
        cfg = new File(c.getFilesDir(), "options.cfg");
        String[] rows = {"1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
        for (String row : rows)
            for (char ch : row.toCharArray())
                board.add(new Btn("" + ch, Character.isDigit(ch) ? KeyEvent.KEYCODE_0 + ch - '0' : KeyEvent.KEYCODE_A + ch - 'A'));
        board.add(new Btn("⌫", KeyEvent.KEYCODE_DEL));
        board.add(new Btn("OK", KeyEvent.KEYCODE_ENTER));
        text.setTextAlign(Paint.Align.CENTER);
        text.setTypeface(Typeface.create("sans-serif-condensed", Typeface.BOLD));
        line.setStyle(Paint.Style.STROKE);
        setFocusable(false);
        reload();
    }

    /** a beállítások újraolvasása (a lenyíló menü változtatásai után) */
    void reload() {
        Ini ini = new Ini(cfg);
        Lang.load(getContext(), ini.str("language", ""));
        padXp = ini.get("touch_pad_x", -1); padYp = ini.get("touch_pad_y", -1); padS = clamp(ini.get("touch_pad_s", 100), 50, 200);
        actXp = ini.get("touch_act_x", -1); actYp = ini.get("touch_act_y", -1); actS = clamp(ini.get("touch_act_s", 100), 50, 200);
        show = clamp(ini.get("touchshow", 1), 0, 2);
        alpha = clamp(ini.get("touchalpha", 80), 20, 100);
        if (show == 2) controls = true;
        if (getWidth() > 0) layout(getWidth(), getHeight());
        invalidate();
    }
    private static int clamp(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

    private void save() {
        Ini ini = new Ini(cfg);
        ini.set("touch_pad_x", "" + padXp); ini.set("touch_pad_y", "" + padYp); ini.set("touch_pad_s", "" + padS);
        ini.set("touch_act_x", "" + actXp); ini.set("touch_act_y", "" + actYp); ini.set("touch_act_s", "" + actS);
    }

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { layout(w, h); }

    private void layout(int w, int h) {
        unit = h / 100f;
        float bar = Math.max((w - h * 4f / 3f) / 2, h * 0.42f);     // a 4:3-as kép melletti sáv
        float r0 = Math.min(bar * 0.43f, 25 * unit), b0 = Math.min(bar * 0.235f, 13 * unit);
        padR = r0 * padS / 100f;
        br = b0 * actS / 100f;
        float dPadX = Math.max(bar * 0.52f, r0 + 4 * unit), dPadY = h - r0 - 8 * unit;
        padX = padXp >= 0 ? padXp * w / 1000f : dPadX;
        padY = padYp >= 0 ? padYp * h / 1000f : dPadY;
        actX = actXp >= 0 ? actXp * w / 1000f : w - dPadX;
        actY = actYp >= 0 ? actYp * h / 1000f : dPadY;
        float off = br * 0.95f;
        px = actX - off; py = actY - off * 0.75f;                   // PUNCH bal-fent, KICK jobb-lent
        kx = actX + off; ky = actY + off * 0.75f;
        float sw = Math.min(bar * 0.36f, 19 * unit), sh = 10 * unit, top = 5 * unit, lx = dPadX, rx = w - dPadX;
        esc.r.set(lx - sw / 2, top, lx + sw / 2, top + sh);
        abc.r.set(lx - sw / 2, top + sh + 3 * unit, lx + sw / 2, top + 2 * sh + 3 * unit);
        menu.r.set(w - 3 * unit - sh * 1.3f, top, w - 3 * unit, top + sh);             // jobb felül, a többi gombbal egy sorban
        pause.r.set(Math.min(rx + sw / 2, menu.r.left - 2 * unit) - sw, top, Math.min(rx + sw / 2, menu.r.left - 2 * unit), top + sh);
        float ew = 16 * unit, ex = w / 2f - 2 * ew - 3 * unit, ey = h * 0.42f;
        for (int i = 0; i < 4; i++) editBtns[i].r.set(ex + i * (ew + 2 * unit), ey, ex + i * (ew + 2 * unit) + ew, ey + 11 * unit);

        float kw = Math.min(w * 0.94f, h * 1.9f), k = kw / 10, kh = 11.5f * unit, y0 = h - 4 * kh - 2 * unit, x0 = (w - kw) / 2;
        float[] indent = {0, 0, 0.5f, 0.5f};
        int[] count = {10, 10, 9, 7};
        int i = 0;
        for (int y = 0; y < 4; y++)
            for (int x = 0; x < count[y]; x++, i++) cell(board.get(i).r, x0 + (indent[y] + x) * k, y0 + y * kh, k, kh);
        cell(board.get(i++).r, x0 + 7.5f * k, y0 + 3 * kh, k, kh);
        cell(board.get(i).r, x0 + 8.5f * k, y0 + 3 * kh, 1.5f * k, kh);
    }

    private void cell(RectF r, float x, float y, float w, float h) { r.set(x + unit / 2, y + unit / 2, x + w - unit / 2, y + h - unit / 2); }

    void setKeyboard(boolean on) { releaseAll(); keyboard = on; invalidate(); }
    /** Kontroller használatakor a gombok eltűnnek (touchshow = 1), az első érintésre visszajönnek. */
    void setControls(boolean on) { if (show == 2) on = true; if (on != controls) { if (!on) releaseAll(); controls = on; invalidate(); } }
    void edit(boolean on) { releaseAll(); editing = on; controls = true; invalidate(); }

    void releaseAll() {
        padPointer = -1; dirs = 0; hits.clear(); dragPointer = -1;
        for (Btn b : small) b.pointer = -1;
        for (Btn b : board) b.pointer = -1;
        for (Btn b : editBtns) b.pointer = -1;
        send();
        invalidate();
    }

    private void send() {
        int b = dirs;
        for (int h : hits.values()) b |= h;
        if (b == sent) return;
        if ((b & ~sent & (PUNCH | KICK)) != 0) performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
        sent = b;
        GameActivity.touch(b);
    }

    private boolean padsShown() { return show != 0 && controls; }

    @Override public boolean onTouchEvent(MotionEvent e) {
        if (editing) return editTouch(e);
        int i = e.getActionIndex(), id = e.getPointerId(i);
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: case MotionEvent.ACTION_POINTER_DOWN:
                if (!controls && show != 0) { setControls(true); break; }
                press(id, e.getX(i), e.getY(i));
                break;
            case MotionEvent.ACTION_MOVE:
                for (int p = 0; p < e.getPointerCount(); p++) {
                    int q = e.getPointerId(p);
                    if (q == padPointer) dirs = direction(e.getX(p), e.getY(p));
                    else if (hits.containsKey(q)) hits.put(q, action(e.getX(p), e.getY(p)));     // átcsúsztatható egyik gombról a másikra
                }
                break;
            case MotionEvent.ACTION_UP: case MotionEvent.ACTION_POINTER_UP:
                if (id == padPointer) { padPointer = -1; dirs = 0; }
                hits.remove(id);
                for (Btn b : small) if (b.pointer == id) b.pointer = -1;
                for (Btn b : board) if (b.pointer == id) b.pointer = -1;
                break;
            case MotionEvent.ACTION_CANCEL: releaseAll(); break;
        }
        send();
        invalidate();
        return true;
    }

    /** szerkesztés: a gyűrű és az ütés/rúgás pár húzható, a − / + a legutóbb érintett méretét állítja */
    private boolean editTouch(MotionEvent e) {
        int i = e.getActionIndex(), id = e.getPointerId(i);
        float x = e.getX(i), y = e.getY(i);
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: case MotionEvent.ACTION_POINTER_DOWN:
                for (Btn b : editBtns) if (b.r.contains(x, y)) { b.pointer = id; editButton(b); invalidate(); return true; }
                if (dragPointer >= 0) break;
                if (Math.hypot(x - padX, y - padY) < padR * 1.3f) { dragWhat = 1; dragDX = x - padX; dragDY = y - padY; }
                else if (Math.hypot(x - actX, y - actY) < br * 2.6f) { dragWhat = 2; dragDX = x - actX; dragDY = y - actY; }
                else break;
                dragPointer = id; last = dragWhat;
                break;
            case MotionEvent.ACTION_MOVE:
                for (int p = 0; p < e.getPointerCount(); p++) {
                    if (e.getPointerId(p) != dragPointer) continue;
                    int w = getWidth(), h = getHeight();
                    float nx = Math.max(0, Math.min(w, e.getX(p) - dragDX)), ny = Math.max(0, Math.min(h, e.getY(p) - dragDY));
                    if (dragWhat == 1) { padXp = Math.round(nx * 1000 / w); padYp = Math.round(ny * 1000 / h); }
                    else { actXp = Math.round(nx * 1000 / w); actYp = Math.round(ny * 1000 / h); }
                    layout(w, h);
                }
                break;
            case MotionEvent.ACTION_UP: case MotionEvent.ACTION_POINTER_UP: case MotionEvent.ACTION_CANCEL:
                if (id == dragPointer || e.getActionMasked() == MotionEvent.ACTION_CANCEL) dragPointer = -1;
                for (Btn b : editBtns) if (b.pointer == id) b.pointer = -1;
                break;
        }
        invalidate();
        return true;
    }

    private void editButton(Btn b) {
        buzz();
        if (b == eMinus || b == ePlus) {
            int d = b == ePlus ? 10 : -10;
            if (last == 1) padS = clamp(padS + d, 50, 200); else actS = clamp(actS + d, 50, 200);
        } else if (b == eReset) { padXp = padYp = actXp = actYp = -1; padS = actS = 100; }
        else { save(); editing = false; }
        layout(getWidth(), getHeight());
    }

    private void press(int id, float x, float y) {
        if (keyboard)
            for (Btn b : board) if (b.r.contains(x, y)) { b.pointer = id; buzz(); GameActivity.tap(b.key); return; }
        for (Btn b : small) {
            if (!padsShown() && b != menu && b != esc) continue;
            tmp.set(b.r); tmp.inset(-unit, -unit);
            if (!tmp.contains(x, y)) continue;
            b.pointer = id;
            buzz();
            if (b == esc) activity.escape(); else if (b == abc) setKeyboard(!keyboard); else if (b == menu) activity.openMenu(); else GameActivity.tap(b.key);
            return;
        }
        if (keyboard || !padsShown()) return;
        double dp = Math.hypot(x - padX, y - padY), da = Math.min(Math.hypot(x - px, y - py), Math.hypot(x - kx, y - ky));
        if (padPointer < 0 && dp < padR * 1.5f && dp / padR < da / br) { padPointer = id; dirs = direction(x, y); return; }
        int a = action(x, y);
        if (a != 0) hits.put(id, a);
    }

    private void buzz() { performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP); }

    private int action(float x, float y) {
        double p = Math.hypot(x - px, y - py) / br, k = Math.hypot(x - kx, y - ky) / br;
        if (Math.min(p, k) > 1.6) return 0;
        if (Math.abs(p - k) < 0.35) return PUNCH | KICK;            // a két gomb között: mindkettő
        return p < k ? PUNCH : KICK;
    }

    private int direction(float x, float y) {
        float dx = x - padX, dy = y - padY;
        if (Math.hypot(dx, dy) < padR * 0.22f) return 0;
        int s = (int) Math.round(Math.atan2(dy, dx) / (Math.PI / 4)) & 7;
        return new int[]{R, R | D, D, D | L, L, L | U, U, U | R}[s];
    }

    private int a(int base) { return Math.round(base * alpha / 100f); }

    @Override protected void onDraw(Canvas c) {
        line.setStrokeWidth(0.4f * unit);
        if (editing) {
            fill.setColor(0x80000000); c.drawRect(0, 0, getWidth(), getHeight(), fill);
            text.setColor(INK); text.setAlpha(230); text.setTextSize(5 * unit);
            c.drawText(Lang.t("DRAG THE BUTTONS WHERE YOU WANT THEM"), getWidth() / 2f, getHeight() * 0.25f, text);
            text.setTextSize(3.6f * unit);
            c.drawText(Lang.t("- AND +: THE SIZE OF THE ONE TOUCHED LAST"), getWidth() / 2f, getHeight() * 0.32f, text);
            for (Btn b : editBtns) button(c, b, 4.2f * unit, true, Lang.t(b.label));
        }
        boolean full = padsShown() || editing;
        for (Btn b : small) if (full || b == menu || b == esc) button(c, b, 4.4f * unit, false, b.label);
        if (!full) return;
        if (keyboard && !editing) { for (Btn b : board) button(c, b, 6 * unit, true, b.label); return; }
        circle(c, padX, padY, padR, padPointer >= 0 || editing && last == 1);
        for (int i = 0; i < 8; i++) {
            double an = i * Math.PI / 4;
            boolean on = dirs == new int[]{R, R | D, D, D | L, L, L | U, U, U | R}[i];
            float ax = padX + (float) Math.cos(an) * padR * 0.72f, ay = padY + (float) Math.sin(an) * padR * 0.72f;
            fill.setColor(on ? ON : INK);
            fill.setAlpha(a(on ? 255 : 150));
            if (i % 2 == 1) { c.drawCircle(ax, ay, padR * (on ? 0.09f : 0.04f), fill); continue; }
            c.save();
            c.translate(ax, ay);
            c.rotate(i * 45);
            float s = padR * 0.15f;
            path.rewind();
            path.moveTo(s, 0); path.lineTo(-s * 0.8f, s); path.lineTo(-s * 0.8f, -s); path.close();
            c.drawPath(path, fill);
            c.restore();
        }
        action(c, px, py, "PUNCH", (sent & PUNCH) != 0 || editing && last == 2);
        action(c, kx, ky, "KICK", (sent & KICK) != 0 || editing && last == 2);
    }

    private void action(Canvas c, float x, float y, String s, boolean on) {
        circle(c, x, y, br, on);
        text.setColor(on ? ON : INK);
        text.setAlpha(a(230));
        text.setTextSize(br * 0.5f);
        c.drawText(s, x, y - (text.ascent() + text.descent()) / 2, text);
    }

    private void circle(Canvas c, float x, float y, float r, boolean on) {
        fill.setShader(new RadialGradient(x, y - r * 0.3f, r * 1.2f, on ? 0x90000000 | (ON & 0xFFFFFF) : 0x60303848, 0x50101828, Shader.TileMode.CLAMP));
        fill.setAlpha(a(255));
        c.drawCircle(x, y, r, fill);
        fill.setShader(null);
        line.setColor(on ? ON : INK);
        line.setAlpha(a(on ? 255 : 130));
        c.drawCircle(x, y, r, line);
    }

    private void button(Canvas c, Btn b, float size, boolean solid, String label) {
        boolean on = b.pointer >= 0 || b == abc && keyboard;
        fill.setColor(on ? ON : BACK);
        fill.setAlpha(on ? 140 : a(solid ? 215 : 110));
        c.drawRoundRect(b.r, 2.4f * unit, 2.4f * unit, fill);
        line.setColor(on ? ON : INK);
        line.setAlpha(on ? 255 : a(130));
        c.drawRoundRect(b.r, 2.4f * unit, 2.4f * unit, line);
        text.setColor(INK);
        text.setAlpha(on ? 255 : a(230));
        text.setTextSize(size);
        c.drawText(label, b.r.centerX(), b.r.centerY() - (text.ascent() + text.descent()) / 2, text);
    }
}
