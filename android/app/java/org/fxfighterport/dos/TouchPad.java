package org.fxfighterport.dos;

import android.content.Context;
import android.graphics.*;
import android.view.*;
import java.util.*;

/** Érintőgombok: bal oldalt nyolcirányú gyűrű, jobb oldalt PUNCH és KICK (a kettő közé érve mindkettő), fölül ESC, szünet, ABC. */
final class TouchPad extends View {
    private static final int L = 1, R = 2, U = 4, D = 8, PUNCH = 16, KICK = 32;
    private static final int INK = 0xFFD8E4F0, ON = 0xFFFF9A2E, BACK = 0xFF101828;

    private static final class Btn {
        final String label;
        final int key;
        final RectF r = new RectF();
        int pointer = -1;
        Btn(String l, int k) { label = l; key = k; }
    }

    private final List<Btn> board = new ArrayList<>();
    private final Btn esc = new Btn("ESC", 0), pause = new Btn("II", KeyEvent.KEYCODE_BREAK), abc = new Btn("ABC", 0);
    private final Btn[] small = {esc, pause, abc};
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), line = new Paint(Paint.ANTI_ALIAS_FLAG), text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final RectF tmp = new RectF();
    private final GameActivity activity;
    private final Map<Integer, Integer> hits = new HashMap<>();     // ujj -> az ütés/rúgás bitjei
    private float unit, padX, padY, padR, px, py, kx, ky, br;
    private int padPointer = -1, dirs, sent;
    private boolean keyboard, controls = true;

    TouchPad(GameActivity c) {
        super(c);
        activity = c;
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
    }

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
        unit = h / 100f;
        float bar = Math.max((w - h * 4f / 3f) / 2, h * 0.42f);     // a 4:3-as kép melletti sáv
        padR = Math.min(bar * 0.43f, 25 * unit);
        padX = Math.max(bar * 0.52f, padR + 4 * unit);
        padY = h - padR - 8 * unit;
        br = Math.min(bar * 0.235f, 13 * unit);
        float cx = w - padX, off = br * 0.95f;
        px = cx - off; py = padY - off * 0.75f;                     // PUNCH bal-fent, KICK jobb-lent
        kx = cx + off; ky = padY + off * 0.75f;
        float sw = Math.min(bar * 0.36f, 19 * unit), sh = 10 * unit, top = 5 * unit;
        esc.r.set(padX - sw / 2, top, padX + sw / 2, top + sh);
        pause.r.set(cx - sw / 2, top, cx + sw / 2, top + sh);
        abc.r.set(padX - sw / 2, top + sh + 3 * unit, padX + sw / 2, top + 2 * sh + 3 * unit);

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
    /** Kontroller használatakor a gombok eltűnnek, az első érintésre visszajönnek. */
    void setControls(boolean on) { if (on != controls) { if (!on) releaseAll(); controls = on; invalidate(); } }

    void releaseAll() {
        padPointer = -1; dirs = 0; hits.clear();
        for (Btn b : small) b.pointer = -1;
        for (Btn b : board) b.pointer = -1;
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

    @Override public boolean onTouchEvent(MotionEvent e) {
        int i = e.getActionIndex(), id = e.getPointerId(i);
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: case MotionEvent.ACTION_POINTER_DOWN:
                if (!controls) { setControls(true); break; }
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

    private void press(int id, float x, float y) {
        if (keyboard)
            for (Btn b : board) if (b.r.contains(x, y)) { b.pointer = id; buzz(); GameActivity.tap(b.key); return; }
        for (Btn b : small) {
            tmp.set(b.r); tmp.inset(-unit, -unit);
            if (!tmp.contains(x, y)) continue;
            b.pointer = id;
            buzz();
            if (b == esc) activity.escape(); else if (b == abc) setKeyboard(!keyboard); else GameActivity.tap(b.key);
            return;
        }
        if (keyboard) return;
        if (x < getWidth() / 2f) {
            if (padPointer < 0 && Math.hypot(x - padX, y - padY) < padR * 1.5f) { padPointer = id; dirs = direction(x, y); }
        } else {
            int a = action(x, y);
            if (a != 0) hits.put(id, a);
        }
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

    @Override protected void onDraw(Canvas c) {
        if (!controls) return;
        line.setStrokeWidth(0.4f * unit);
        for (Btn b : small) button(c, b, 4.4f * unit, false);
        if (keyboard) { for (Btn b : board) button(c, b, 6 * unit, true); return; }
        circle(c, padX, padY, padR, padPointer >= 0);
        for (int i = 0; i < 8; i++) {
            double a = i * Math.PI / 4;
            boolean on = dirs == new int[]{R, R | D, D, D | L, L, L | U, U, U | R}[i];
            float ax = padX + (float) Math.cos(a) * padR * 0.72f, ay = padY + (float) Math.sin(a) * padR * 0.72f;
            fill.setColor(on ? ON : INK);
            fill.setAlpha(on ? 255 : 140);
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
        action(c, px, py, "PUNCH", (sent & PUNCH) != 0);
        action(c, kx, ky, "KICK", (sent & KICK) != 0);
    }

    private void action(Canvas c, float x, float y, String s, boolean on) {
        circle(c, x, y, br, on);
        text.setColor(on ? ON : INK);
        text.setAlpha(220);
        text.setTextSize(br * 0.5f);
        c.drawText(s, x, y - (text.ascent() + text.descent()) / 2, text);
    }

    private void circle(Canvas c, float x, float y, float r, boolean on) {
        fill.setColor(on ? ON : BACK);
        fill.setAlpha(on ? 70 : 80);
        c.drawCircle(x, y, r, fill);
        line.setColor(on ? ON : INK);
        line.setAlpha(on ? 255 : 120);
        c.drawCircle(x, y, r, line);
    }

    private void button(Canvas c, Btn b, float size, boolean solid) {
        boolean on = b.pointer >= 0 || b == abc && keyboard;
        fill.setColor(on ? ON : BACK);
        fill.setAlpha(on ? 120 : solid ? 215 : 80);
        c.drawRoundRect(b.r, 2 * unit, 2 * unit, fill);
        line.setColor(on ? ON : INK);
        line.setAlpha(on ? 255 : 120);
        c.drawRoundRect(b.r, 2 * unit, 2 * unit, line);
        text.setColor(INK);
        text.setAlpha(220);
        text.setTextSize(size);
        c.drawText(b.label, b.r.centerX(), b.r.centerY() - (text.ascent() + text.descent()) / 2, text);
    }
}
